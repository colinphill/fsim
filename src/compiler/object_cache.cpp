// SPDX-License-Identifier: Apache-2.0
#include "fsim/compiler/object_cache.hpp"
#include "fsim/compiler/cache_support.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <utility>
#include <limits>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <thread>
#include <unordered_set>

#if defined(_WIN32)
#  if !defined(NOMINMAX)
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <csignal>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

namespace fsim::compiler {
namespace {

constexpr std::uintmax_t kMaximumCacheEntryBytes =
    256U * 1024U * 1024U;

std::atomic_uint64_t lock_counter{};

void hash_size(support::Sha256& hasher, const std::size_t size) noexcept {
    std::array<std::byte, sizeof(std::uint64_t)> encoded{};
    const auto value = static_cast<std::uint64_t>(size);
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        encoded[i] = static_cast<std::byte>((value >> (i * 8U)) & 0xffU);
    }
    hasher.update(encoded);
}

std::optional<std::vector<std::byte>> read_all(
    const std::filesystem::path& path,
    std::error_code& error,
    const std::uintmax_t maximum_size =
        std::numeric_limits<std::uintmax_t>::max()) {
    error.clear();
    const auto size = support::native_fs::file_size(path, error);
    if (error) {
        return std::nullopt;
    }
    if (size > maximum_size
        || size > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())
        || size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        error = std::make_error_code(std::errc::file_too_large);
        return std::nullopt;
    }

    auto stream = support::native_fs::open_ifstream(path, std::ios::binary);
    if (!stream) {
        error = std::make_error_code(std::errc::io_error);
        return std::nullopt;
    }
    std::vector<std::byte> result(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(result.size()));
    if (!stream && !result.empty()) {
        error = std::make_error_code(std::errc::io_error);
        return std::nullopt;
    }
    return result;
}

} // namespace

