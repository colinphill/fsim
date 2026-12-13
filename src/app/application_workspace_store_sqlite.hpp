// SPDX-License-Identifier: Apache-2.0
#pragma once


#include "fsim/support/sqlite_database.hpp"
#include "application_workspace_store.hpp"
#include "fsim/library/artifact.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>


namespace fsim::app::workspace::detail {

class Database final {
public:
    enum class OpenMode {
        read_only,
        read_write_existing,
        read_write_create,
    };

    [[nodiscard]] bool open(const LibraryLocation&, OpenMode, std::string& error);
    [[nodiscard]] bool execute(const char*, std::string& error);
    [[nodiscard]] bool validate_schema(std::string& error);
    [[nodiscard]] bool initialize_schema(std::string& error);
    // After a committed write to a catalog that existed before this
    // connection: switches it to WAL for its next commits where the
    // catalog may use WAL (owner 12-13; never before the catalog was
    // validated, never for a new catalog's first commit). A refused or busy
    // switch leaves the rollback journal.
    void prefer_write_ahead_log() noexcept;
    support::sqlite::Database connection { "workspace library catalog" };
    std::size_t decoded_bytes { 0U };

private:
    bool write_ahead_log_allowed_ { false };
    bool existed_ { false };
    bool write_ahead_log_ { false };
};

class Statement final {
public:
    Statement(Database&, const char* sql, std::string& error);
    explicit operator bool() const { return static_cast<bool>(statement_); }
    [[nodiscard]] support::sqlite::Step step(std::string& error);
    [[nodiscard]] bool bind(int, std::string_view, std::string& error);
    [[nodiscard]] bool bind(int, int, std::string& error);
    [[nodiscard]] bool bind_digest(int, std::uint64_t, std::string& error);
    [[nodiscard]] bool finish(std::string& error);
    // Clears the bindings and rewinds, for the statement's next row.
    [[nodiscard]] bool reset(std::string& error);
    [[nodiscard]] std::optional<std::string> text(int, std::string& error);
    [[nodiscard]] std::optional<int> integer(int, std::string& error);
    [[nodiscard]] std::optional<std::uint64_t> digest(int, std::string& error);

private:
    Database& database_;
    support::sqlite::Statement statement_;
};

[[nodiscard]] std::optional<library::UnitIndexEntry> read_unit(
    Statement&, int offset, std::string& error);
[[nodiscard]] bool bind_unit(Statement&, int offset,
    const library::UnitIndexEntry&, std::string& error);

} // namespace fsim::app::workspace::detail
