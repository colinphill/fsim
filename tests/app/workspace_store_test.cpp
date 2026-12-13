// SPDX-License-Identifier: Apache-2.0
#include "../../src/app/application_workspace_store.hpp"

#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

namespace workspace = fsim::app::workspace;
namespace fs = std::filesystem;

class TemporaryWorkspace {
public:
    TemporaryWorkspace()
    {
        static std::atomic_uint64_t sequence { 0U };
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("fsim-workspace-store-"
            + std::to_string(stamp) + "-" + std::to_string(sequence++));
        fs::create_directories(root);
        // Resolved as the store resolves its root (Store::Store), so a
        // short (8.3) or linked temporary directory compares equal.
        root = fs::canonical(root);
    }

    ~TemporaryWorkspace()
    {
        std::error_code error;
        fs::recursive_directory_iterator iterator { root, error };
        const fs::recursive_directory_iterator end;
        while (!error && iterator != end) {
            if (!iterator->is_symlink())
                fs::permissions(iterator->path(), fs::perms::owner_all,
                    fs::perm_options::add, error);
            iterator.increment(error);
        }
        fs::remove_all(root, error);
    }

    fs::path root;
};

fsim::library::UnitIndexEntry unit(std::string name)
{
    fsim::library::UnitIndexEntry result;
    result.language = "systemverilog";
    result.kind = "module";
    result.name = std::move(name);
    result.artifact = "compiled-hir.bin";
    result.checksum = "checksum";
    result.standard = "1800-2023";
    return result;
}

workspace::ArtifactRecord artifact(workspace::LibraryTransaction& transaction,
    std::vector<std::string> sources, std::vector<workspace::OwnedUnit> units,
    const workspace::ArtifactKind kind = workspace::ArtifactKind::Hdl)
{
    std::string error;
    auto record = transaction.allocate_artifact(kind, error);
    assert(record && error.empty());
    record->sources = std::move(sources);
    record->units = std::move(units);
    record->fingerprint = record->id;
    // Until commit names it, a record is published to a hidden pending file
    // beside the catalog. Every artifact kind is one file.
    const auto path = transaction.artifact_path(*record);
    assert(!fs::exists(path) && path.parent_path() == transaction.catalog().location.directory);
    assert(fsim::support::path_to_utf8(path.filename()).starts_with(".pending-"));
    std::ofstream { path } << "payload";
    return std::move(*record);
}

