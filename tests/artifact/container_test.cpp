// SPDX-License-Identifier: Apache-2.0
#include "fsim/artifact/container.hpp"
#include "../../src/artifact/container_format.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

std::filesystem::path scratch_directory()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto directory = std::filesystem::temp_directory_path()
        / ("fsim-container-test-" + std::to_string(stamp));
    std::filesystem::create_directories(directory);
    return directory;
}

std::size_t file_count(const std::filesystem::path& directory)
{
    std::size_t count = 0U;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        (void)entry;
        ++count;
    }
    return count;
}

void round_trip(const std::filesystem::path& directory)
{
    const auto path = directory / "unit.fsimobj";
    std::string error;
    // A payload that spans several chunks, written both whole and streamed.
    std::string large(fsim::artifact::kContainerChunkBytes * 2U + 17U, 'x');
    for (std::size_t index = 0U; index < large.size(); index += 4099U)
        large[index] = static_cast<char>('a' + index % 26U);
    {
        auto writer = fsim::artifact::ContainerWriter::create(
            path, "fsim-object", fsim::artifact::ContainerPages::bulk, error);
        assert(writer && error.empty());
        assert(writer->meta("unit", "work.e", error));
        assert(writer->put("metadata", "abc", error));
        assert(writer->put("empty", "", error));
        assert(writer->put("large", large, error));
        assert(writer->put_stream("streamed", [&](std::ostream& output) {
            output.write(large.data(), static_cast<std::streamsize>(large.size()));
            return true;
        }, error));
        // Nothing is visible before publication.
        assert(!std::filesystem::exists(path));
        assert(writer->publish(error));
    }
    assert(file_count(directory) == 1U);

    auto reader = fsim::artifact::ContainerReader::open(path, "fsim-object", error);
    assert(reader && error.empty());
    assert(reader->meta("unit", error) == "work.e");
    assert(reader->read("metadata", 1024U, error) == "abc");
    assert(reader->read("empty", 0U, error) == "");
    assert(reader->read("large", large.size(), error) == large);
    assert(reader->read("streamed", large.size(), error) == large);
    const auto entries = reader->entries(error);
    assert(entries && entries->size() == 4U);
    const auto large_entry = reader->entry("large", error);
    assert(large_entry && large_entry->chunks == 3U && large_entry->size == large.size());
    const auto streamed_entry = reader->entry("streamed", error);
    assert(streamed_entry && streamed_entry->checksum == large_entry->checksum);

    // Size limits apply before any chunk is read; absent payloads fail.
    assert(!reader->read("large", large.size() - 1U, error) && !error.empty());
    error.clear();
    assert(!reader->entry("missing", error) && error.empty());
    assert(!reader->read("missing", 1U, error) && !error.empty());

    // The kind is checked.
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(path, "fsim-design", error));
    assert(error.find("fsim-object") != std::string::npos);
}

void replace_and_abandon(const std::filesystem::path& directory)
{
    const auto path = directory / "replaced.fsimdesign";
    std::string error;
    for (const auto* value : { "first", "second" }) {
        auto writer = fsim::artifact::ContainerWriter::create(
            path, "fsim-design", fsim::artifact::ContainerPages::bulk, error);
        assert(writer && writer->put("state", value, error) && writer->publish(error));
    }
    auto reader = fsim::artifact::ContainerReader::open(path, "fsim-design", error);
    assert(reader && reader->read("state", 16U, error) == "second");

    // An unpublished writer leaves no file behind.
    const auto before = file_count(directory);
    {
        auto writer = fsim::artifact::ContainerWriter::create(
            directory / "abandoned.fsimobj", "fsim-object",
            fsim::artifact::ContainerPages::compact, error);
        assert(writer && writer->put("metadata", "x", error));
    }
    assert(file_count(directory) == before);
}

void rejects_foreign_files(const std::filesystem::path& directory)
{
    const auto path = directory / "not-an-artifact.fsimobj";
    {
        std::ofstream output { path, std::ios::binary };
        output << "plain text";
    }
    std::string error;
    assert(!fsim::artifact::ContainerReader::open(path, "fsim-object", error));
    assert(!error.empty());
}


std::string read_file(const std::filesystem::path& path)
{
    std::ifstream input { path, std::ios::binary };
    return { std::istreambuf_iterator<char> { input }, std::istreambuf_iterator<char> { } };
}

