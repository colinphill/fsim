// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_store_sqlite.hpp"

#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "application_workspace_store.hpp"
#include "application_workspace_store_internal.hpp"
#include "fsim/library/artifact.hpp"
#include "fsim/support/sqlite_database.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/mount.h>
#include <sys/param.h>
#else
#include <sys/vfs.h>
#endif

#include <cstdint>
#include <limits>
#include <optional>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fsim::app::workspace::detail {
namespace {

constexpr std::array<std::pair<std::string_view, const char*>, 6> kSchema { {
    { "metadata",
        "CREATE TABLE metadata(version INTEGER NOT NULL, library TEXT NOT NULL)" },
    { "artifacts",
        "CREATE TABLE artifacts(id TEXT PRIMARY KEY NOT NULL, kind INTEGER NOT NULL, "
        "path TEXT NOT NULL, fingerprint TEXT NOT NULL, analyzed INTEGER NOT NULL UNIQUE, "
        "bindings TEXT NOT NULL)" },
    { "sources",
        "CREATE TABLE sources(owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "source TEXT NOT NULL, PRIMARY KEY(owner, source))" },
    { "units",
        "CREATE TABLE units(identity TEXT NOT NULL, "
        "owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "language TEXT NOT NULL, kind TEXT NOT NULL, name TEXT NOT NULL, "
        "primary_name TEXT NOT NULL, architecture TEXT NOT NULL, artifact TEXT NOT NULL, "
        "checksum TEXT NOT NULL, standard TEXT NOT NULL, profile TEXT NOT NULL, source TEXT NOT NULL, "
        "name_form INTEGER NOT NULL DEFAULT 0, primary_name_form INTEGER NOT NULL DEFAULT 0, "
        "content_digest INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(owner, identity))" },
    { "dependencies",
        "CREATE TABLE dependencies(owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "ordinal INTEGER NOT NULL, library TEXT NOT NULL, language TEXT NOT NULL, kind TEXT NOT NULL, "
        "name TEXT NOT NULL, primary_name TEXT NOT NULL, architecture TEXT NOT NULL, "
        "artifact TEXT NOT NULL, checksum TEXT NOT NULL, standard TEXT NOT NULL, profile TEXT NOT NULL, "
        "fingerprint TEXT NOT NULL, name_form INTEGER NOT NULL DEFAULT 0, "
        "primary_name_form INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(owner, ordinal))" },
    { "obsolete",
        "CREATE TABLE obsolete(identity TEXT PRIMARY KEY NOT NULL, "
        "language TEXT NOT NULL, kind TEXT NOT NULL, name TEXT NOT NULL, "
        "primary_name TEXT NOT NULL, architecture TEXT NOT NULL, artifact TEXT NOT NULL, "
        "checksum TEXT NOT NULL, standard TEXT NOT NULL, profile TEXT NOT NULL, "
        "name_form INTEGER NOT NULL, primary_name_form INTEGER NOT NULL, "
        "dependency_library TEXT NOT NULL, dependency_language TEXT NOT NULL, "
        "dependency_kind TEXT NOT NULL, dependency_name TEXT NOT NULL, "
        "dependency_primary_name TEXT NOT NULL, dependency_architecture TEXT NOT NULL, "
        "dependency_artifact TEXT NOT NULL, dependency_checksum TEXT NOT NULL, "
        "dependency_standard TEXT NOT NULL, dependency_profile TEXT NOT NULL, "
        "dependency_name_form INTEGER NOT NULL, "
        "dependency_primary_name_form INTEGER NOT NULL)" },
} };

// Whether `directory` is on a file system of this machine, which WAL's
// shared memory needs; an unknown file system counts as not local.
[[nodiscard]] bool local_file_system(const std::filesystem::path& directory) noexcept
{
#if defined(_WIN32)
    const auto root = directory.root_name().native();
    // A UNC path (\\server\share) is remote; a drive letter is asked.
    if (root.size() != 2U || root[1] != L':')
        return false;
    const std::wstring drive = root + L"\\";
    switch (GetDriveTypeW(drive.c_str())) {
    case DRIVE_FIXED:
    case DRIVE_REMOVABLE:
    case DRIVE_RAMDISK:
        return true;
    default:
        return false;
    }
#elif defined(__APPLE__)
    struct statfs information { };
    return statfs(directory.c_str(), &information) == 0
        && (information.f_flags & MNT_LOCAL) != 0;
#else
    struct statfs information { };
    if (statfs(directory.c_str(), &information) != 0)
        return false;
    switch (static_cast<std::uint32_t>(information.f_type)) {
    case 0xEF53U: // ext2, ext3, ext4
    case 0x58465342U: // xfs
    case 0x9123683EU: // btrfs
    case 0x01021994U: // tmpfs
    case 0x858458F6U: // ramfs
    case 0x2FC12FC1U: // zfs
    case 0xF2F52010U: // f2fs
    case 0x794C7630U: // overlayfs
    case 0xCA451A4EU: // bcachefs
    case 0x52654973U: // reiserfs
    case 0x3153464AU: // jfs
    case 0x00003434U: // nilfs2
    case 0x0000F15FU: // ecryptfs
    case 0x00004D44U: // vfat, msdos
    case 0x2011BAB0U: // exfat
    case 0x7366746EU: // ntfs3
    case 0x5346544EU: // ntfs
    case 0x0000482BU: // hfsplus
        return true;
    default:
        return false;
    }
#endif
}

} // namespace

