// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"

#include "fsim/semantic/vhdl_native_identity.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>

namespace fsim::elaboration {
using namespace runtime::simir;
namespace {

    // The math and time routine a system function call names, by its typed
    // identity (support::SystemTf, resolved when the HIR is built).
    [[nodiscard]] std::optional<runtime::SystemVerilogMathFunction>
    systemverilog_math_function(const support::SystemTf routine) noexcept
    {
        using Function = runtime::SystemVerilogMathFunction;
        using Routine = support::SystemTf;
        switch (routine) {
        case Routine::rtoi: return Function::Rtoi;
        case Routine::itor: return Function::Itor;
        case Routine::bitstoreal: return Function::BitsToReal;
        case Routine::realtobits: return Function::RealToBits;
        case Routine::bitstoshortreal: return Function::BitsToShortReal;
        case Routine::shortrealtobits: return Function::ShortRealToBits;
        case Routine::ln: return Function::Ln;
        case Routine::log10: return Function::Log10;
        case Routine::exp: return Function::Exp;
        case Routine::sqrt: return Function::Sqrt;
        case Routine::pow: return Function::Pow;
        case Routine::floor: return Function::Floor;
        case Routine::ceil: return Function::Ceil;
        case Routine::sin: return Function::Sin;
        case Routine::cos: return Function::Cos;
        case Routine::tan: return Function::Tan;
        case Routine::asin: return Function::Asin;
        case Routine::acos: return Function::Acos;
        case Routine::atan: return Function::Atan;
        case Routine::atan2: return Function::Atan2;
        case Routine::hypot: return Function::Hypot;
        case Routine::sinh: return Function::Sinh;
        case Routine::cosh: return Function::Cosh;
        case Routine::tanh: return Function::Tanh;
        case Routine::asinh: return Function::Asinh;
        case Routine::acosh: return Function::Acosh;
        case Routine::atanh: return Function::Atanh;
        case Routine::time: return Function::Time;
        case Routine::stime: return Function::Stime;
        case Routine::realtime: return Function::Realtime;
        default: return std::nullopt;
        }
    }

    [[nodiscard]] bool binary_math_function(
        const runtime::SystemVerilogMathFunction function) noexcept
    {
        using Function = runtime::SystemVerilogMathFunction;
        return function == Function::Pow
            || function == Function::Atan2
            || function == Function::Hypot;
    }

    [[nodiscard]] bool time_math_function(
        const runtime::SystemVerilogMathFunction function) noexcept
    {
        using Function = runtime::SystemVerilogMathFunction;
        return function == Function::Time
            || function == Function::Stime
            || function == Function::Realtime;
    }

    [[nodiscard]] std::optional<std::uint64_t>
    systemverilog_time_scale_femtoseconds(
        const std::string_view spelling) noexcept
    {
        const auto unit_begin = spelling.find_first_not_of("0123456789");
        const auto magnitude_text = unit_begin == std::string_view::npos
            ? spelling
            : spelling.substr(0U, unit_begin);
        const auto unit = unit_begin == std::string_view::npos
            ? std::string_view { }
            : spelling.substr(unit_begin);
        std::uint64_t magnitude = 1U;
        if (!magnitude_text.empty()) {
            const auto [end, error] = std::from_chars(
                magnitude_text.data(),
                magnitude_text.data() + magnitude_text.size(), magnitude);
            if (error != std::errc { }
                || end != magnitude_text.data() + magnitude_text.size()) {
                return std::nullopt;
            }
        }
        const auto factor = unit == "s" ? 1'000'000'000'000'000ULL
            : unit == "ms"              ? 1'000'000'000'000ULL
            : unit == "us"              ? 1'000'000'000ULL
            : unit == "ns"              ? 1'000'000ULL
            : unit == "ps"              ? 1'000ULL
            : unit == "fs"              ? 1ULL
                                        : 0ULL;
        if (factor == 0U
            || magnitude
                > std::numeric_limits<std::uint64_t>::max() / factor) {
            return std::nullopt;
        }
        return magnitude * factor;
    }

} // namespace

std::uint64_t Lowerer::hir_time_unit_femtoseconds() const
{
    // A unit without a timescale counts in the project resolution, which
    // the maximum value names.
    const auto unit = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->design().find_unit(
              specialized_hir_unit_->unit())
        : std::nullopt;
    const auto* const context = unit && unit->systemverilog != nullptr
        ? &unit->systemverilog->compilation
        : nullptr;
    const auto scale = context
        ? systemverilog_unit_time_scale_femtoseconds(context->time_unit)
        : std::nullopt;
    return scale.value_or(std::numeric_limits<std::uint64_t>::max());
}

std::optional<std::uint64_t> systemverilog_unit_time_scale_femtoseconds(
    const std::string_view spelling) noexcept
{
    return systemverilog_time_scale_femtoseconds(spelling);
}

std::optional<runtime::SystemVerilogMathFunction>
Lowerer::hir_systemverilog_math_function(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr
        || expression->systemverilog->kind
            != semantic::sv::ExpressionKind::call) {
        return std::nullopt;
    }
    return systemverilog_math_function(expression->systemverilog->system_tf);
}

