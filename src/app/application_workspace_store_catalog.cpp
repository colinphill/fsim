// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "application_workspace_store.hpp"
#include "application_workspace_store_internal.hpp"
#include "fsim/compiler/cache_support.hpp"
#include "fsim/support/payload_checksum.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <thread>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string_view>
#include <vector>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace fsim::app::workspace::detail {
namespace {

// The catalog file's schema. Version 9 (owner 12-13) is a file of fsim's
// own (library.fsimcat) instead of the SQLite database library.sqlite3 of
// versions 2-8: one read per load, one written file per commit. A library
// that has only a library.sqlite3 was compiled by an older fsim (no
// migration).
// Earlier versions (SQLite):
// Version 8 records the library units a compile removed as obsolete (IEEE
// 1076-2019 13.5) with the unit whose re-analysis made them so
// (LibraryCatalog::obsolete), which selection reports (FSIM-WS-002); a
// catalog of version 7 or older is refused (recompile the library), as it
// cannot say which of its units were removed. Version 7 stores every source key (ArtifactRecord::sources,
// OwnedUnit::source_key) relative to the library's own directory, so a
// library directory copied, moved or installed elsewhere keeps its keys; a
// catalog of version 6 or older stored absolute keys and is refused
// (recompile the library). Version 6 records each artifact's project-binding digest
// (ArtifactRecord::bindings_digest); a catalog of an older version is
// refused (compile again), so no artifact lacks one. Version 5 records each
// unit's content digest and lets two objects own copies of one unit;
// version 4 records the order in which artifacts were analyzed; version 3
// named each artifact file after its primary unit beside the catalog;
// version 2 kept read-only `artifacts/r<hex>` trees.
constexpr std::uint32_t kCatalogSchemaVersion = 9;
constexpr std::string_view kCatalogMagic = "FSIMCAT1";
constexpr std::string_view kCatalogEnd = "FSIMCEND";
constexpr std::uintmax_t kMaximumCatalogBytes = 256U * 1024U * 1024U;

// The directory a catalog's source keys are relative to: the canonical
// identity (workspace::source_identity) of the library directory, so a key
// written through one spelling of the directory (a symbolic link, a relative
// mapping) reads back as the source's canonical identity through any other.
std::optional<std::filesystem::path> source_key_base(
    const LibraryLocation& location, std::string& error)
{
    auto base = source_identity(location.directory, error);
    if (!base)
        return std::nullopt;
    return support::path_from_utf8(*base);
}

// The stored form of a source key: the canonical source identity relative to
// the library directory's (`../../src/top.vhd`). A Windows source on another
// drive or share than the library has no relative path and keeps its
// absolute identity, as objects keep such a source's absolute path. A key
// that is not absolute is already relative to the library; the empty key of
// a SystemC plug-in's unit stays empty.
std::string stored_source_key(const std::filesystem::path& base, const std::string& key)
{
    const auto path = support::path_from_utf8(key);
    if (key.empty() || !path.is_absolute())
        return key;
    const auto relative = path.lexically_relative(base);
    return relative.empty() ? key : support::path_to_utf8(relative);
}

// The source identity a stored key names from this library directory.
std::string loaded_source_key(const std::filesystem::path& base, const std::string& stored)
{
    const auto path = support::path_from_utf8(stored);
    if (stored.empty() || path.is_absolute())
        return stored;
    return support::path_to_utf8((base / path).lexically_normal());
}

// loaded_source_key for the keys of one catalog load, computed once per
// distinct stored key: a library's units share a few sources (the
// precompiled UVM library: 716 rows, 2 keys), and the lexical
// normalization was most of an SV compile's catalog cost (F-K-F143P).
class LoadedSourceKeys final {
public:
    explicit LoadedSourceKeys(std::filesystem::path base)
        : base_(std::move(base))
    {
    }

