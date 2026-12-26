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

semantic::vhdl::SubtypeIndication vhdl_without_index_ranges(
    const semantic::SpecializedHirUnit& unit, semantic::vhdl::SubtypeIndication subtype)
{
    if (subtype.type_mark.target.valid()) {
        subtype.type_mark.target = semantic::vhdl_root_type(unit, subtype.type_mark.target);
    }
    subtype.constraints.clear();
    subtype.unconstrained = true;
    subtype.executable_width.reset();
    return subtype;
}

bool vhdl_same_index_ranges(const semantic::vhdl::SubtypeIndication& left,
    const semantic::vhdl::SubtypeIndication& right)
{
    return !left.unconstrained && !right.unconstrained
        && std::ranges::equal(left.constraints, right.constraints,
            [](const semantic::vhdl::RangeConstraint& one,
                const semantic::vhdl::RangeConstraint& other) {
                return one.left && one.right && one.left == other.left
                    && one.right == other.right;
            });
}

// Whether the default of the generic `formal` names a constant whose index
// ranges are not, or not known to be, the generic's: its elements then lie in
// the constant's ranges and convert left to right (IEEE 1076-2019 9.3.6,
// 14.3.3.2).
static bool named_constant_range_differs(const semantic::SpecializedHirUnit& unit,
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
    // A constant without a declared range has its value's (5.3.2.2), and a
    // bound that is not known here may be any.
    return from && to && !to->unconstrained && !vhdl_same_index_ranges(*from, *to);
}

bool vhdl_default_needs_value(const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Declaration& formal, const bool names_object)
{
    if (named_constant_range_differs(unit, formal)) {
        return true;
    }
    if (names_object) {
        return false;
    }
    const auto initializer = unit.find_expression(*formal.initializer);
    return formal.subtype->unconstrained
        || vhdl_actual_calls_function(unit, *formal.initializer)
        || (initializer && initializer->vhdl != nullptr
            && initializer->vhdl->kind == semantic::vhdl::ExpressionKind::call);
}

} // namespace fsim::elaboration
