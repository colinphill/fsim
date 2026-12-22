// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_evaluator.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_constant_array.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/support/systemverilog_real_text.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The typed constant evaluator as the semantic layer asks it. This is part of
// the library that is always loaded: analysis evaluates class parameters, and
// the elaborator's own library is loaded only to elaborate.

namespace fsim::elaboration {

using semantic::sv::ExpressionKind;

namespace {

// Whether a parameter of type `declared` takes the type of its value.
bool has_type_of_value(const semantic::sv::TypeReference* const declared)
{
    return declared == nullptr || declared->type_of_value();
}

// The value of `expression`, for a parameter of type `declared` in the
// context of that type and converted to it (IEEE 1800-2023 6.20.2, 10.8).
std::optional<HirSystemVerilogConstant>
typed_parameter_value(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression,
    const semantic::sv::TypeReference* const declared, std::string& error)
{
    const bool by_value = has_type_of_value(declared);
    const auto kind = !by_value
        ? hir_systemverilog_declared_scalar_kind(
              specialization, *declared, specialization.scope())
        : frontend::SystemVerilogScalarKind::None;
    if (by_value || kind != frontend::SystemVerilogScalarKind::None) {
        auto value = evaluate_hir_systemverilog_value(
            specialization, expression, error);
        if (value && !value->scalar && declared != nullptr
            && declared->signing_written) {
            value->signed_value = declared->signed_value;
        }
        return value && kind != frontend::SystemVerilogScalarKind::None
            ? convert_hir_systemverilog_value_kind(
                  std::move(*value), kind, error)
            : value;
    }
    return evaluate_hir_systemverilog_typed_constant(
        specialization, expression, *declared, error);
}

// Whether a value is a known 32-bit signed one, as a plain decimal literal
// is (IEEE 1800-2023 5.7.1). -2147483648 is none: its digits alone need 33
// bits.
bool plain_integer(const HirSystemVerilogConstant& value)
{
    return value.known() && value.signed_value && value.width == 32U
        && value.integer_value() != std::numeric_limits<std::int32_t>::min();
}

// The 64-bit pattern of a known value that has one: every value of up to 64
// bits, and a wider one that a signed 64-bit number holds.
std::optional<std::int64_t> pattern_64(const HirSystemVerilogConstant& value)
{
    if (!value.known() || value.width > 64U) {
        return value.integer_value();
    }
    std::uint64_t bits { };
    for (std::uint32_t bit { }; bit < value.width; ++bit) {
        if (value.packed.get(bit) == runtime::Logic4::one) {
            bits |= std::uint64_t { 1 } << bit;
        }
    }
    const auto unused = 64U - value.width;
    return value.signed_value
        ? static_cast<std::int64_t>(bits << unused) >> unused
        : static_cast<std::int64_t>(bits);
}

// The literal of an integral value: its width, signedness and bits.
std::string sized_literal(const HirSystemVerilogConstant& value)
{
    return std::to_string(value.width) + (value.signed_value ? "'sb" : "'b")
        + support::ascii_lower(value.packed.to_msb_string());
}

} // namespace

bool register_semantic_constant_evaluators()
{
    // Generate selection in a specialization reaches this evaluator where its
    // integral fast path stops (IEEE 1800-2017 27.5).
    semantic::set_systemverilog_constant_integral(
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression)
            -> std::optional<std::int64_t> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_constant(
                unit, expression, error);
            return value ? value->integer_value() : std::nullopt;
        });

    // An element of an unpacked array parameter actual whose elements are not
    // all 64-bit integers: a string, a real-family value, or a pattern in the
    // formal's element type (IEEE 1800-2017 6.20.2, 10.9).
    semantic::set_systemverilog_constant_element(
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression,
            const semantic::sv::TypeReference& element_type)
            -> std::optional<std::string> {
            if (element_type.value_form == semantic::sv::TypeForm::string
                || element_type.builtin
                    == support::SystemVerilogBuiltinType::string) {
                const auto text = unit.evaluate_string_expression(expression);
                return text ? std::optional {
                                  semantic::systemverilog_string_identity(
                                      *text) }
                            : std::nullopt;
            }
            std::string error;
            const auto view = unit.find_expression(expression);
            const auto value = view && view->systemverilog != nullptr
                    && view->systemverilog->kind
                        == ExpressionKind::assignment_pattern
                ? evaluate_hir_systemverilog_typed_constant(
                      unit, expression, element_type, error)
                : evaluate_hir_systemverilog_value(unit, expression, error);
            return value ? std::optional { value->canonical() }
                         : std::nullopt;
        });

    // A constant function call as an unpacked array parameter actual
    // (IEEE 1800-2017 13.4.3, 23.10).
    semantic::set_systemverilog_constant_array(
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression)
            -> std::optional<std::vector<std::int64_t>> {
            std::string error;
            const auto array = evaluate_hir_systemverilog_array_constant(
                unit, expression, error);
            if (!array) {
                return std::nullopt;
            }
            std::vector<std::int64_t> values;
            values.reserve(array->elements.size());
            for (const auto& element : array->elements) {
                const auto value = element.integer_value();
                if (!value) {
                    return std::nullopt;
                }
                values.push_back(*value);
            }
            return values;
        });

    // The value of a class parameter or actual (IEEE 1800-2023 6.20.2, 8.25).
    semantic::sv::set_systemverilog_typed_constant(
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression,
            const semantic::sv::TypeReference* const declared)
            -> std::optional<semantic::sv::ClassInstanceActual> {
            std::string error;
            const auto value = typed_parameter_value(
                unit, expression, declared, error);
            if (!value) {
                return std::nullopt;
            }
            semantic::sv::ClassInstanceActual result;
            result.expression = expression;
            if (value->scalar) {
                if (!frontend::is_real_scalar_kind(value->scalar->kind)) {
                    return std::nullopt;
                }
                result.real = true;
                result.text = support::systemverilog_real_text(
                    value->scalar->real().value_or(0.0));
                return result;
            }
            result.display = value->display();
            result.untyped = has_type_of_value(declared);
            result.logic = !value->unbounded && !plain_integer(*value);
            result.text = result.logic ? sized_literal(*value) : result.display;
            if (!value->unbounded) {
                result.integral = {
                    pattern_64(*value), value->width, value->signed_value };
            }
            return result;
        });
    return true;
}

} // namespace fsim::elaboration
