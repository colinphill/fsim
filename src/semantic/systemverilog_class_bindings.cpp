// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_class_bindings.hpp"
#include "systemverilog_generated_class_identity.hpp"

#include "fsim/support/systemverilog_real_text.hpp"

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
            actual.identity = bound.integer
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

std::optional<std::int64_t> class_identity_integer(
    const std::string_view canonical_identity)
{
    constexpr std::string_view prefix { "value{integer:" };
    if (!canonical_identity.starts_with(prefix)) {
        return std::nullopt;
    }
    std::int64_t value { };
    const auto* const last
        = canonical_identity.data() + canonical_identity.size();
    const auto [next, error] = std::from_chars(
        canonical_identity.data() + prefix.size(), last, value, 10);
    return error == std::errc { } && next != last
            && (*next == ':' || *next == '}')
        ? std::optional { value } : std::nullopt;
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
        bound.canonical = "integer:" + std::to_string(integral.value);
        if (actual.untyped && (integral.width != 32U || !integral.signed_value)) {
            bound.canonical += ':' + std::to_string(integral.width)
                + (integral.signed_value ? 's' : 'u');
        }
        bound.integer = integral.value;
        bound.integral = integral;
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

ValueBinding constant_binding(const Hir& hir, const double value)
{
    ClassInstanceActual actual;
    actual.real = true;
    actual.text = support::systemverilog_real_text(value);
    return constant_binding(hir, actual);
}

} // namespace fsim::semantic::sv
