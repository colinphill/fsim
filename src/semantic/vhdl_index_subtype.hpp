// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vhdl_range_rules.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"

#include <cstddef>
#include <functional>
#include <optional>

/// The index subtype of an array type (IEEE 1076-2008 5.3.2.1): the one
/// answer for constants, elaboration and generated code.
namespace fsim::semantic {

/// The bounds and direction of a range constraint whose bounds may be
/// expressions, as the caller evaluates them; none when it cannot.
using VhdlRangeEvaluator = std::function<std::optional<vhdl_range::ArrayRange>(
    const vhdl::RangeConstraint&)>;

/// The evaluator for constraints whose bounds are already known values.
[[nodiscard]] std::optional<vhdl_range::ArrayRange> vhdl_stored_range(
    const vhdl::RangeConstraint& range);

/// The index range of the result of a logical or shift operator that typing
/// resolved to the native function `callee`, null for a predefined operator
/// (IEEE 1076-2008 9.2.2, 9.2.4, and the package bodies of 16.7, 16.8.5). A
/// logical operator with a `scalar_operand` of the element type and an array:
/// the bodies of NUMERIC_STD convert and call STD_LOGIC_1164's function,
/// those of NUMERIC_BIT the predefined operator.
[[nodiscard]] vhdl_range::OperatorResultForm vhdl_operator_result_form(
    const VhdlNativeIntrinsic* callee, bool scalar_operand) noexcept;

/// The index subtype for index position `dimension` of the base type of the
/// array subtype `array`; without a position, that of a one-dimensional
/// array. None for any other type, or when a bound is not known.
[[nodiscard]] std::optional<vhdl_range::IndexSubtype> vhdl_array_index_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array,
    const VhdlRangeEvaluator& evaluate,
    std::optional<std::size_t> dimension = std::nullopt);

/// The subtype of the value an operator gives, its index range open: the
/// base type typing stored for the node (IEEE 1076-2008 9.2, 12.5). None for
/// a node that is no operator, that typing left undecided, or whose function
/// the design declares (`native` null), which gives its own result subtype.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_operator_value_subtype(
    const SpecializedHirUnit& unit, const vhdl::Expression& expression,
    const VhdlNativeIntrinsic* native);

} // namespace fsim::semantic
