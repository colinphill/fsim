// SPDX-License-Identifier: Apache-2.0
#pragma once

// The artifact container file (schema 2, analysis plan B3, 12-13): one plain
// file, read with a few positioned reads (or, when small, one read).
//
//   header   16 bytes: "FSIMART\0", schema (u32), reserved (u32)
//   chunks   payload bytes, appended as they are written
//   index    the meta properties and payloads, each sorted by name; a payload
//            lists its size, checksum and the file extents of its chunks in
//            order
//   footer   32 bytes: index offset, index size, xxh64 of the index (u64
//            each), "FSIMEND\0"
//
// Integers are little-endian; a string is its length (u64) and its bytes.
// Schema 1 was a SQLite database (its file starts "SQLite format 3").
// container.cpp reads and writes it; tests edit an index with the same code.

#include "fsim/support/payload_checksum.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::artifact::container_format {

inline constexpr std::string_view kHeaderMagic { "FSIMART\0", 8 };
inline constexpr std::string_view kFooterMagic { "FSIMEND\0", 8 };
inline constexpr std::string_view kSqliteMagic { "SQLite format 3\0", 16 };
inline constexpr std::uint32_t kSchema = 2U;
inline constexpr std::size_t kHeaderBytes = 16U;
inline constexpr std::size_t kFooterBytes = 32U;
/// An index larger than this is not read (a damaged footer).
inline constexpr std::uint64_t kMaximumIndexBytes = 64U * 1024U * 1024U;

struct Extent {
    std::uint64_t offset {};
    std::uint64_t length {};
    bool operator==(const Extent&) const = default;
};

struct Payload {
    std::string name;
    std::uint64_t size {};
    std::string checksum;
    std::vector<Extent> extents;
};

struct Index {
    std::vector<std::pair<std::string, std::string>> meta;
    std::vector<Payload> payloads;
};

struct Footer {
    std::uint64_t index_offset {};
    std::uint64_t index_size {};
    std::uint64_t index_checksum {};
};

inline void put_u32(std::string& out, const std::uint32_t value)
{
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
}

inline void put_u64(std::string& out, const std::uint64_t value)
{
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
}

inline void put_string(std::string& out, const std::string_view value)
{
    put_u64(out, value.size());
    out.append(value);
}

class Reader {
public:
    explicit Reader(const std::string_view bytes) noexcept : bytes_ { bytes } { }

    [[nodiscard]] bool u32(std::uint32_t& value) noexcept
    {
        if (bytes_.size() - at_ < 4U) {
            return false;
        }
        value = 0U;
        for (unsigned index = 0U; index < 4U; ++index) {
            value |= static_cast<std::uint32_t>(
                         static_cast<unsigned char>(bytes_[at_ + index]))
                << (8U * index);
        }
        at_ += 4U;
        return true;
    }

    [[nodiscard]] bool u64(std::uint64_t& value) noexcept
    {
        if (bytes_.size() - at_ < 8U) {
            return false;
        }
        value = 0U;
        for (unsigned index = 0U; index < 8U; ++index) {
            value |= static_cast<std::uint64_t>(
                         static_cast<unsigned char>(bytes_[at_ + index]))
                << (8U * index);
        }
        at_ += 8U;
        return true;
    }

    [[nodiscard]] bool string(std::string& value)
    {
        std::uint64_t size {};
        if (!u64(size) || size > bytes_.size() - at_) {
            return false;
        }
        value.assign(bytes_.substr(at_, static_cast<std::size_t>(size)));
        at_ += static_cast<std::size_t>(size);
        return true;
    }

    [[nodiscard]] bool done() const noexcept { return at_ == bytes_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - at_; }

private:
    std::string_view bytes_;
    std::size_t at_ {};
};

[[nodiscard]] inline std::string encode_header()
{
    std::string out { kHeaderMagic };
    put_u32(out, kSchema);
    put_u32(out, 0U);
    return out;
}