    [[nodiscard]] const std::string& operator()(const std::string& stored)
    {
        if (const auto found = keys_.find(stored); found != keys_.end())
            return found->second;
        return keys_.emplace(stored, loaded_source_key(base_, stored))
            .first->second;
    }

private:
    std::filesystem::path base_;
    std::unordered_map<std::string, std::string> keys_;
};


// ---- Catalog file encoding --------------------------------------------------
// Little-endian. A string is a u32 byte count and its bytes (no NUL, at most
// kMaximumTextBytes); a list is a u32 count and its items. After the header
// (magic, schema, the logical library name): the artifacts in analysis
// order, then the obsolete units; then the payload checksum of everything
// before it (support::payload_checksum, xxh64) and the end magic.

class CatalogEncoder final {
public:
    void u8(const std::uint8_t value) { bytes_.push_back(static_cast<char>(value)); }
    void u32(const std::uint32_t value)
    {
        for (unsigned shift = 0U; shift < 32U; shift += 8U)
            bytes_.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
    void u64(const std::uint64_t value)
    {
        for (unsigned shift = 0U; shift < 64U; shift += 8U)
            bytes_.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
    [[nodiscard]] bool text(const std::string_view value, std::string& error)
    {
        if (value.size() > kMaximumTextBytes || value.find('\0') != std::string_view::npos) {
            error = "workspace catalog field is invalid or exceeds its size limit";
            return false;
        }
        u32(static_cast<std::uint32_t>(value.size()));
        bytes_.append(value);
        return true;
    }
    [[nodiscard]] bool count(const std::size_t value, std::string& error)
    {
        if (value > kMaximumRecords) {
            error = "workspace library catalog exceeds its record limit";
            return false;
        }
        u32(static_cast<std::uint32_t>(value));
        return true;
    }
    [[nodiscard]] bool unit(const library::UnitIndexEntry& entry, std::string& error)
    {
        if (!text(entry.language, error) || !text(entry.kind, error)
            || !text(entry.name, error) || !text(entry.primary_name, error)
            || !text(entry.architecture, error)
            || !text(support::path_to_utf8(entry.artifact), error)
            || !text(entry.checksum, error) || !text(entry.standard, error)
            || !text(entry.compatibility_profile, error))
            return false;
        u8(static_cast<std::uint8_t>(entry.name_form));
        u8(static_cast<std::uint8_t>(entry.primary_name_form));
        return true;
    }
    void raw(const std::string_view value) { bytes_.append(value); }
    [[nodiscard]] std::string& bytes() noexcept { return bytes_; }

private:
    std::string bytes_;
};

class CatalogDecoder final {
public:
    explicit CatalogDecoder(const std::string_view bytes) noexcept : bytes_(bytes) { }
    [[nodiscard]] bool u8(std::uint8_t& value)
    {
        if (at_ + 1U > bytes_.size())
            return false;
        value = static_cast<std::uint8_t>(bytes_[at_++]);
        return true;
    }
    [[nodiscard]] bool u32(std::uint32_t& value)
    {
        if (bytes_.size() - at_ < 4U)
            return false;
        value = 0U;
        for (unsigned index = 0U; index < 4U; ++index)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes_[at_ + index]))
                << (8U * index);
        at_ += 4U;
        return true;
    }
    [[nodiscard]] bool u64(std::uint64_t& value)
    {
        if (bytes_.size() - at_ < 8U)
            return false;
        value = 0U;
        for (unsigned index = 0U; index < 8U; ++index)
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes_[at_ + index]))
                << (8U * index);
        at_ += 8U;
        return true;
    }
    [[nodiscard]] bool text(std::string& value)
    {
        std::uint32_t size { };
        if (!u32(size) || size > kMaximumTextBytes || bytes_.size() - at_ < size)
            return false;
        value.assign(bytes_.substr(at_, size));
        at_ += size;
        return value.find('\0') == std::string::npos;
    }
    // A list count: each item takes at least `smallest` bytes.
    [[nodiscard]] bool count(std::size_t& value, const std::size_t smallest)
    {
        std::uint32_t read { };
        if (!u32(read) || read > kMaximumRecords
            || read > (bytes_.size() - at_) / std::max<std::size_t>(smallest, 1U))
            return false;
        value = read;
        return true;
    }
    [[nodiscard]] bool unit(library::UnitIndexEntry& entry)
    {
        std::string artifact;
        std::uint8_t name_form { };
        std::uint8_t primary_name_form { };
        if (!text(entry.language) || !text(entry.kind) || !text(entry.name)
            || !text(entry.primary_name) || !text(entry.architecture) || !text(artifact)
            || !text(entry.checksum) || !text(entry.standard)
            || !text(entry.compatibility_profile) || !u8(name_form)
            || !u8(primary_name_form))
            return false;
        if (name_form > 2U || primary_name_form > 2U) {
            invalid_form_ = true;
            return false;
        }
        entry.artifact = support::path_from_utf8(artifact);
        entry.name_form = static_cast<library::VhdlIdentifierForm>(name_form);
        entry.primary_name_form = static_cast<library::VhdlIdentifierForm>(primary_name_form);
        return true;
    }
    [[nodiscard]] bool done() const noexcept { return at_ == bytes_.size(); }
    // A unit's VHDL identifier form was outside its values.
    [[nodiscard]] bool invalid_form() const noexcept { return invalid_form_; }