bool Database::open(const LibraryLocation& location, const OpenMode mode, std::string& error)
{
    for (const auto* name : { "library.sqlite3", "library.sqlite3-journal",
             "library.sqlite3-wal", "library.sqlite3-shm" }) {
        if (!safe_descendant(location.directory, name, error))
            return false;
    }
    const auto path = location.directory / "library.sqlite3";
    std::error_code code;
    const bool existed = support::native_fs::exists(path, code);
    if (existed) {
        const auto size = support::native_fs::file_size(path, code);
        if (code || size > 256U * 1024U * 1024U) {
            error = "workspace library catalog exceeds its size limit";
            return false;
        }
    }
    auto open_mode = support::sqlite::Database::OpenMode::read_only;
    if (mode == OpenMode::read_write_existing)
        open_mode = support::sqlite::Database::OpenMode::read_write_existing;
    else if (mode == OpenMode::read_write_create)
        open_mode = support::sqlite::Database::OpenMode::read_write_create;
    // SQLite's default synchronous=FULL: with a rollback journal, NORMAL
    // leaves a small chance of a corrupt catalog after a power loss, which
    // the owner's rule excludes (audit C1 12-13).
    if (!connection.open(path, open_mode,
            { static_cast<std::int64_t>(kMaximumTextBytes), 65536, 32 }, error)
        || !execute("PRAGMA foreign_keys=ON", error))
        return false;
    // A workspace library's catalog on a local file system commits in WAL
    // mode with synchronous=NORMAL, and no connection checkpoints the log
    // when it closes (owner 12-13): a commit needs no sync and cannot
    // corrupt the catalog; a power loss may undo the last commits. The log
    // (library.sqlite3-wal, -shm) stays beside the catalog and is
    // checkpointed past the auto-checkpoint size. A standard or mapped
    // library (read-only installs, shared directories) and a catalog on a
    // network or unknown file system (WAL's shared memory does not cross
    // machines) keep the rollback journal and synchronous=FULL; NORMAL with
    // a rollback journal could corrupt the catalog (audit C1 12-13). Opening
    // reads the mode only: a catalog switches after a validated commit
    // (prefer_write_ahead_log), so a refused catalog is left as it was.
    if (location.mapped || standard_library_name(location.name)
        || !local_file_system(location.directory))
        return true;
    connection.keep_log_on_close();
    write_ahead_log_allowed_ = mode != OpenMode::read_only;
    existed_ = existed;
    if (!write_ahead_log_allowed_)
        return true;
    std::string ignored;
    {
        Statement journal { *this, "PRAGMA journal_mode", ignored };
        if (journal && journal.step(ignored) == support::sqlite::Step::row) {
            const auto current = journal.text(0, ignored);
            write_ahead_log_ = current && *current == "wal";
        }
    }
    return !write_ahead_log_ || execute("PRAGMA synchronous=NORMAL", error);
}

void Database::prefer_write_ahead_log() noexcept
{
    // A new catalog keeps the rollback journal for its first commit:
    // switching at once cost more syncs than that commit saves (bf888:
    // +10 ms per new library).
    if (!write_ahead_log_allowed_ || !existed_ || write_ahead_log_)
        return;
    std::string ignored;
    std::optional<std::string> selected;
    {
        Statement journal { *this, "PRAGMA journal_mode=WAL", ignored };
        if (journal && journal.step(ignored) == support::sqlite::Step::row)
            selected = journal.text(0, ignored);
    }
    write_ahead_log_ = selected && *selected == "wal";
    if (write_ahead_log_)
        (void)execute("PRAGMA synchronous=NORMAL", ignored);
}

bool Database::execute(const char* sql, std::string& error)
{
    return connection.execute(sql, error);
}

bool Database::initialize_schema(std::string& error)
{
    for (const auto& [unused, sql] : kSchema) {
        (void)unused;
        if (!execute(sql, error))
            return false;
    }
    return true;
}

bool Database::validate_schema(std::string& error)
{
    Statement query { *this,
        "SELECT type, name, sql FROM sqlite_schema WHERE name NOT LIKE 'sqlite_%'", error };
    if (!query)
        return false;
    std::size_t count = 0U;
    support::sqlite::Step status;
    while ((status = query.step(error)) == support::sqlite::Step::row) {
        const auto type = query.text(0, error);
        const auto name = query.text(1, error);
        const auto sql = query.text(2, error);
        bool found = false;
        for (const auto& [expected_name, expected_sql] : kSchema) {
            if (name == expected_name && sql == expected_sql)
                found = true;
        }
        if (!found || type != "table" || ++count > kSchema.size()) {
            error = "workspace library catalog has an unsupported schema";
            return false;
        }
    }
    if (status != support::sqlite::Step::done || count != kSchema.size()) {
        if (error.empty())
            error = "workspace library catalog schema is incomplete";
        return false;
    }
    return true;
}

