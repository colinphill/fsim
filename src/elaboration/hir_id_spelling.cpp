// SPDX-License-Identifier: Apache-2.0
#include "hir_id_spelling.hpp"

#include <limits>
#include <utility>

namespace fsim::elaboration {

namespace {

    constexpr auto kNoUnit = std::numeric_limits<std::uint32_t>::max();

} // namespace

std::string HirIdSpelling::unit_key(const semantic::Unit& unit)
{
    // Library names compare case-insensitively in VHDL and are stored as
    // written; the key is exact, as the link's unit identity is.
    std::string key = unit.library;
    key += '\x1f';
    key += std::to_string(static_cast<unsigned>(unit.kind));
    key += '\x1f';
    key += unit.name;
    key += '\x1f';
    key += unit.secondary_name;
    if (unit.udp_holder) {
        key += '\x1f';
        key += unit.udp_primitive;
    }
    return key;
}

template <typename Row>
HirIdSpelling::Table HirIdSpelling::index(const std::vector<Row>& rows,
    const std::vector<std::uint32_t>& scope_units, const std::size_t units)
{
    Table table;
    table.rows.resize(rows.size(), SpelledHirId { kNoUnit, 0U });
    table.by_unit.resize(units);
    for (std::size_t id { }; id < rows.size(); ++id) {
        const auto scope = rows[id].scope.value();
        if (scope >= scope_units.size() || scope_units[scope] == kNoUnit) {
            continue;
        }
        const auto unit = scope_units[scope];
        auto& owned = table.by_unit[unit];
        table.rows[id] = SpelledHirId { unit,
            static_cast<std::uint32_t>(owned.size()) };
        owned.push_back(static_cast<std::uint32_t>(id));
    }
    return table;
}

HirIdSpelling::HirIdSpelling(const semantic::Model& model)
{
    const auto& units = model.units();
    unit_keys_.reserve(units.size());
    for (const auto& unit : units) {
        auto key = unit_key(unit);
        const auto [found, inserted] = unit_by_key_.try_emplace(
            key, static_cast<std::uint32_t>(unit_keys_.size()));
        if (!inserted) {
            // Two rows with one key (a SystemVerilog unit and the external
            // record of it another object holds, or per-file compilation
            // units): the key names neither, so nothing is spelled by it.
            found->second = kNoUnit;
        }
        unit_keys_.push_back(std::move(key));
    }
    std::vector<std::uint32_t> scope_units;
    scope_units.reserve(model.scopes().size());
    for (const auto& scope : model.scopes()) {
        const auto unit = scope.unit.value();
        scope_units.push_back(unit < units.size()
                && unit_by_key_.at(unit_keys_[unit]) == unit
            ? unit
            : kNoUnit);
    }
    declarations_ = index(model.declarations(), scope_units, units.size());
    types_ = index(model.types(), scope_units, units.size());
    expressions_ = index(model.expression_identities(), scope_units, units.size());
    statements_ = index(model.statement_identities(), scope_units, units.size());
    scopes_.rows.resize(scope_units.size(), SpelledHirId { kNoUnit, 0U });
    scopes_.by_unit.resize(units.size());
    for (std::size_t id { }; id < scope_units.size(); ++id) {
        if (scope_units[id] == kNoUnit) {
            continue;
        }
        auto& owned = scopes_.by_unit[scope_units[id]];
        scopes_.rows[id] = SpelledHirId { scope_units[id],
            static_cast<std::uint32_t>(owned.size()) };
        owned.push_back(static_cast<std::uint32_t>(id));
    }
}

std::optional<std::uint32_t> HirIdSpelling::spell(const semantic::UnitId unit) const
{
    const auto index = unit.value();
    if (index >= unit_keys_.size() || unit_by_key_.at(unit_keys_[index]) != index) {
        return std::nullopt;
    }
    return index;
}

std::optional<SpelledHirId> HirIdSpelling::spell(const semantic::ScopeId scope) const
{
    return spell(scopes_, scope.value());
}

const HirIdSpelling::Table& HirIdSpelling::table(const HirTable which) const noexcept
{
    switch (which) {
    case HirTable::declaration:
        return declarations_;
    case HirTable::type:
        return types_;
    case HirTable::expression:
        return expressions_;
    case HirTable::statement:
        break;
    }
    return statements_;
}

std::optional<SpelledHirId> HirIdSpelling::spell(
    const HirTable which, const std::uint32_t id) const
{
    return spell(table(which), id);
}

std::optional<std::uint32_t> HirIdSpelling::find(
    const HirTable which, const SpelledHirId spelled) const
{
    return find(table(which), spelled);
}

std::optional<std::uint32_t> HirIdSpelling::unit(const std::string_view key) const
{
    const auto found = unit_by_key_.find(std::string { key });
    return found == unit_by_key_.end() || found->second == kNoUnit
        ? std::nullopt
        : std::optional { found->second };
}

std::optional<SpelledHirId> HirIdSpelling::spell(
    const Table& table, const std::uint32_t id)
{
    if (id >= table.rows.size() || table.rows[id].unit == kNoUnit) {
        return std::nullopt;
    }
    return table.rows[id];
}

std::optional<std::uint32_t> HirIdSpelling::find(
    const Table& table, const SpelledHirId spelled)
{
    if (spelled.unit >= table.by_unit.size()) {
        return std::nullopt;
    }
    const auto& owned = table.by_unit[spelled.unit];
    if (spelled.ordinal >= owned.size()) {
        return std::nullopt;
    }
    return owned[spelled.ordinal];
}

std::optional<SpelledHirId> HirIdSpelling::spell(
    const semantic::DeclarationId declaration) const
{
    return spell(declarations_, declaration.value());
}

std::optional<SpelledHirId> HirIdSpelling::spell(const semantic::TypeId type) const
{
    return spell(types_, type.value());
}

std::optional<semantic::DeclarationId> HirIdSpelling::declaration(
    const SpelledHirId spelled) const
{
    const auto id = find(declarations_, spelled);
    return id ? std::optional { semantic::DeclarationId::from_index(*id) } : std::nullopt;
}

std::optional<semantic::TypeId> HirIdSpelling::type(const SpelledHirId spelled) const
{
    const auto id = find(types_, spelled);
    return id ? std::optional { semantic::TypeId::from_index(*id) } : std::nullopt;
}

} // namespace fsim::elaboration
