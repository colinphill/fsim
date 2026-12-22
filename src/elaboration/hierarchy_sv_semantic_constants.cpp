// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_evaluator.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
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
    static constexpr semantic::SystemVerilogConstantEvaluator constants {
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression)
            -> std::optional<std::int64_t> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_constant(
                unit, expression, error);
            return value ? value->integer_value() : std::nullopt;
        },
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression,
            const semantic::SpecializedHirIntegralBinding& binding)
            -> std::optional<std::int64_t> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_constant(unit,
                expression, error, [&](const semantic::ExpressionId operand)
                    -> std::optional<HirSystemVerilogConstant> {
                    const auto view = unit.find_expression(operand);
                    if (!view || view->systemverilog == nullptr
                        || view->systemverilog->kind != ExpressionKind::name
                        || !view->systemverilog->referenced_name
                        || !view->systemverilog->referenced_name->selected) {
                        return std::nullopt;
                    }
                    const auto actual = binding(
                        *view->systemverilog->referenced_name->selected);
                    std::string refused;
                    return actual && *actual != operand
                        ? evaluate_hir_systemverilog_constant(
                              unit, *actual, refused)
                        : std::nullopt;
                });
            return value ? value->integer_value() : std::nullopt;
        },
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::DeclarationId declaration)
            -> std::optional<std::int64_t> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_declaration_value(
                unit, declaration, error);
            return value && !value->scalar ? value->integer_value()
                                           : std::nullopt;
        },
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression)
            -> std::optional<std::string> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_constant(
                unit, expression, error);
            return value ? std::optional { support::ascii_lower(
                               value->packed.to_msb_string()) }
                         : std::nullopt;
        },
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId condition) {
            return evaluate_hir_systemverilog_condition(unit, condition);
        },
        [](const semantic::SpecializedHirUnit& unit,
            const std::span<const semantic::ExpressionId> expressions)
            -> std::optional<std::vector<std::string>> {
            const auto values
                = evaluate_hir_systemverilog_case_values(unit, expressions);
            if (!values) {
                return std::nullopt;
            }
            std::vector<std::string> result;
            result.reserve(values->size());
            for (const auto& value : *values) {
                result.push_back(
                    support::ascii_lower(value.packed.to_msb_string()));
            }
            return result;
        },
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
        },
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
        } };
    semantic::set_systemverilog_constant_evaluator(&constants);

    // The value of a class parameter or actual (IEEE 1800-2023 6.20.2, 8.25).
    semantic::sv::set_systemverilog_typed_constant(
        [](const semantic::SpecializedHirUnit& unit,
            const semantic::ExpressionId expression,
            const semantic::sv::TypeReference* const declared)
            -> std::optional<semantic::sv::ClassInstanceActual> {
            std::string error;
            const auto value = evaluate_hir_systemverilog_parameter(
                unit, expression, declared, unit, unit.scope(), error);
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
            result.untyped = declared == nullptr || declared->type_of_value();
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

semantic::sv::TypeReference hir_systemverilog_constant_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::DeclarationId declaration,
    const semantic::sv::TypeReference& declared)
{
    if (!declared.type_of_value()) {
        return declared;
    }
    std::string error;
    const auto value = evaluate_hir_systemverilog_declaration_value(
        specialization, declaration, error);
    if (!value || value->scalar || value->unbounded) {
        return declared;
    }
    auto type = declared;
    type.builtin = support::SystemVerilogBuiltinType::logic;
    type.value_form = semantic::sv::TypeForm::packed_integral;
    type.executable_width = value->width;
    type.signed_value = value->signed_value;
    type.four_state = true;
    return type;
}

} // namespace fsim::elaboration