void execute_sql(const fs::path& path, const char* sql)
{
    sqlite3* database = nullptr;
    assert(sqlite3_open_v2(fsim::support::path_to_utf8(path).c_str(), &database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK);
    assert(sqlite3_exec(database, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    assert(sqlite3_close(database) == SQLITE_OK);
}

std::string sql_literal(const std::string_view value)
{
    std::string result { "'" };
    for (const char character : value) {
        result += character;
        if (character == '\'')
            result += '\'';
    }
    result += '\'';
    return result;
}

std::string legacy_unit_identity(const fsim::library::UnitIndexEntry& unit)
{
    std::string result;
    for (const auto* field : { &unit.language, &unit.kind, &unit.name,
             &unit.primary_name, &unit.architecture }) {
        result += std::to_string(field->size()) + ":" + *field;
    }
    return result;
}

void write_v1_database(const fs::path& path,
    const workspace::LibraryLocation& location,
    const workspace::ArtifactRecord& record)
{
    assert(record.units.size() == 1U);
    const auto& owned = record.units.front();
    const auto& unit_entry = owned.unit;
    const std::string schema =
        "CREATE TABLE metadata(version INTEGER NOT NULL, library TEXT NOT NULL);"
        "CREATE TABLE artifacts(id TEXT PRIMARY KEY NOT NULL, kind INTEGER NOT NULL, "
        "path TEXT NOT NULL, fingerprint TEXT NOT NULL);"
        "CREATE TABLE sources(owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "source TEXT NOT NULL, PRIMARY KEY(owner, source));"
        "CREATE TABLE units(identity TEXT PRIMARY KEY NOT NULL, "
        "owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "language TEXT NOT NULL, kind TEXT NOT NULL, name TEXT NOT NULL, "
        "primary_name TEXT NOT NULL, architecture TEXT NOT NULL, artifact TEXT NOT NULL, "
        "checksum TEXT NOT NULL, standard TEXT NOT NULL, profile TEXT NOT NULL, source TEXT NOT NULL);"
        "CREATE TABLE dependencies(owner TEXT NOT NULL REFERENCES artifacts(id) ON DELETE CASCADE, "
        "ordinal INTEGER NOT NULL, library TEXT NOT NULL, language TEXT NOT NULL, kind TEXT NOT NULL, "
        "name TEXT NOT NULL, primary_name TEXT NOT NULL, architecture TEXT NOT NULL, "
        "artifact TEXT NOT NULL, checksum TEXT NOT NULL, standard TEXT NOT NULL, profile TEXT NOT NULL, "
        "fingerprint TEXT NOT NULL, PRIMARY KEY(owner, ordinal));";
    std::string inserts = "INSERT INTO metadata VALUES(1, "
        + sql_literal(location.name) + "); INSERT INTO artifacts VALUES("
        + sql_literal(record.id) + ", "
        + std::to_string(static_cast<int>(record.kind)) + ", "
        + sql_literal(fsim::support::path_to_utf8(record.path)) + ", "
        + sql_literal(record.fingerprint) + "); INSERT INTO sources VALUES("
        + sql_literal(record.id) + ", " + sql_literal(owned.source_key)
        + "); INSERT INTO units VALUES(" + sql_literal(legacy_unit_identity(unit_entry))
        + ", " + sql_literal(record.id) + ", "
        + sql_literal(unit_entry.language) + ", " + sql_literal(unit_entry.kind)
        + ", " + sql_literal(unit_entry.name) + ", "
        + sql_literal(unit_entry.primary_name) + ", "
        + sql_literal(unit_entry.architecture) + ", "
        + sql_literal(fsim::support::path_to_utf8(unit_entry.artifact)) + ", "
        + sql_literal(unit_entry.checksum) + ", "
        + sql_literal(unit_entry.standard) + ", "
        + sql_literal(unit_entry.compatibility_profile) + ", "
        + sql_literal(owned.source_key) + ");";
    const auto sql = schema + inserts;
    execute_sql(path, sql.c_str());
}

std::string encode_path(const fs::path& path)
{
    constexpr char digits[] = "0123456789abcdef";
    const auto utf8 = fsim::support::path_to_utf8(path);
    std::string encoded;
    encoded.reserve(utf8.size() * 2U);
    for (const char character : utf8) {
        const auto byte = static_cast<unsigned char>(character);
        encoded += digits[byte >> 4U];
        encoded += digits[byte & 0x0fU];
    }
    return encoded;
}

std::optional<fs::path> decode_path(const std::string_view encoded)
{
    if (encoded.empty() || encoded.size() % 2U != 0U)
        return std::nullopt;
    const auto value = [](const char digit) -> int {
        if (digit >= '0' && digit <= '9')
            return digit - '0';
        if (digit >= 'a' && digit <= 'f')
            return digit - 'a' + 10;
        if (digit >= 'A' && digit <= 'F')
            return digit - 'A' + 10;
        return -1;
    };
    std::string utf8;
    utf8.reserve(encoded.size() / 2U);
    for (std::size_t offset = 0U; offset < encoded.size(); offset += 2U) {
        const int high = value(encoded[offset]);
        const int low = value(encoded[offset + 1U]);
        if (high < 0 || low < 0)
            return std::nullopt;
        utf8 += static_cast<char>((high << 4) | low);
    }
    return fsim::support::path_from_utf8(utf8);
}

int leave_hot_journal(const fs::path& database_path)
{
    sqlite3* database = nullptr;
    const int opened = sqlite3_open_v2(
        fsim::support::native_fs::utf8_for_native_io(database_path).c_str(), &database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_NOFOLLOW, nullptr);
    if (opened != SQLITE_OK) {
        if (database)
            sqlite3_close(database);
        return 10;
    }
    const int updated = sqlite3_exec(database,
        "BEGIN IMMEDIATE; UPDATE metadata SET version=99 WHERE version=8",
        nullptr, nullptr, nullptr);
    if (updated != SQLITE_OK || sqlite3_changes(database) != 1
        || sqlite3_db_cacheflush(database) != SQLITE_OK) {
        sqlite3_exec(database, "ROLLBACK", nullptr, nullptr, nullptr);
        sqlite3_close(database);
        return 11;
    }
    // Exit without SQLite cleanup to model a writer process interrupted after
    // its rollback journal is durable and before COMMIT.
    std::_Exit(0);
}

#if defined(_WIN32)
std::wstring quote_windows_argument(const std::wstring_view argument)
{
    std::wstring result { L"\"" };
    std::size_t backslashes = 0U;
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'\"') {
            result.append(backslashes * 2U + 1U, L'\\');
            result += character;
        } else {
            result.append(backslashes, L'\\');
            result += character;
        }
        backslashes = 0U;
    }
    result.append(backslashes * 2U, L'\\');
    result += L'\"';
    return result;
}
#endif

