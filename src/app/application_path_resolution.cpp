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
    auto result = support::detail::normalized_absolute_path(path);
    const std::scoped_lock lock { memo->mutex };
    return memo->normalized.try_emplace(path.native(), std::move(result)).first->second;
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
    result.path = support::native_fs::weakly_canonical(path, result.error);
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
