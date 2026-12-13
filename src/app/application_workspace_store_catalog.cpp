// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_store_sqlite.hpp"

#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "application_workspace_store.hpp"
#include "application_workspace_store_internal.hpp"
#include "fsim/support/sqlite_database.hpp"

#include <map>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace fsim::app::workspace::detail {
namespace {

// The `metadata.version` of a catalog with the current table schema.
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
constexpr int kCatalogSchemaVersion = 8;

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

class PendingCatalog final {
public:
    PendingCatalog(std::filesystem::path path, const bool exists)
        : path_(std::move(path))
        , retained_(exists)
    {
    }

    ~PendingCatalog()
    {
        if (retained_)
            return;
        std::error_code code;
        support::native_fs::remove(path_, code);
        for (const auto* sibling : { "library.sqlite3-journal", "library.sqlite3-wal",
                 "library.sqlite3-shm" })
            support::native_fs::remove(path_.parent_path() / sibling, code);
    }

    void retain() { retained_ = true; }

private:
    std::filesystem::path path_;
    bool retained_;
};

bool read_identity(Database& database, const LibraryLocation& location,
    std::string& error)
{
    Statement query { database, "SELECT version, library FROM metadata", error };
    if (!query || query.step(error) != support::sqlite::Step::row) {
        if (error.empty())
            error = "workspace library catalog has no identity metadata";
        return false;
    }
    const auto version = query.integer(0, error);
    const auto name = query.text(1, error);
    if (version && *version < kCatalogSchemaVersion) {
        // Version 6 differs from 7 only by its absolute source keys; older
        // versions may have left read-only state behind.
        const bool absolute_keys = *version == 6;
        error = "workspace library '" + location.name + "' was compiled by an older fsim (catalog "
            "version " + std::to_string(*version)
            + (absolute_keys ? ", absolute source keys" : "") + "); recompile this library: "
            + (*version >= 6 ? "delete the directory '"
                      + support::path_to_utf8(location.directory) + "'"
                             : legacy_removal_advice(location.directory))
            + ", and compile its sources again";
        return false;
    }
    if (version != kCatalogSchemaVersion || name != location.name) {
        error = "workspace library catalog version or logical library name does not match";
        return false;
    }
    if (query.step(error) != support::sqlite::Step::done) {
        error = "workspace library catalog has duplicate metadata";
        return false;
    }
    return true;
}

using RecordMap = std::map<std::string, std::size_t>;

ArtifactRecord* owner_record(Statement& query, LibraryCatalog& catalog,
    const RecordMap& records, std::size_t& row_count, std::string& error)
{
    const auto owner = query.text(0, error);
    if (!owner)
        return nullptr;
    const auto found = records.find(*owner);
    if (found == records.end() || ++row_count > kMaximumRecords) {
        error = "workspace library catalog has dangling or excessive records";
        return nullptr;
    }
    return &catalog.artifacts[found->second];
}

bool read_artifacts(Database& database, LibraryCatalog& catalog,
    RecordMap& records, std::size_t& count, std::string& error)
{
    // In analysis order: VHDL's most recently analyzed architecture of an
    // entity is the later one (IEEE 1076-2008 7.3.3).
    Statement query { database,
        "SELECT id, kind, path, fingerprint, bindings FROM artifacts ORDER BY analyzed",
        error };
    if (!query)
        return false;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        auto id = query.text(0, error);
        const auto kind = query.integer(1, error);
        auto path = query.text(2, error);
        auto fingerprint = query.text(3, error);
        auto bindings = query.text(4, error);
        if (!id || !kind || !path || !fingerprint || !bindings || *kind < 0 || *kind > 2
            || ++count > kMaximumRecords) {
            if (error.empty())
                error = "workspace library catalog has invalid or excessive artifacts";
            return false;
        }
        ArtifactRecord record;
        record.id = std::move(*id);
        record.kind = static_cast<ArtifactKind>(*kind);
        record.path = support::path_from_utf8(*path);
        record.fingerprint = std::move(*fingerprint);
        record.bindings_digest = std::move(*bindings);
        if (!managed_artifact_path(record)
            || !safe_descendant(catalog.location.directory, record.path, error)
            || !records.emplace(record.id, catalog.artifacts.size()).second) {
            if (error.empty())
                error = "workspace library catalog contains an unsafe artifact path";
            return false;
        }
        catalog.artifacts.push_back(std::move(record));
    }
    return status == support::sqlite::Step::done;
}

