// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace fsim::semantic::sv {

/// A folded value of a class parameter expression: an integer, a real, or
/// neither when the operand folds to no number.
struct ClassConstant {
    std::optional<std::int64_t> integer;
    std::optional<double> real;
};

/// The value of a unary or binary operator over folded operands (IEEE
/// 1800-2023 11.3, 11.4.3); a real operand makes the operation real
/// (11.3.1). None for an operator or operands this does not fold.
[[nodiscard]] std::optional<ClassConstant> class_constant_unary(
    std::string_view operation, const ClassConstant& operand);
[[nodiscard]] std::optional<ClassConstant> class_constant_binary(
    std::string_view operation, const ClassConstant& left,
    const ClassConstant& right);

/// The integral type a cast converts to.
struct ClassConstantCastTarget {
    unsigned width { };
    bool signed_value { };
};

/// The target of a cast to an integer atom type or to a width (`int'(42)`,
/// `byte'(8)`, `4'(9)`); none for any other expression.
[[nodiscard]] std::optional<ClassConstantCastTarget> class_constant_cast_target(
    const Expression& expression);

/// The operand's value converted to the target type (IEEE 1800-2023 6.24.1,
/// 8.25).
[[nodiscard]] std::optional<ClassConstant> class_constant_cast(
    const ClassConstantCastTarget& target, const ClassConstant& operand);

} // namespace fsim::semantic::sv
