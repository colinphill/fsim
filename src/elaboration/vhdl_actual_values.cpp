// SPDX-License-Identifier: Apache-2.0
#include "vhdl_actual_values.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>

namespace fsim::elaboration {

bool vhdl_actual_calls_function(const semantic::SpecializedHirUnit& unit,
    const semantic::ExpressionId id)
{
    const auto expression = unit.find_expression(id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    const auto is_function = [&](const semantic::DeclarationId declaration_id) {
        const auto declaration
            = unit.find_declaration(declaration_id);
        return declaration && declaration->vhdl != nullptr
            && declaration->vhdl->callable
            && declaration->vhdl->callable->function;
    };
    if (source.resolved_declaration
        && is_function(*source.resolved_declaration)) {
        return true;
    }
    // A call bound to no declaration of the design calls a subprogram
    // of a library whose declarations the compiled design does not
    // keep, such as NUMERIC_STD's TO_UNSIGNED (IEEE 1076-2019 16.6). A
    // qualified expression (`STRING'(":U1")`, 9.3.5) is no call.
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker != support::ExpressionMarker::vhdl_qualified
        && source.referenced_name && !source.referenced_name->selected
        && source.referenced_name->overloads.empty()
        && !source.resolved_declaration) {
        return true;
    }
    // A call whose overload is chosen later still names functions
    // only.
    if (source.referenced_name
        && (source.referenced_name->selected
                ? is_function(*source.referenced_name->selected)
                : !source.referenced_name->overloads.empty()
                    && std::ranges::all_of(
                        source.referenced_name->overloads,
                        is_function))) {
        return true;
    }
    return std::ranges::any_of(source.operands,
               [&](const semantic::ExpressionId operand) {
                   return support::with_stack([&] { return vhdl_actual_calls_function(unit, operand); });
               })
        || std::ranges::any_of(source.associations,
            [&](const semantic::vhdl::AggregateAssociation& association) {
                return support::with_stack([&] { return vhdl_actual_calls_function(unit, association.value); });
            });
}

bool vhdl_named_constant_range_differs(const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Declaration& formal)
{
    const auto initializer = formal.initializer
        ? unit.find_expression(*formal.initializer) : std::nullopt;
    const auto named = initializer && initializer->vhdl != nullptr
        ? semantic::vhdl::whole_declaration_named(*initializer->vhdl)
        : std::nullopt;
    const auto constant = named ? unit.find_declaration(*named) : std::nullopt;
    if (!constant || constant->vhdl == nullptr || !constant->vhdl->subtype) {
        return false;
    }
    const auto from = semantic::vhdl_declared_subtype(unit, *constant->vhdl);
    const auto to = semantic::vhdl_declared_subtype(unit, formal);
    return from && to && !from->unconstrained && !to->unconstrained
        && !std::ranges::equal(from->constraints, to->constraints,
            [](const semantic::vhdl::RangeConstraint& left,
                const semantic::vhdl::RangeConstraint& right) {
                return left.left == right.left && left.right == right.right;
            });
}

} // namespace fsim::elaboration
