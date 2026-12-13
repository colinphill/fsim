// SPDX-License-Identifier: Apache-2.0
#include "application_path_resolution.hpp"

#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace fsim::app::application_detail {
namespace {

struct Resolution {
    std::filesystem::path path;
    std::error_code error;
};

struct Memo {
    std::mutex mutex;
    std::unordered_map<std::filesystem::path::string_type, std::filesystem::path> normalized;
    std::unordered_map<std::filesystem::path::string_type, Resolution> canonical;
    std::optional<std::filesystem::path> standard_library_directory;
};

std::atomic<Memo*> active_memo { nullptr };

// The last component of `path` when resolving it is resolving its parent and
// appending it (analysis plan B1, 12-13): a plain name (not ".", ".." or
// empty) whose entry is not a symbolic link, or does not exist. A source,
// object or catalog path then costs one lstat instead of one readlink per
// component; every directory resolves once per scope. Otherwise nothing.
// On Windows a path resolves in one call (GetFinalPathNameByHandle), which
// also gives each component its on-disk case that a composed path would not
// have: there every path resolves whole, as before.
std::optional<std::filesystem::path> plain_leaf(const std::filesystem::path& path)
{
#ifdef _WIN32
    static_cast<void>(path);
    return std::nullopt;
#else
    const auto leaf = path.filename();
    if (leaf.empty() || leaf == "." || leaf == ".." || !path.has_parent_path()
        || path.parent_path() == path) {
        return std::nullopt;
    }
    return leaf;
#endif
}

// Whether `entry` (a resolved directory joined with a plain leaf) names no
// symbolic link: a real entry, or none.
bool not_a_link(const std::filesystem::path& entry)
{
    std::error_code code;
    const auto status = support::native_fs::symlink_status(entry, code);
    if (code) {
        return code == std::errc::no_such_file_or_directory;
    }
    return !support::native_fs::is_symlink(status);
}

} // namespace

PathResolutionScope::PathResolutionScope()
{
    auto memo = std::make_unique<Memo>();
    Memo* expected = nullptr;
    // A nested scope uses the outer one's memo.
    if (active_memo.compare_exchange_strong(expected, memo.get())) {
        memo.release();
        owner_ = true;
    }
}

PathResolutionScope::~PathResolutionScope()
{
    if (owner_) {
        delete active_memo.exchange(nullptr);
    }
}

std::filesystem::path resolved_absolute_path(const std::filesystem::path& path)
{
    auto* const memo = active_memo.load(std::memory_order_acquire);
    if (memo == nullptr || !path.is_absolute()) {
        return support::detail::normalized_absolute_path(path);
    }
    {
        const std::scoped_lock lock { memo->mutex };
        if (const auto found = memo->normalized.find(path.native());
            found != memo->normalized.end()) {
            if (semantic::lookup_verify_enabled()
                && support::detail::normalized_absolute_path(path) != found->second) {
                semantic::lookup_mismatch("application_path_resolution.cpp:resolved_absolute_path");
            }
            return found->second;
        }
    }
    std::optional<std::filesystem::path> result;
    if (const auto leaf = plain_leaf(path)) {
        auto entry = resolved_absolute_path(path.parent_path()) / *leaf;
        if (not_a_link(entry)) {
            result = std::move(entry);
            if (semantic::lookup_verify_enabled()
                && support::detail::normalized_absolute_path(path) != *result) {
                semantic::lookup_mismatch(
                    "application_path_resolution.cpp:resolved_absolute_path composed");
            }
        }
    }
    if (!result) {
        result = support::detail::normalized_absolute_path(path);
    }
    const std::scoped_lock lock { memo->mutex };
    return memo->normalized.try_emplace(path.native(), std::move(*result)).first->second;
}

std::filesystem::path resolved_weakly_canonical(
    const std::filesystem::path& path, std::error_code& error)
{
    auto* const memo = active_memo.load(std::memory_order_acquire);
    if (memo == nullptr || !path.is_absolute()) {
        return support::native_fs::weakly_canonical(path, error);
    }
    {
        const std::scoped_lock lock { memo->mutex };
        if (const auto found = memo->canonical.find(path.native());
            found != memo->canonical.end()) {
            if (semantic::lookup_verify_enabled()) {
                std::error_code fresh_error;
                const auto fresh = support::native_fs::weakly_canonical(path, fresh_error);
                if (fresh != found->second.path || fresh_error != found->second.error) {
                    semantic::lookup_mismatch(
                        "application_path_resolution.cpp:resolved_weakly_canonical");
                }
            }
            error = found->second.error;
            return found->second.path;
        }
    }
    Resolution result;
    bool composed = false;
    if (const auto leaf = plain_leaf(path)) {
        std::error_code parent_error;
        const auto parent = resolved_weakly_canonical(path.parent_path(), parent_error);
        if (!parent_error && not_a_link(parent / *leaf)) {
            result.path = parent / *leaf;
            composed = true;
        }
    }
    if (!composed) {
        result.path = support::native_fs::weakly_canonical(path, result.error);
    } else if (semantic::lookup_verify_enabled()) {
        std::error_code fresh_error;
        const auto fresh = support::native_fs::weakly_canonical(path, fresh_error);
        if (fresh != result.path || fresh_error) {
            semantic::lookup_mismatch(
                "application_path_resolution.cpp:resolved_weakly_canonical composed");
        }
    }
    const std::scoped_lock lock { memo->mutex };
    const auto& stored
        = memo->canonical.try_emplace(path.native(), std::move(result)).first->second;
    error = stored.error;
    return stored.path;
}

std::filesystem::path resolved_standard_library_directory(
    const std::function<std::filesystem::path()>& compute)
{
    auto* const memo = active_memo.load(std::memory_order_acquire);
    if (memo == nullptr) {
        return compute();
    }
    {
        const std::scoped_lock lock { memo->mutex };
        if (memo->standard_library_directory) {
            if (semantic::lookup_verify_enabled()
                && compute() != *memo->standard_library_directory) {
                semantic::lookup_mismatch(
                    "application_path_resolution.cpp:resolved_standard_library_directory");
            }
            return *memo->standard_library_directory;
        }
    }
    auto result = compute();
    const std::scoped_lock lock { memo->mutex };
    if (!memo->standard_library_directory) {
        memo->standard_library_directory = std::move(result);
    }
    return *memo->standard_library_directory;
}

} // namespace fsim::app::application_detail