bool read_sources(Database& database, LibraryCatalog& catalog,
    const RecordMap& records, LoadedSourceKeys& keys, std::size_t& count,
    std::string& error)
{
    Statement query { database, "SELECT owner, source FROM sources ORDER BY owner, source", error };
    if (!query)
        return false;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        auto* record = owner_record(query, catalog, records, count, error);
        auto source = query.text(1, error);
        if (!record || !source)
            return false;
        record->sources.push_back(keys(*source));
    }
    return status == support::sqlite::Step::done;
}

bool read_units(Database& database, LibraryCatalog& catalog,
    const RecordMap& records, LoadedSourceKeys& keys, std::size_t& count,
    std::string& error)
{
    Statement query { database,
        "SELECT owner, identity, language, kind, name, primary_name, "
        "architecture, "
        "artifact, checksum, standard, profile, name_form, primary_name_form, "
        "source, content_digest "
        "FROM units ORDER BY owner, identity",
        error };
    if (!query)
        return false;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        auto* record = owner_record(query, catalog, records, count, error);
        const auto identity = query.text(1, error);
        auto unit = read_unit(query, 2, error);
        auto source = query.text(13, error);
        const auto digest = query.digest(14, error);
        if (!record || !unit || !identity || !source || !digest)
            return false;
        if (*identity != unit_identity(*unit)) {
            error = "workspace unit identity does not match its metadata";
            return false;
        }
        record->units.push_back(
            { std::move(*unit), keys(*source), *digest });
    }
    return status == support::sqlite::Step::done;
}

bool read_dependencies(Database& database, LibraryCatalog& catalog,
    const RecordMap& records, std::size_t& count, std::string& error)
{
    Statement query { database,
        "SELECT owner, ordinal, library, language, kind, name, primary_name, "
        "architecture, "
        "artifact, checksum, standard, profile, name_form, primary_name_form, "
        "fingerprint "
        "FROM dependencies ORDER BY owner, ordinal",
        error };
    if (!query)
        return false;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        auto* record = owner_record(query, catalog, records, count, error);
        const auto ordinal = query.integer(1, error);
        auto library = query.text(2, error);
        auto unit = read_unit(query, 3, error);
        auto fingerprint = query.text(14, error);
        if (!record || !ordinal || !library || !unit || !fingerprint)
            return false;
        if (*ordinal < 0 || static_cast<std::size_t>(*ordinal) != record->dependencies.size()) {
            error = "workspace dependency ordinal is invalid";
            return false;
        }
        record->dependencies.push_back(
            { std::move(*library), std::move(*unit), std::move(*fingerprint) });
    }
    return status == support::sqlite::Step::done;
}

bool read_obsolete(Database& database, LibraryCatalog& catalog, std::size_t& count,
    std::string& error)
{
    Statement query { database,
        "SELECT identity, language, kind, name, primary_name, architecture, artifact, "
        "checksum, standard, profile, name_form, primary_name_form, dependency_library, "
        "dependency_language, dependency_kind, dependency_name, dependency_primary_name, "
        "dependency_architecture, dependency_artifact, dependency_checksum, "
        "dependency_standard, dependency_profile, dependency_name_form, "
        "dependency_primary_name_form FROM obsolete ORDER BY identity",
        error };
    if (!query)
        return false;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        const auto identity = query.text(0, error);
        auto unit = read_unit(query, 1, error);
        auto library = query.text(12, error);
        auto dependency = read_unit(query, 13, error);
        if (!identity || !unit || !library || !dependency)
            return false;
        if (*identity != unit_identity(*unit) || ++count > kMaximumRecords) {
            error = "workspace obsolete unit record is invalid or excessive";
            return false;
        }
        catalog.obsolete.push_back(
            { std::move(*unit), std::move(*library), std::move(*dependency) });
    }
    return status == support::sqlite::Step::done;
}