private:
    std::string_view bytes_;
    std::size_t at_ { };
    bool invalid_form_ { };
};

// The smallest encoded unit entry: nine empty strings and two forms.
constexpr std::size_t kSmallestUnit = 9U * 4U + 2U;

[[nodiscard]] std::filesystem::path catalog_path(const LibraryLocation& location)
{
    return location.directory / kCatalogFile;
}

[[nodiscard]] std::string older_catalog_error(const LibraryLocation& location)
{
    return "workspace library '" + location.name + "' was compiled by an older fsim "
        "(an SQLite library catalog); recompile this library: delete the directory '"
        + support::path_to_utf8(location.directory) + "', and compile its sources again";
}

[[nodiscard]] std::optional<std::string> encode_catalog(
    const LibraryCatalog& catalog, const bool validate, std::string& error)
{
    const auto base = source_key_base(catalog.location, error);
    if (!base)
        return std::nullopt;
    CatalogEncoder output;
    output.raw(kCatalogMagic);
    output.u32(kCatalogSchemaVersion);
    if (!output.text(catalog.location.name, error)
        || !output.count(catalog.artifacts.size(), error))
        return std::nullopt;
    for (const auto& record : catalog.artifacts) {
        if ((validate && !valid_record(record, error)) || !output.text(record.id, error))
            return std::nullopt;
        output.u8(static_cast<std::uint8_t>(record.kind));
        if (!output.text(support::path_to_utf8(record.path), error)
            || !output.text(record.fingerprint, error)
            || !output.text(record.bindings_digest, error)
            || !output.count(record.sources.size(), error))
            return std::nullopt;
        for (const auto& source : record.sources) {
            if (!output.text(stored_source_key(*base, source), error))
                return std::nullopt;
        }
        if (!output.count(record.units.size(), error))
            return std::nullopt;
        for (const auto& owned : record.units) {
            if (!output.unit(owned.unit, error)
                || !output.text(stored_source_key(*base, owned.source_key), error))
                return std::nullopt;
            output.u64(owned.content_digest);
        }
        if (!output.count(record.dependencies.size(), error))
            return std::nullopt;
        for (const auto& dependency : record.dependencies) {
            if (!output.text(dependency.library, error) || !output.unit(dependency.unit, error)
                || !output.text(dependency.fingerprint, error))
                return std::nullopt;
        }
    }
    // The limits the reader applies: records in all, and the file size.
    std::size_t records = catalog.obsolete.size();
    for (const auto& record : catalog.artifacts) {
        records += 1U + record.sources.size() + record.units.size()
            + record.dependencies.size();
    }
    if (records > kMaximumRecords) {
        error = "workspace library catalog exceeds its record limit";
        return std::nullopt;
    }
    if (!output.count(catalog.obsolete.size(), error))
        return std::nullopt;
    for (const auto& obsolete : catalog.obsolete) {
        if (!output.unit(obsolete.unit, error)
            || !output.text(obsolete.dependency_library, error)
            || !output.unit(obsolete.dependency, error))
            return std::nullopt;
    }
    const auto checksum = support::payload_checksum(output.bytes());
    if (!output.text(checksum, error))
        return std::nullopt;
    output.raw(kCatalogEnd);
    if (output.bytes().size() > kMaximumCatalogBytes) {
        error = "workspace library catalog exceeds its size limit";
        return std::nullopt;
    }
    return std::move(output.bytes());
}