Statement::Statement(Database& database, const char* sql, std::string& error)
    : database_(database)
    , statement_(database.connection, sql, error)
{
}

support::sqlite::Step Statement::step(std::string& error)
{
    return statement_.step(error);
}

bool Statement::bind(const int index, const std::string_view value, std::string& error)
{
    if (value.size() > kMaximumTextBytes
        || value.find('\0') != std::string_view::npos) {
        error = "workspace catalog field is invalid or exceeds its size limit";
        return false;
    }
    return statement_.bind_text(index, value, error);
}

bool Statement::bind(const int index, const int value, std::string& error)
{
    return statement_.bind_integer(index, value, error);
}

bool Statement::bind_digest(
    const int index, const std::uint64_t value, std::string& error)
{
    // SQLite integers are signed 64-bit: the digest's bits are stored.
    return statement_.bind_integer(
        index, std::bit_cast<std::int64_t>(value), error);
}

std::optional<std::uint64_t> Statement::digest(
    const int index, std::string& error)
{
    const auto value = statement_.integer(index, error);
    if (!value) {
        error = "workspace library catalog digest is invalid";
        return std::nullopt;
    }
    return std::bit_cast<std::uint64_t>(*value);
}

bool Statement::finish(std::string& error)
{
    return statement_.finish(error);
}

bool Statement::reset(std::string& error)
{
    return statement_.reset(error);
}

std::optional<std::string> Statement::text(const int index, std::string& error)
{
    const auto view = statement_.text(index, error);
    if (!view || view->size() > kMaximumTextBytes
        || view->size() > 128U * 1024U * 1024U - database_.decoded_bytes) {
        error = "workspace library catalog contains invalid or excessive text";
        return std::nullopt;
    }
    database_.decoded_bytes += view->size();
    std::string value { *view };
    if (value.find('\0') != std::string::npos) {
        error = "workspace library catalog text contains a null byte";
        return std::nullopt;
    }
    return value;
}

std::optional<int> Statement::integer(const int index, std::string& error)
{
    const auto value = statement_.integer(index, error);
    if (!value || *value < std::numeric_limits<int>::min()
        || *value > std::numeric_limits<int>::max()) {
        error = "workspace library catalog integer is invalid";
        return std::nullopt;
    }
    return static_cast<int>(*value);
}

std::optional<library::UnitIndexEntry> read_unit(
    Statement& query, const int offset, std::string& error)
{
    library::UnitIndexEntry unit;
    std::array<std::string, 9> fields;
    for (int index = 0; index < 9; ++index) {
        auto field = query.text(offset + index, error);
        if (!field)
            return std::nullopt;
        fields[static_cast<std::size_t>(index)] = std::move(*field);
    }
    unit.language = std::move(fields[0]);
    unit.kind = std::move(fields[1]);
    unit.name = std::move(fields[2]);
    unit.primary_name = std::move(fields[3]);
    unit.architecture = std::move(fields[4]);
    unit.artifact = support::path_from_utf8(fields[5]);
    unit.checksum = std::move(fields[6]);
    unit.standard = std::move(fields[7]);
    unit.compatibility_profile = std::move(fields[8]);
    const auto name_form = query.integer(offset + 9, error);
    const auto primary_name_form = query.integer(offset + 10, error);
    if (!name_form || !primary_name_form || *name_form < 0 || *name_form > 2
        || *primary_name_form < 0 || *primary_name_form > 2) {
        error = "workspace catalog has an invalid VHDL identifier form";
        return std::nullopt;
    }
    unit.name_form = static_cast<library::VhdlIdentifierForm>(*name_form);
    unit.primary_name_form
        = static_cast<library::VhdlIdentifierForm>(*primary_name_form);
    return unit;
}

bool bind_unit(Statement& query, const int offset,
    const library::UnitIndexEntry& unit, std::string& error)
{
    const std::array<std::string, 9> fields { unit.language, unit.kind, unit.name,
        unit.primary_name, unit.architecture, support::path_to_utf8(unit.artifact),
        unit.checksum, unit.standard, unit.compatibility_profile };
    for (int index = 0; index < 9; ++index) {
        if (!query.bind(offset + index, fields[static_cast<std::size_t>(index)], error))
            return false;
    }
    const auto name_form = static_cast<int>(unit.name_form);
    const auto primary_name_form = static_cast<int>(unit.primary_name_form);
    if (name_form < 0 || name_form > 2 || primary_name_form < 0
        || primary_name_form > 2
        || !query.bind(offset + 9, name_form, error)
        || !query.bind(offset + 10, primary_name_form, error)) {
        if (error.empty())
            error = "workspace catalog unit has an invalid VHDL identifier form";
        return false;
    }
    return true;
}

} // namespace fsim::app::workspace::detail