const semantic::sv::Unit* Lowerer::hir_time_scope_unit(
    const semantic::ScopeId scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    const auto& design = specialized_hir_unit_->design();
    const auto current = design.find_unit(specialized_hir_unit_->unit());
    const auto* const fallback
        = current ? current->systemverilog : nullptr;
    const auto& scopes = design.semantics.scopes();
    if (!scope.valid() || scope.value() >= scopes.size()) {
        return fallback;
    }
    // Code declared in a package or in $unit, such as a class method,
    // keeps that scope's time unit (IEEE 1800-2023 3.14.2.3).
    const auto owner = design.find_unit(scopes[scope.value()].unit);
    if (!owner || owner->systemverilog == nullptr) {
        return fallback;
    }
    // A $unit class without a timeunit or `timescale keeps the caller's.
    const auto& unit = *owner->systemverilog;
    return unit.kind == semantic::sv::UnitKind::package
            || (unit.kind == semantic::sv::UnitKind::compilation_unit
                && (!unit.compilation.time_unit.empty()
                    || !unit.compilation.time_precision.empty()))
        ? &unit
        : fallback;
}

std::optional<semantic::VhdlNativeName> Lowerer::hir_vhdl_math_real_function(
    const semantic::ExpressionId expression_id) const
{
    using Name = semantic::VhdlNativeName;
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->operands.empty()
        || expression->vhdl->operands.size() > 2U) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // The selected callee is the IEEE.MATH_REAL declaration (IEEE 1076-2019
    // 16.7 and the package of IEEE 1076.2): overload resolution has already
    // chosen it over any user homograph.
    const auto* const native = hir_vhdl_native_callee(expression_id);
    if (native == nullptr
        || native->package_id != semantic::VhdlNativePackage::ieee_math_real
        || native->kind != semantic::VhdlNativeKind::function) {
        return std::nullopt;
    }
    std::size_t arity_low { 1U };
    std::size_t arity_high { 1U };
    switch (native->name) {
    case Name::log:
    case Name::arctan:
        arity_high = 2U;
        break;
    case Name::realmax:
    case Name::realmin:
        arity_low = 2U;
        arity_high = 2U;
        break;
    case Name::ceil:
    case Name::floor:
    case Name::sqrt:
    case Name::exp:
    case Name::log2:
    case Name::log10:
    case Name::sin:
    case Name::cos:
    case Name::tan:
    case Name::arcsin:
    case Name::arccos:
    case Name::sinh:
    case Name::cosh:
    case Name::tanh:
    case Name::arcsinh:
    case Name::arccosh:
    case Name::arctanh:
    case Name::cbrt:
    case Name::sign:
    case Name::round:
    case Name::trunc:
        break;
    default:
        return std::nullopt;
    }
    if (source.operands.size() < arity_low
        || source.operands.size() > arity_high) {
        return std::nullopt;
    }
    return native->name;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_math_real_call(
    const semantic::ExpressionId expression_id)
{
    const auto name = hir_vhdl_math_real_function(expression_id);
    if (!name) {
        return std::nullopt;
    }
    using Function = runtime::SystemVerilogMathFunction;
    using ScalarKind = frontend::SystemVerilogScalarKind;
    using Name = semantic::VhdlNativeName;
    const auto& operands
        = specialized_hir_unit_->find_expression(expression_id)->vhdl->operands;
    std::vector<RegisterId> values;
    for (const auto operand : operands) {
        const auto value = lower_hir_expression(operand, 64U, ScalarKind::Real);
        if (!value) {
            return std::nullopt;
        }
        values.push_back(*value);
    }
    const auto math = [&](const Function function, const RegisterId first,
                          const std::optional<RegisterId> second
                          = std::nullopt) {
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            function, destination, first, second.value_or(0U), 64U,
            second ? 64U : 0U, ScalarKind::Real,
            second ? ScalarKind::Real : ScalarKind::None, false, false });
        return destination;
    };
    const auto binary = [&](const runtime::SystemVerilogScalarBinaryOperator
                                operation,
                            const RegisterId left, const RegisterId right,
                            const ScalarKind result = ScalarKind::Real) {
        const auto destination = allocate_register(
            result == ScalarKind::Real ? 64U : 1U,
            result == ScalarKind::Real ? frontend::ValueDomain::Bit2
                                       : frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            operation, destination, left, right, ScalarKind::Real,
            ScalarKind::Real, result });
        return destination;
    };
    const auto real = [&](const double value) {
        return load_constant(
            unsigned_value(std::bit_cast<std::uint64_t>(value), 64U),
            frontend::ValueDomain::Bit2);
    };
    using Operator = runtime::SystemVerilogScalarBinaryOperator;
    if (*name == Name::arctanh) {
        return math(Function::Atanh, values.front());
    }
    // ARCTAN(Y, X) is the angle of the point (X, Y).
    if (*name == Name::arctan && values.size() == 2U) {
        return math(Function::Atan2, values[0], values[1]);
    }
    // LOG(X, BASE) is LOG(X) / LOG(BASE).
    if (*name == Name::log && values.size() == 2U) {
        return binary(Operator::Divide, math(Function::Ln, values[0]),
            math(Function::Ln, values[1]));
    }
    // CBRT(X) is X ** (1/3), keeping the sign of X.
    if (*name == Name::cbrt) {
        const auto zero = real(0.0);
        const auto negative = binary(
            Operator::Less, values.front(), zero, ScalarKind::None);
        const auto negated = binary(Operator::Subtract, zero, values.front());
        const auto magnitude = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            magnitude, negative, negated, values.front() });
        const auto root = math(Function::Pow, magnitude, real(1.0 / 3.0));
        const auto negative_root = binary(Operator::Subtract, zero, root);
        const auto result = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            result, negative, negative_root, root });
        return result;
    }
    const auto select = [&](const RegisterId condition,
                            const RegisterId when_true,
                            const RegisterId when_false) {
        const auto result = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            result, condition, when_true, when_false });
        return result;
    };
    // REALMAX and REALMIN select the larger or smaller operand.
    if (*name == Name::realmax || *name == Name::realmin) {
        const auto less = binary(
            Operator::Less, values[0], values[1], ScalarKind::None);
        return *name == Name::realmax ? select(less, values[1], values[0])
                                  : select(less, values[0], values[1]);
    }
    // SIGN(X) is -1.0, 0.0 or 1.0.
    if (*name == Name::sign) {
        const auto zero = real(0.0);
        return select(
            binary(Operator::Less, values.front(), zero, ScalarKind::None),
            real(-1.0),
            select(binary(Operator::Greater, values.front(), zero,
                       ScalarKind::None),
                real(1.0), zero));
    }
    // ROUND(X) rounds halves away from zero; TRUNC(X) rounds toward zero.
    if (*name == Name::round || *name == Name::trunc) {
        const auto negative = binary(
            Operator::Less, values.front(), real(0.0), ScalarKind::None);
        const auto half = real(*name == Name::round ? 0.5 : 0.0);
        return select(negative,
            math(Function::Ceil,
                binary(Operator::Subtract, values.front(), half)),
            math(Function::Floor,
                binary(Operator::Add, values.front(), half)));
    }
    // LOG2(X) is LN(X) / LN(2), exact at the powers of two.
    if (*name == Name::log2) {
        const auto ratio = binary(Operator::Divide,
            math(Function::Ln, values.front()), real(std::log(2.0)));
        const auto nearest = math(
            Function::Floor, binary(Operator::Add, ratio, real(0.5)));
        const auto exact = binary(Operator::Equal,
            math(Function::Pow, real(2.0), nearest), values.front(),
            ScalarKind::None);
        const auto result = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            result, exact, nearest, ratio });
        return result;
    }
    // The remaining functions are one SystemVerilog math function of the
    // first operand.
    Function function {};
    switch (*name) {
    case Name::ceil: function = Function::Ceil; break;
    case Name::floor: function = Function::Floor; break;
    case Name::sqrt: function = Function::Sqrt; break;
    case Name::exp: function = Function::Exp; break;
    case Name::log: function = Function::Ln; break;
    case Name::log10: function = Function::Log10; break;
    case Name::sin: function = Function::Sin; break;
    case Name::cos: function = Function::Cos; break;
    case Name::tan: function = Function::Tan; break;
    case Name::arcsin: function = Function::Asin; break;
    case Name::arccos: function = Function::Acos; break;
    case Name::arctan: function = Function::Atan; break;
    case Name::sinh: function = Function::Sinh; break;
    case Name::cosh: function = Function::Cosh; break;
    case Name::tanh: function = Function::Tanh; break;
    case Name::arcsinh: function = Function::Asinh; break;
    case Name::arccosh: function = Function::Acosh; break;
    default: return std::nullopt;
    }
    return math(function, values.front());
}