[[nodiscard]] std::optional<LibraryCatalog> decode_catalog(
    const LibraryLocation& location, const std::string_view bytes, std::string& error)
{
    std::optional<CatalogDecoder> decoder;
    const auto corrupt = [&]() -> std::optional<LibraryCatalog> {
        if (decoder && decoder->invalid_form()) {
            error = "workspace catalog has an invalid VHDL identifier form";
            return std::nullopt;
        }
        error = "workspace library catalog '"
            + support::path_to_utf8(catalog_path(location))
            + "' is damaged; recompile this library: delete the directory '"
            + support::path_to_utf8(location.directory) + "', and compile its sources again";
        return std::nullopt;
    };
    // The trailer: the checksum string (u32 size + "xxh64:" + 16 hex) and
    // the end magic.
    constexpr std::size_t trailer = 4U + 22U + kCatalogEnd.size();
    if (bytes.size() < kCatalogMagic.size() + 4U + trailer
        || bytes.substr(0U, kCatalogMagic.size()) != kCatalogMagic
        || bytes.substr(bytes.size() - kCatalogEnd.size()) != kCatalogEnd)
        return corrupt();
    const auto body = bytes.substr(0U, bytes.size() - trailer);
    {
        CatalogDecoder tail { bytes.substr(body.size(), 4U + 22U) };
        std::string stored;
        if (!tail.text(stored) || stored != support::payload_checksum(body))
            return corrupt();
    }
    auto& input = decoder.emplace(body.substr(kCatalogMagic.size()));
    std::uint32_t version { };
    std::string name;
    if (!input.u32(version))
        return corrupt();
    if (version != kCatalogSchemaVersion) {
        error = "workspace library '" + location.name + "' has catalog schema "
            + std::to_string(version) + "; this fsim reads schema "
            + std::to_string(kCatalogSchemaVersion) + ": recompile this library: delete the "
            "directory '" + support::path_to_utf8(location.directory)
            + "', and compile its sources again";
        return std::nullopt;
    }
    if (!input.text(name) || name != location.name) {
        error = "workspace library catalog version or logical library name does not match";
        return std::nullopt;
    }
    const auto base = source_key_base(location, error);
    if (!base)
        return std::nullopt;
    LoadedSourceKeys keys { *base };
    LibraryCatalog catalog { location, { } };
    std::set<std::string> ids;
    std::size_t records { };
    std::size_t artifacts { };
    if (!input.count(artifacts, 4U + 1U + 4U * 3U + 4U * 3U))
        return corrupt();
    catalog.artifacts.reserve(artifacts);
    for (std::size_t index = 0; index < artifacts; ++index) {
        ArtifactRecord record;
        std::uint8_t kind { };
        std::string path;
        if (!input.text(record.id) || !input.u8(kind) || kind > 2U || !input.text(path)
            || !input.text(record.fingerprint) || !input.text(record.bindings_digest))
            return corrupt();
        record.kind = static_cast<ArtifactKind>(kind);
        record.path = support::path_from_utf8(path);
        if (!managed_artifact_path(record)
            || !safe_descendant(location.directory, record.path, error)
            || !ids.insert(record.id).second) {
            if (error.empty())
                error = "workspace library catalog contains an unsafe artifact path";
            return std::nullopt;
        }
        std::size_t sources { };
        if (!input.count(sources, 4U))
            return corrupt();
        // In the order the SQLite catalog gave them: by stored key.
        std::vector<std::string> stored_sources(sources);
        for (auto& stored : stored_sources) {
            if (!input.text(stored))
                return corrupt();
        }
        std::ranges::sort(stored_sources);
        for (const auto& stored : stored_sources) {
            record.sources.push_back(keys(stored));
        }
        std::size_t units { };
        if (!input.count(units, kSmallestUnit + 4U + 8U))
            return corrupt();
        for (std::size_t at = 0; at < units; ++at) {
            OwnedUnit owned;
            std::string stored;
            if (!input.unit(owned.unit) || !input.text(stored) || !input.u64(owned.content_digest))
                return corrupt();
            owned.source_key = keys(stored);
            record.units.push_back(std::move(owned));
        }
        std::size_t dependencies { };
        if (!input.count(dependencies, 4U + kSmallestUnit + 4U))
            return corrupt();
        for (std::size_t at = 0; at < dependencies; ++at) {
            UnitDependency dependency;
            if (!input.text(dependency.library) || !input.unit(dependency.unit)
                || !input.text(dependency.fingerprint))
                return corrupt();
            record.dependencies.push_back(std::move(dependency));
        }
        records += 1U + sources + units + dependencies;
        if (records > kMaximumRecords) {
            error = "workspace library catalog has dangling or excessive records";
            return std::nullopt;
        }
        // Units in the order the SQLite catalog gave them: by identity.
        std::ranges::sort(record.units, {}, [](const OwnedUnit& owned) {
            return unit_identity(owned.unit);
        });
        if (!valid_record(record, error))
            return std::nullopt;
        catalog.artifacts.push_back(std::move(record));
    }
    std::size_t obsolete { };
    if (!input.count(obsolete, 2U * kSmallestUnit + 4U))
        return corrupt();
    for (std::size_t at = 0; at < obsolete; ++at) {
        ObsoleteUnit unit;
        if (!input.unit(unit.unit) || !input.text(unit.dependency_library)
            || !input.unit(unit.dependency))
            return corrupt();
        if (++records > kMaximumRecords) {
            error = "workspace obsolete unit record is invalid or excessive";
            return std::nullopt;
        }
        catalog.obsolete.push_back(std::move(unit));
    }
    std::ranges::sort(catalog.obsolete, {}, [](const ObsoleteUnit& unit) {
        return unit_identity(unit.unit);
    });
    if (!input.done())
        return corrupt();
    return catalog;
}

