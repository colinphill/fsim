// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/symbol.hpp"

#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace fsim::support {

// The table's storage lives here, not in the header. Entries are appended in
// fixed-size chunks that never move, so text(id) reads without a lock; a
// symbol's text lives in an arena block that is never freed.
struct SymbolTableAccess {
    static constexpr std::size_t shard_count = 64U;
    static constexpr std::size_t chunk_size = 4096U;
    static constexpr std::size_t chunk_limit = 1U << 16U;
    static constexpr std::size_t arena_block = 1U << 16U;

    // A shard's lock: held only for one lookup (and, for a new symbol, its
    // append), so a waiter yields rather than sleeping; uncontended it is
    // one atomic exchange and one store (an interned identifier per name
    // use made the mutex calls ~3% of a VHDL compile, R9).
    class ShardLock {
    public:
        void lock() noexcept
        {
            while (held_.exchange(true, std::memory_order_acquire)) {
                while (held_.load(std::memory_order_relaxed)) {
                    std::this_thread::yield();
                }
            }
        }
        void unlock() noexcept { held_.store(false, std::memory_order_release); }

    private:
        std::atomic<bool> held_ { false };
    };
    // A key carries its text's hash, computed once per intern for both the
    // shard and the bucket.
    struct Key {
        std::string_view text;
        std::size_t hash { };
        friend bool operator==(const Key& left, const Key& right) noexcept
        {
            return left.text == right.text;
        }
    };
    struct KeyHash {
        std::size_t operator()(const Key& key) const noexcept { return key.hash; }
    };
    struct Shard {
        ShardLock lock;
        std::unordered_map<Key, std::uint32_t, KeyHash> ids;
    };
    struct Chunk {
        std::array<std::string_view, chunk_size> entries { };
    };

    std::array<Shard, shard_count> shards;
    // Entry `index` (1-based) lives in chunks[index / chunk_size].
    std::array<std::atomic<Chunk*>, chunk_limit> chunks { };
    std::mutex growth_mutex;
    std::uint32_t next_index { 1U };
    char* arena_cursor { nullptr };
    std::size_t arena_left { 0U };

    static SymbolTableAccess& instance()
    {
        // Never destroyed: symbols are read during static destruction.
        static SymbolTableAccess* const table = new SymbolTableAccess;
        return *table;
    }

    // Caller holds growth_mutex.
    std::string_view store(const std::string_view text)
    {
        if (text.empty()) {
            return { };
        }
        if (text.size() > arena_left) {
            const auto size = std::max(text.size(), arena_block);
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            arena_cursor = new char[size];
            arena_left = size;
        }
        char* const at = arena_cursor;
        std::memcpy(at, text.data(), text.size());
        arena_cursor += text.size();
        arena_left -= text.size();
        return { at, text.size() };
    }

    std::uint32_t append(const std::string_view text, std::string_view& stored)
    {
        const std::lock_guard lock { growth_mutex };
        const auto index = next_index;
        const auto chunk_at = static_cast<std::size_t>(index) / chunk_size;
        if (chunk_at >= chunk_limit) {
            throw std::length_error { "the symbol table is full" };
        }
        auto* chunk = chunks[chunk_at].load(std::memory_order_relaxed);
        if (chunk == nullptr) {
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
            chunk = new Chunk;
            chunks[chunk_at].store(chunk, std::memory_order_release);
        }
        stored = store(text);
        chunk->entries[static_cast<std::size_t>(index) % chunk_size] = stored;
        ++next_index;
        return index;
    }
};

SymbolTable& SymbolTable::global()
{
    static SymbolTable* const table = new SymbolTable;
    return *table;
}

SymbolId SymbolTable::intern(const std::string_view canonical)
{
    auto& access = SymbolTableAccess::instance();
    const auto hash = std::hash<std::string_view> { }(canonical);
    // The shard from the high bits; the bucket uses the low ones.
    auto& shard = access.shards[(hash >> 26U) % SymbolTableAccess::shard_count];
    const std::lock_guard lock { shard.lock };
    if (const auto found = shard.ids.find({ canonical, hash });
        found != shard.ids.end()) {
        return SymbolId { found->second };
    }
    std::string_view stored;
    const auto index = access.append(canonical, stored);
    shard.ids.emplace(SymbolTableAccess::Key { stored, hash }, index);
    return SymbolId { index };
}

std::string_view SymbolTable::text(const SymbolId symbol) const noexcept
{
    if (!symbol.valid()) {
        return { };
    }
    const auto index = static_cast<std::size_t>(symbol.index());
    const auto* const chunk = SymbolTableAccess::instance()
                                  .chunks[index / SymbolTableAccess::chunk_size]
                                  .load(std::memory_order_acquire);
    return chunk == nullptr
        ? std::string_view { }
        : chunk->entries[index % SymbolTableAccess::chunk_size];
}

SymbolId vhdl_symbol(const std::string_view spelling)
{
    // A spelling with no upper-case letter is its own canonical form
    // (canonical_vhdl_spelling only lower-cases); a short one is folded on
    // the stack. Either way no string is built (R9).
    const auto upper = [](const char character) {
        return character >= 'A' && character <= 'Z';
    };
    if (std::ranges::none_of(spelling, upper)) {
        return SymbolTable::global().intern(spelling);
    }
    constexpr std::size_t kStackSpelling = 128U;
    if (spelling.size() <= kStackSpelling && spelling.front() != '\''
        && spelling.find('\\') == std::string_view::npos) {
        std::array<char, kStackSpelling> folded { };
        std::ranges::transform(spelling, folded.begin(),
            [](const char character) { return ascii_lower(character); });
        return SymbolTable::global().intern(
            std::string_view { folded.data(), spelling.size() });
    }
    return SymbolTable::global().intern(canonical_vhdl_spelling(spelling));
}

SymbolId systemverilog_symbol(std::string_view text)
{
    // An escaped identifier's backslash and terminating white space are not
    // part of the identifier (IEEE 1800-2023 5.6.1).
    while (!text.empty()
        && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n'
            || text.back() == '\r' || text.back() == '\f'
            || text.back() == '\v')) {
        text.remove_suffix(1U);
    }
    if (text.size() >= 2U && text.front() == '\\') {
        text.remove_prefix(1U);
    }
    return SymbolTable::global().intern(text);
}

} // namespace fsim::support
