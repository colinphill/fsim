// SPDX-License-Identifier: Apache-2.0
#pragma once

// A linked design's HIR ids spelled so another link can find them (REPLAN
// R8b, the persisted lowered-body cache): an id is (its unit's logical key,
// its ordinal among the rows of its table that the unit owns, in id order).
//
// Ids themselves are not stable: the link appends each object's rows after
// the running totals of the objects before it and drops identical unit
// copies (compiled_design_linker.cpp link_compiled_designs), so one
// declaration has another id in a design that links other objects. A
// unit's rows keep their relative order through both, and an identical
// copy has the same rows in the same order, so the unit-relative ordinal is
// stable for as long as the unit's content is (the cache entry records which
// content: the library object the unit came from).

#include "fsim/semantic/model.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fsim::elaboration {

struct SpelledHirId {
    // The unit's index in HirIdSpelling::unit_keys().
    std::uint32_t unit { };
    std::uint32_t ordinal { };

    friend bool operator==(const SpelledHirId&, const SpelledHirId&) = default;
};

// The HIR tables an id may name.
enum class HirTable : std::uint8_t {
    declaration,
    type,
    expression,
    statement,
    // Design element instance statements (semantic::InstanceId) and scopes.
    instance,
    scope,
};

class HirIdSpelling {
public:
    explicit HirIdSpelling(const semantic::Model& model);

    /// A unit's logical key: library, kind, name and secondary name; equal
    /// keys in two links name the same source unit.
    [[nodiscard]] static std::string unit_key(const semantic::Unit& unit);

    [[nodiscard]] const std::vector<std::string>& unit_keys() const noexcept
    {
        return unit_keys_;
    }
    /// The unit with this logical key in this link.
    [[nodiscard]] std::optional<std::uint32_t> unit(std::string_view key) const;
    /// A unit's index in unit_keys(), when its key names it alone.
    [[nodiscard]] std::optional<std::uint32_t> spell(semantic::UnitId unit) const;
    /// A scope: its unit and its ordinal among the unit's scopes.
    [[nodiscard]] std::optional<SpelledHirId> spell(semantic::ScopeId scope) const;

    [[nodiscard]] std::optional<SpelledHirId> spell(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<SpelledHirId> spell(semantic::TypeId type) const;
    [[nodiscard]] std::optional<semantic::DeclarationId> declaration(
        SpelledHirId spelled) const;
    [[nodiscard]] std::optional<semantic::TypeId> type(SpelledHirId spelled) const;
    /// Any table's id by its index (expressions and statements: the call
    /// sites of debug frame maps).
    [[nodiscard]] std::optional<SpelledHirId> spell(
        HirTable table, std::uint32_t id) const;
    [[nodiscard]] std::optional<std::uint32_t> find(
        HirTable table, SpelledHirId spelled) const;

private:
    // One table's rows by unit: a row's unit and ordinal, and each unit's
    // rows in id order.
    struct Table {
        std::vector<SpelledHirId> rows;
        std::vector<std::vector<std::uint32_t>> by_unit;
    };
    template <typename Row>
    static Table index(const std::vector<Row>& rows,
        const std::vector<std::uint32_t>& scope_units, std::size_t units);
    static std::optional<SpelledHirId> spell(const Table& table, std::uint32_t id);
    static std::optional<std::uint32_t> find(
        const Table& table, SpelledHirId spelled);

    std::vector<std::string> unit_keys_;
    std::unordered_map<std::string, std::uint32_t> unit_by_key_;
    [[nodiscard]] const Table& table(HirTable which) const noexcept;

    Table declarations_;
    Table types_;
    Table expressions_;
    Table statements_;
    Table instances_;
    Table scopes_;
};

} // namespace fsim::elaboration