fs::path current_executable([[maybe_unused]] const char* argument_zero)
{
#if defined(_WIN32)
    std::wstring path(32768U, L'\0');
    const auto size = GetModuleFileNameW(nullptr, path.data(),
        static_cast<DWORD>(path.size()));
    assert(size != 0U && size < path.size());
    path.resize(size);
    return fs::path { path };
#else
    return fs::absolute(fs::path { argument_zero });
#endif
}

bool launch_hot_journal_child(const fs::path& executable, const fs::path& database)
{
    const auto encoded = encode_path(database);
#if defined(_WIN32)
    std::wstring command = quote_windows_argument(executable.native());
    command += L" --leave-hot-journal ";
    for (const char character : encoded)
        command += static_cast<wchar_t>(character);
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');
    STARTUPINFOW startup { };
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process { };
    if (!CreateProcessW(executable.c_str(), mutable_command.data(), nullptr, nullptr,
            FALSE, 0, nullptr, nullptr, &startup, &process))
        return false;
    const auto waited = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1U;
    const bool completed = waited == WAIT_OBJECT_0
        && GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return completed && exit_code == 0U;
#else
    const auto child = fork();
    if (child < 0)
        return false;
    if (child == 0) {
        execl(executable.c_str(), executable.c_str(), "--leave-hot-journal",
            encoded.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

std::string read_bytes(const fs::path& path)
{
    std::ifstream input { path, std::ios::binary };
    assert(input);
    return { std::istreambuf_iterator<char> { input },
        std::istreambuf_iterator<char> { } };
}

// A source key as compile records it: the canonical identity of a source.
std::string source_key(const fs::path& root, const std::string_view name)
{
    std::string error;
    auto key = workspace::source_identity(root / name, error);
    assert(key && error.empty());
    return std::move(*key);
}

// The text values one column query of a catalog returns, in order.
std::vector<std::string> sql_texts(const fs::path& path, const char* sql)
{
    sqlite3* database = nullptr;
    assert(sqlite3_open_v2(fsim::support::path_to_utf8(path).c_str(), &database,
        SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK);
    sqlite3_stmt* statement = nullptr;
    assert(sqlite3_prepare_v2(database, sql, -1, &statement, nullptr) == SQLITE_OK);
    std::vector<std::string> result;
    while (sqlite3_step(statement) == SQLITE_ROW) {
        const auto* text = sqlite3_column_text(statement, 0);
        result.emplace_back(reinterpret_cast<const char*>(text),
            static_cast<std::size_t>(sqlite3_column_bytes(statement, 0)));
    }
    assert(sqlite3_finalize(statement) == SQLITE_OK);
    assert(sqlite3_close(database) == SQLITE_OK);
    return result;
}

void test_source_replacement_and_group_selection()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };
    const auto missing = store.read_library("work", error);
    assert(missing && missing->artifacts.empty());
    assert(!fs::exists(temporary.root / ".fsim"));
    auto transaction = store.begin_library("work", error);
    assert(transaction);
    auto grouped = artifact(*transaction, { key("a.sv"), key("b.sv") },
        { { unit("old_a"), key("a.sv") }, { unit("keep_b"), key("b.sv") } });
    const auto grouped_id = grouped.id;
    assert(transaction->commit(grouped, error));
    // An object holding several units (a SystemVerilog compilation unit with
    // shared `$unit` state) is named after its first source; it keeps its id.
    const auto grouped_path = transaction->artifact_path(grouped);
    assert(grouped_path.filename() == "a-unit.fsimobj" && fs::is_regular_file(grouped_path));
    transaction.reset();

    transaction = store.begin_library("work", error);
    auto first = artifact(*transaction, { key("a.sv") }, { { unit("new_a"), key("a.sv") } });
    auto second = artifact(*transaction, { key("a.sv") }, { { unit("new_a2"), key("a.sv") } });
    first.dependencies.push_back({ "support", unit("package"), "import-fingerprint" });
    assert(transaction->commit({ first, second }, error));
    transaction.reset();
    auto catalog = store.read_library("work", error);
    assert(catalog && catalog->artifacts.size() == 3U);
    const auto retained = std::ranges::find(catalog->artifacts, grouped_id,
        &workspace::ArtifactRecord::id);
    assert(retained != catalog->artifacts.end());
    assert(retained->sources == std::vector<std::string> { key("b.sv") });
    assert(retained->units.size() == 1U && retained->units.front().unit.name == "keep_b");
    assert(fs::is_regular_file(grouped_path) && retained->path == "a-unit.fsimobj");
    for (const auto* name : { "new_a.fsimobj", "new_a2.fsimobj" }) {
        assert(fs::is_regular_file(catalog->location.directory / name));
        assert(std::ranges::any_of(catalog->artifacts,
            [&](const auto& record) { return record.path == name; }));
    }
    // Nothing else is left beside the catalog: no pending files, no trees
    // (a WAL catalog keeps its log beside it, owner 12-13).
    for (const auto& entry : fs::directory_iterator { catalog->location.directory }) {
        const auto name = fsim::support::path_to_utf8(entry.path().filename());
        assert(name == "library.sqlite3" || name == "library.sqlite3-wal"
            || name == "library.sqlite3-shm" || name == ".writer-lock"
            || name.ends_with(".fsimobj"));
    }
    const auto imported = std::ranges::find(catalog->artifacts, first.id,
        &workspace::ArtifactRecord::id);
    assert(imported->dependencies.front().fingerprint == "import-fingerprint");

    transaction = store.begin_library("work", error);
    const std::vector<std::string> removed { key("a.sv") };
    assert(transaction->commit({ }, removed, error));
    transaction.reset();
    catalog = store.read_library("work", error);
    assert(catalog && catalog->artifacts.size() == 1U);
    assert(catalog->artifacts.front().id == grouped_id);
    assert(!fs::exists(catalog->location.directory / "new_a.fsimobj"));
    assert(!fs::exists(catalog->location.directory / "new_a2.fsimobj"));

    // A unit gets its own name; one that differs only in case from a kept
    // name gets a suffix; a recompiled unit replaces its file in place.
    transaction = store.begin_library("work", error);
    auto lower = artifact(*transaction, { key("lower.sv") }, { { unit("keep"), key("lower.sv") } });
    assert(transaction->commit(lower, error));
    assert(transaction->artifact_path(lower).filename() == "keep.fsimobj");
    transaction.reset();
    transaction = store.begin_library("work", error);
    auto upper = artifact(*transaction, { key("upper.sv") }, { { unit("KEEP"), key("upper.sv") } });
    assert(transaction->commit(upper, error));
    assert(transaction->artifact_path(upper).filename() == "KEEP~2.fsimobj");
    transaction.reset();
    transaction = store.begin_library("work", error);
    auto again = artifact(*transaction, { key("upper.sv") }, { { unit("KEEP"), key("upper.sv") } });
    assert(transaction->commit(again, error));
    assert(transaction->artifact_path(again).filename() == "KEEP~2.fsimobj");
    transaction.reset();
    catalog = store.read_library("work", error);
    assert(catalog && catalog->artifacts.size() == 3U);

    // The catalog lists artifacts in analysis order: a recompiled artifact
    // is the most recently analyzed one.
    const auto paths = [&] {
        std::vector<std::string> result;
        const auto listed = store.read_library("work", error);
        assert(listed);
        for (const auto& record : listed->artifacts)
            result.push_back(fsim::support::path_to_utf8(record.path));
        return result;
    };
    assert((paths() == std::vector<std::string> {
        "a-unit.fsimobj", "keep.fsimobj", "KEEP~2.fsimobj" }));
    transaction = store.begin_library("work", error);
    auto reanalyzed = artifact(*transaction, { key("lower.sv") }, { { unit("keep"), key("lower.sv") } });
    assert(transaction->commit(reanalyzed, error));
    transaction.reset();
    assert((paths() == std::vector<std::string> {
        "a-unit.fsimobj", "KEEP~2.fsimobj", "keep.fsimobj" }));
}

void test_vhdl_identifier_form_round_trip_and_v1_rejection()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };

    auto basic = unit("ctx");
    basic.language = "vhdl";
    basic.kind = "context";
    basic.standard = "2008";
    basic.compatibility_profile = "ieee-1076-standard:2008:fsim-v3";
    basic.name_form = fsim::library::VhdlIdentifierForm::basic;
    auto extended = basic;
    extended.name_form = fsim::library::VhdlIdentifierForm::extended;
    assert(workspace::unit_identity(basic) != workspace::unit_identity(extended));

    auto transaction = store.begin_library("work", error);
    assert(transaction && error.empty());
    auto pair = artifact(*transaction, { key("contexts.vhd") }, { });
    pair.units = { { basic, key("contexts.vhd") }, { extended, key("contexts.vhd") } };
    assert(transaction->commit(std::move(pair), error));
    transaction.reset();

    auto catalog = store.read_library("work", error);
    assert(catalog && error.empty() && catalog->artifacts.size() == 1U);
    const auto& stored_units = catalog->artifacts.front().units;
    assert(stored_units.size() == 2U);
    assert(std::ranges::any_of(stored_units, [&](const auto& owned) {
        return owned.unit.name_form == fsim::library::VhdlIdentifierForm::basic;
    }));
    assert(std::ranges::any_of(stored_units, [&](const auto& owned) {
        return owned.unit.name_form == fsim::library::VhdlIdentifierForm::extended;
    }));
    const auto database = catalog->location.directory / "library.sqlite3";
    execute_sql(database,
        "UPDATE units SET name_form=3 WHERE name='ctx' AND name_form=1");
    assert(!store.read_library("work", error));
    assert(error.find("invalid VHDL identifier form") != std::string::npos);

    TemporaryWorkspace legacy_temporary;
    workspace::Store legacy_store { legacy_temporary.root };
    const auto legacy_key = [&](const std::string_view name) {
        return source_key(legacy_temporary.root, name);
    };
    auto legacy_unit = extended;
    auto legacy_transaction = legacy_store.begin_library("work", error);
    assert(legacy_transaction && error.empty());
    auto original = artifact(*legacy_transaction, { legacy_key("legacy.vhd") },
        { { legacy_unit, legacy_key("legacy.vhd") } });
    const auto old_database
        = legacy_transaction->catalog().location.directory / "library.sqlite3";
    const auto old_location = legacy_transaction->catalog().location;
    assert(legacy_transaction->commit(original, error));
    legacy_transaction.reset();
    assert(fs::remove(old_database));
    write_v1_database(old_database, old_location, original);

    // A catalog written by an older fsim is not migrated.
    const auto file_bytes = [](const fs::path& path) {
        std::ifstream input { path, std::ios::binary };
        return std::string { std::istreambuf_iterator<char> { input }, { } };
    };
    const auto old_bytes = file_bytes(old_database);
    error.clear();
    assert(!legacy_store.read_library("work", error));
    assert(error.find("older fsim") != std::string::npos);
    error.clear();
    assert(!legacy_store.begin_library("work", error));
    assert(error.find("older fsim") != std::string::npos);
    assert(file_bytes(old_database) == old_bytes);
}

