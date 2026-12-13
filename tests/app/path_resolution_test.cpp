// SPDX-License-Identifier: Apache-2.0
// Path resolution inside a PathResolutionScope (analysis plan B1): a path is
// resolved as its resolved parent joined with its last component, which must
// give exactly what resolving the whole path gives (POSIX lstat of the leaf;
// Windows FindFirstFileW, which also gives the name's on-disk case), first
// and stored.
#include "../../src/app/application_path_resolution.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using fsim::app::application_detail::PathResolutionScope;
using fsim::app::application_detail::resolved_absolute_path;
using fsim::app::application_detail::resolved_weakly_canonical;

int failures = 0;

void expect_same(const fs::path& query)
{
    std::error_code full_error;
    const auto full = fsim::support::native_fs::weakly_canonical(query, full_error);
    const auto full_absolute = fsim::support::detail::normalized_absolute_path(query);
    // Twice: the first call resolves (composed or whole), the second is the
    // stored answer.
    for (int round = 0; round < 2; ++round) {
        std::error_code error;
        const auto resolved = resolved_weakly_canonical(query, error);
        if (resolved != full || error != full_error) {
            std::cerr << "weakly_canonical differs for " << query.string() << ": "
                      << resolved.string() << " vs " << full.string() << '\n';
            ++failures;
        }
        const auto absolute = resolved_absolute_path(query);
        if (absolute != full_absolute) {
            std::cerr << "absolute path differs for " << query.string() << ": "
                      << absolute.string() << " vs " << full_absolute.string() << '\n';
            ++failures;
        }
    }
}

void write_file(const fs::path& path)
{
    std::ofstream output { fsim::support::path_for_native_io(path) };
    output << "-- test\n";
}

} // namespace

int main()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path()
        / ("fsim-path-resolution-" + std::to_string(stamp));
    std::error_code error;
    fs::create_directories(root / "Dir" / "Sub", error);
    if (error) {
        std::cerr << "cannot create " << root.string() << ": " << error.message() << '\n';
        return 1;
    }
    write_file(root / "Dir" / "Sub" / "File.vhd");
    {
        // Each query in its own scope, so each starts unresolved, and all of
        // them in one scope, so later ones reuse resolved directories.
        const std::vector<fs::path> queries {
            root / "Dir" / "Sub" / "File.vhd",
            // Another case: on Windows the same file (its stored case comes
            // back); on a case-sensitive system a missing path.
            root / "dir" / "SUB" / "file.VHD",
            root / "Dir" / "Sub" / "missing.vhd",
            root / "Dir" / "Missing" / "deeper.vhd",
            root / "Dir" / "Sub" / ".." / "Sub" / "File.vhd",
            root / "Dir" / "." / "Sub" / "File.vhd",
            // Shapes that resolve whole: a trailing separator, a ".." leaf,
            // a path through a regular file, the root.
            root / "Dir" / "Sub" / "",
            root / "Dir" / "Sub" / "..",
            root / "Dir" / "Sub" / "File.vhd" / "inside.vhd",
            root.root_path(),
#ifdef _WIN32
            // Names Windows spells its own way when they do not exist.
            root / "Dir" / "Sub" / "missing.",
            root / "Dir" / "Sub" / "nul",
            root / "Dir" / "Sub" / "NUL.txt",
            root / "Dir" / "Sub" / "com1",
            root / "Dir" / "Sub" / "Con .vhd",
#endif
        };
        for (const auto& query : queries) {
            const PathResolutionScope scope;
            expect_same(query);
        }
        const PathResolutionScope scope;
        for (const auto& query : queries) {
            expect_same(query);
        }
    }
    {
        // A relative path is never stored: it resolves whole each time.
        const PathResolutionScope scope;
        expect_same(fs::path { "relative" } / "File.vhd");
    }
    // Links resolve whole (where this system lets the test make them).
    fs::create_symlink(root / "Dir" / "Sub" / "File.vhd",
        root / "Dir" / "Sub" / "Link.vhd", error);
    const bool file_link = !error;
    error.clear();
    fs::create_directory_symlink(root / "Dir", root / "DirLink", error);
    const bool directory_link = !error;
    {
        const PathResolutionScope scope;
        if (file_link) {
            expect_same(root / "Dir" / "Sub" / "Link.vhd");
        }
        if (directory_link) {
            expect_same(root / "DirLink" / "Sub" / "File.vhd");
            expect_same(root / "DirLink" / "Sub" / "missing.vhd");
        }
        expect_same(root / "Dir" / "Sub" / "File.vhd");
    }
    fs::remove_all(root, error);
    if (failures != 0) {
        std::cerr << failures << " resolution difference(s)\n";
        return 1;
    }
    std::cout << "path resolution: composed and whole resolutions agree"
              << (file_link ? "" : " (no file link made)")
              << (directory_link ? "" : " (no directory link made)") << '\n';
    return 0;
}
