// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_class_bindings.hpp"
#include "systemverilog_generated_class_identity.hpp"

#include "fsim/support/systemverilog_real_text.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <system_error>

namespace fsim::semantic::sv {

void Environment::take(const Environment& other)
{
    for (const auto& [parameter, bound] : other.values) {
        values.insert_or_assign(parameter, bound);
    }
    for (const auto& [parameter, bound] : other.types) {
        types.insert_or_assign(parameter, bound);
    }
}

std::vector<SpecializedHirActualIdentity> Environment::unit_actuals() const
{
    std::vector<SpecializedHirActualIdentity> actuals;
    for (const auto& [parameter, bound] : values) {
        if (bound.expression) {
            auto& actual = actuals.emplace_back();
            actual.declaration = parameter;
            actual.actual_expression = bound.expression;
            actual.identity = !bound.literal.empty()
                ? bound.literal
                : bound.integer
                ? std::to_string(*bound.integer)
                : bound.canonical.starts_with("string:")
                ? systemverilog_string_identity(bound.display)
                : "class-scope-expression";
        }
    }
    for (const auto& [parameter, bound] : types) {
        if (bound.parameter.valid()) {
            auto& actual = actuals.emplace_back();
            actual.declaration = bound.parameter;
            actual.identity = "class-scope-type";
            actual.systemverilog_type = bound.type;
        }
    }
    return actuals;
}

std::optional<std::int64_t> integer_literal(const std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    std::int64_t value { };
    const auto [end, error] = std::from_chars(
        text.data(), text.data() + text.size(), value, 10);
    if (error != std::errc { } || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<TypeReference> Environment::type_of_value(
    const Declaration& parameter) const
{
    const auto bound = values.find(parameter.id);
    if (bound == values.end() || !bound->second.integral
        || (parameter.type && !parameter.type->type_of_value())) {
        return std::nullopt;
    }
    TypeReference type;
    type.builtin = support::SystemVerilogBuiltinType::logic;
    type.value_form = TypeForm::packed_integral;
    type.executable_width = bound->second.integral->width;
    type.signed_value = bound->second.integral->signed_value;
    type.four_state = true;
    return type;
}

std::string constraint_constant_text(const std::int64_t value)
{
    return std::to_string(static_cast<std::uint64_t>(value));
}

ClassIntegralValue solver_constant(ClassIntegralValue value)
{
    if (value.value && *value.value < 0 && value.width < 32U) {
        *value.value &= (std::int64_t { 1 } << value.width) - 1;
    }
    value.width = std::clamp(value.width, 32U, 64U);
    return value;
}

std::optional<ClassIntegralValue> class_identity_integral(
    const std::string_view canonical_identity)
{
    constexpr std::string_view prefix { "value{integer:" };
    if (!canonical_identity.starts_with(prefix)) {
        return std::nullopt;
    }
    // `N`, a 32-bit signed value or one of the declared type, or `N:WIDTHs`
    // or `N:WIDTHu` (constant_binding).
    ClassIntegralValue result { 0, 32U, true };
    const auto* const last
        = canonical_identity.data() + canonical_identity.size();
    const auto value = std::from_chars(
        canonical_identity.data() + prefix.size(), last, *result.value, 10);
    if (value.ec != std::errc { } || value.ptr == last) {
        return std::nullopt;
    }
    if (*value.ptr == ':') {
        const auto width
            = std::from_chars(value.ptr + 1, last, result.width, 10);
        if (width.ec != std::errc { } || width.ptr == last
            || (*width.ptr != 's' && *width.ptr != 'u')) {
            return std::nullopt;
        }
        result.signed_value = *width.ptr == 's';
        return result;
    }
    return *value.ptr == '}' ? std::optional { result } : std::nullopt;
}

std::string real_canonical(const double value)
{
    char text[24];
    std::snprintf(text, sizeof text, "%016llx",
        static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(value)));
    return std::string { "real:" } + text;
}

ValueBinding constant_binding(const Hir& hir, const ClassInstanceActual& actual)
{
    ValueBinding bound;
    bound.display = actual.display.empty() ? actual.text : actual.display;
    auto literal = ExpressionKind::integer_literal;
    if (actual.real) {
        bound.real = std::strtod(actual.text.c_str(), nullptr);
        bound.canonical = real_canonical(*bound.real);
    } else if (actual.string) {
        bound.canonical = "string:" + encoded(actual.text);
        literal = ExpressionKind::string_literal;
    } else if (actual.logic) {
        bound.canonical = "logic:" + encoded(actual.text);
        literal = ExpressionKind::logic_literal;
    } else {
        bound.canonical = "integer:" + actual.text;
        bound.integer = integer_literal(actual.text);
    }
    if (actual.integral) {
        const auto& integral = *actual.integral;
        if (integral.value) {
            bound.canonical = "integer:" + std::to_string(*integral.value);
            if (actual.untyped
                && (integral.width != 32U || !integral.signed_value)) {
                bound.canonical += ':' + std::to_string(integral.width)
                    + (integral.signed_value ? 's' : 'u');
            }
        }
        // An unsigned value of 64 bits above the largest signed one has a
        // pattern and no signed 64-bit number.
        bound.integer = integral.value
                && (integral.signed_value || integral.width < 64U
                    || *integral.value >= 0)
            ? integral.value : std::nullopt;
        bound.integral = integral;
        bound.literal = actual.text;
    }
    bound.expression = hir.intern_constant(literal, actual.text);
    return bound;
}

ValueBinding constant_binding(const Hir& hir, const std::int64_t value)
{
    ClassInstanceActual actual;
    actual.text = std::to_string(value);
    return constant_binding(hir, actual);
}

} // namespace fsim::semantic::sv