std::optional<RegisterId> Lowerer::lower_hir_systemverilog_math_call(
    const semantic::ExpressionId expression_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto function = hir_systemverilog_math_function(expression_id);
    if (!expression || expression->systemverilog == nullptr || !function) {
        return std::nullopt;
    }
    const auto& call = *expression->systemverilog;
    const auto arity = time_math_function(*function)
        ? 0U
        : binary_math_function(*function) ? 2U
                                          : 1U;
    if (call.operands.size() != arity) {
        report(
            time_math_function(*function)
                ? "FSIM-ELAB-SVTIME-003"
                : "FSIM-ELAB-SVMATH-001",
            time_math_function(*function)
                ? call.text + " requires SystemVerilog and no arguments"
                : call.text + " requires " + std::to_string(arity)
                    + (arity == 1U
                            ? " numeric operand"
                            : " numeric operands"),
            hir_source_span(call.source));
        return std::nullopt;
    }
    if (time_math_function(*function)) {
        const auto* const time_unit_owner = hir_time_scope_unit(call.scope);
        const auto* const context = time_unit_owner != nullptr
            ? &time_unit_owner->compilation
            : nullptr;
        const auto time_unit = context == nullptr
            ? std::optional<std::uint64_t> { }
            : systemverilog_time_scale_femtoseconds(context->time_unit);
        const auto time_precision = context == nullptr
            ? std::optional<std::uint64_t> { }
            : systemverilog_time_scale_femtoseconds(
                  context->time_precision);
        const auto result_width
            = *function == runtime::SystemVerilogMathFunction::Stime
            ? 32U
            : 64U;
        const auto destination = allocate_register(
            result_width, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            .function = *function,
            .destination = destination,
            // A unit without a timescale runs at the project resolution,
            // which the runtime substitutes for zero.
            .time_unit_femtoseconds
            = time_unit.value_or(0U),
            .time_precision_femtoseconds
            = time_precision.value_or(0U),
        });
        return destination;
    }

    struct Operand {
        RegisterId id { };
        std::uint32_t width { };
        frontend::SystemVerilogScalarKind kind {
            frontend::SystemVerilogScalarKind::None
        };
        bool signed_value { };
    };
    const auto lower_operand = [&](const semantic::ExpressionId operand_id)
        -> std::optional<Operand> {
        auto kind = hir_systemverilog_scalar_kind(operand_id);
        // A real argument of $shortrealtobits converts to shortreal, as an
        // assignment would (IEEE 1800-2017 20.5, 6.12.1).
        if (*function == runtime::SystemVerilogMathFunction::ShortRealToBits
            && (kind == frontend::SystemVerilogScalarKind::Real
                || kind == frontend::SystemVerilogScalarKind::Realtime)) {
            kind = frontend::SystemVerilogScalarKind::ShortReal;
        }
        // Likewise a shortreal argument of $realtobits converts to real.
        if (*function == runtime::SystemVerilogMathFunction::RealToBits
            && kind == frontend::SystemVerilogScalarKind::ShortReal) {
            kind = frontend::SystemVerilogScalarKind::Real;
        }
        // The bit_val argument of $bitstoreal and $bitstoshortreal is
        // bit [63:0] and bit [31:0]; an integral argument converts to it.
        if (kind == frontend::SystemVerilogScalarKind::None
            && (*function == runtime::SystemVerilogMathFunction::BitsToReal
                || *function
                    == runtime::SystemVerilogMathFunction::BitsToShortReal)) {
            const auto width = *function
                    == runtime::SystemVerilogMathFunction::BitsToReal
                ? 64U
                : 32U;
            const auto lowered = lower_hir_expression(
                operand_id, width, kind);
            if (!lowered) {
                return std::nullopt;
            }
            return Operand { *lowered, width, kind, false };
        }
        const auto width = kind
                == frontend::SystemVerilogScalarKind::ShortReal
            ? std::optional<std::size_t> { 32U }
            : kind != frontend::SystemVerilogScalarKind::None
                && kind != frontend::SystemVerilogScalarKind::Chandle
            ? std::optional<std::size_t> { 64U }
            : hir_expression_width(operand_id, hir_process_scope_);
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()
            || kind == frontend::SystemVerilogScalarKind::Chandle) {
            report(
                "FSIM-ELAB-SVMATH-002",
                call.text
                    + " requires a statically sized packed integral, real, "
                      "shortreal, realtime, or time operand",
                hir_source_span(call.source));
            return std::nullopt;
        }
        // Converted to the argument's kind (a shortreal one to real for
        // $realtobits, 6.12.1).
        const auto lowered = lower_hir_scalar_converted_value(
            operand_id, *width, kind);
        if (!lowered) {
            return std::nullopt;
        }
        return Operand {
            *lowered,
            static_cast<std::uint32_t>(*width),
            kind,
            hir_expression_signed(operand_id),
        };
    };

    const auto first = lower_operand(call.operands.front());
    const auto second = arity == 2U
        ? lower_operand(call.operands[1])
        : std::optional<Operand> { };
    if (!first || (arity == 2U && !second)) {
        return std::nullopt;
    }

    using Function = runtime::SystemVerilogMathFunction;
    const bool first_real = frontend::is_real_scalar_kind(first->kind);
    const bool valid_profile = *function == Function::Rtoi
        ? first_real
        // $itor converts an integral value of any width (20.5).
        : *function == Function::Itor
        ? first->kind == frontend::SystemVerilogScalarKind::None
        : *function == Function::BitsToReal
        ? first->kind == frontend::SystemVerilogScalarKind::None
            && first->width == 64U
        : *function == Function::RealToBits
        ? first->kind == frontend::SystemVerilogScalarKind::Real
            || first->kind == frontend::SystemVerilogScalarKind::Realtime
        : *function == Function::BitsToShortReal
        ? first->kind == frontend::SystemVerilogScalarKind::None
            && first->width == 32U
        : *function == Function::ShortRealToBits
        ? first->kind == frontend::SystemVerilogScalarKind::ShortReal
        : true;
    if (!valid_profile) {
        report(
            "FSIM-ELAB-SVMATH-002",
            call.text
                + " operand type does not match its IEEE 1800 scalar profile",
            hir_source_span(call.source));
        return std::nullopt;
    }

    const auto result_width = *function == Function::Rtoi
            || *function == Function::BitsToShortReal
            || *function == Function::ShortRealToBits
        ? 32U
        : 64U;
    const auto destination = allocate_register(
        result_width, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogMath {
        *function,
        destination,
        first->id,
        second ? second->id : 0U,
        first->width,
        second ? second->width : 0U,
        first->kind,
        second ? second->kind
               : frontend::SystemVerilogScalarKind::None,
        first->signed_value,
        second ? second->signed_value : false,
    });
    return destination;
}