void test_collision_failure_and_sql_rollback()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };
    auto transaction = store.begin_library("work", error);
    auto original = artifact(*transaction, { key("original.sv") }, { { unit("top"), key("original.sv") } });
    assert(transaction->commit(original, error));
    transaction.reset();
    transaction = store.begin_library("work", error);
    auto collision = artifact(*transaction, { key("other.sv") }, { { unit("top"), key("other.sv") } });
    const auto failed_path = transaction->artifact_path(collision);
    assert(!transaction->commit(std::move(collision), error));
    assert(error.find("collision") != std::string::npos);
    transaction.reset();
    assert(!fs::exists(failed_path));
    auto catalog = store.read_library("work", error);
    assert(catalog && catalog->artifacts.size() == 1U && catalog->artifacts.front().id == original.id);

    transaction = store.begin_library("work", error);
    auto native = artifact(*transaction, { key("native.cpp") }, { }, workspace::ArtifactKind::SystemCObject);
    const auto native_path = transaction->artifact_path(native);
    // Duplicate IDs fail after the first INSERT, proving SQLite rolls back the
    // DELETE and partial replacement rather than publishing a partial catalog.
    assert(!transaction->commit({ native, native }, error));
    transaction.reset();
    assert(!fs::exists(native_path));
    catalog = store.read_library("work", error);
    assert(catalog && catalog->artifacts.size() == 1U && catalog->artifacts.front().id == original.id);
}

