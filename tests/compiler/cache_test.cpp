// SPDX-License-Identifier: Apache-2.0
#include "fsim/compiler/object_cache.hpp"
#include "fsim/compiler/cache_support.hpp"
#include "fsim/support/sha256.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <functional>
#include <future>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#  if !defined(NOMINMAX)
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {

// The file of one entry of a cache directory (ObjectCache: <key>, a
// 32-byte header then the payload).
std::filesystem::path entry_file(
    const std::filesystem::path& cache, const std::string_view key) {
    return cache / std::string{key};
}

// Rewrites an entry's file through `change` (header and payload bytes).
template <typename Change>
void rewrite_entry(
    const std::filesystem::path& cache, const std::string_view key, Change change) {
    const auto path = entry_file(cache, key);
    std::string bytes;
    {
        std::ifstream stream(path, std::ios::binary);
        assert(stream);
        bytes.assign(std::istreambuf_iterator<char>{stream}, {});
    }
    assert(bytes.size() >= 32U);
    change(bytes);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    assert(stream);
}

// Sets the 8-byte little-endian header field at `offset`.
void set_field(std::string& bytes, const std::size_t offset, const std::uint64_t value) {
    for (std::size_t index = 0; index < 8U; ++index) {
        bytes[offset + index] = static_cast<char>((value >> (index * 8U)) & 0xffU);
    }
}

// An entry last used `age` ago (its file's modification time).
void age_entry(
    const std::filesystem::path& cache,
    const std::string_view key,
    const std::chrono::seconds age) {
    std::error_code error;
    std::filesystem::last_write_time(entry_file(cache, key),
        std::filesystem::file_time_type::clock::now() - age, error);
    assert(!error);
}

} // namespace