RegisterId Lowerer::convert_hir_integral_to_real(const RegisterId value,
    const bool signed_value, const frontend::SystemVerilogScalarKind target)
{
    auto source = value;
    if (register_domain(value) != frontend::ValueDomain::Bit2) {
        source = allocate_register(
            register_width(value), frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConvertToTwoState { source, value });
    }
    const auto real = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogMath {
        runtime::SystemVerilogMathFunction::Itor,
        real,
        source,
        0U,
        static_cast<std::uint32_t>(register_width(source)),
        0U,
        frontend::SystemVerilogScalarKind::None,
        frontend::SystemVerilogScalarKind::None,
        signed_value,
        false,
    });
    if (target != frontend::SystemVerilogScalarKind::ShortReal) {
        return real;
    }
    const auto narrowed = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogScalarBinary {
        runtime::SystemVerilogScalarBinaryOperator::Convert,
        narrowed,
        real,
        real,
        frontend::SystemVerilogScalarKind::Real,
        frontend::SystemVerilogScalarKind::Real,
        frontend::SystemVerilogScalarKind::ShortReal,
    });
    return narrowed;
}

RegisterId Lowerer::convert_hir_real_to_integral(const RegisterId value,
    const frontend::SystemVerilogScalarKind source, const std::size_t width)
{
    using ScalarKind = frontend::SystemVerilogScalarKind;
    using Operator = runtime::SystemVerilogScalarBinaryOperator;
    const auto convert64 = [&](const RegisterId real, const ScalarKind kind) {
        const auto integral
            = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            Operator::Convert, integral, real, real, kind, kind,
            ScalarKind::None });
        return integral;
    };
    if (width <= 64U) {
        const auto integral = convert64(value, source);
        return width == 64U ? integral : resize_register(integral, width, true);
    }
    // A target wider than 64 bits takes the whole rounded value (IEEE
    // 1800-2017 6.12.2). Below 2**63 in magnitude the 64-bit conversion is
    // exact and sign-extends; beyond it a double is an exact integer that
    // splits into a high part (floor(r / 2**64)) and a low 64-bit word.
    auto real = value;
    if (source != ScalarKind::Real && source != ScalarKind::Realtime) {
        real = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            Operator::Convert, real, value, value, source, source,
            ScalarKind::Real });
    }
    const auto real_constant = [&](const double number) {
        return load_constant(
            unsigned_value(std::bit_cast<std::uint64_t>(number), 64U),
            frontend::ValueDomain::Bit2);
    };
    const auto real_binary = [&](const Operator operation,
                                 const RegisterId left, const RegisterId right,
                                 const ScalarKind result) {
        const auto destination = allocate_register(
            result == ScalarKind::None ? 1U : 64U,
            frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            operation, destination, left, right, ScalarKind::Real,
            ScalarKind::Real, result });
        return destination;
    };
    const auto result = allocate_register(width, frontend::ValueDomain::Bit2);
    const auto narrow = resize_register(
        convert64(real, ScalarKind::Real), width, true);
    const auto above = real_binary(Operator::GreaterEqual, real,
        real_constant(9223372036854775808.0), ScalarKind::None);
    const auto below = real_binary(Operator::LessEqual, real,
        real_constant(-9223372036854775808.0), ScalarKind::None);
    const auto wide = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        Binary { BinaryOperator::bit_or, wide, above, below });
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch { wide, 0U, 0U });
    process_.operations.emplace_back(CopyRegister { result, narrow });
    const auto skip = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Jump { 0U });
    const auto split = static_cast<InstructionIndex>(
        process_.operations.size());
    const auto two64 = real_constant(18446744073709551616.0);
    const auto quotient
        = real_binary(Operator::Divide, real, two64, ScalarKind::Real);
    const auto high_real = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogMath {
        .function = runtime::SystemVerilogMathFunction::Floor,
        .destination = high_real,
        .first = quotient,
        .first_width = 64U,
        .first_kind = ScalarKind::Real,
    });
    const auto high_scaled
        = real_binary(Operator::Multiply, high_real, two64, ScalarKind::Real);
    const auto low_real = real_binary(
        Operator::Subtract, real, high_scaled, ScalarKind::Real);
    const auto low = convert64(low_real, ScalarKind::Real);
    const auto high = convert_hir_real_to_integral(
        high_real, ScalarKind::Real, width - 64U);
    const auto joined = allocate_register(width, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Concatenate {
        joined, { high, low }, static_cast<std::uint32_t>(width) });
    process_.operations.emplace_back(CopyRegister { result, joined });
    process_.operations[branch] = Branch { wide, split,
        static_cast<InstructionIndex>(branch + 1U) };
    process_.operations[skip]
        = Jump { static_cast<InstructionIndex>(process_.operations.size()) };
    return result;
}

