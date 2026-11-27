// SPDX-License-Identifier: Apache-2.0
//
// Compile-time analysis rules for physical types (IEEE 1076-2019 5.2.4.1,
// 4.7, 4.8).
// Each rule decides from the unit as analyzed and never from a generic's
// value, an actual or an unconstrained interface object's bounds; an
// undecidable case reports nothing, and elaboration keeps its own checks.
#include "vhdl_analysis_rules.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fsim::elaboration {

namespace {

namespace vh = semantic::vhdl;
using Issue = VhdlHirTypeValidationIssue;

/// Positions in the design's VHDL HIR of the items of the entity and the
/// architecture, in HIR order; every position when the lookup indexes are
/// stale (the callers still filter by scope).
struct UnitItems {
    std::vector<std::uint32_t> declarations;
    std::vector<std::uint32_t> types;
    std::vector<std::uint32_t> expressions;
    std::vector<std::uint32_t> statements;
    std::vector<std::uint32_t> processes;
    std::vector<std::uint32_t> instances;
};

UnitItems unit_items(const semantic::CompiledDesign& design,
    const vh::Unit& entity, const vh::Unit& architecture)
{
    const auto* entity_items = design.vhdl_unit_items(entity.id);
    const auto* architecture_items = design.vhdl_unit_items(architecture.id);
    UnitItems items;
    const auto select = [&](std::vector<std::uint32_t> UnitItems::*result,
                            const std::vector<std::uint32_t>
                                semantic::CompiledVhdlUnitItems::*member) {
        auto& positions = items.*result;
        if (entity.id == architecture.id) {
            positions = entity_items->*member;
        } else {
            std::ranges::merge(entity_items->*member,
                architecture_items->*member, std::back_inserter(positions));
        }
    };
    using Stored = semantic::CompiledVhdlUnitItems;
    select(&UnitItems::declarations, &Stored::declarations);
    select(&UnitItems::types, &Stored::types);
    select(&UnitItems::expressions, &Stored::expressions);
    select(&UnitItems::statements, &Stored::statements);
    select(&UnitItems::processes, &Stored::processes);
    select(&UnitItems::instances, &Stored::instances);
    return items;
}

/// Whether a scope belongs to the entity or the architecture.
bool owned_by_unit(const semantic::CompiledDesign& design,
    const semantic::ScopeId scope, const vh::Unit& entity,
    const vh::Unit& architecture)
{
    const auto* found = design.find_scope(scope);
    return found != nullptr
        && (found->unit == entity.id || found->unit == architecture.id);
}

// ---- physical types (5.2.4.1) --------------------------------------------

/// Whether a range bound of a physical type is of a real type (5.2.4.1:
/// each bound shall be a locally static expression of some integer type). A
/// real literal, or an expression the typing gave a real type, is decided
/// without evaluation.
bool real_bound(const semantic::SpecializedHirUnit& specialization,
    const std::optional<semantic::ExpressionId>& id)
{
    if (!id) {
        return false;
    }
    const auto bound = specialization.find_expression(*id);
    if (!bound || bound->vhdl == nullptr) {
        return false;
    }
    const auto& type = bound->vhdl->type;
    return bound->vhdl->kind == vh::ExpressionKind::real_literal
        || type.kind == vh::TypeIdentity::Kind::universal_real
        || (type.kind == vh::TypeIdentity::Kind::standard
            && type.standard == support::StandardDeclaration::real);
}

/// The units of one physical type declaration. At most one issue is reported
/// per type, as elaboration does.
void check_physical_type(const semantic::SpecializedHirUnit& specialization,
    const vh::TypeDefinition& type, std::vector<Issue>& issues)
{
    // A missing range or primary unit is a syntax error the parser reports
    // (5.2.4.1).
    if (!type.scalar_range || type.physical_units.empty()) {
        return;
    }
    if (real_bound(specialization, type.scalar_range->left_expression)
        || real_bound(specialization, type.scalar_range->right_expression)) {
        issues.push_back({ "FSIM-ELAB-VHPHYSICAL-011",
            "the range of a VHDL physical type must have integer bounds",
            type.scalar_range->source });
        return;
    }
    // Before VHDL-2019 a physical range stays within the implementation's
    // signed 32-bit primary-unit ticks, as INTEGER does (5.2.3.1, 5.2.4.1;
    // VHDL-2019 requires -(2**63) to (2**63)-1 for both). Without a VHDL-2019
    // unit in the design the range stays 32 bits: the design has one
    // INTEGER. A bound that is not locally static is FSIM-ELAB-VHRANGE-004.
    if (!specialization.design().vhdl_wide_integer()) {
        const auto static_bound = [&](const std::optional<std::int64_t> value,
                                      const std::optional<semantic::ExpressionId> id) {
            return value ? value
                : id     ? specialization.evaluate_integral_expression(*id)
                         : std::nullopt;
        };
        const auto fits = [](const std::optional<std::int64_t> bound) {
            return !bound
                || (*bound >= std::numeric_limits<std::int32_t>::min()
                    && *bound <= std::numeric_limits<std::int32_t>::max());
        };
        if (!fits(static_bound(type.scalar_range->left,
                type.scalar_range->left_expression))
            || !fits(static_bound(type.scalar_range->right,
                type.scalar_range->right_expression))) {
            issues.push_back({ "FSIM-ELAB-VHPHYSICAL-002",
                "a bounded physical range must fit signed 32-bit "
                "primary-unit ticks before VHDL-2019",
                type.scalar_range->source });
            return;
        }
    }
    // The units declared so far, with their value in primary units when the
    // literals that define them are all locally static integers.
    struct Earlier {
        support::SymbolId symbol;
        std::optional<std::int64_t> scale;
    };
    std::vector<Earlier> earlier;
    for (std::size_t index { }; index < type.physical_units.size(); ++index) {
        const auto& unit = type.physical_units[index];
        const auto symbol = support::vhdl_symbol(unit.name);
        if (index == 0U) {
            // primary_unit_declaration ::= identifier (5.2.4.1).
            if (unit.scale) {
                issues.push_back({ "FSIM-ELAB-VHPHYSICAL-003",
                    "the primary physical unit cannot have a "
                    "secondary-unit scale",
                    unit.source });
                return;
            }
            earlier.push_back({ symbol, 1 });
            continue;
        }
        const auto invalid = [&] {
            issues.push_back({ "FSIM-ELAB-VHPHYSICAL-004",
                "secondary unit '" + unit.name
                    + "' has an invalid, forward, or overflowing scale",
                unit.source });
        };
        std::optional<std::int64_t> scale;
        const auto literal_view = unit.scale
            ? specialization.find_expression(*unit.scale)
            : std::nullopt;
        // Only `[abstract_literal] unit_name` is decided; another form of
        // the right-hand side leaves this unit's value unknown.
        if (literal_view && literal_view->vhdl != nullptr
            && literal_view->vhdl->marker
                == support::ExpressionMarker::vhdl_physical
            && literal_view->vhdl->operands.size() == 1U) {
            const auto& literal = *literal_view->vhdl;
            const auto prior = std::ranges::find(earlier,
                support::vhdl_symbol(literal.marker_argument),
                &Earlier::symbol);
            // A secondary unit is defined in terms of a unit of this type
            // declared before it (5.2.4.1): any other unit name denotes a
            // unit of another type, a later unit, or nothing.
            if (prior == earlier.end()) {
                invalid();
                return;
            }
            const auto multiplier_view
                = specialization.find_expression(literal.operands.front());
            if (multiplier_view && multiplier_view->vhdl != nullptr) {
                // The abstract literal shall be an integer literal (5.2.4.1).
                if (multiplier_view->vhdl->kind
                    == vh::ExpressionKind::real_literal) {
                    invalid();
                    return;
                }
                const auto multiplier = specialization
                    .evaluate_integral_expression(literal.operands.front());
                if (multiplier) {
                    if (*multiplier <= 0
                        || (prior->scale
                            && *prior->scale
                                > std::numeric_limits<std::int64_t>::max()
                                    / *multiplier)) {
                        invalid();
                        return;
                    }
                    if (prior->scale) {
                        scale = *prior->scale * *multiplier;
                    }
                }
            }
        }
        earlier.push_back({ symbol, scale });
    }
}

void check_physical_types(const semantic::SpecializedHirUnit& specialization,
    const vh::Unit& entity, const vh::Unit& architecture,
    const UnitItems& items, std::vector<Issue>& issues)
{
    const auto& design = specialization.design();
    for (const auto position : items.types) {
        const auto& stored = design.vhdl_hir.types()[position];
        const auto effective = specialization.find_type(stored.id);
        if (!effective || effective->vhdl == nullptr
            || effective->vhdl->form != vh::TypeForm::physical) {
            continue;
        }
        const auto declaration
            = specialization.find_declaration(effective->vhdl->declaration);
        if (!declaration || declaration->vhdl == nullptr
            || !owned_by_unit(
                design, declaration->vhdl->scope, entity, architecture)) {
            continue;
        }
        check_physical_type(specialization, *effective->vhdl, issues);
    }
}

} // namespace

std::vector<VhdlHirTypeValidationIssue> check_vhdl_physical_name_rules(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture)
{
    std::vector<Issue> issues;
    const auto items
        = unit_items(specialization.design(), entity, architecture);
    check_physical_types(specialization, entity, architecture, items, issues);
    // Expanded names whose prefix denotes a construct or a function (8.3)
    // are typing's decision (FSIM-VHDL-NAME-010; gate BD2 K5).
    return issues;
}

} // namespace fsim::elaboration