bool insert_obsolete(Statement& query, const ObsoleteUnit& obsolete, std::string& error)
{
    return query.bind(1, unit_identity(obsolete.unit), error)
        && bind_unit(query, 2, obsolete.unit, error)
        && query.bind(13, obsolete.dependency_library, error)
        && bind_unit(query, 14, obsolete.dependency, error) && query.finish(error)
        && query.reset(error);
}

// The catalog's inserts, prepared once per save (deep dive F16: a commit
// prepared four statements per record, 39,784 over the UVVM sequence).
struct CatalogInserts {
    explicit CatalogInserts(Database& database, std::string& error)
        : artifact { database,
            "INSERT INTO artifacts(id, kind, path, fingerprint, analyzed, bindings) "
            "VALUES(?, ?, ?, ?, ?, ?)",
            error }
        , source { database, "INSERT INTO sources VALUES(?, ?)", error }
        , unit { database,
            "INSERT INTO units(identity, owner, language, kind, name, primary_name, "
            "architecture, artifact, checksum, standard, profile, name_form, "
            "primary_name_form, source, content_digest) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            error }
        , dependency { database,
            "INSERT INTO dependencies(owner, ordinal, library, language, kind, name, "
            "primary_name, architecture, artifact, checksum, standard, profile, "
            "name_form, primary_name_form, fingerprint) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", error }
        , obsolete { database,
            "INSERT INTO obsolete VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
            "?, ?, ?, ?, ?)",
            error }
    {
    }
    [[nodiscard]] bool ready() const
    {
        return artifact && source && unit && dependency && obsolete;
    }
    Statement artifact;
    Statement source;
    Statement unit;
    Statement dependency;
    Statement obsolete;
};

bool insert_record(CatalogInserts& inserts, const ArtifactRecord& record,
    const int analyzed, const std::filesystem::path& base, std::string& error)
{
    auto& artifact = inserts.artifact;
    if (!artifact || !artifact.bind(1, record.id, error)
        || !artifact.bind(2, static_cast<int>(record.kind), error)
        || !artifact.bind(3, support::path_to_utf8(record.path), error)
        || !artifact.bind(4, record.fingerprint, error)
        || !artifact.bind(5, analyzed, error)
        || !artifact.bind(6, record.bindings_digest, error) || !artifact.finish(error)
        || !artifact.reset(error))
        return false;
    for (const auto& source : record.sources) {
        auto& query = inserts.source;
        if (!query.bind(1, record.id, error)
            || !query.bind(2, stored_source_key(base, source), error)
            || !query.finish(error) || !query.reset(error))
            return false;
    }
    for (const auto& owned : record.units) {
        auto& query = inserts.unit;
        if (!query.bind(1, unit_identity(owned.unit), error)
            || !query.bind(2, record.id, error) || !bind_unit(query, 3, owned.unit, error)
            || !query.bind(14, stored_source_key(base, owned.source_key), error)
            || !query.bind_digest(15, owned.content_digest, error)
            || !query.finish(error) || !query.reset(error))
            return false;
    }
    int ordinal = 0;
    for (const auto& dependency : record.dependencies) {
        auto& query = inserts.dependency;
        if (!query.bind(1, record.id, error)
            || !query.bind(2, ordinal++, error) || !query.bind(3, dependency.library, error)
            || !bind_unit(query, 4, dependency.unit, error)
            || !query.bind(15, dependency.fingerprint, error) || !query.finish(error)
            || !query.reset(error))
            return false;
    }
    return true;
}

} // namespace

std::optional<std::vector<std::string>> load_unit_names(
    const LibraryLocation& location, const std::string_view language,
    const std::string_view kind, std::string& error)
{
    Database database;
    if (!database.open(location, Database::OpenMode::read_only, error)
        || !database.execute("BEGIN", error) || !read_identity(database, location, error)
        || !database.validate_schema(error))
        return std::nullopt;
    Statement query { database,
        "SELECT DISTINCT name FROM units WHERE language = ? AND kind = ? ORDER BY name",
        error };
    if (!query || !query.bind(1, language, error) || !query.bind(2, kind, error))
        return std::nullopt;
    std::vector<std::string> names;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        auto name = query.text(0, error);
        if (!name)
            return std::nullopt;
        names.push_back(std::move(*name));
    }
    if (status != support::sqlite::Step::done || !database.execute("COMMIT", error))
        return std::nullopt;
    return names;
}

