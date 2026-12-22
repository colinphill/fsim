// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_class_constant_arithmetic.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace fsim::semantic::sv {

std::optional<ClassConstant> class_constant_unary(
    const std::string_view operation, const ClassConstant& operand)
{
    if (operand.real) {
        if (operation == "+" || operation == "-") {
            return ClassConstant { std::nullopt,
                operation == "-" ? -*operand.real : *operand.real };
        }
        return std::nullopt;
    }
    if (!operand.integer) {
        return std::nullopt;
    }
    if (operation == "+") {
        return operand;
    }
    if (operation == "-") {
        return ClassConstant { -*operand.integer, std::nullopt };
    }
    if (operation == "~") {
        return ClassConstant { ~*operand.integer, std::nullopt };
    }
    return std::nullopt;
}

std::optional<ClassConstant> class_constant_binary(
    const std::string_view operation, const ClassConstant& left,
    const ClassConstant& right)
{
    ClassConstant result;
    if ((left.real || right.real) && (left.real || left.integer)
        && (right.real || right.integer)) {
        const auto lhs
            = left.real ? *left.real : static_cast<double>(*left.integer);
        const auto rhs
            = right.real ? *right.real : static_cast<double>(*right.integer);
        if (operation == "+") {
            result.real = lhs + rhs;
        } else if (operation == "-") {
            result.real = lhs - rhs;
        } else if (operation == "*") {
            result.real = lhs * rhs;
        } else if (operation == "/") {
            result.real = lhs / rhs;
        }
    } else if (left.integer && right.integer) {
        const auto lhs = *left.integer;
        const auto rhs = *right.integer;
        if (operation == "+") {
            result.integer = lhs + rhs;
        } else if (operation == "-") {
            result.integer = lhs - rhs;
        } else if (operation == "*") {
            result.integer = lhs * rhs;
        } else if (operation == "/" && rhs != 0) {
            result.integer = lhs / rhs;
        } else if (operation == "%" && rhs != 0) {
            result.integer = lhs % rhs;
        } else if (operation == "<<" && rhs >= 0 && rhs < 64) {
            result.integer = static_cast<std::int64_t>(
                static_cast<std::uint64_t>(lhs) << static_cast<unsigned>(rhs));
        } else if (operation == ">>" && rhs >= 0 && rhs < 64) {
            result.integer = lhs >> static_cast<unsigned>(rhs);
        }
    }
    return result.real || result.integer ? std::optional { result }
                                         : std::nullopt;
}

std::optional<ClassConstantCastTarget> class_constant_cast_target(
    const Expression& expression)
{
    if (expression.kind != ExpressionKind::call
        || expression.marker != support::ExpressionMarker::sv_cast
        || expression.operands.size() != 1U) {
        return std::nullopt;
    }
    if (expression.cast_target == support::SystemVerilogCastTarget::builtin) {
        using Builtin = support::SystemVerilogBuiltinType;
        switch (expression.cast_builtin) {
        case Builtin::byte:
            return ClassConstantCastTarget { 8U, true };
        case Builtin::shortint:
            return ClassConstantCastTarget { 16U, true };
        case Builtin::int_type:
        case Builtin::integer:
            return ClassConstantCastTarget { 32U, true };
        case Builtin::longint:
            return ClassConstantCastTarget { 64U, true };
        default:
            return std::nullopt;
        }
    }
    const std::string_view name { expression.marker_argument };
    if (expression.cast_target == support::SystemVerilogCastTarget::size
        && !name.empty() && name.size() <= 2U
        && std::ranges::all_of(name, [](const char character) {
               return character >= '0' && character <= '9';
           })) {
        const auto width
            = static_cast<unsigned>(std::stoul(std::string { name }));
        if (width > 0U && width <= 64U) {
            return ClassConstantCastTarget { width, false };
        }
    }
    return std::nullopt;
}

std::optional<ClassConstant> class_constant_cast(
    const ClassConstantCastTarget& target, const ClassConstant& operand)
{
    // A real operand converts by rounding to the nearest integer, ties away
    // from zero (6.12.2).
    auto integral = operand.integer;
    if (operand.real) {
        integral.reset();
        if (std::isfinite(*operand.real) && std::fabs(*operand.real) < 9.2e18) {
            integral = std::llround(*operand.real);
        }
    }
    if (!integral || (!target.signed_value && *integral < 0)) {
        return std::nullopt;
    }
    auto bits = static_cast<std::uint64_t>(*integral);
    if (target.width < 64U) {
        const auto mask = (std::uint64_t { 1 } << target.width) - 1U;
        bits &= mask;
        if (target.signed_value && (bits >> (target.width - 1U)) != 0U) {
            bits |= ~mask;
        }
    }
    return ClassConstant { static_cast<std::int64_t>(bits), std::nullopt };
}

} // namespace fsim::semantic::sv