std::optional<RegisterId> Lowerer::lower_hir_scalar_converted_value(
    const semantic::ExpressionId value, const std::size_t width,
    const frontend::SystemVerilogScalarKind target)
{
    const auto source = hir_systemverilog_scalar_kind(value);
    const bool real_target = frontend::is_real_scalar_kind(target);
    // An integral value, a time one included (6.11.1), converts to real.
    if (real_target && (source == frontend::SystemVerilogScalarKind::None
            || source == frontend::SystemVerilogScalarKind::Time)) {
        const auto lowered = lower_hir_expression(value,
            hir_expression_width(value, hir_process_scope_).value_or(32U));
        return lowered
            ? std::optional { convert_hir_integral_to_real(
                  *lowered, hir_expression_signed(value), target) }
            : std::nullopt;
    }
    if (!real_target && frontend::is_real_scalar_kind(source)) {
        const auto lowered = lower_hir_expression(value,
            source == frontend::SystemVerilogScalarKind::ShortReal ? 32U : 64U,
            source);
        if (!lowered) {
            return std::nullopt;
        }
        return convert_hir_real_to_integral(*lowered, source, width);
    }
    // shortreal to real or real to shortreal (6.12.1); real and realtime
    // share one representation (6.12).
    using Kind = frontend::SystemVerilogScalarKind;
    if (real_target && (source == Kind::ShortReal) != (target == Kind::ShortReal)
        && frontend::is_real_scalar_kind(source)) {
        const auto lowered = lower_hir_expression(
            value, source == Kind::ShortReal ? 32U : 64U, source);
        if (!lowered) {
            return std::nullopt;
        }
        const auto converted = allocate_register(
            target == Kind::ShortReal ? 32U : 64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            runtime::SystemVerilogScalarBinaryOperator::Convert, converted,
            *lowered, *lowered, source, source, target });
        return converted;
    }
    return lower_hir_expression(value, width, target);
}


