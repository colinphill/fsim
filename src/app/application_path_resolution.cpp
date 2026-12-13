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

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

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

// Resolving a path whose last component is a plain name (not ".", ".." or
// empty) resolves its parent, through the scope's memo, and appends that
// name (analysis plan B1, 12-13): every directory resolves once per scope
// and a file costs one query of its own entry instead of one per component.
std::optional<std::filesystem::path> plain_leaf(const std::filesystem::path& path)
{
#if defined(__APPLE__)
    // Darwin's realpath gives a name its stored case and Unicode form, which
    // a composed path would not have: every path resolves whole there.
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

#ifdef _WIN32
// A reserved DOS device name (CON, PRN, AUX, NUL, COM0-9, LPT0-9, the
// superscript-digit COM/LPT forms, CONIN$, CONOUT$), with or without an
// extension or trailing spaces: Windows resolves it as the device, which
// FindFirstFileW reports as an entry of any directory. It resolves whole.
[[nodiscard]] bool device_name(const std::wstring_view leaf) noexcept
{
    // The name before an extension or a colon (`NUL.txt`, `NUL:`).
    auto stem = leaf.substr(0, leaf.find_first_of(L".:"));
    while (!stem.empty() && stem.back() == L' ') {
        stem.remove_suffix(1);
    }
    std::wstring upper;
    for (const wchar_t character : stem) {
        upper.push_back(character >= L'a' && character <= L'z'
                ? static_cast<wchar_t>(character - L'a' + L'A')
                : character);
    }
    if (upper == L"CON" || upper == L"PRN" || upper == L"AUX" || upper == L"NUL"
        || upper == L"CONIN$" || upper == L"CONOUT$") {
        return true;
    }
    if (upper.size() == 4U
        && (upper.starts_with(L"COM") || upper.starts_with(L"LPT"))) {
        const wchar_t digit = upper[3];
        return (digit >= L'0' && digit <= L'9') || digit == L'\u00B9'
            || digit == L'\u00B2' || digit == L'\u00B3';
    }
    return false;
}
#endif

// The spelling the resolution gives `leaf` inside the resolved directory
// `parent`, or nothing when the entry must resolve whole: a symbolic link (a
// reparse point on Windows) or an entry that cannot be inspected. On POSIX a
// missing entry keeps its spelling, as weakly_canonical keeps a missing
// tail. On Windows the resolution spells a name as the directory stores it
// (its case), which FindFirstFileW reports; a missing entry, or a leaf with
// a wildcard character, is left to the full resolution.
std::optional<std::filesystem::path> composed_leaf(
    const std::filesystem::path& parent, const std::filesystem::path& leaf)
{
#ifdef _WIN32
    if (leaf.native().find_first_of(L"*?") != std::wstring::npos
        || device_name(leaf.native())) {
        return std::nullopt;
    }
    WIN32_FIND_DATAW found { };
    const HANDLE search = FindFirstFileW(
        support::path_for_native_io(parent / leaf).c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) {
        // A missing entry resolves whole: Windows spells a missing name
        // its own way (a trailing dot or space dropped, a device name).
        return std::nullopt;
    }
    FindClose(search);
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        return std::nullopt;
    }
    return std::filesystem::path { found.cFileName };
#else
    std::error_code code;
    const auto status = support::native_fs::symlink_status(parent / leaf, code);
    if (code) {
        return code == std::errc::no_such_file_or_directory
            ? std::optional { leaf } : std::nullopt;
    }
    return support::native_fs::is_symlink(status) ? std::nullopt : std::optional { leaf };
#endif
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
        const auto parent = resolved_absolute_path(path.parent_path());
        if (const auto spelled = composed_leaf(parent, *leaf)) {
            result = parent / *spelled;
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
        if (!parent_error) {
            if (const auto spelled = composed_leaf(parent, *leaf)) {
                result.path = parent / *spelled;
                composed = true;
            }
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