namespace detail {
namespace {

constexpr std::string_view kLockMagic = "FSIM-CACHE-LOCK-V1";
constexpr std::chrono::milliseconds kLockPoll{5};
#if defined(_WIN32)
// How long a lock directory may keep refusing creation with access denied
// before the refusal is reported. Windows refuses to create a directory
// whose earlier removal is still pending (another handle, an indexer or a
// virus scanner holds it), which a releasing owner leaves for a moment.
constexpr std::chrono::milliseconds kPendingDeleteWait{5000};
#endif

struct ActiveLocks {
    std::mutex mutex;
    std::unordered_set<std::string> tokens;
};

[[nodiscard]] ActiveLocks& active_locks() {
    // Construct on first lock acquisition so this registry also outlives any
    // static-duration CacheDirectoryLock whose constructor registered in it.
    static ActiveLocks locks;
    return locks;
}

void register_active_lock(const std::string& token) {
    auto& locks = active_locks();
    const std::scoped_lock lock{locks.mutex};
    locks.tokens.insert(token);
}

void unregister_active_lock(const std::string& token) noexcept {
    auto& locks = active_locks();
    const std::scoped_lock lock{locks.mutex};
    locks.tokens.erase(token);
}

[[nodiscard]] bool active_lock(const std::string& token) noexcept {
    auto& locks = active_locks();
    const std::scoped_lock lock{locks.mutex};
    return locks.tokens.contains(token);
}

[[nodiscard]] std::uint64_t current_process_id() noexcept {
#if defined(_WIN32)
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(::getpid());
#endif
}

struct LockOwner {
    std::uint64_t process_id{};
    std::string token;
};

[[nodiscard]] std::optional<LockOwner> read_owner(
    const std::filesystem::path& directory) {
    auto stream = support::native_fs::open_ifstream(directory / "owner", std::ios::binary);
    std::string magic;
    LockOwner owner;
    if (!stream || !std::getline(stream, magic) || magic != kLockMagic
        || !(stream >> owner.process_id >> owner.token) || owner.token.empty()) {
        return std::nullopt;
    }
    return owner;
}

[[nodiscard]] bool write_owner_exclusive(
    const std::filesystem::path& directory,
    const LockOwner& owner,
    std::error_code& error) {
    const auto marker = directory / "owner";
    const auto text = std::string{kLockMagic} + "\n"
        + std::to_string(owner.process_id) + " " + owner.token + "\n";
#if defined(_WIN32)
    const HANDLE file = CreateFileW(
        support::path_for_native_io(marker).c_str(), GENERIC_WRITE, 0,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = std::error_code{
            static_cast<int>(GetLastError()), std::system_category()};
        return false;
    }
    DWORD written = 0;
    const bool ok =
        WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
        && written == static_cast<DWORD>(text.size());
    const auto native_error = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        error = std::error_code{static_cast<int>(native_error), std::system_category()};
        return false;
    }
#else
    const int descriptor =
        ::open(support::path_for_native_io(marker).c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (descriptor < 0) {
        error = std::error_code{errno, std::generic_category()};
        return false;
    }
    std::size_t offset = 0;
    while (offset < text.size()) {
        const auto count =
            ::write(descriptor, text.data() + offset, text.size() - offset);
        if (count > 0) {
            offset += static_cast<std::size_t>(count);
            continue;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        error = std::error_code{errno, std::generic_category()};
        ::close(descriptor);
        return false;
    }
    // Not synced (owner 12-13: consistent, not durable): an application
    // crash leaves the record; an OS crash may leave it empty, and an empty
    // owner record is recovered by age (old_enough), as an unreadable one is.
    ::close(descriptor);
#endif
    error.clear();
    return true;
}

[[nodiscard]] bool old_enough(
    const std::filesystem::path& path,
    const std::chrono::seconds stale_after,
    std::error_code& error) {
    const auto stamp = support::native_fs::last_write_time(path, error);
    if (error) {
        return false;
    }
    return std::filesystem::file_time_type::clock::now() - stamp >= stale_after;
}

[[nodiscard]] bool stale_lock(
    const std::filesystem::path& path,
    const std::chrono::seconds stale_after,
    std::error_code& error) {
    error.clear();
    if (const auto owner = read_owner(path)) {
        if (owner->process_id == current_process_id()) {
            return !active_lock(owner->token);
        }
        return !process_is_alive(owner->process_id);
    }
    return old_enough(path, stale_after, error);
}

[[nodiscard]] bool recover_stale_lock(
    const std::filesystem::path& path,
    const std::string_view contender_token,
    const std::chrono::seconds stale_after,
    std::error_code& error) {
    const auto original_owner = read_owner(path);
    if (!stale_lock(path, stale_after, error) || error) {
        return false;
    }

    const auto quarantine =
        std::filesystem::path{path.string() + ".stale." + std::string{contender_token}};
    support::native_fs::rename(path, quarantine, error);
    if (error) {
        // Another contender either recovered the lock or its owner released it.
        error.clear();
        return false;
    }

    const auto quarantined_owner = read_owner(quarantine);
    const bool same_owner =
        (!original_owner && !quarantined_owner)
        || (original_owner && quarantined_owner
            && original_owner->process_id == quarantined_owner->process_id
            && original_owner->token == quarantined_owner->token);
    std::error_code ignored;
    if (same_owner) {
        support::native_fs::remove_all(quarantine, ignored);
        return true;
    }

    // Ownership changed while recovery was being attempted. Restore the
    // directory if possible and conservatively leave it alone otherwise.
    support::native_fs::rename(quarantine, path, ignored);
    return false;
}

[[nodiscard]] std::string new_lock_token() {
    const auto serial = lock_counter.fetch_add(1, std::memory_order_relaxed);
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::to_string(current_process_id()) + "-" + std::to_string(now) + "-"
        + std::to_string(serial);
}

} // namespace

bool process_is_alive(const std::uint64_t process_id) noexcept {
    if (process_id == 0
        || process_id > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
        return false;
    }
#if defined(_WIN32)
    const HANDLE process =
        OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                    static_cast<DWORD>(process_id));
    if (process == nullptr) {
        // Access denial is conservative: a process that cannot be inspected
        // must be treated as alive.
        return GetLastError() != ERROR_INVALID_PARAMETER;
    }
    const auto state = WaitForSingleObject(process, 0);
    CloseHandle(process);
    return state == WAIT_TIMEOUT;
#else
    const auto native_id = static_cast<pid_t>(process_id);
    if (::kill(native_id, 0) == 0) {
        return true;
    }
    return errno == EPERM;
#endif
}

CacheDirectoryLock::CacheDirectoryLock(
    std::filesystem::path path,
    std::error_code& error,
    const std::chrono::milliseconds wait_for,
    const std::chrono::seconds stale_after)
    : path_(std::move(path)), token_(new_lock_token()) {
    const bool wait_forever = wait_for == std::chrono::milliseconds::max();
    const auto deadline = wait_forever
        ? std::chrono::steady_clock::time_point::max()
        : std::chrono::steady_clock::now() + wait_for;
#if defined(_WIN32)
    std::optional<std::chrono::steady_clock::time_point> pending_delete_since;
#endif
    while (true) {
        error.clear();
        if (support::native_fs::create_directory(path_, error)) {
            const LockOwner owner{current_process_id(), token_};
            // Register before publishing the owner record. A same-process
            // contender that observes the record must never reclaim a lock
            // that is still active in this process.
            try {
                register_active_lock(token_);
            } catch (const std::bad_alloc&) {
                error = std::make_error_code(std::errc::not_enough_memory);
                std::error_code ignored;
                support::native_fs::remove_all(path_, ignored);
                return;
            }
            if (write_owner_exclusive(path_, owner, error)) {
                held_ = true;
                return;
            }
            // Do not remove a directory now owned by a racing process.
            if (const auto published = read_owner(path_);
                published && published->token == token_) {
                std::error_code ignored;
                support::native_fs::remove_all(path_, ignored);
            }
            unregister_active_lock(token_);
            return;
        }
        if (error && error != std::errc::file_exists) {
#if defined(_WIN32)
            // A lock directory still pending removal after its owner
            // released it refuses creation with access denied (CI r19:
            // a second writer's begin_library failed right after the
            // first released). Retry it like a held lock, for a bounded
            // time so a directory that is truly not writable still fails.
            if (error == std::errc::permission_denied) {
                const auto now = std::chrono::steady_clock::now();
                if (!pending_delete_since) {
                    pending_delete_since = now;
                }
                if (now - *pending_delete_since < kPendingDeleteWait
                    && (wait_forever || now < deadline)) {
                    std::this_thread::sleep_for(kLockPoll);
                    continue;
                }
            }
#endif
            return;
        }
#if defined(_WIN32)
        pending_delete_since.reset();
#endif
        error.clear();
        if (recover_stale_lock(path_, token_, stale_after, error)) {
            continue;
        }
        if (!wait_forever && std::chrono::steady_clock::now() >= deadline) {
            error = std::make_error_code(std::errc::timed_out);
            return;
        }
        std::this_thread::sleep_for(kLockPoll);
    }
}

CacheDirectoryLock::~CacheDirectoryLock() {
    if (!held_) {
        return;
    }
    const auto owner = read_owner(path_);
    if (!owner || owner->token != token_
        || owner->process_id != current_process_id()) {
        unregister_active_lock(token_);
        return;
    }
    std::error_code ignored;
    support::native_fs::remove(path_ / "owner", ignored);
    support::native_fs::remove(path_, ignored);
    // Windows virus scanners and indexers can transiently prevent either
    // removal. Once this destructor has stopped touching the canonical path,
    // make its token reclaimable so a later operation in the same process
    // cannot wait forever on an owner record that no longer owns anything.
    unregister_active_lock(token_);
}

bool CacheDirectoryLock::held() const noexcept {
    return held_;
}

bool atomic_replace_file(
    const std::filesystem::path& source,
    const std::filesystem::path& destination,
    std::error_code& error) noexcept {
    error.clear();
#if defined(_WIN32)
    // Endpoint scanners on hosted Windows runners have held newly replaced
    // cache files for longer than the former 505 ms window. Keep the retry
    // bounded, but allow five seconds for a transient sharing lock to clear.
    constexpr DWORD maximum_attempts = 1001;
    for (DWORD attempt = 0; attempt < maximum_attempts; ++attempt) {
        if (MoveFileExW(
                support::path_for_native_io(source).c_str(),
                support::path_for_native_io(destination).c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        const auto native_error = GetLastError();
        const bool transient = native_error == ERROR_ACCESS_DENIED
            || native_error == ERROR_SHARING_VIOLATION
            || native_error == ERROR_LOCK_VIOLATION;
        if (!transient || attempt + 1 == maximum_attempts) {
            error = std::error_code{
                static_cast<int>(native_error), std::system_category()};
            return false;
        }
        Sleep(5);
    }
    return false;
#else
    if (::rename(source.c_str(), destination.c_str()) == 0) {
        return true;
    }
    error = std::error_code{errno, std::generic_category()};
    return false;
#endif
}

} // namespace detail

CacheKeyBuilder::CacheKeyBuilder() {
    add("format", "fsim-cache-key-v1");
}

CacheKeyBuilder& CacheKeyBuilder::add(
    const std::string_view label, const std::string_view value) noexcept {
    return add_bytes(label, std::as_bytes(std::span{value.data(), value.size()}));
}

CacheKeyBuilder& CacheKeyBuilder::add_bytes(
    const std::string_view label, const std::span<const std::byte> value) noexcept {
    if (finished_) {
        return *this;
    }
    hash_size(hasher_, label.size());
    hasher_.update(label);
    hash_size(hasher_, value.size());
    hasher_.update(value);
    return *this;
}

bool CacheKeyBuilder::add_file(
    const std::string_view label, const std::filesystem::path& path, std::error_code& error) {
    const auto data = read_all(path, error);
    if (!data) {
        return false;
    }
    add(label, path.generic_string());
    add_bytes("content", *data);
    return true;
}

std::string CacheKeyBuilder::finish() {
    finished_ = true;
    return support::Sha256::hex(hasher_.finish());
}

struct ObjectCache::Connection {
    std::filesystem::path path;
    // Whether the directory was found to be a cache of this format (a copy
    // sharing the connection checks it once).
    std::mutex mutex;
    bool checked{};
};

namespace {

// The cache is a directory: a marker file naming its format, and one file
// per entry named by its key, flat (workspace state stays at most two
// directories below .fsim, tests/app/workspace_long_paths_test.cpp), written
// whole under a
// temporary name beside it and renamed into place, so a reader sees the
// old entry or the new one; an interrupted writer leaves only its
// temporary file, which prune removes. An entry file is a 32-byte header,
// then the payload:
//   bytes  0-7   "FSIMOBJ1"
//   bytes  8-15  payload size, little-endian
//   bytes 16-23  xxh64 (seed 0) of the payload, little-endian
//   bytes 24-31  xxh64 of the key, little-endian
// A load verifies all four and reads nothing else; any mismatch is a
// corrupt entry, a miss. The entry file's modification time is its last
// use: a hit sets it, and prune removes the least recently used first.
// Nothing is flushed to disk: an entry a power failure tears fails its
// checksum and is rebuilt.
constexpr std::string_view kEntryMagic{"FSIMOBJ1"};
constexpr std::size_t kHeaderBytes = 32;
constexpr std::string_view kMarkerName{"fsim-object-cache"};
constexpr std::string_view kMarkerPrefix{"fsim object cache "};
constexpr std::string_view kMarkerText{"fsim object cache 1\n"};
constexpr std::string_view kTemporarySuffix{".tmp"};
// A temporary file this old belongs to a writer that died.
constexpr std::chrono::hours kAbandonedTemporaryAge{1};
std::atomic_uint64_t temporary_counter{};

void put_u64(char* out, const std::uint64_t value) noexcept {
    for (std::size_t i = 0; i < 8U; ++i) {
        out[i] = static_cast<char>((value >> (i * 8U)) & 0xffU);
    }
}

[[nodiscard]] std::uint64_t get_u64(const char* in) noexcept {
    std::uint64_t value{};
    for (std::size_t i = 0; i < 8U; ++i) {
        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(in[i])) << (i * 8U);
    }
    return value;
}

[[nodiscard]] std::filesystem::path entry_path(
    const std::filesystem::path& root, const std::string_view key) {
    return root / std::string{key};
}

[[nodiscard]] std::uint64_t current_process_id() noexcept {
#if defined(_WIN32)
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(::getpid());
#endif
}

// A file opened for reading that others may still rename over or delete
// (Windows: FILE_SHARE_DELETE, which std::ifstream does not grant).
class EntryFile final {
public:
    explicit EntryFile(const std::filesystem::path& path, std::error_code& error) {
#if defined(_WIN32)
        handle_ = CreateFileW(support::path_for_native_io(path).c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            const auto native = GetLastError();
            error = native == ERROR_FILE_NOT_FOUND || native == ERROR_PATH_NOT_FOUND
                ? std::make_error_code(std::errc::no_such_file_or_directory)
                : std::make_error_code(std::errc::io_error);
        }
#else
        descriptor_ = ::open(support::path_for_native_io(path).c_str(), O_RDONLY | O_CLOEXEC);
        if (descriptor_ < 0) {
            error = errno == ENOENT || errno == ENOTDIR
                ? std::make_error_code(std::errc::no_such_file_or_directory)
                : std::make_error_code(std::errc::io_error);
        }
#endif
    }
    EntryFile(const EntryFile&) = delete;
    EntryFile& operator=(const EntryFile&) = delete;
    ~EntryFile() {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
#else
        if (descriptor_ >= 0) {
            ::close(descriptor_);
        }
#endif
    }
    [[nodiscard]] std::optional<std::uint64_t> size() const noexcept {
#if defined(_WIN32)
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(handle_, &size) || size.QuadPart < 0) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(size.QuadPart);
#else
        struct stat information{};
        if (::fstat(descriptor_, &information) != 0 || information.st_size < 0) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(information.st_size);
#endif
    }
    // Reads exactly `size` bytes from the current position.
    [[nodiscard]] bool read(char* out, std::size_t size) noexcept {
        while (size != 0U) {
#if defined(_WIN32)
            const auto chunk = static_cast<DWORD>(
                std::min<std::size_t>(size, std::size_t{1} << 30U));
            DWORD read_bytes{};
            if (!::ReadFile(handle_, out, chunk, &read_bytes, nullptr) || read_bytes == 0U) {
                return false;
            }
#else
            const auto read_bytes = ::read(descriptor_, out,
                std::min<std::size_t>(size, std::size_t{1} << 30U));
            if (read_bytes < 0 && errno == EINTR) {
                continue;
            }
            if (read_bytes <= 0) {
                return false;
            }
#endif
            out += read_bytes;
            size -= static_cast<std::size_t>(read_bytes);
        }
        return true;
    }

private:
#if defined(_WIN32)
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    int descriptor_{-1};
#endif
};

// Whether `name` is a temporary file publish_file makes for the marker or
// an entry: `.<marker or key>.<process>-<counter>.tmp`.
[[nodiscard]] bool cache_temporary_name(const std::string_view name) {
    if (!name.starts_with('.') || !name.ends_with(kTemporarySuffix)) {
        return false;
    }
    const auto inner = name.substr(1U, name.size() - 1U - kTemporarySuffix.size());
    const auto dot = inner.rfind('.');
    if (dot == std::string_view::npos) {
        return false;
    }
    const auto base = inner.substr(0U, dot);
    const auto serial = inner.substr(dot + 1U);
    const auto dash = serial.find('-');
    const auto digits = [](const std::string_view text) {
        return !text.empty() && std::ranges::all_of(text, [](const char c) {
            return c >= '0' && c <= '9';
        });
    };
    return (base == kMarkerName || valid_cache_key(base)) && dash != std::string_view::npos
        && digits(serial.substr(0U, dash)) && digits(serial.substr(dash + 1U));
}

// Writes `contents` to `destination` through a temporary file beside it.
[[nodiscard]] bool publish_file(const std::filesystem::path& destination,
    const std::span<const std::string_view> contents, std::error_code& error) {
    const auto temporary = destination.parent_path()
        / ("." + destination.filename().string() + "."
            + std::to_string(current_process_id()) + "-"
            + std::to_string(temporary_counter.fetch_add(1U)) + std::string{kTemporarySuffix});
    {
        auto stream = support::native_fs::open_ofstream(
            temporary, std::ios::binary | std::ios::trunc);
        for (const auto part : contents) {
            if (!stream) {
                break;
            }
            stream.write(part.data(), static_cast<std::streamsize>(part.size()));
        }
        stream.close();
        if (!stream) {
            std::error_code ignored;
            support::native_fs::remove(temporary, ignored);
            error = std::make_error_code(std::errc::io_error);
            return false;
        }
    }
    if (!detail::atomic_replace_file(temporary, destination, error)) {
        std::error_code ignored;
        support::native_fs::remove(temporary, ignored);
        if (!error) {
            error = std::make_error_code(std::errc::io_error);
        }
        return false;
    }
    return true;
}

[[nodiscard]] std::optional<std::string> read_marker(const std::filesystem::path& root) {
    std::error_code error;
    EntryFile file{root / std::string{kMarkerName}, error};
    if (error) {
        return std::nullopt;
    }
    const auto size = file.size();
    if (!size || *size > 256U) {
        return std::string{};
    }
    std::string text(static_cast<std::size_t>(*size), '\0');
    if (!file.read(text.data(), text.size())) {
        return std::string{};
    }
    return text;
}

} // namespace

