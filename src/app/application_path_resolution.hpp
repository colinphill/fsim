// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <functional>
#include <system_error>

namespace fsim::app::application_detail {

// While a PathResolutionScope lives (one command, such as a workspace
// compile), how the file system resolves an absolute path is asked once per
// spelling: the links a command's paths pass through are taken as fixed for
// that command. Outside a scope, and for relative paths, every call asks the
// file system. (C4: one UVVM VIP compile resolved its few hundred source
// paths ~45,000 times, one readlink per path component each time.)
class PathResolutionScope final {
public:
    PathResolutionScope();
    ~PathResolutionScope();
    PathResolutionScope(const PathResolutionScope&) = delete;
    PathResolutionScope& operator=(const PathResolutionScope&) = delete;

private:
    bool owner_ { };
};

// support::detail::normalized_absolute_path, resolved once in a scope.
[[nodiscard]] std::filesystem::path resolved_absolute_path(
    const std::filesystem::path& path);

// support::native_fs::weakly_canonical, resolved once in a scope (with its
// error).
[[nodiscard]] std::filesystem::path resolved_weakly_canonical(
    const std::filesystem::path& path, std::error_code& error);

// `compute()` (the standard library directory), computed once in a scope.
[[nodiscard]] std::filesystem::path resolved_standard_library_directory(
    const std::function<std::filesystem::path()>& compute);

} // namespace fsim::app::application_detail