std::optional<LibraryCatalog> load_catalog(const LibraryLocation& location,
    const bool create, const CatalogAccess access, std::string& error)
{
    std::error_code code;
    if (create
        && !support::native_fs::exists(location.directory / "library.sqlite3", code)
        && !code) {
        LibraryCatalog empty { location, { } };
        if (save_catalog(empty, error))
            return empty;
        return std::nullopt;
    }
    Database database;
    const auto mode = access == CatalogAccess::writer_lock_held
        ? Database::OpenMode::read_write_existing : Database::OpenMode::read_only;
    if (!database.open(location, mode, error)
        || !database.execute("BEGIN", error) || !read_identity(database, location, error)
        || !database.validate_schema(error))
        return std::nullopt;
    const auto base = source_key_base(location, error);
    if (!base)
        return std::nullopt;
    LibraryCatalog catalog { location, { } };
    RecordMap records;
    LoadedSourceKeys keys { *base };
    std::size_t count = 0U;
    if (!read_artifacts(database, catalog, records, count, error)
        || !read_sources(database, catalog, records, keys, count, error)
        || !read_units(database, catalog, records, keys, count, error)
        || !read_dependencies(database, catalog, records, count, error)
        || !read_obsolete(database, catalog, count, error))
        return std::nullopt;
    for (const auto& record : catalog.artifacts) {
        if (!valid_record(record, error))
            return std::nullopt;
    }
    if (!database.execute("COMMIT", error))
        return std::nullopt;
    return catalog;
}

bool save_catalog(const LibraryCatalog& catalog, std::string& error)
{
    std::size_t count = catalog.artifacts.size() + catalog.obsolete.size();
    for (const auto& record : catalog.artifacts) {
        for (const auto size : { record.sources.size(), record.units.size(),
                 record.dependencies.size() }) {
            if (count > kMaximumRecords || size > kMaximumRecords - count) {
                error = "workspace library catalog exceeds its record limit";
                return false;
            }
            count += size;
        }
    }
    std::error_code code;
    const bool exists = support::native_fs::exists(
        catalog.location.directory / "library.sqlite3", code);
    if (code) {
        error = "cannot inspect library catalog before publication: " + code.message();
        return false;
    }
    PendingCatalog pending { catalog.location.directory / "library.sqlite3", exists };
    Database database;
    if (!database.open(catalog.location, Database::OpenMode::read_write_create, error)
        || !database.execute("BEGIN IMMEDIATE", error))
        return false;
    if (exists) {
        if (!read_identity(database, catalog.location, error) || !database.validate_schema(error))
            return false;
    } else {
        if (!database.initialize_schema(error))
            return false;
        Statement identity { database, "INSERT INTO metadata VALUES(?, ?)", error };
        if (!identity || !identity.bind(1, kCatalogSchemaVersion, error)
            || !identity.bind(2, catalog.location.name, error) || !identity.finish(error))
            return false;
    }
    const auto base = source_key_base(catalog.location, error);
    if (!base || !database.execute("DELETE FROM artifacts", error)
        || !database.execute("DELETE FROM obsolete", error))
        return false;
    // The catalog keeps artifacts in analysis order: a recompiled artifact
    // moves to the end.
    int analyzed = 0;
    {
        CatalogInserts inserts { database, error };
        if (!inserts.ready())
            return false;
        for (const auto& record : catalog.artifacts) {
            if (!valid_record(record, error)
                || !insert_record(inserts, record, analyzed++, *base, error))
                return false;
        }
        for (const auto& obsolete : catalog.obsolete) {
            if (!insert_obsolete(inserts.obsolete, obsolete, error))
                return false;
        }
    }
    if (!database.execute("COMMIT", error))
        return false;
    pending.retain();
    // The committed catalog was validated above: it may now take the WAL
    // mode its next commits use (owner 12-13).
    database.prefer_write_ahead_log();
    return true;
}

} // namespace fsim::app::workspace::detail