std::optional<bool> Lowerer::lower_hir_vhdl_math_real_uniform(
    const semantic::StatementId statement_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto statement = specialized_hir_unit_->find_statement(statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return std::nullopt;
    }
    if (statement->vhdl->procedure_arguments.size() != 3U) {
        return std::nullopt;
    }
    // Only the IEEE.MATH_REAL procedure UNIFORM the call resolved to; a user
    // procedure of that name is lowered as written.
    // The callee is the one analysis stored: the resolved procedure, else
    // the name's selection or its only (overloaded) candidates.
    const auto is_uniform = [&](const semantic::DeclarationId id) {
        const auto callee = specialized_hir_unit_->find_declaration(id);
        return callee && callee->vhdl != nullptr
            && semantic::vhdl_native_is(*callee->vhdl,
                semantic::VhdlNativePackage::ieee_math_real,
                semantic::VhdlNativeName::uniform);
    };
    const auto& call = *statement->vhdl;
    const bool uniform = call.resolved_procedure
        ? is_uniform(*call.resolved_procedure)
        : call.procedure.selected
        ? is_uniform(*call.procedure.selected)
        : !call.procedure.overloads.empty()
            && std::ranges::all_of(call.procedure.overloads, is_uniform);
    if (!uniform) {
        return std::nullopt;
    }
    const auto& arguments = statement->vhdl->procedure_arguments;
    if (std::ranges::any_of(arguments, [](const auto& argument) {
            return argument.formal.has_value();
        })) {
        return std::nullopt;
    }
    // SEED1, SEED2 : inout POSITIVE; X : out REAL. A whole local variable
    // named directly is used in its register; any other actual (an element
    // or field of a variable, of an object an access value designates:
    // UVVM's `node.seeds(0)`) is read here and written back after (IEEE
    // 1076-2008 4.2.2.1 copy-in/copy-out), never through its root's
    // register (the access value).
    std::array<RegisterId, 3U> targets { };
    std::array<std::size_t, 3U> widths { };
    std::array<bool, 3U> copied_out { };
    for (std::size_t index { }; index < arguments.size(); ++index) {
        const auto actual = arguments[index].actual;
        const auto declaration = hir_referenced_declaration(actual);
        const auto binding = declaration
            ? hir_runtime_binding(*declaration, hir_process_scope_, true)
            : std::nullopt;
        if (binding && binding->local && binding->width != 0U
            && binding->width <= 64U
            && (index != 2U || binding->width == 64U)) {
            targets[index] = *binding->local;
            widths[index] = binding->width;
            continue;
        }
        const auto width = hir_expression_width(actual, hir_process_scope_);
        if (!width || *width == 0U || *width > 64U
            || (index == 2U && *width != 64U)) {
            return std::nullopt;
        }
        if (index == 2U) {
            // X is mode out: its value is not read.
            targets[index] = allocate_register(64U, frontend::ValueDomain::Bit2);
        } else {
            const auto value = lower_hir_expression(actual, *width);
            if (!value) {
                return std::nullopt;
            }
            // The generator updates its registers in place: a copy, never a
            // register lower_hir_expression may share.
            targets[index] = allocate_register(*width,
                register_domains_[*value]);
            process_.operations.emplace_back(CopyRegister {
                targets[index], *value });
        }
        widths[index] = *width;
        copied_out[index] = true;
    }
    const auto constant = [&](const std::uint64_t value) {
        return load_constant(unsigned_value(value, 64U),
            frontend::ValueDomain::Integer);
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs) {
        const auto destination
            = allocate_register(64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    // `value + modulus` when `value < bound`.
    const auto wrap = [&](const RegisterId value, const std::uint64_t bound,
                          const std::uint64_t modulus) {
        const auto below = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary { BinaryOperator::less_signed,
            below, value, constant(bound) });
        return binary(BinaryOperator::add_signed, value,
            binary(BinaryOperator::multiply_signed,
                resize_register(below, 64U, false), constant(modulus)));
    };
    // L'Ecuyer's combined generator, as IEEE 1076.2 defines it.
    const auto step = [&](const RegisterId seed, const std::uint64_t q,
                          const std::uint64_t a, const std::uint64_t r,
                          const std::uint64_t m) {
        const auto k = binary(BinaryOperator::divide_signed, seed,
            constant(q));
        const auto product = binary(BinaryOperator::multiply_signed,
            constant(a),
            binary(BinaryOperator::subtract_signed, seed,
                binary(BinaryOperator::multiply_signed, k, constant(q))));
        return wrap(binary(BinaryOperator::subtract_signed, product,
                        binary(BinaryOperator::multiply_signed, k,
                            constant(r))),
            0U, m);
    };
    const auto seed1 = step(resize_register(targets[0], 64U, true), 53668U,
        40014U, 12211U, 2147483563U);
    const auto seed2 = step(resize_register(targets[1], 64U, true), 52774U,
        40692U, 3791U, 2147483399U);
    const auto z = wrap(
        binary(BinaryOperator::subtract_signed, seed1, seed2), 1U,
        2147483562U);
    process_.operations.emplace_back(CopyRegister { targets[0],
        resize_register(seed1, widths[0], true) });
    process_.operations.emplace_back(CopyRegister { targets[1],
        resize_register(seed2, widths[1], true) });
    const auto real = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogMath {
        .function = runtime::SystemVerilogMathFunction::Itor,
        .destination = real,
        .first = z,
        .first_width = 64U,
        .first_signed = true,
    });
    const auto scale = load_constant(
        unsigned_value(std::bit_cast<std::uint64_t>(4.656613e-10), 64U),
        frontend::ValueDomain::Bit2);
    using ScalarKind = frontend::SystemVerilogScalarKind;
    process_.operations.emplace_back(SystemVerilogScalarBinary {
        runtime::SystemVerilogScalarBinaryOperator::Multiply, targets[2],
        real, scale, ScalarKind::Real, ScalarKind::Real, ScalarKind::Real });
    for (std::size_t index { }; index < arguments.size(); ++index) {
        if (!copied_out[index]) {
            continue;
        }
        // A part of an object an access value designates is written
        // through the access value (8.3); any other actual as an out
        // actual is.
        const auto designated = write_hir_vhdl_designated_part(
            arguments[index].actual, targets[index]);
        // Otherwise as an out actual is copied back (an element or field
        // of a local variable: `uniform(seeds(0), seeds(1), x)`).
        if (designated ? !*designated
                       : !lower_hir_output_actual_write(
                             arguments[index].actual, targets[index])
                && !lower_hir_packed_copy_out(
                    arguments[index].actual, targets[index])) {
            return false;
        }
    }
    return true;
}

} // namespace fsim::elaboration
