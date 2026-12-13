// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "../../src/artifact/container_format.hpp"
#include "fsim/artifact/container.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fsim::test {

// Publishes `path` again with some payloads replaced byte for byte. No fsim
// format check runs, so tests can corrupt or downgrade a published artifact.
inline void rewrite_container_payloads(const std::filesystem::path& path,
    const std::map<std::string, std::string>& replacements)
{
    std::string error;
    const auto kind = artifact::ContainerReader::read_kind(path, error);
    assert(kind);
    auto reader = artifact::ContainerReader::open(path, *kind, error);
    assert(reader);
    const auto meta = reader->meta_entries(error);
    const auto entries = reader->entries(error);
    assert(meta && entries);
    auto writer = artifact::ContainerWriter::create(path, *kind,
        *kind == "fsim-object" ? artifact::ContainerPages::compact
                               : artifact::ContainerPages::bulk,
        error);
    assert(writer);
    for (const auto& [key, value] : *meta) {
        if (key != "kind")
            assert(writer->meta(key, value, error));
    }
    for (const auto& entry : *entries) {
        const auto replaced = replacements.find(entry.name);
        if (replaced != replacements.end()) {
            assert(writer->put(entry.name, replaced->second, error));
            continue;
        }
        const auto bytes = reader->read(entry.name, entry.size, error);
        assert(bytes);
        assert(writer->put(entry.name, *bytes, error));
    }
    for (const auto& [name, bytes] : replacements)
        assert(reader->entry(name, error) || writer->put(name, bytes, error));
    reader.reset();
    assert(writer->publish(error));
}

// Rewrites a container's index in place (its chunks stay), recomputing the
// index checksum: only fsim's own checks of the payloads can find the edit.
inline void edit_container_index(const std::filesystem::path& path,
    const std::function<void(artifact::container_format::Index&)>& edit)
{
    namespace format = artifact::container_format;
    std::string bytes;
    {
        auto input = support::native_fs::open_ifstream(path, std::ios::binary);
        assert(input);
        bytes.assign(std::istreambuf_iterator<char> { input }, std::istreambuf_iterator<char> { });
    }
    assert(bytes.size() >= format::kHeaderBytes + format::kFooterBytes);
    const auto footer = format::decode_footer(
        std::string_view { bytes }.substr(bytes.size() - format::kFooterBytes));
    assert(footer);
    auto index = format::decode_index(
        std::string_view { bytes }.substr(static_cast<std::size_t>(footer->index_offset),
            static_cast<std::size_t>(footer->index_size)),
        footer->index_offset);
    assert(index);
    edit(*index);
    const auto index_bytes = format::encode_index(*index);
    bytes.resize(static_cast<std::size_t>(footer->index_offset));
    bytes += index_bytes;
    bytes += format::encode_footer({ footer->index_offset, index_bytes.size(),
        support::Xxh64::digest(index_bytes) });
    auto output = support::native_fs::open_ofstream(path, std::ios::binary | std::ios::trunc);
    assert(output);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    assert(output);
}

// Records a payload size without storing that many bytes, for tests of the
// size checks readers apply before reading any chunk.
inline void forge_container_payload_size(const std::filesystem::path& path,
    const std::string& name, const std::uint64_t size)
{
    bool found = false;
    edit_container_index(path, [&](artifact::container_format::Index& index) {
        for (auto& payload : index.payloads) {
            if (payload.name == name) {
                payload.size = size;
                found = true;
            }
        }
    });
    assert(found);
}

// Drops one payload, as a damaged or partial artifact would.
inline void remove_container_payload(const std::filesystem::path& path,
    const std::string& name)
{
    edit_container_index(path, [&](artifact::container_format::Index& index) {
        std::erase_if(index.payloads,
            [&](const artifact::container_format::Payload& payload) {
                return payload.name == name;
            });
    });
}

// The bytes of one container payload, unchecked by any fsim format.
inline std::string read_container_payload(
    const std::filesystem::path& path, const std::string& name)
{
    std::string error;
    const auto kind = artifact::ContainerReader::read_kind(path, error);
    assert(kind);
    auto reader = artifact::ContainerReader::open(path, *kind, error);
    assert(reader);
    const auto entry = reader->entry(name, error);
    assert(entry);
    auto bytes = reader->read(name, entry->size, error);
    assert(bytes);
    return std::move(*bytes);
}

} // namespace fsim::test

namespace fsim::test {

// Every meta property (as "meta:<key>") and payload of a container, in
// name order, for comparing artifacts by content rather than file bytes.
inline std::vector<std::pair<std::string, std::string>> container_contents(
    const std::filesystem::path& path)
{
    std::string error;
    auto reader = artifact::ContainerReader::open(path, { }, error);
    assert(reader);
    std::vector<std::pair<std::string, std::string>> contents;
    const auto meta = reader->meta_entries(error);
    const auto entries = reader->entries(error);
    assert(meta && entries);
    for (const auto& [key, value] : *meta)
        contents.emplace_back("meta:" + key, value);
    for (const auto& entry : *entries) {
        auto bytes = reader->read(entry.name, entry.size, error);
        assert(bytes);
        contents.emplace_back(entry.name, std::move(*bytes));
    }
    return contents;
}

// Appends bytes to one payload; the container checksum is recomputed, so
// only the artifact's own index can detect the change.
inline void append_container_payload(const std::filesystem::path& path,
    const std::string& name, const std::string& suffix)
{
    auto bytes = read_container_payload(path, name);
    bytes += suffix;
    rewrite_container_payloads(path, { { name, bytes } });
}

} // namespace fsim::test