void test_native_invalidation_and_delete()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };
    auto transaction = store.begin_library("native", error);
    auto object = artifact(*transaction, { key("native.cpp") }, { }, workspace::ArtifactKind::SystemCObject);
    assert(transaction->commit(object, error));
    transaction.reset();
    transaction = store.begin_library("native", error);
    auto factory = unit("NativeFactory");
    factory.language = "systemc";
    auto plugin = artifact(*transaction, { key("native.cpp") }, { { factory, "" } },
        workspace::ArtifactKind::SystemCPlugin);
    assert(transaction->commit(plugin, error));
    transaction.reset();
    auto catalog = store.read_library("native", error);
    assert(catalog && catalog->artifacts.size() == 2U);
    transaction = store.begin_library("native", error);
    auto replacement = artifact(*transaction, { key("native.cpp") }, { }, workspace::ArtifactKind::SystemCObject);
    assert(transaction->commit(replacement, error));
    transaction.reset();
    catalog = store.read_library("native", error);
    assert(catalog && catalog->artifacts.size() == 1U);
    assert(catalog->artifacts.front().id == replacement.id);
    assert(!store.delete_artifact("native", "absent", error));
    assert(store.delete_artifact("native", replacement.id, error));
    catalog = store.read_library("native", error);
    assert(catalog && catalog->artifacts.empty());
    assert(store.delete_library("native", error));
    assert(!fs::exists(temporary.root / ".fsim/libraries/native"));
}