bool ObjectCache::open_connection(const bool create, std::error_code& error) const {
    auto& connection = *connection_;
    const std::scoped_lock lock{connection.mutex};
    if (connection.checked) {
        return true;
    }
    const auto& root = connection.path;
    std::error_code status;
    const auto root_status = support::native_fs::status(root, status);
    if (!support::native_fs::exists(root_status)) {
        if (!create) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
            return false;
        }
        support::native_fs::create_directories(root, status);
        // Racing first-time creators may report an existing directory.
        if (status && !support::native_fs::is_directory(root, status)) {
            error = std::make_error_code(std::errc::io_error);
            return false;
        }
    } else if (!support::native_fs::is_directory(root_status)) {
        // A file that is not a cache directory is never written to.
        error = std::make_error_code(std::errc::illegal_byte_sequence);
        return false;
    }
    const auto marker = read_marker(root);
    if (marker && *marker == kMarkerText) {
        connection.checked = true;
        return true;
    }
    // A marker of this cache whose bytes are damaged (a power failure while
    // the cache was first made can leave it empty), or one lost while its
    // entries stayed: the directory is this cache's when nothing else is in
    // it but regular files named as its marker, entries and temporary files
    // are, and it is rebuilt like a cache of another format (audit r45 C1,
    // r46 F8: every run missed, silently). A directory or anything else in
    // it makes it someone else's, never touched.
    const auto only_cache_files = [&] {
        std::error_code listing;
        bool entries = false;
        for (const auto& entry : support::native_fs::directory_iterator(root, listing)) {
            const auto name = entry.path().filename().string();
            std::error_code kind;
            if (!entry.is_regular_file(kind) || entry.is_symlink(kind) || kind) {
                return false;
            }
            if (valid_cache_key(name)) {
                entries = true;
            } else if (name != kMarkerName && !cache_temporary_name(name)) {
                return false;
            }
        }
        return !listing && (marker || entries);
    };
    const bool other_format = (marker && marker->starts_with(kMarkerPrefix)) || only_cache_files();
    if (!other_format) {
        // A directory holding anything but this cache's files is not one.
        // (A marker another creator is still writing is its temporary file.)
        bool empty = true;
        for (const auto& entry : support::native_fs::directory_iterator(root, status)) {
            const auto name = entry.path().filename().string();
            if (!(name.starts_with("." + std::string{kMarkerName} + ".")
                    && name.ends_with(kTemporarySuffix))) {
                empty = false;
                break;
            }
        }
        if (status || !empty || marker) {
            error = std::make_error_code(std::errc::illegal_byte_sequence);
            return false;
        }
    }
    if (!create) {
        error = std::make_error_code(std::errc::no_such_file_or_directory);
        return false;
    }
    if (other_format) {
        // A cache of another format is rebuilt: its entries (and any
        // directory it kept them in) go first; its marker is replaced.
        std::vector<std::filesystem::path> stale;
        for (const auto& entry : support::native_fs::directory_iterator(root, status)) {
            if (entry.path().filename().string() != kMarkerName) {
                stale.push_back(entry.path());
            }
        }
        for (const auto& path : stale) {
            std::error_code ignored;
            support::native_fs::remove_all(path, ignored);
        }
    }
    const std::array contents{kMarkerText};
    if (!publish_file(root / std::string{kMarkerName}, contents, error)) {
        return false;
    }
    connection.checked = true;
    return true;
}

