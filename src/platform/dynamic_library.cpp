// SPDX-License-Identifier: Apache-2.0
#include "fsim/platform/dynamic_library.hpp"

#if defined(_WIN32)
#  if !defined(NOMINMAX)
#    define NOMINMAX
#  endif
#  if !defined(WIN32_LEAN_AND_MEAN)
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  if !defined(PSAPI_VERSION)
#    define PSAPI_VERSION 2
#  endif
#  include <psapi.h>
#  include <vector>
#else
#  include <dlfcn.h>
#endif

#include <utility>

namespace fsim::platform {
namespace {

#if defined(_WIN32)
std::string windows_error(const DWORD code) {
    if (code == 0) {
        return "unknown Windows loader error";
    }
    char* message = nullptr;
    const auto size = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
            | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<char*>(&message),
        0,
        nullptr);
    std::string result =
        size == 0 || message == nullptr ? "Windows loader error " + std::to_string(code)
                                       : std::string{message, size};
    if (message != nullptr) {
        LocalFree(message);
    }
    return result;
}
#endif

} // namespace

DynamicLibrary::DynamicLibrary() noexcept = default;

DynamicLibrary::DynamicLibrary(void* handle) noexcept : handle_(handle) {}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

DynamicLibrary::~DynamicLibrary() {
    close();
}

std::unique_ptr<DynamicLibrary> DynamicLibrary::open(
    const std::filesystem::path& path, std::string& error, const bool global) {
    error.clear();
#if defined(_WIN32)
    (void)global;
    std::error_code path_error;
    const auto resolved = path.is_absolute()
        ? path.lexically_normal()
        : std::filesystem::absolute(path, path_error).lexically_normal();
    if (path_error) {
        error = "cannot resolve Windows library path: "
            + path_error.message();
        return nullptr;
    }
    // Resolve dependent DLLs from the loaded image's directory and the
    // process' safe default locations. This makes a cached plug-in independent
    // of the caller's current directory and avoids legacy search-path capture.
    // The loader accepts paths beyond MAX_PATH as-is. An extended-length
    // spelling would hide the module from GetModuleHandleExW in is_loaded.
    const auto handle = LoadLibraryExW(
        resolved.c_str(),
        nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR
            | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (handle == nullptr) {
        error = windows_error(GetLastError());
        return nullptr;
    }
    return std::unique_ptr<DynamicLibrary>{
        new DynamicLibrary{reinterpret_cast<void*>(handle)}};
#else
    dlerror();
    const auto handle = dlopen(
        path.c_str(), RTLD_NOW | (global ? RTLD_GLOBAL : RTLD_LOCAL));
    if (handle == nullptr) {
        const auto* message = dlerror();
        error = message == nullptr ? "unknown dynamic loader error" : message;
        return nullptr;
    }
    return std::unique_ptr<DynamicLibrary>{new DynamicLibrary{handle}};
#endif
}

void* DynamicLibrary::default_symbol(const std::string_view name) {
    if (name.empty() || name.find('\0') != std::string_view::npos) {
        return nullptr;
    }
    const std::string owned_name{name};
#if defined(_WIN32)
    // Windows has no global symbol namespace: search the program, then every
    // other module of the process in load order.
    const auto process = GetCurrentProcess();
    std::vector<HMODULE> modules(64);
    DWORD needed = 0;
    while (true) {
        const auto capacity =
            static_cast<DWORD>(modules.size() * sizeof(HMODULE));
        if (!K32EnumProcessModules(process, modules.data(), capacity, &needed)) {
            return nullptr;
        }
        if (needed <= capacity) {
            break;
        }
        modules.resize(needed / sizeof(HMODULE));
    }
    modules.resize(needed / sizeof(HMODULE));
    for (const auto module : modules) {
        if (const auto address = GetProcAddress(module, owned_name.c_str())) {
            return reinterpret_cast<void*>(address);
        }
    }
    return nullptr;
#else
    return dlsym(RTLD_DEFAULT, owned_name.c_str());
#endif
}

bool DynamicLibrary::is_loaded(
    const std::filesystem::path& path) noexcept {
    if (path.empty()) {
        return false;
    }
#if defined(_WIN32)
    std::error_code path_error;
    const auto resolved = path.is_absolute()
        ? path.lexically_normal()
        : std::filesystem::absolute(path, path_error).lexically_normal();
    if (path_error) {
        return false;
    }
    HMODULE module = nullptr;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            resolved.c_str(),
            &module)) {
        return true;
    }
    return false;
#elif defined(RTLD_NOLOAD)
    const auto handle = dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
    if (handle == nullptr) {
        return false;
    }
    dlclose(handle);
    return true;
#else
    (void)path;
    return false;
#endif
}

std::filesystem::path DynamicLibrary::module_path(const void* const address) {
    if (address == nullptr) {
        return {};
    }
#if defined(_WIN32)
    HMODULE module = nullptr;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(address),
            &module)
        == 0) {
        return {};
    }
    std::wstring path(MAX_PATH, L'\0');
    while (path.size() <= 32768U) {
        const auto length = GetModuleFileNameW(
            module, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) {
            return {};
        }
        if (length < path.size()) {
            path.resize(length);
            return std::filesystem::path{path};
        }
        path.resize(path.size() * 2U);
    }
    return {};
#else
    Dl_info info{};
    if (dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
        return {};
    }
    std::error_code error;
    auto path = std::filesystem::absolute(info.dli_fname, error);
    return error ? std::filesystem::path{} : path.lexically_normal();
#endif
}

void* DynamicLibrary::open_beside(const void* const address,
    const std::filesystem::path& file, const std::string_view entry,
    std::string& error, const bool global) {
    const auto self = module_path(address);
    const auto path = self.empty() ? file : self.parent_path() / file;
    auto library = open(path, error, global);
    if (!library) {
        error = "cannot load '" + path.string() + "': " + error;
        return nullptr;
    }
    auto* const symbol = library->symbol(entry, error);
    if (symbol == nullptr) {
        error = "'" + path.string() + "' has no entry " + std::string{entry}
            + ": " + error;
        return nullptr;
    }
    // Never unloaded: code and objects the library made stay in use.
    static_cast<void>(library.release());
    return symbol;
}

void* DynamicLibrary::symbol(const std::string_view name, std::string& error) const {
    error.clear();
    if (handle_ == nullptr || name.empty() || name.find('\0') != std::string_view::npos) {
        error = "invalid dynamic-library symbol request";
        return nullptr;
    }
    const std::string owned_name{name};
#if defined(_WIN32)
    const auto address =
        GetProcAddress(reinterpret_cast<HMODULE>(handle_), owned_name.c_str());
    if (address == nullptr) {
        error = windows_error(GetLastError());
        return nullptr;
    }
    return reinterpret_cast<void*>(address);
#else
    dlerror();
    const auto address = dlsym(handle_, owned_name.c_str());
    if (const auto* message = dlerror(); message != nullptr) {
        error = message;
        return nullptr;
    }
    return address;
#endif
}

bool DynamicLibrary::valid() const noexcept {
    return handle_ != nullptr;
}

void DynamicLibrary::close() noexcept {
    if (handle_ == nullptr) {
        return;
    }
#if defined(_WIN32)
    FreeLibrary(reinterpret_cast<HMODULE>(handle_));
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
}

} // namespace fsim::platform