void test_mapping_and_corrupt_metadata()
{
    TemporaryWorkspace temporary;
    const auto external_root = temporary.root / "external";
    const auto consumer_root = temporary.root / "consumer";
    fs::create_directory(external_root);
    fs::create_directory(consumer_root);
    workspace::Store external { external_root };
    workspace::Store consumer { consumer_root };
    std::string error;
    const auto external_key = [&](const std::string_view name) {
        return source_key(external_root, name);
    };
    const auto key = [&](const std::string_view name) { return source_key(consumer_root, name); };
    auto transaction = external.begin_library("support", error);
    auto record = artifact(*transaction, { external_key("package.sv") }, { { unit("package"), external_key("package.sv") } });
    const auto location = transaction->catalog().location.directory;
    assert(transaction->commit(record, error));
    transaction.reset();
    assert(!consumer.map_library("wrong_name", location, error));
    assert(consumer.map_library("support", fs::relative(location, consumer_root), error));
    const auto mapped = consumer.read_library("support", error);
    assert(mapped && mapped->location.mapped && mapped->artifacts.size() == 1U);
    const auto locations = consumer.library_locations(error);
    assert(locations && locations->size() == 1U && locations->front().name == "support");
    assert(consumer.unmap_library("support", error));
    assert(fs::exists(location / "library.sqlite3"));
    assert(consumer.map_library("support", location, error));
    std::ofstream { location / "unrelated.txt" } << "keep me";
    assert(consumer.delete_library("support", error));
    assert(fs::exists(location / "unrelated.txt"));
    assert(!fs::exists(location / "library.sqlite3"));
    assert(consumer.library_locations(error)->empty());

    transaction = consumer.begin_library("work", error);
    record = artifact(*transaction, { key("top.sv") }, { { unit("top"), key("top.sv") } });
    const auto database = transaction->catalog().location.directory / "library.sqlite3";
    assert(transaction->commit(record, error));
    transaction.reset();
    execute_sql(database, "UPDATE metadata SET version=99");
    const auto modified = fs::last_write_time(database);
    assert(!consumer.read_library("work", error));
    assert(fs::last_write_time(database) == modified);
    execute_sql(database, "UPDATE metadata SET version=8; CREATE TABLE foreign_data(value TEXT)");
    assert(!consumer.read_library("work", error));
    assert(error.find("schema") != std::string::npos);
    execute_sql(database, "DROP TABLE foreign_data");
    execute_sql(database, "UPDATE metadata SET version=8; UPDATE artifacts SET path='../outside'");
    assert(!consumer.read_library("work", error));
    assert(error.find("unsafe") != std::string::npos);
    execute_sql(database, "UPDATE artifacts SET path='nested/top.fsimobj'");
    assert(!consumer.read_library("work", error));
    assert(error.find("unsafe") != std::string::npos);
    // A catalog of absolute source keys asks for the library to be
    // recompiled (no migration).
    execute_sql(database, "UPDATE metadata SET version=6");
    assert(!consumer.read_library("work", error));
    assert(error.find("older fsim") != std::string::npos
        && error.find("absolute source keys") != std::string::npos
        && error.find("recompile this library") != std::string::npos);
    // Catalogs without obsolete-unit records, binding digests, unit digests
    // or analysis order, and of the read-only tree layout, ask for
    // recompilation.
    for (const auto* older : { "UPDATE metadata SET version=7",
             "UPDATE metadata SET version=5",
             "UPDATE metadata SET version=4",
             "UPDATE metadata SET version=3",
             "UPDATE metadata SET version=2" }) {
        execute_sql(database, older);
        assert(!consumer.read_library("work", error));
        assert(error.find("older fsim") != std::string::npos
            && error.find("recompile this library") != std::string::npos);
    }
    assert(!consumer.delete_library("work", error));
}

