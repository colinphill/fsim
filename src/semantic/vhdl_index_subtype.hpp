// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vhdl_range_rules.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>

/// The index subtype and the element subtype of an array type (IEEE 1076-2008
/// 5.3.2.1): the one answer for constants, elaboration and generated code.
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

/// The form of the index range of the vector a function of a standard package
/// gives, an operator too, as the package's body declares it (16.7, 16.8.5;
/// STD_LOGIC_ARITH, _SIGNED, _UNSIGNED and _MISC): the arithmetic,
/// conversions and mappings. `operands` tells an operator's one array operand
/// from two, and a unary one. None for any other function.
enum class VhdlOperatorOperands : std::uint8_t { arrays, one_array, unary };
[[nodiscard]] std::optional<vhdl_range::OperatorResultForm> vhdl_function_result_form(
    const VhdlNativeIntrinsic& callee,
    VhdlOperatorOperands operands = VhdlOperatorOperands::arrays) noexcept;

/// The index subtype for index position `dimension` of the base type of the
/// array subtype `array`; without a position, that of a one-dimensional
/// array. None for any other type, or when a bound is not known.
[[nodiscard]] std::optional<vhdl_range::IndexSubtype> vhdl_array_index_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array,
    const VhdlRangeEvaluator& evaluate,
    std::optional<std::size_t> dimension = std::nullopt);

/// The array subtype `array` with its index range open, for a value of its type
/// with a range of its own (a slice, 8.5): the type mark of its chain that no
/// index constraint follows.
[[nodiscard]] vhdl::SubtypeIndication vhdl_open_array_subtype(
    const SpecializedHirUnit& unit, vhdl::SubtypeIndication array);

/// `member`, the declared subtype of an element (`step` empty) or of the
/// record element `step` (15.4.3) of `owner`'s type, with the constraints the
/// subtypes along `owner`'s chain give it (`t(open)(7 downto 0)`, IEEE
/// 1076-2008 5.3.2.2, 5.3.3), the outermost taking precedence.
[[nodiscard]] vhdl::SubtypeIndication vhdl_constrained_member_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& owner,
    vhdl::SubtypeIndication member, std::string_view step = { });

/// The subtype of an element of an array of subtype `array` (5.3.2.1), an
/// array type of STD.STANDARD too (16.3); none for any other type.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_array_element_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array);

/// Whether `callee`, null for a predefined operator, is declared by
/// NUMERIC_STD_UNSIGNED or NUMERIC_BIT_UNSIGNED: it converts its vectors to
/// UNSIGNED and calls NUMERIC_STD's or NUMERIC_BIT's operator (16.8.6).
[[nodiscard]] bool vhdl_unsigned_vector_callee(const VhdlNativeIntrinsic* callee) noexcept;

/// Whether `subtype` is an UNSIGNED or SIGNED of NUMERIC_STD or NUMERIC_BIT,
/// their unresolved forms too, or of STD_LOGIC_ARITH.
[[nodiscard]] bool vhdl_numeric_array(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& subtype);

/// The value domain of the elements of an array of subtype `array`, whose
/// packed layout may be recorded as plain bits; none for any other type.
[[nodiscard]] std::optional<vhdl::ValueDomain> vhdl_array_value_domain(
    const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
    const vhdl::SubtypeIndication& array);

/// The subtype of the value an operator or the predefined MINIMUM or MAXIMUM
/// gives, or a call of a function vhdl_function_result_form knows, its index range open: the base type typing
/// stored for the node (IEEE 1076-2008 9.2, 12.5). None for any other node,
/// one typing left undecided, or one whose function the design declares
/// (`native` null), which gives its own result subtype.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_operator_value_subtype(
    const SpecializedHirUnit& unit, const vhdl::Expression& expression,
    const VhdlNativeIntrinsic* native);

/// The subtype the type mark of the type conversion or qualified expression
/// `expression` denotes (IEEE 1076-2008 9.3.5, 9.3.6), before the value's
/// index range is known; none for any other node.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_marked_value_subtype(
    const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
    ExpressionId expression);

} // namespace fsim::semantic
