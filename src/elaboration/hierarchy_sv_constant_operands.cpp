// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_operands.hpp"
#include "hierarchy_sv_constant_evaluator.hpp"
#include "hierarchy_sv_constant_values.hpp"

#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/systemverilog_real_math.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_set>

namespace fsim::elaboration {

using semantic::sv::ExpressionKind;
using sv_constant_values::scalar_kind;
using sv_constant_values::ScalarKind;

namespace {

// Whether an operand is of type string: a string constant, a function that
// returns one, or a concatenation of one (IEEE 1800-2023 6.16).
bool string_operand(const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId id)
{
    const auto view = specialization.find_expression(id);
    if (!view || view->systemverilog == nullptr) {
        return false;
    }
    const auto& record = *view->systemverilog;
    if (record.kind == ExpressionKind::concatenation) {
        return std::ranges::any_of(record.operands, [&](const auto operand) {
            return string_operand(specialization, operand);
        });
    }
    const auto* const function = constant_call_function(specialization, record);
    const auto* type
        = function != nullptr ? &function->callable->return_type : nullptr;
    if (type == nullptr && record.kind == ExpressionKind::name) {
        const auto selected = systemverilog_constant_name_declaration(
            specialization, record);
        const auto declaration = selected
            ? specialization.find_declaration(*selected) : std::nullopt;
        if (declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->type) {
            type = &*declaration->systemverilog->type;
        }
    }
    return type != nullptr && !type->container_form
        && (type->value_form == semantic::sv::TypeForm::string
            || type->builtin == support::SystemVerilogBuiltinType::string);
}

bool scalar_expression_applicable(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression,
    std::unordered_set<std::uint32_t>& expressions,
    std::unordered_set<std::uint32_t>& declarations)
{
    if (!expressions.insert(expression.value()).second) {
        return false;
    }
    const auto view = specialization.find_expression(expression);
    if (!view || view->systemverilog == nullptr) {
        return false;
    }
    const auto& record = *view->systemverilog;
    if (semantic::sv::is_expression_size_cast(record)) {
        // The packed constant evaluator validates the operand and applies
        // the expression-sized cast's target width.
        return false;
    }
    if (record.decimal_literal
        || scalar_kind(record.scalar_kind) != ScalarKind::None
        || record.kind == ExpressionKind::class_null
        || record.marker == support::ExpressionMarker::sv_null) {
        return true;
    }
    if (record.kind == ExpressionKind::call
        && ((record.marker == support::ExpressionMarker::sv_cast
                && record.cast_target
                    == support::SystemVerilogCastTarget::builtin
                && (support::systemverilog_real_family(record.cast_builtin)
                    || record.cast_builtin
                        == support::SystemVerilogBuiltinType::time
                    || record.cast_builtin
                        == support::SystemVerilogBuiltinType::chandle))
            || support::systemverilog_real_math_function(record.system_tf))) {
        return true;
    }
    if (record.kind == ExpressionKind::name) {
        const auto declaration = systemverilog_constant_name_declaration(
            specialization, record);
        if (declaration && declarations.insert(declaration->value()).second) {
            const auto value = specialization.find_declaration(*declaration);
            if (value && value->systemverilog != nullptr) {
                const auto& candidate = *value->systemverilog;
                if ((candidate.type
                        && hir_systemverilog_declared_scalar_kind(
                               specialization, *candidate.type,
                               candidate.scope)
                            != ScalarKind::None)
                    || (candidate.initializer
                        && scalar_expression_applicable(specialization,
                            *candidate.initializer, expressions,
                            declarations))) {
                    return true;
                }
            }
        }
    }
    return std::ranges::any_of(record.operands,
        [&](const auto operand) {
            return scalar_expression_applicable(
                specialization, operand, expressions, declarations);
        });
}

} // namespace

std::pair<const semantic::sv::ClassDeclaration*,
    const semantic::sv::ClassMethod*>
constant_static_method(const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record)
{
    const std::string_view identity { record.marker_argument };
    // BD2 E1 R2: the methods of this canonical identity (class order,
    // then member order); the first one of a non-forward class is the
    // old first match.
    const auto& static_design = specialization.design();
    // The first non-forward class with a method of this identity.
    return semantic::checked_find(
        "hierarchy_sv_constant_evaluator.cpp:static method constant "
        "call: class method by canonical identity",
        [&] {
            std::pair<const semantic::sv::ClassDeclaration*,
                const semantic::sv::ClassMethod*> found { };
            for (const auto& holder : static_design
                    .systemverilog_class_methods_with_identity(
                        identity)) {
                const auto& candidate
                    = static_design.systemverilog_hir.classes()[
                        holder.class_position];
                if (candidate.forward_declaration) continue;
                found = { &candidate,
                    &*(candidate.methods.begin()
                        + holder.member_position) };
                break;
            }
            return found;
        },
        [&] {
            std::pair<const semantic::sv::ClassDeclaration*,
                const semantic::sv::ClassMethod*> found { };
            for (const auto& candidate :
                static_design.systemverilog_hir.classes()) {
                if (candidate.forward_declaration) continue;
                const auto method = std::ranges::find(
                    candidate.methods, identity,
                    &semantic::sv::ClassMethod::canonical_identity);
                if (method == candidate.methods.end()) continue;
                found = { &candidate, &*method };
                break;
            }
            return found;
        },
        [](const auto& indexed, const auto& scanned) {
            return indexed.second == scanned.second;
        });
}

const semantic::sv::Declaration* constant_call_function(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record)
{
    const bool method
        = record.marker == support::ExpressionMarker::sv_static_method;
    const auto* const selected = method
        ? constant_static_method(specialization, record).second : nullptr;
    const auto declaration = selected != nullptr
        ? specialization.find_declaration(selected->declaration)
        : !method && record.kind == ExpressionKind::call
                && record.referenced_name && record.referenced_name->selected
        ? specialization.find_declaration(*record.referenced_name->selected)
        : std::nullopt;
    if (!declaration || declaration->systemverilog == nullptr
        || !declaration->systemverilog->callable) {
        return nullptr;
    }
    const auto& type = declaration->systemverilog->callable->return_type;
    const bool fixed = !type.target.target.valid() && !type.type_of
        && type.packed_dimensions.empty()
        && (!type.packed_range
            || (!type.packed_range->left_expression
                && !type.packed_range->right_expression));
    return !method || fixed ? declaration->systemverilog : nullptr;
}

std::optional<bool> compare_constant_strings(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& relation)
{
    if (!string_operand(specialization, relation.operands.front())
        && !string_operand(specialization, relation.operands.back())) {
        return std::nullopt;
    }
    const auto left = specialization.evaluate_string_expression(
        relation.operands.front());
    const auto right = specialization.evaluate_string_expression(
        relation.operands.back());
    if (!left || !right) {
        return std::nullopt;
    }
    const auto order = left->compare(*right);
    const auto& op = relation.text;
    return op == "==" || op == "===" ? order == 0
        : op == "!=" || op == "!=="  ? order != 0
        : op == "<"                  ? order < 0
        : op == "<="                 ? order <= 0
        : op == ">"                  ? order > 0
                                     : order >= 0;
}

bool hir_systemverilog_scalar_expression_applicable(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    std::unordered_set<std::uint32_t> expressions;
    std::unordered_set<std::uint32_t> declarations;
    return scalar_expression_applicable(
        specialization, expression, expressions, declarations);
}

} // namespace fsim::elaboration