void test_relative_source_keys_and_copied_library()
{
    TemporaryWorkspace temporary;
    const auto original_root = temporary.root / "original";
    fs::create_directories(original_root / "src");
    workspace::Store store { original_root };
    std::string error;
    auto transaction = store.begin_library("lib", error);
    assert(transaction && error.empty());
    const auto top = source_key(original_root, "src/top.sv");
    const auto record = artifact(*transaction, { top }, { { unit("top"), top } });
    const auto library = transaction->catalog().location.directory;
    assert(transaction->commit(record, error));
    transaction.reset();
    // The catalog stores each source key relative to the library's own
    // directory (.fsim/libraries/lib), and reads it back as the source's
    // canonical identity.
    const auto database = library / "library.sqlite3";
    const std::vector<std::string> stored { "../../../src/top.sv" };
    assert(sql_texts(database, "SELECT source FROM sources") == stored);
    assert(sql_texts(database, "SELECT source FROM units") == stored);
    auto catalog = store.read_library("lib", error);
    assert(catalog && catalog->artifacts.size() == 1U);
    assert(catalog->artifacts.front().sources == std::vector<std::string> { top });
    assert(catalog->artifacts.front().units.front().source_key == top);

    // A copy of the whole workspace keeps a valid library whose keys name
    // the copy's sources: recompiling a copied source replaces its object.
    const auto copy_root = temporary.root / "copy";
    fs::copy(original_root, copy_root, fs::copy_options::recursive);
    workspace::Store copy { copy_root };
    const auto copied_top = source_key(copy_root, "src/top.sv");
    catalog = copy.read_library("lib", error);
    assert(catalog && catalog->artifacts.size() == 1U);
    assert(catalog->artifacts.front().sources == std::vector<std::string> { copied_top });
    assert(catalog->artifacts.front().units.front().source_key == copied_top);
    transaction = copy.begin_library("lib", error);
    assert(transaction && error.empty());
    const auto replacement = artifact(*transaction, { copied_top },
        { { unit("top"), copied_top } });
    assert(transaction->commit(replacement, error));
    transaction.reset();
    catalog = copy.read_library("lib", error);
    assert(catalog && catalog->artifacts.size() == 1U
        && catalog->artifacts.front().id == replacement.id);
    catalog = store.read_library("lib", error);
    assert(catalog && catalog->artifacts.size() == 1U
        && catalog->artifacts.front().id == record.id);

    // The library directory alone, copied elsewhere and mapped, stays valid;
    // its keys resolve from its new directory.
    const auto shelf = temporary.root / "shelf" / "lib";
    fs::create_directories(shelf.parent_path());
    fs::copy(library, shelf, fs::copy_options::recursive);
    const auto consumer_root = temporary.root / "consumer";
    fs::create_directory(consumer_root);
    workspace::Store consumer { consumer_root };
    assert(consumer.map_library("lib", shelf, error));
    catalog = consumer.read_library("lib", error);
    assert(catalog && catalog->artifacts.size() == 1U
        && catalog->artifacts.front().id == record.id);
    const auto relocated = fsim::support::path_to_utf8(
        (fsim::support::path_from_utf8(source_key(shelf.parent_path(), "lib"))
            / "../../../src/top.sv").lexically_normal());
    assert(catalog->artifacts.front().sources == std::vector<std::string> { relocated });
}

void test_writer_recovers_hot_journal_without_changing_reader_mode(
    const fs::path& executable)
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };
    auto transaction = store.begin_library("work", error);
    assert(transaction && error.empty());
    auto original = artifact(*transaction, { key("top.sv") }, { { unit("top"), key("top.sv") } });
    const auto database = transaction->catalog().location.directory / "library.sqlite3";
    assert(transaction->commit(std::move(original), error));
    transaction.reset();

    const auto journal = database.parent_path() / "library.sqlite3-journal";
    assert(launch_hot_journal_child(executable, database));
    assert(fs::exists(journal));
    const auto database_before_reader = read_bytes(database);
    const auto journal_before_reader = read_bytes(journal);
    assert(!journal_before_reader.empty());

    // A plain read remains read-only: it reports the hot journal and leaves
    // both files byte-for-byte intact. Recovery belongs to the locked writer.
    const auto unreadable = store.read_library("work", error);
    assert(!unreadable && error.find("readonly") != std::string::npos);
    assert(read_bytes(database) == database_before_reader);
    assert(read_bytes(journal) == journal_before_reader);

    auto recovered_writer = store.begin_library("work", error);
    assert(recovered_writer && error.empty());
    assert(recovered_writer->catalog().artifacts.size() == 1U);
    recovered_writer.reset();
    assert(!fs::exists(journal));
    const auto recovered = store.read_library("work", error);
    assert(recovered && error.empty() && recovered->artifacts.size() == 1U);
}