/// The schema of a file that starts with `header` (16 bytes or more): 2 (or
/// another fsim container schema), 1 for a SQLite container, or nothing for
/// a file that is no fsim container.
[[nodiscard]] inline std::optional<std::uint32_t> header_schema(
    const std::string_view header) noexcept
{
    if (header.size() >= kSqliteMagic.size()
        && header.substr(0U, kSqliteMagic.size()) == kSqliteMagic) {
        return 1U;
    }
    if (header.size() < kHeaderBytes || header.substr(0U, kHeaderMagic.size()) != kHeaderMagic) {
        return std::nullopt;
    }
    Reader reader { header.substr(kHeaderMagic.size(), 4U) };
    std::uint32_t schema {};
    return reader.u32(schema) ? std::optional { schema } : std::nullopt;
}

[[nodiscard]] inline std::string encode_index(const Index& index)
{
    std::string out;
    put_u64(out, index.meta.size());
    for (const auto& [key, value] : index.meta) {
        put_string(out, key);
        put_string(out, value);
    }
    put_u64(out, index.payloads.size());
    for (const auto& payload : index.payloads) {
        put_string(out, payload.name);
        put_u64(out, payload.size);
        put_string(out, payload.checksum);
        put_u64(out, payload.extents.size());
        for (const auto& extent : payload.extents) {
            put_u64(out, extent.offset);
            put_u64(out, extent.length);
        }
    }
    return out;
}

/// Decodes an index; `file_size` (where the index starts) bounds every
/// extent.
[[nodiscard]] inline std::optional<Index> decode_index(
    const std::string_view bytes, const std::uint64_t file_size)
{
    Reader reader { bytes };
    Index index;
    std::uint64_t count {};
    // Each count is bounded by the bytes left over the smallest record it
    // counts, before anything is allocated for it (a crafted index cannot
    // ask for more than it holds).
    if (!reader.u64(count) || count > reader.remaining() / 16U) {
        return std::nullopt;
    }
    index.meta.resize(static_cast<std::size_t>(count));
    for (auto& [key, value] : index.meta) {
        if (!reader.string(key) || !reader.string(value)) {
            return std::nullopt;
        }
    }
    if (!reader.u64(count) || count > reader.remaining() / 32U) {
        return std::nullopt;
    }
    index.payloads.resize(static_cast<std::size_t>(count));
    for (auto& payload : index.payloads) {
        std::uint64_t extents {};
        if (!reader.string(payload.name) || !reader.u64(payload.size)
            || !reader.string(payload.checksum) || !reader.u64(extents)
            || extents > reader.remaining() / 16U) {
            return std::nullopt;
        }
        payload.extents.resize(static_cast<std::size_t>(extents));
        // (A size that disagrees with the extents is found when the payload
        // is read: its size limit is checked before any chunk.)
        for (auto& extent : payload.extents) {
            if (!reader.u64(extent.offset) || !reader.u64(extent.length)
                || extent.offset < kHeaderBytes || extent.offset > file_size
                || extent.length > file_size - extent.offset) {
                return std::nullopt;
            }
        }
    }
    // Readers search the index by name: each list strictly ascending (sorted,
    // no name twice).
    for (std::size_t at = 1U; at < index.meta.size(); ++at) {
        if (!(index.meta[at - 1U].first < index.meta[at].first)) {
            return std::nullopt;
        }
    }
    for (std::size_t at = 1U; at < index.payloads.size(); ++at) {
        if (!(index.payloads[at - 1U].name < index.payloads[at].name)) {
            return std::nullopt;
        }
    }
    return reader.done() ? std::optional { std::move(index) } : std::nullopt;
}

[[nodiscard]] inline std::string encode_footer(const Footer& footer)
{
    std::string out;
    put_u64(out, footer.index_offset);
    put_u64(out, footer.index_size);
    put_u64(out, footer.index_checksum);
    out.append(kFooterMagic);
    return out;
}

[[nodiscard]] inline std::optional<Footer> decode_footer(const std::string_view bytes)
{
    if (bytes.size() != kFooterBytes
        || bytes.substr(kFooterBytes - kFooterMagic.size()) != kFooterMagic) {
        return std::nullopt;
    }
    Reader reader { bytes.substr(0U, kFooterBytes - kFooterMagic.size()) };
    Footer footer;
    if (!reader.u64(footer.index_offset) || !reader.u64(footer.index_size)
        || !reader.u64(footer.index_checksum)) {
        return std::nullopt;
    }
    return footer;
}

} // namespace fsim::artifact::container_format