// Writes `bytes` to a new file at `path` and syncs it, so the rename that
// publishes it cannot leave a torn catalog after a power loss (owner 12-13:
// consistent, not durable; the directory is not synced).
[[nodiscard]] bool write_synced(const std::filesystem::path& path, const std::string_view bytes,
    std::string& error)
{
#if defined(_WIN32)
    const HANDLE file = CreateFileW(support::path_for_native_io(path).c_str(), GENERIC_WRITE, 0,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "cannot write workspace library catalog";
        return false;
    }
    std::size_t offset = 0U;
    bool ok = true;
    while (ok && offset < bytes.size()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 1U << 30U));
        DWORD written = 0;
        ok = WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) && written == chunk;
        offset += written;
    }
    ok = ok && FlushFileBuffers(file);
    CloseHandle(file);
#else
    const int file = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (file < 0) {
        error = "cannot write workspace library catalog";
        return false;
    }
    std::size_t offset = 0U;
    bool ok = true;
    while (ok && offset < bytes.size()) {
        const auto count = ::write(file, bytes.data() + offset, bytes.size() - offset);
        if (count > 0) {
            offset += static_cast<std::size_t>(count);
        } else if (!(count < 0 && errno == EINTR)) {
            ok = false;
        }
    }
    ok = ok && ::fsync(file) == 0;
    ok = ::close(file) == 0 && ok;
#endif
    if (!ok) {
        std::error_code code;
        support::native_fs::remove(path, code);
        error = "cannot write workspace library catalog";
    }
    return ok;
}

} // namespace

bool catalog_exists(const std::filesystem::path& directory, std::error_code& code)
{
    return support::native_fs::exists(directory / kCatalogFile, code)
        || (!code && support::native_fs::exists(directory / kLegacyCatalogFile, code));
}