void test_snapshot_replacement_and_workspace_boundary()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    const auto key = [&](const std::string_view name) { return source_key(temporary.root, name); };
    // A snapshot is one file; each elaboration publishes a hidden pending
    // file that commit renames over it.
    const auto snapshot_path = temporary.root / ".fsim/snapshots/default.fsimdesign";
    auto transaction = store.begin_snapshot("default", error);
    assert(transaction && !fs::exists(transaction->artifact_path()));
    const auto first_pending = transaction->artifact_path();
    assert(first_pending.parent_path() == snapshot_path.parent_path());
    assert(fs::path { first_pending }.filename().string().starts_with(".pending-"));
    std::ofstream { first_pending } << "first";
    assert(transaction->commit(error));
    transaction.reset();
    assert(!fs::exists(first_pending));
    auto snapshot = store.read_snapshot("default", error);
    assert(snapshot && snapshot->path == snapshot_path);
    transaction = store.begin_snapshot("default", error);
    const auto failed_path = transaction->artifact_path();
    std::ofstream { failed_path } << "failed";
    transaction.reset();
    assert(!fs::exists(failed_path));
    assert(read_bytes(snapshot_path) == "first");
    transaction = store.begin_snapshot("default", error);
    const auto second_path = transaction->artifact_path();
    assert(second_path != first_pending);
    std::ofstream { second_path } << "second";
    assert(transaction->commit(error));
    transaction.reset();
    assert(store.read_snapshot("default", error)->path == snapshot_path);
    assert(read_bytes(snapshot_path) == "second");
    auto library = store.begin_library("work", error);
    auto record = artifact(*library, { key("top.sv") }, { { unit("top"), key("top.sv") } });
    assert(library->commit(std::move(record), error));
    library.reset();
    assert(store.delete_library("work", error));
    assert(store.read_snapshot("default", error)->path == snapshot_path);
    assert(!store.begin_snapshot("../escape", error));
    assert(!store.begin_library("../escape", error));
    assert(!store.begin_library("CON", error));

    fs::create_directory(temporary.root / "nested");
    workspace::Store nested { temporary.root / "nested" };
    assert(!nested.read_snapshot("default", error));
    assert(nested.library_locations(error)->empty());
    // A directory where a snapshot file belongs is an older fsim's layout.
    fs::remove(temporary.root / ".fsim/snapshots/default.fsimdesign");
    fs::create_directory(temporary.root / ".fsim/snapshots/default");
    assert(!store.read_snapshot("default", error));
    assert(error.find("older fsim") != std::string::npos);
}

void test_serialized_writers_and_symlinks()
{
    TemporaryWorkspace temporary;
    workspace::Store store { temporary.root };
    std::string error;
    auto first = store.begin_library("work", error);
    assert(first);
    std::promise<void> started;
    auto ready = started.get_future();
    auto second = std::async(std::launch::async, [&] {
        started.set_value();
        std::string second_error;
        return store.begin_library("work", second_error);
    });
    ready.wait();
    assert(second.wait_for(std::chrono::milliseconds { 100 }) == std::future_status::timeout);
    first.reset();
    assert(second.wait_for(std::chrono::seconds { 5 }) == std::future_status::ready);
    assert(second.get());

    const auto outside = temporary.root / "outside";
    fs::create_directory(outside);
    const auto linked = temporary.root / ".fsim/libraries/linked";
    std::error_code code;
    fs::create_directory_symlink(outside, linked, code);
    if (!code) {
        auto transaction = store.begin_library("linked", error);
        assert(!transaction || !transaction->allocate_artifact(workspace::ArtifactKind::Hdl, error));
        transaction.reset();
        assert(fs::is_empty(outside));
    }

    // A link in the path given for the workspace is the caller's choice of
    // directory: the store resolves its root once, and its catalogs open
    // below the resolved root (gate BE NGF 161).
    const auto real_workspace = temporary.root / "real-workspace";
    fs::create_directory(real_workspace);
    const auto linked_workspace = temporary.root / "linked-workspace";
    code.clear();
    fs::create_directory_symlink(real_workspace, linked_workspace, code);
    if (!code) {
        workspace::Store via_link { linked_workspace };
        std::string link_error;
        auto transaction = via_link.begin_library("work", link_error);
        if (!transaction) {
            std::cerr << link_error << '\n';
        }
        assert(transaction);
        transaction.reset();
        assert(fs::exists(real_workspace / ".fsim"));
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::string_view { argv[1] } == "--leave-hot-journal") {
        const auto database = decode_path(argv[2]);
        return database ? leave_hot_journal(*database) : 12;
    }
    assert(argc == 1);
    test_source_replacement_and_group_selection();
    test_vhdl_identifier_form_round_trip_and_v1_rejection();
    test_collision_failure_and_sql_rollback();
    test_native_invalidation_and_delete();
    test_mapping_and_corrupt_metadata();
    test_relative_source_keys_and_copied_library();
    test_writer_recovers_hot_journal_without_changing_reader_mode(
        current_executable(argv[0]));
    test_snapshot_replacement_and_workspace_boundary();
    test_serialized_writers_and_symlinks();
}