void write_file(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream output { path, std::ios::binary | std::ios::trunc };
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::filesystem::path publish_small(const std::filesystem::path& directory, const std::string& name)
{
    const auto path = directory / name;
    std::string error;
    auto writer = fsim::artifact::ContainerWriter::create(
        path, "fsim-object", fsim::artifact::ContainerPages::compact, error);
    assert(writer && writer->put("alpha", "first", error) && writer->put("beta", "second", error));
    assert(writer->publish(error));
    return path;
}

// Schema 2 refuses what it did not write (owner 12-13: no compatibility) and
// every damaged layout, with an error, never an exception.
void refuses_damaged(const std::filesystem::path& directory)
{
    namespace format = fsim::artifact::container_format;
    std::string error;
    // A schema-1 (SQLite) container.
    const auto old = directory / "old.fsimobj";
    write_file(old, std::string { "SQLite format 3" } + std::string(1, '\0') + std::string(4096, 'x'));
    assert(!fsim::artifact::ContainerReader::open(old, { }, error));
    assert(error.find("container schema 1") != std::string::npos);
    assert(error.find("Regenerate") != std::string::npos);
    // Truncated: a header alone.
    const auto truncated = directory / "truncated.fsimobj";
    write_file(truncated, format::encode_header());
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(truncated, { }, error) && !error.empty());
    // A damaged footer magic, a damaged index byte, a footer whose offset
    // would wrap the bound check.
    const auto good = read_file(publish_small(directory, "good.fsimobj"));
    auto footer_damaged = good;
    footer_damaged.back() = 'X';
    write_file(directory / "footer.fsimobj", footer_damaged);
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(directory / "footer.fsimobj", { }, error));
    assert(error.find("damaged") != std::string::npos);
    const auto footer = format::decode_footer(
        std::string_view { good }.substr(good.size() - format::kFooterBytes));
    assert(footer);
    auto index_damaged = good;
    index_damaged[static_cast<std::size_t>(footer->index_offset) + 3U] ^= 0x5a;
    write_file(directory / "index.fsimobj", index_damaged);
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(directory / "index.fsimobj", { }, error));
    assert(error.find("damaged") != std::string::npos);
    auto wrapped = good;
    const auto forged = format::encode_footer({ ~std::uint64_t { 0 } - 8U, 64U, 0U });
    wrapped.replace(good.size() - format::kFooterBytes, format::kFooterBytes, forged);
    write_file(directory / "wrapped.fsimobj", wrapped);
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(directory / "wrapped.fsimobj", { }, error));
    // An index whose payloads are out of order (readers search it).
    const auto index_bytes = std::string_view { good }.substr(
        static_cast<std::size_t>(footer->index_offset), static_cast<std::size_t>(footer->index_size));
    auto index = format::decode_index(index_bytes, footer->index_offset);
    assert(index && index->payloads.size() == 2U);
    std::swap(index->payloads[0], index->payloads[1]);
    const auto reordered_index = format::encode_index(*index);
    auto reordered = good.substr(0U, static_cast<std::size_t>(footer->index_offset)) + reordered_index
        + format::encode_footer({ footer->index_offset, reordered_index.size(),
            fsim::support::Xxh64::digest(reordered_index) });
    write_file(directory / "reordered.fsimobj", reordered);
    error.clear();
    assert(!fsim::artifact::ContainerReader::open(directory / "reordered.fsimobj", { }, error));
    // A payload written twice.
    error.clear();
    auto writer = fsim::artifact::ContainerWriter::create(directory / "twice.fsimobj",
        "fsim-object", fsim::artifact::ContainerPages::compact, error);
    assert(writer && writer->put("same", "a", error));
    assert(!writer->put("same", "b", error) && !error.empty());
}