ObjectCache::ObjectCache(std::filesystem::path directory)
    : connection_(std::make_shared<Connection>()) {
    connection_->path = std::move(directory);
}

const std::filesystem::path& ObjectCache::path() const noexcept {
    return connection_->path;
}

std::optional<std::vector<std::byte>> ObjectCache::load(
    const std::string_view key, std::error_code& error) const {
    auto payload = load_payload(key, error);
    if (!payload) {
        return std::nullopt;
    }
    const auto bytes = payload->bytes();
    return std::vector<std::byte>{bytes.begin(), bytes.end()};
}

std::optional<ObjectCachePayload> ObjectCache::load_payload(
    const std::string_view key, std::error_code& error) const {
    error.clear();
    if (!valid_cache_key(key)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return std::nullopt;
    }
    if (!open_connection(false, error)) {
        if (error == std::errc::illegal_byte_sequence) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
        }
        return std::nullopt;
    }
    const auto path = entry_path(connection_->path, key);
    EntryFile file{path, error};
    if (error) {
        return std::nullopt;
    }
    const auto file_size = file.size();
    std::array<char, kHeaderBytes> header{};
    if (!file_size || *file_size < kHeaderBytes || !file.read(header.data(), header.size())
        || std::string_view{header.data(), kEntryMagic.size()} != kEntryMagic) {
        error = std::make_error_code(file_size ? std::errc::illegal_byte_sequence
                                               : std::errc::io_error);
        return std::nullopt;
    }
    const auto size = get_u64(header.data() + 8);
    // The entry ceiling is checked before allocation.
    if (size > kMaximumCacheEntryBytes) {
        error = std::make_error_code(std::errc::file_too_large);
        return std::nullopt;
    }
    if (size != *file_size - kHeaderBytes
        || get_u64(header.data() + 24) != support::Xxh64::digest(key)) {
        error = std::make_error_code(std::errc::illegal_byte_sequence);
        return std::nullopt;
    }
    auto buffer = std::make_unique_for_overwrite<char[]>(static_cast<std::size_t>(size));
    if (!file.read(buffer.get(), static_cast<std::size_t>(size))
        || support::Xxh64::digest({buffer.get(), static_cast<std::size_t>(size)})
            != get_u64(header.data() + 16)) {
        error = std::make_error_code(std::errc::illegal_byte_sequence);
        return std::nullopt;
    }
    // A hit refreshes LRU recency (its file's modification time). Failing
    // to record it (a read-only cache) never turns a valid hit into a
    // failure.
    std::error_code ignored;
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto used = support::native_fs::last_write_time(path, ignored);
    if (!ignored && now - used > std::chrono::seconds{1}) {
        support::native_fs::last_write_time(path, now, ignored);
    }
    return ObjectCachePayload{std::move(buffer), static_cast<std::size_t>(size)};
}