int main() {
    using fsim::compiler::CacheKeyBuilder;
    using fsim::compiler::ObjectCache;
    using fsim::support::Sha256;

    assert(
        Sha256::hex(Sha256::digest("abc"))
        == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string million_a(1'000'000U, 'a');
    assert(
        Sha256::hex(Sha256::digest(million_a))
        == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    Sha256 chunked;
    for (std::size_t offset = 0; offset < million_a.size(); offset += 137U) {
        chunked.update(std::string_view { million_a }.substr(offset, 137U));
    }
    assert(
        Sha256::hex(chunked.finish())
        == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    CacheKeyBuilder first;
    const auto key = first.add("source", "module m; endmodule").add("llvm", "22.1.8").finish();
    CacheKeyBuilder second;
    assert(
        key
        == second.add("source", "module m; endmodule").add("llvm", "22.1.8").finish());

    CacheKeyBuilder debug_native;
    const auto debug_native_key = debug_native
                                      .add("engine", "llvm")
                                      .add("optimization", "O0")
                                      .add("build-configuration", "Debug")
                                      .finish();
    CacheKeyBuilder release_native;
    const auto release_native_key = release_native
                                        .add("engine", "llvm")
                                        .add("optimization", "O0")
                                        .add("build-configuration", "Release")
                                        .finish();
    CacheKeyBuilder optimized_native;
    const auto optimized_native_key = optimized_native
                                          .add("engine", "llvm")
                                          .add("optimization", "O2")
                                          .add("build-configuration", "Debug")
                                          .finish();
    CacheKeyBuilder interpreted;
    const auto interpreter_key = interpreted
                                     .add("engine", "interpreter")
                                     .add("optimization", "O0")
                                     .add("build-configuration", "Debug")
                                     .finish();
    assert(debug_native_key != release_native_key);
    assert(debug_native_key != optimized_native_key);
    assert(debug_native_key != interpreter_key);

    const auto nonce =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto build_hash = std::hash<std::string>{}(
        std::filesystem::current_path().generic_string());
    const auto root =
        std::filesystem::temp_directory_path()
        / ("fsim-cache-test-" + key.substr(0, 12) + "-"
           + std::to_string(build_hash) + "-" + std::to_string(nonce));
    std::error_code error;
    std::filesystem::remove_all(root, error);
    error.clear();

    const auto database = root / "objects";
    ObjectCache cache{database};
    const std::array payload{
        std::byte{0xde}, std::byte{0xad}, std::byte{0xbe}, std::byte{0xef}};

    // A load from an absent database is a miss and creates nothing.
    assert(!cache.load(key, error));
    assert(error == std::errc::no_such_file_or_directory);
    assert(!std::filesystem::exists(database));
    std::filesystem::create_directories(root, error);
    assert(!error);

    // A process that died before publishing lock ownership must not wedge a
    // directory lock forever. Marker-less locks are only reclaimed after a
    // grace age.
    const auto stale_lock = root / "stale.lock";
    std::filesystem::create_directories(stale_lock, error);
    assert(!error);
    std::filesystem::last_write_time(
        stale_lock,
        std::filesystem::file_time_type::clock::now() - std::chrono::hours{1},
        error);
    assert(!error);
    {
        std::error_code lock_error;
        fsim::compiler::detail::CacheDirectoryLock reclaimed{
            stale_lock, lock_error, std::chrono::milliseconds{200}};
        assert(reclaimed.held());
        assert(!lock_error);
    }
    assert(!std::filesystem::exists(stale_lock));

    // Age alone never permits stealing a lock whose recorded local process is
    // still alive.
    const auto live_lock_path = root / "live.lock";
    {
        std::error_code owner_error;
        fsim::compiler::detail::CacheDirectoryLock owner{
            live_lock_path, owner_error, std::chrono::milliseconds{20}};
        assert(owner.held());
        assert(!owner_error);
        std::filesystem::last_write_time(
            live_lock_path,
            std::filesystem::file_time_type::clock::now() - std::chrono::hours{1},
            owner_error);
        assert(!owner_error);
        std::error_code contender_error;
        fsim::compiler::detail::CacheDirectoryLock contender{
            live_lock_path,
            contender_error,
            std::chrono::milliseconds{20},
            std::chrono::seconds{0}};
        assert(!contender.held());
        assert(contender_error == std::errc::timed_out);
    }
    assert(!std::filesystem::exists(live_lock_path));

#if defined(_WIN32)
    // A Windows scanner can retain a non-delete-sharing handle after the lock
    // owner has finished. The stale owner record must not make a later lock
    // in this same process wait forever.
    const auto stranded_lock_path = root / "stranded.lock";
    HANDLE retained_owner = INVALID_HANDLE_VALUE;
    {
        std::error_code owner_error;
        fsim::compiler::detail::CacheDirectoryLock owner{
            stranded_lock_path, owner_error, std::chrono::milliseconds{20}};
        assert(owner.held());
        assert(!owner_error);
        retained_owner = CreateFileW(
            (stranded_lock_path / "owner").c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(retained_owner != INVALID_HANDLE_VALUE);
    }
    assert(std::filesystem::exists(stranded_lock_path / "owner"));
    assert(CloseHandle(retained_owner));
    {
        std::error_code contender_error;
        fsim::compiler::detail::CacheDirectoryLock contender{
            stranded_lock_path, contender_error,
            std::chrono::milliseconds{200}};
        assert(contender.held());
        assert(!contender_error);
    }
    assert(!std::filesystem::exists(stranded_lock_path));
#endif

    assert(cache.store(key, payload, error));
    assert(!error);
    const auto loaded = cache.load(key, error);
    assert(loaded);
    assert(!error);
    assert(std::equal(loaded->begin(), loaded->end(), payload.begin(), payload.end()));

    // Storing again replaces the entry.
    const std::array replacement{
        std::byte{0xca}, std::byte{0xfe}, std::byte{0xba}, std::byte{0xbe}};
    assert(cache.store(key, replacement, error));
    const auto replaced = cache.load(key, error);
    assert(replaced);
    assert(std::equal(
        replaced->begin(), replaced->end(), replacement.begin(), replacement.end()));

    constexpr std::uintmax_t maximum_cache_entry_bytes =
        256U * 1024U * 1024U;
    const auto maximum_payload
        = fsim::compiler::maximum_object_cache_payload_bytes();
    assert(maximum_payload == maximum_cache_entry_bytes);
    assert(fsim::compiler::object_cache_payload_fits(maximum_payload));
    assert(!fsim::compiler::object_cache_payload_fits(
        maximum_payload + 1U));

    // Corrupt and truncated entries are isolated as cache misses with a stable
    // data-integrity error. A subsequent publisher can replace either entry.
    rewrite_entry(database, key, [](std::string& bytes) {
        bytes.replace(32U, 4U, "\xca\xfe\xba\x00");
    });
    assert(!cache.load(key, error));
    assert(error == std::errc::illegal_byte_sequence);
    assert(cache.store(key, replacement, error));
    rewrite_entry(database, key, [](std::string& bytes) { bytes.resize(34U); });
    assert(!cache.load(key, error));
    assert(error == std::errc::illegal_byte_sequence);
    assert(cache.store(key, replacement, error));
    rewrite_entry(database, key, [](std::string& bytes) { set_field(bytes, 16U, 0U); });
    assert(!cache.load(key, error));
    assert(error == std::errc::illegal_byte_sequence);
    assert(cache.store(key, replacement, error));

    // Entries have a governed size ceiling, checked before allocation.
    rewrite_entry(database, key, [&](std::string& bytes) {
        set_field(bytes, 8U, maximum_cache_entry_bytes + 1U);
    });
    assert(!cache.load(key, error));
    assert(error == std::errc::file_too_large);
    assert(cache.store(key, replacement, error));

    // Valid cache hits require no write access. Restore owner write permission
    // before exercising replacement and cleanup on both POSIX and Windows.
    std::filesystem::permissions(
        entry_file(database, key),
        std::filesystem::perms::owner_write
            | std::filesystem::perms::group_write
            | std::filesystem::perms::others_write,
        std::filesystem::perm_options::remove,
        error);
    assert(!error);
    {
        const ObjectCache read_only_cache{database};
        const auto read_only = read_only_cache.load(key, error);
        assert(read_only);
        assert(!error);
        assert(std::equal(
            read_only->begin(), read_only->end(), replacement.begin(), replacement.end()));
    }
    std::filesystem::permissions(
        entry_file(database, key),
        std::filesystem::perms::owner_write,
        std::filesystem::perm_options::add,
        error);
    assert(!error);

    // Concurrent writers, through one cache and through separate caches on
    // the same directory, each publish a whole entry by rename and leave no
    // temporary file behind.
    std::vector<std::future<std::pair<bool, std::error_code>>> publishers;
    for (int writer = 0; writer < 8; ++writer) {
        publishers.emplace_back(std::async(
            std::launch::async,
            [&cache, &database, &key, &replacement, writer] {
                std::error_code publisher_error;
                const ObjectCache separate{database};
                const auto& target = writer % 2 == 0 ? cache : separate;
                const auto stored = target.store(key, replacement, publisher_error);
                return std::make_pair(stored, publisher_error);
            }));
    }
    for (auto& publisher : publishers) {
        const auto [stored, publisher_error] = publisher.get();
        assert(stored);
        assert(!publisher_error);
    }
    const auto concurrently_published = cache.load(key, error);
    assert(concurrently_published);
    assert(std::equal(
        concurrently_published->begin(),
        concurrently_published->end(),
        replacement.begin(),
        replacement.end()));
    for (const auto& entry : std::filesystem::recursive_directory_iterator{database}) {
        if (entry.is_regular_file()) {
            const auto name = entry.path().filename().string();
            assert(name == "fsim-object-cache" || name == key);
        }
    }

    // Canonical keys are lowercase hexadecimal; case variants cannot alias
    // the same cache entry.
    auto uppercase_key = key;
    uppercase_key.front() = static_cast<char>(
        uppercase_key.front() >= 'a' && uppercase_key.front() <= 'f'
            ? uppercase_key.front() - ('a' - 'A')
            : 'G');
    assert(!cache.load(uppercase_key, error));
    assert(error == std::errc::invalid_argument);
    assert(!cache.store(uppercase_key, payload, error));
    assert(error == std::errc::invalid_argument);

    assert(cache.erase(key, error));
    assert(!cache.erase(key, error));
    assert(!error);
    assert(!cache.load(key, error));
    assert(error == std::errc::no_such_file_or_directory);

    const auto make_key = [](const std::string_view identity) {
        CacheKeyBuilder builder;
        return builder.add("identity", identity).finish();
    };
    const auto eviction_database = root / "eviction";
    ObjectCache eviction_cache{eviction_database};
    const auto key_a = make_key("entry-a");
    const auto key_b = make_key("entry-b");
    const auto key_c = make_key("entry-c");
    const auto key_d = make_key("entry-d");
    assert(eviction_cache.store(key_a, payload, error));
    assert(eviction_cache.store(key_b, payload, error));
    assert(eviction_cache.store(key_c, payload, error));
    assert(eviction_cache.store(key_d, replacement, error));
    age_entry(eviction_database, key_a, std::chrono::hours{4});
    age_entry(eviction_database, key_b, std::chrono::hours{3});
    age_entry(eviction_database, key_c, std::chrono::hours{2});
    age_entry(eviction_database, key_d, std::chrono::hours{1});
    const auto present = [&](const std::string& entry) {
        std::error_code ignored;
        return eviction_cache.load(entry, ignored).has_value();
    };

    // A successful hit refreshes LRU recency, so count pruning preserves A and
    // D while evicting the older untouched B and C entries.
    assert(eviction_cache.load(key_a, error));
    fsim::compiler::ObjectCachePruneResult prune;
    fsim::compiler::ObjectCachePruneOptions count_limit;
    count_limit.maximum_entries = 2;
    assert(eviction_cache.prune(count_limit, prune, error));
    assert(!error);
    assert(prune.scanned_entries == 4);
    assert(prune.removed_entries == 2);
    assert(prune.remaining_entries == 2);
    assert(!present(key_b));
    assert(!present(key_c));
    assert(present(key_a));
    assert(present(key_d));

    // A byte limit removes oldest entries until it is met.
    fsim::compiler::ObjectCachePruneOptions byte_limit;
    byte_limit.maximum_bytes = payload.size() - 1U;
    assert(eviction_cache.prune(byte_limit, prune, error));
    assert(prune.bytes_before == 2U * payload.size());
    assert(prune.removed_entries == 2);
    assert(prune.remaining_entries == 0);
    assert(prune.remaining_bytes == 0);
    assert(prune.bytes_removed == prune.bytes_before);

    const auto key_e = make_key("entry-e");
    const auto key_f = make_key("entry-f");
    assert(eviction_cache.store(key_e, payload, error));
    assert(eviction_cache.store(key_f, payload, error));
    age_entry(eviction_database, key_e, std::chrono::hours{2});
    fsim::compiler::ObjectCachePruneOptions age_limit;
    age_limit.maximum_age = std::chrono::hours{1};
    assert(eviction_cache.prune(age_limit, prune, error));
    assert(prune.removed_entries == 1);
    assert(!present(key_e));
    assert(present(key_f));

    fsim::compiler::ObjectCachePruneOptions remove_all;
    remove_all.maximum_entries = 0;
    assert(eviction_cache.prune(remove_all, prune, error));
    assert(prune.removed_entries == 1);
    assert(prune.remaining_entries == 0);

    // Pruning gives the space back to the file system: the entry's file goes,
    // and so does a temporary file a writer that died left over an hour ago.
    const std::vector<std::byte> large(8U * 1024U * 1024U, std::byte{0x5a});
    const auto large_key = make_key("entry-large");
    assert(eviction_cache.store(large_key, large, error));
    const auto stored_size = std::filesystem::file_size(
        entry_file(eviction_database, large_key), error);
    assert(!error && stored_size > large.size());
    const auto abandoned = entry_file(eviction_database, large_key).parent_path()
        / ("." + large_key + ".1-0.tmp");
    {
        std::ofstream partial(abandoned, std::ios::binary);
        partial << "partial";
    }
    std::filesystem::last_write_time(abandoned,
        std::filesystem::file_time_type::clock::now() - std::chrono::hours{2}, error);
    assert(!error);
    assert(eviction_cache.prune(remove_all, prune, error));
    assert(prune.removed_entries == 1);
    assert(!std::filesystem::exists(entry_file(eviction_database, large_key)));
    assert(!std::filesystem::exists(abandoned));

    fsim::compiler::ObjectCachePruneOptions invalid;
    invalid.maximum_age = std::chrono::seconds{-1};
    assert(!eviction_cache.prune(invalid, prune, error));
    assert(error == std::errc::invalid_argument);

    const auto absent_database = root / "absent";
    ObjectCache absent{absent_database};
    fsim::compiler::ObjectCachePruneOptions no_limits;
    assert(absent.prune(no_limits, prune, error));
    assert(!error);
    assert(prune == fsim::compiler::ObjectCachePruneResult{});
    assert(!std::filesystem::exists(absent_database));

    // A file that is not an fsim cache is never written to.
    const auto foreign_text = root / "foreign.txt";
    {
        std::ofstream foreign(foreign_text, std::ios::binary);
        foreign << "not a database";
    }
    assert(!ObjectCache{foreign_text}.store(key, payload, error));
    assert(error);
    {
        std::ifstream foreign(foreign_text, std::ios::binary);
        std::string text;
        std::getline(foreign, text);
        assert(text == "not a database");
    }
    // Nor is a directory holding anything else.
    const auto foreign_database = root / "foreign";
    std::filesystem::create_directories(foreign_database, error);
    {
        std::ofstream kept(foreign_database / "kept", std::ios::binary);
        kept << "kept";
    }
    assert(!ObjectCache{foreign_database}.store(key, payload, error));
    assert(error == std::errc::illegal_byte_sequence);
    assert(!ObjectCache{foreign_database}.load(key, error));
    assert(std::filesystem::file_size(foreign_database / "kept") == 4U);
    assert(!std::filesystem::exists(foreign_database / "fsim-object-cache"));

    // A cache of another format is a miss, then rebuilt: its entries go.
    const auto older_database = root / "older";
    std::filesystem::create_directories(older_database / "ab", error);
    {
        std::ofstream marker(older_database / "fsim-object-cache", std::ios::binary);
        marker << "fsim object cache 0\n";
        std::ofstream old_entry(older_database / "ab" / "old-entry", std::ios::binary);
        old_entry << "old";
    }
    {
        const ObjectCache older{older_database};
        assert(!older.load(key, error));
        assert(error == std::errc::no_such_file_or_directory);
    }
    {
        const ObjectCache older{older_database};
        assert(older.store(key, payload, error));
        const auto rebuilt = older.load(key, error);
        assert(rebuilt && !error);
    }
    assert(!std::filesystem::exists(older_database / "ab"));

    // A damaged marker (empty after a power failure, a wrong byte) in a
    // directory of nothing but cache entries is rebuilt, not a cache that
    // misses for good; with anything else in it the directory stays as it is.
    for (const std::string_view damaged : {std::string_view{}, std::string_view{"fsim objekt cache 1\n"}}) {
        const auto damaged_database = root / ("damaged-" + std::to_string(damaged.size()));
        {
            const ObjectCache fresh{damaged_database};
            assert(fresh.store(key, payload, error));
        }
        {
            std::ofstream marker(damaged_database / "fsim-object-cache",
                std::ios::binary | std::ios::trunc);
            marker << damaged;
        }
        {
            const ObjectCache reopened{damaged_database};
            assert(!reopened.load(key, error));
            assert(reopened.store(key, payload, error));
            const auto stored = reopened.load(key, error);
            assert(stored && !error);
        }
        {
            const ObjectCache again{damaged_database};
            const auto stored = again.load(key, error);
            assert(stored && !error);
        }
    }
    {
        const auto mixed_database = root / "damaged-mixed";
        {
            const ObjectCache fresh{mixed_database};
            assert(fresh.store(key, payload, error));
        }
        {
            std::ofstream marker(mixed_database / "fsim-object-cache",
                std::ios::binary | std::ios::trunc);
            std::ofstream kept(mixed_database / "kept", std::ios::binary);
            kept << "kept";
        }
        assert(!ObjectCache{mixed_database}.store(key, payload, error));
        assert(error == std::errc::illegal_byte_sequence);
        assert(std::filesystem::file_size(mixed_database / "kept") == 4U);
        assert(std::filesystem::file_size(mixed_database / key) > 0U);
    }

    // A lost marker with the entries still there is rebuilt too.
    {
        const auto lost_database = root / "lost-marker";
        {
            const ObjectCache fresh{lost_database};
            assert(fresh.store(key, payload, error));
        }
        assert(std::filesystem::remove(lost_database / "fsim-object-cache", error));
        const ObjectCache reopened{lost_database};
        assert(!reopened.load(key, error));
        assert(reopened.store(key, payload, error));
        const auto stored = reopened.load(key, error);
        assert(stored && !error);
        assert(std::filesystem::exists(lost_database / "fsim-object-cache"));
    }
    // Only regular files named as the cache names them: a directory named
    // like an entry, or a file only ending in ".tmp", is someone else's.
    for (const bool directory : {true, false}) {
        const auto foreign_names = root / (directory ? "damaged-subdirectory" : "damaged-notes");
        {
            const ObjectCache fresh{foreign_names};
            assert(fresh.store(key, payload, error));
        }
        {
            std::ofstream marker(foreign_names / "fsim-object-cache",
                std::ios::binary | std::ios::trunc);
        }
        const auto other = directory ? foreign_names / std::string(64U, 'a')
                                     : foreign_names / ".notes.tmp";
        if (directory) {
            std::filesystem::create_directories(other / "kept", error);
        } else {
            std::ofstream notes(other, std::ios::binary);
            notes << "notes";
        }
        assert(!ObjectCache{foreign_names}.store(key, payload, error));
        assert(error == std::errc::illegal_byte_sequence);
        assert(std::filesystem::exists(directory ? other / "kept" : other));
        assert(std::filesystem::file_size(foreign_names / key) > 0U);
    }

    // The SQLite database an earlier fsim kept a cache in goes with its
    // side files; others stay.
    {
        const auto legacy = root / "legacy";
        std::filesystem::create_directories(legacy, error);
        for (const char* name : {"systemc.sqlite3", "systemc.sqlite3-journal",
                 "systemc.sqlite3-wal", "systemc.sqlite3-shm", "kept.sqlite3"}) {
            std::ofstream file(legacy / name, std::ios::binary);
            file << "x";
        }
        fsim::compiler::remove_legacy_object_cache(legacy / "systemc.sqlite3");
        fsim::compiler::remove_legacy_object_cache(legacy / "absent.sqlite3");
        assert(!std::filesystem::exists(legacy / "systemc.sqlite3"));
        assert(!std::filesystem::exists(legacy / "systemc.sqlite3-journal"));
        assert(!std::filesystem::exists(legacy / "systemc.sqlite3-wal"));
        assert(!std::filesystem::exists(legacy / "systemc.sqlite3-shm"));
        assert(std::filesystem::exists(legacy / "kept.sqlite3"));
    }

    // A v268 namespace entry cannot satisfy the current native-object key.
    CacheKeyBuilder legacy_native;
    const auto legacy_native_key = legacy_native
        .add("llvm-object-schema", "fsim-llvm-native-object-v268")
        .add("process-identity", "legacy-namespace-fixture")
        .finish();
    CacheKeyBuilder current_native;
    const auto current_native_key = current_native
        .add("llvm-object-schema",
            "fsim-llvm-native-object-v275")
        .add("process-identity", "legacy-namespace-fixture")
        .finish();
    assert(legacy_native_key != current_native_key);
    ObjectCache native_namespace{root / "native-namespace"};
    assert(native_namespace.store(legacy_native_key, payload, error));
    assert(!error);
    assert(!native_namespace.load(current_native_key, error));
    const auto legacy_payload = native_namespace.load(legacy_native_key, error);
    assert(legacy_payload);
    assert(std::equal(legacy_payload->begin(), legacy_payload->end(),
        payload.begin(), payload.end()));

    std::filesystem::remove_all(root, error);
    std::cout << "cache tests passed\n";
}