// Files just below and above the size read whole at open, payloads streamed
// from several threads at once, and reads from several threads of one
// reader of a large file.
void sizes_and_threads(const std::filesystem::path& directory)
{
    std::string error;
    for (const std::size_t size : { std::size_t { 1024U * 1024U - 4096U },
             std::size_t { 1024U * 1024U + 4096U } }) {
        const auto path = directory / ("size-" + std::to_string(size) + ".fsimobj");
        std::string payload(size, 'p');
        for (std::size_t at = 0U; at < payload.size(); at += 997U)
            payload[at] = static_cast<char>('a' + at % 23U);
        auto writer = fsim::artifact::ContainerWriter::create(
            path, "fsim-object", fsim::artifact::ContainerPages::bulk, error);
        assert(writer && writer->put("payload", payload, error) && writer->publish(error));
        auto reader = fsim::artifact::ContainerReader::open(path, "fsim-object", error);
        assert(reader && reader->read("payload", payload.size(), error) == payload);
    }
    const auto path = directory / "threads.fsimdesign";
    std::vector<std::string> payloads;
    for (int stream = 0; stream < 4; ++stream) {
        std::string bytes(9U * 1024U * 1024U + static_cast<std::size_t>(stream), 'q');
        for (std::size_t at = 0U; at < bytes.size(); at += 4093U)
            bytes[at] = static_cast<char>('A' + (at + static_cast<std::size_t>(stream)) % 26U);
        payloads.push_back(std::move(bytes));
    }
    {
        auto writer = fsim::artifact::ContainerWriter::create(
            path, "fsim-design", fsim::artifact::ContainerPages::bulk, error);
        assert(writer);
        std::vector<std::thread> threads;
        std::vector<char> ok(payloads.size(), 0);
        for (std::size_t stream = 0U; stream < payloads.size(); ++stream) {
            threads.emplace_back([&, stream] {
                std::string thread_error;
                ok[stream] = writer->put_stream("stream-" + std::to_string(stream),
                    [&](std::ostream& output) {
                        const auto& bytes = payloads[stream];
                        for (std::size_t at = 0U; at < bytes.size(); at += 65536U) {
                            output.write(bytes.data() + at, static_cast<std::streamsize>(
                                std::min<std::size_t>(65536U, bytes.size() - at)));
                        }
                        return true;
                    }, thread_error) ? 1 : 0;
            });
        }
        for (auto& thread : threads)
            thread.join();
        for (const auto value : ok)
            assert(value == 1);
        assert(writer->publish(error));
    }
    auto reader = fsim::artifact::ContainerReader::open(path, "fsim-design", error);
    assert(reader);
    std::vector<std::thread> readers;
    std::vector<char> same(payloads.size(), 0);
    for (std::size_t stream = 0U; stream < payloads.size(); ++stream) {
        readers.emplace_back([&, stream] {
            std::string thread_error;
            same[stream] = reader->read("stream-" + std::to_string(stream),
                payloads[stream].size(), thread_error) == payloads[stream] ? 1 : 0;
        });
    }
    for (auto& thread : readers)
        thread.join();
    for (const auto value : same)
        assert(value == 1);
}

// Q-SNAP-1 (owner 12-13): an elaborate with --jobs > 1 streams payloads
// concurrently, so the order of their chunks in the file depends on thread
// timing. Accepted: the file bytes may differ, the payloads read back are
// the same whichever order wrote them.
void insertion_order(const std::filesystem::path& directory)
{
    std::string error;
    std::vector<std::string> payloads;
    for (int stream = 0; stream < 2; ++stream) {
        std::string bytes(9U * 1024U * 1024U + static_cast<std::size_t>(stream) * 7U, 'r');
        for (std::size_t at = 0U; at < bytes.size(); at += 4091U)
            bytes[at] = static_cast<char>('a' + (at / 4091U + static_cast<std::size_t>(stream)) % 26U);
        payloads.push_back(std::move(bytes));
    }
    const auto write = [&](const std::filesystem::path& path, const std::array<std::size_t, 2> order) {
        auto writer = fsim::artifact::ContainerWriter::create(
            path, "fsim-design", fsim::artifact::ContainerPages::bulk, error);
        assert(writer);
        for (const auto stream : order) {
            assert(writer->put_stream("stream-" + std::to_string(stream),
                [&](std::ostream& output) {
                    output.write(payloads[stream].data(),
                        static_cast<std::streamsize>(payloads[stream].size()));
                    return true;
                }, error));
        }
        assert(writer->publish(error));
    };
    const auto first = directory / "first.fsimdesign";
    const auto second = directory / "second.fsimdesign";
    write(first, { 0U, 1U });
    write(second, { 1U, 0U });
    const auto bytes = [](const std::filesystem::path& path) {
        std::ifstream input { path, std::ios::binary };
        return std::string { std::istreambuf_iterator<char> { input }, { } };
    };
    assert(bytes(first) != bytes(second));
    auto one = fsim::artifact::ContainerReader::open(first, "fsim-design", error);
    auto two = fsim::artifact::ContainerReader::open(second, "fsim-design", error);
    assert(one && two);
    for (std::size_t stream = 0U; stream < payloads.size(); ++stream) {
        const auto name = "stream-" + std::to_string(stream);
        assert(one->read(name, payloads[stream].size(), error) == payloads[stream]);
        assert(two->read(name, payloads[stream].size(), error) == payloads[stream]);
    }
}

} // namespace

int main()
{
    const auto directory = scratch_directory();
    for (const auto* name : { "round-trip", "replace", "foreign", "damaged", "threads", "order" })
        std::filesystem::create_directories(directory / name);
    round_trip(directory / "round-trip");
    replace_and_abandon(directory / "replace");
    rejects_foreign_files(directory / "foreign");
    refuses_damaged(directory / "damaged");
    sizes_and_threads(directory / "threads");
    insertion_order(directory / "order");
    std::filesystem::remove_all(directory);
    return 0;
}