std::shared_ptr<const std::string_view> ObjectCachePayload::share() && {
    struct Owner {
        std::unique_ptr<char[]> storage;
        std::string_view view;
    };
    auto owner = std::make_shared<Owner>();
    owner->view = text();
    owner->storage = std::move(storage_);
    return std::shared_ptr<const std::string_view>{owner, &owner->view};
}

bool ObjectCache::store(
    const std::string_view key,
    const std::span<const std::byte> payload,
    std::error_code& error) const {
    error.clear();
    if (!valid_cache_key(key)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return false;
    }
    if (!object_cache_payload_fits(payload.size())) {
        error = std::make_error_code(std::errc::file_too_large);
        return false;
    }
    if (!open_connection(true, error)) {
        return false;
    }
    const auto path = entry_path(connection_->path, key);
    const std::string_view bytes{
        reinterpret_cast<const char*>(payload.data()), payload.size()};
    std::array<char, kHeaderBytes> header{};
    std::ranges::copy(kEntryMagic, header.begin());
    put_u64(header.data() + 8, static_cast<std::uint64_t>(payload.size()));
    put_u64(header.data() + 16, support::Xxh64::digest(bytes));
    put_u64(header.data() + 24, support::Xxh64::digest(key));
    const std::array contents{std::string_view{header.data(), header.size()}, bytes};
    return publish_file(path, contents, error);
}

