// SPDX-License-Identifier: Apache-2.0
// What a VHDL array value takes from its index range (IEEE 1076-2019 9.3.6):
// converted to another range, its elements keep their order from left to
// right, so an evaluator that follows a constant to its initial value must
// place elements by the constant's own range. The range an aggregate itself
// gives is decided in semantic/vhdl_range_rules.hpp.
#pragma once

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>

namespace fsim::elaboration {

/// Whether an aggregate, or one in it, places elements by an index choice:
/// its value then depends on its index range. `type` is the aggregate's type,
/// from its `dimension`th index on; the choices of a record aggregate name
/// elements (9.3.3.2). Without a type every choice counts as an index.
[[nodiscard]] inline bool vhdl_places_by_index(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId id, const PackedTypeMetadata* const type,
    const std::size_t dimension = 0U)
{
    const auto source = specialization.find_expression(id);
    if (!source || source->vhdl == nullptr) {
        return false;
    }
    const auto* const array
        = type != nullptr && type->vhdl_array ? &*type->vhdl_array : nullptr;
    const bool record
        = type != nullptr && array == nullptr && !type->packed_members.empty();
    const bool last = array != nullptr && dimension + 1U >= array->dimensions.size();
    const auto* const part_type = array == nullptr ? nullptr
        : !last                                    ? type
        : array->element_types.empty()             ? nullptr
                                                   : &array->element_types.front();
    return std::ranges::any_of(source->vhdl->associations,
        [&](const semantic::vhdl::AggregateAssociation& part) {
            return (!record && !part.choices.empty()
                       && part.choice_marker
                           != support::ExpressionMarker::vhdl_others_choice)
                || (part.value.valid() && support::with_stack([&] {
                       return vhdl_places_by_index(specialization, part.value,
                           part_type, last ? 0U : dimension + 1U);
                   }));
        });
}

/// Whether two array types have the same index ranges, those of their
/// elements included.
[[nodiscard]] inline bool vhdl_same_index_ranges(
    const PackedTypeMetadata& left, const PackedTypeMetadata& right)
{
    if (!left.vhdl_array || !right.vhdl_array) {
        return !left.vhdl_array && !right.vhdl_array;
    }
    const auto same = [](const VhdlArrayDimensionMetadata& a,
                          const VhdlArrayDimensionMetadata& b) {
        return a.null == b.null && a.range.has_value() == b.range.has_value()
            && (!a.range
                || (a.range->left == b.range->left
                    && a.range->right == b.range->right));
    };
    return std::ranges::equal(left.vhdl_array->dimensions,
               right.vhdl_array->dimensions, same)
        && std::ranges::equal(left.vhdl_array->element_types,
            right.vhdl_array->element_types,
            [](const PackedTypeMetadata& a, const PackedTypeMetadata& b) {
                return support::with_stack(
                    [&] { return vhdl_same_index_ranges(a, b); });
            });
}

} // namespace fsim::elaboration
