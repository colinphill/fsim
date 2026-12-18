// SPDX-License-Identifier: Apache-2.0
#include "fsim/compiler/object_cache.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

namespace {

std::string read_file(const std::filesystem::path& path)
{
    std::ifstream stream { path, std::ios::binary };
    assert(stream);
    return { std::istreambuf_iterator<char> { stream }, { } };
}

void write_file(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream stream { path, std::ios::binary | std::ios::trunc };
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    assert(stream);
}

std::string little_endian(const std::uint64_t value)
{
    std::string bytes(8U, '\0');
    for (std::size_t index = 0; index < 8U; ++index) {
        bytes[index] = static_cast<char>((value >> (index * 8U)) & 0xffU);
    }
    return bytes;
}

} // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now()
                           .time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path()
        / ("fsim-cache-wire-fixture-" + std::to_string(nonce));
    const auto path = root / "fixture";
    const fsim::compiler::ObjectCache cache { path };
    fsim::compiler::CacheKeyBuilder builder;
    const auto key = builder.add("codec-fixture", "v1").finish();
    const std::array payload {
        std::byte { 0x61 }, std::byte { 0x62 }, std::byte { 0x63 }
    };
    std::error_code error;
    assert(cache.store(key, payload, error) && !error);

    // Freeze the stored form: the directory's format marker, and one file
    // per entry named by its key: "FSIMOBJ1", the payload's
    // size, its xxh64 and the key's xxh64 (little-endian), then the payload.
    assert(read_file(path / "fsim-object-cache") == "fsim object cache 1\n");
    const auto entry = path / key;
    const auto expected = std::string { "FSIMOBJ1" } + little_endian(3U)
        + little_endian(0x44bc2cf5ad770999U)
        + little_endian(fsim::support::Xxh64::digest(key)) + "abc";
    const auto stored = read_file(entry);
    assert(stored == expected);
    const auto loaded = cache.load(key, error);
    assert(loaded && std::ranges::equal(*loaded, payload) && !error);

    const auto reject = [&](const std::function<void(std::string&)>& change) {
        auto bytes = stored;
        change(bytes);
        write_file(entry, bytes);
        assert(!cache.load(key, error));
        assert(error == std::errc::illegal_byte_sequence);
        assert(cache.store(key, payload, error) && !error);
    };
    // No payload, a short one, a long one, a size that is not the payload's,
    // a payload checksum one bit off, another key's checksum, another magic.
    reject([](std::string& bytes) { bytes.resize(32U); });
    reject([](std::string& bytes) { bytes.resize(34U); });
    reject([](std::string& bytes) { bytes += 'd'; });
    reject([](std::string& bytes) { bytes.replace(8U, 8U, little_endian(4U)); });
    reject([](std::string& bytes) {
        bytes.replace(16U, 8U, little_endian(0x44bc2cf5ad770998U));
    });
    reject([](std::string& bytes) { bytes.replace(24U, 8U, little_endian(0U)); });
    reject([](std::string& bytes) { bytes[7] = '0'; });
    // A header cut short.
    reject([](std::string& bytes) { bytes.resize(20U); });

    assert(cache.load(key, error) && !error);
    std::filesystem::remove_all(root, error);
}