std::uintmax_t maximum_object_cache_payload_bytes() noexcept
{
    return kMaximumCacheEntryBytes;
}

bool object_cache_payload_fits(const std::uintmax_t payload_bytes) noexcept
{
    return payload_bytes <= maximum_object_cache_payload_bytes();
}

bool ObjectCache::erase(const std::string_view key, std::error_code& error) const {
    error.clear();
    if (!valid_cache_key(key)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return false;
    }
    if (!open_connection(false, error)) {
        if (error == std::errc::no_such_file_or_directory) {
            error.clear();
        }
        return false;
    }
    std::error_code status;
    const bool removed = support::native_fs::remove(entry_path(connection_->path, key), status);
    if (status && status != std::errc::no_such_file_or_directory) {
        error = std::make_error_code(std::errc::io_error);
        return false;
    }
    return removed;
}

bool ObjectCache::prune(
    const ObjectCachePruneOptions& options,
    ObjectCachePruneResult& result,
    std::error_code& error) const {
    result = {};
    error.clear();
    if (options.maximum_age && *options.maximum_age < std::chrono::seconds::zero()) {
        error = std::make_error_code(std::errc::invalid_argument);
        return false;
    }
    if (!open_connection(false, error)) {
        if (error == std::errc::no_such_file_or_directory) {
            error.clear();
            return true;
        }
        return false;
    }
    using Clock = std::filesystem::file_time_type::clock;
    const auto now = Clock::now();
    struct Entry {
        std::filesystem::path path;
        std::string key;
        std::uint64_t size{};
        std::filesystem::file_time_type last_used{};
    };
    std::vector<Entry> entries;
    std::error_code status;
    {
        for (const auto& file :
            support::native_fs::directory_iterator(connection_->path, status)) {
            std::error_code ignored;
            const auto name = file.path().filename().string();
            const auto modified = support::native_fs::last_write_time(file.path(), ignored);
            if (ignored) {
                continue;
            }
            if (name.ends_with(kTemporarySuffix)) {
                // An interrupted writer's file.
                if (now - modified > kAbandonedTemporaryAge) {
                    support::native_fs::remove(file.path(), ignored);
                }
                continue;
            }
            const auto bytes = support::native_fs::file_size(file.path(), ignored);
            if (ignored || !valid_cache_key(name)) {
                continue;
            }
            if (bytes < kHeaderBytes) {
                // Not an entry a load accepts.
                support::native_fs::remove(file.path(), ignored);
                continue;
            }
            entries.push_back({file.path(), name, bytes - kHeaderBytes, modified});
            ++result.scanned_entries;
            result.bytes_before += bytes - kHeaderBytes;
        }
    }
    if (status) {
        error = std::make_error_code(std::errc::io_error);
        return false;
    }
    std::ranges::sort(entries, [](const Entry& left, const Entry& right) {
        return left.last_used != right.last_used ? left.last_used < right.last_used
                                                 : left.key < right.key;
    });
    result.remaining_entries = result.scanned_entries;
    result.remaining_bytes = result.bytes_before;
    const auto over_limit = [&] {
        return (options.maximum_entries
                   && result.remaining_entries > *options.maximum_entries)
            || (options.maximum_bytes
                && result.remaining_bytes > *options.maximum_bytes);
    };
    const auto cutoff = now - (options.maximum_age ? *options.maximum_age : std::chrono::seconds{});
    // Oldest first: aged entries, then whatever the limits still need. An
    // entry another process holds open (Windows) stays for a later prune.
    for (const auto& entry : entries) {
        if (!(options.maximum_age && entry.last_used <= cutoff) && !over_limit()) {
            break;
        }
        std::error_code removal;
        if (!support::native_fs::remove(entry.path, removal) || removal) {
            continue;
        }
        ++result.removed_entries;
        result.bytes_removed += entry.size;
        --result.remaining_entries;
        result.remaining_bytes -= entry.size;
    }
    return true;
}

void remove_legacy_object_cache(const std::filesystem::path& database) noexcept {
    for (const std::string_view suffix : {"", "-journal", "-wal", "-shm"}) {
        std::error_code ignored;
        auto path = database;
        path += std::string{suffix};
        support::native_fs::remove(path, ignored);
    }
}

bool valid_cache_key(const std::string_view key) noexcept {
    if (key.size() != 64) {
        return false;
    }
    for (const char c : key) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

} // namespace fsim::compiler