std::optional<std::vector<std::string>> load_unit_names(
    const LibraryLocation& location, const std::string_view language,
    const std::string_view kind, std::string& error)
{
    const auto catalog = load_catalog(location, false, CatalogAccess::read_only, error);
    if (!catalog)
        return std::nullopt;
    std::set<std::string> names;
    for (const auto& record : catalog->artifacts) {
        for (const auto& owned : record.units) {
            if (owned.unit.language == language && owned.unit.kind == kind)
                names.insert(owned.unit.name);
        }
    }
    return std::vector<std::string> { names.begin(), names.end() };
}

std::optional<LibraryCatalog> load_catalog(const LibraryLocation& location,
    const bool create, const CatalogAccess, std::string& error)
{
    for (const auto* name : { kCatalogFile.data(), kLegacyCatalogFile.data() }) {
        if (!safe_descendant(location.directory, name, error))
            return std::nullopt;
    }
    std::error_code code;
    const auto path = catalog_path(location);
    if (!support::native_fs::exists(path, code) && !code) {
        if (support::native_fs::exists(location.directory / kLegacyCatalogFile, code)) {
            error = older_catalog_error(location);
            return std::nullopt;
        }
        if (create) {
            LibraryCatalog empty { location, { } };
            if (save_catalog(empty, error))
                return empty;
            return std::nullopt;
        }
    }
    if (code) {
        error = "cannot inspect workspace library catalog: " + code.message();
        return std::nullopt;
    }
    // The size and the bytes come from one open file: a writer renames a
    // whole new catalog over the path, so the open file is one catalog
    // (audit 12-13: sizing the path first raced with that rename). An open
    // that fails while a writer replaces the file (Windows) is retried.
    const auto unreadable = [&] {
        error = "cannot read workspace library catalog '" + support::path_to_utf8(path) + "'";
        return std::nullopt;
    };
    std::ifstream input;
    for (int attempt = 0; attempt < 50; ++attempt) {
        input = support::native_fs::open_ifstream(path, std::ios::binary);
        if (input || !support::native_fs::exists(path, code) || code)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds { 100 });
    }
    if (!input)
        return unreadable();
    input.seekg(0, std::ios::end);
    const auto end = input.tellg();
    input.seekg(0, std::ios::beg);
    if (end < 0 || !input)
        return unreadable();
    if (static_cast<std::uintmax_t>(end) > kMaximumCatalogBytes) {
        error = "workspace library catalog exceeds its size limit";
        return std::nullopt;
    }
    std::string bytes(static_cast<std::size_t>(end), '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (input.gcount() != static_cast<std::streamsize>(bytes.size()))
        return unreadable();
    return decode_catalog(location, bytes, error);
}

namespace {

[[nodiscard]] bool publish_catalog(const LibraryCatalog& catalog, const bool validate,
    std::string& error)
{
    const auto bytes = encode_catalog(catalog, validate, error);
    if (!bytes)
        return false;
    for (const auto* name : { kCatalogFile.data() }) {
        if (!safe_descendant(catalog.location.directory, name, error))
            return false;
    }
    // Written beside the catalog and renamed over it: a reader sees the old
    // catalog or the new one.
    const auto temporary = catalog.location.directory
        / (std::string { kCatalogFile } + "." + new_revision() + ".tmp");
    if (!write_synced(temporary, *bytes, error))
        return false;
    std::error_code code;
    if (!compiler::detail::atomic_replace_file(temporary, catalog_path(catalog.location), code)) {
        error = "cannot publish workspace library catalog: " + code.message();
        std::error_code ignored;
        support::native_fs::remove(temporary, ignored);
        return false;
    }
    return true;
}

} // namespace

bool save_catalog(const LibraryCatalog& catalog, std::string& error)
{
    return publish_catalog(catalog, true, error);
}

bool write_catalog_unchecked(const LibraryCatalog& catalog, std::string& error)
{
    return publish_catalog(catalog, false, error);
}

} // namespace fsim::app::workspace::detail
