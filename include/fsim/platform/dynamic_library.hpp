// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace fsim::platform {

class DynamicLibrary final {
public:
    DynamicLibrary() noexcept;
    DynamicLibrary(DynamicLibrary&& other) noexcept;
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    ~DynamicLibrary();

    /// Load a library. A global one's symbols also resolve references of
    /// libraries loaded after it and default_symbol lookups.
    [[nodiscard]] static std::unique_ptr<DynamicLibrary> open(
        const std::filesystem::path& path, std::string& error,
        bool global = false);
    /// A symbol of the program or of any globally loaded library (on
    /// Windows, of any module of the process); null when none defines it.
    [[nodiscard]] static void* default_symbol(std::string_view name);
    [[nodiscard]] static bool is_loaded(
        const std::filesystem::path& path) noexcept;
    /// The file of the loaded module (program or library) holding
    /// `address`; empty when none does.
    [[nodiscard]] static std::filesystem::path module_path(
        const void* address);
    /// Load `file` from the directory of the module holding `address` (a
    /// library fsim installs beside its own), else by `file` alone. The
    /// library stays loaded for the life of the process; null on failure.
    /// A global one is loaded as open(..., global = true) loads it.
    [[nodiscard]] static void* open_beside(const void* address,
        const std::filesystem::path& file, std::string_view entry,
        std::string& error, bool global = false);

    [[nodiscard]] void* symbol(std::string_view name, std::string& error) const;
    [[nodiscard]] bool valid() const noexcept;

private:
    explicit DynamicLibrary(void* handle) noexcept;
    void close() noexcept;

    void* handle_{};
};

} // namespace fsim::platform
