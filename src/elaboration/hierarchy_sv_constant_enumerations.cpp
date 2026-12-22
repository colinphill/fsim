// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_enumerations.hpp"

#include "hierarchy_sv_constant_values.hpp"

#include "fsim/semantic/systemverilog_enumeration_methods.hpp"
#include "fsim/support/builtin_method.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace fsim::elaboration {

namespace {

using semantic::sv::ExpressionKind;
using Constant = HirSystemVerilogConstant;
using Method = support::BuiltinMethod;
using Literals = std::vector<semantic::sv::EnumerationLiteral>;

bool gives_member(const Method method) noexcept
{
    return method == Method::first || method == Method::last
        || method == Method::next || method == Method::prev;
}

// The literals of the enumerated type of an expression that names an object
// or applies an enumeration method to one, or null.
const Literals* enumeration_literals(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    const auto view = specialization.find_expression(expression);
    if (!view || view->systemverilog == nullptr) {
        return nullptr;
    }
    const auto& record = *view->systemverilog;
    if (record.kind == ExpressionKind::call && !record.operands.empty()
        && gives_member(record.builtin_method)) {
        return enumeration_literals(specialization, record.operands.front());
    }
    if (const auto dotted = semantic::systemverilog_enumeration_methods(
            specialization, record)) {
        // num and name give no value of the enumeration.
        return gives_member(dotted->methods.back())
            ? semantic::systemverilog_enumeration_literals(
                  specialization, dotted->declaration)
            : nullptr;
    }
    return record.referenced_name && record.referenced_name->selected
        ? semantic::systemverilog_enumeration_literals(
              specialization, *record.referenced_name->selected)
        : nullptr;
}

// One method. `receiver` gives the value next(), prev() and name() use.
template <typename Receiver>
std::optional<Constant> apply_method(const Literals& literals,
    const Method method, const Receiver& receiver, const std::int64_t step,
    SystemVerilogConstantValues& values)
{
    if (literals.empty()) {
        return std::nullopt;
    }
    if (method == Method::num) {
        return sv_constant_values::make_known(literals.size(), 32U, true,
            false, frontend::ValueDomain::Bit2);
    }
    if (method == Method::first || method == Method::last) {
        return values.constant(method == Method::first
                ? literals.front().declaration
                : literals.back().declaration);
    }
    const auto value = method == Method::next || method == Method::prev
            || method == Method::name
        ? receiver() : std::nullopt;
    if (!value || value->scalar || step < 0) {
        return std::nullopt;
    }
    const auto count = literals.size();
    for (std::size_t index { }; index < count; ++index) {
        const auto literal = values.constant(literals[index].declaration);
        if (!literal || literal->packed != value->packed) {
            continue;
        }
        if (method == Method::name) {
            return string_constant(literals[index].name);
        }
        const auto offset = static_cast<std::size_t>(step) % count;
        return values.constant(literals[method == Method::next
                ? (index + offset) % count
                : (index + count - offset) % count].declaration);
    }
    // A value outside the enumeration has an empty name (6.19.5.6).
    return method == Method::name
        ? std::optional { string_constant({ }) } : std::nullopt;
}

} // namespace

bool enumeration_operation(const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record)
{
    const auto method = record.builtin_method;
    return record.kind == ExpressionKind::call
        ? !record.operands.empty()
            && (gives_member(method) || method == Method::num
                || method == Method::name)
            && enumeration_literals(specialization, record.operands.front())
                != nullptr
        : record.kind == ExpressionKind::name
            && semantic::systemverilog_enumeration_methods(
                specialization, record).has_value();
}

std::optional<Constant> evaluate_enumeration_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record,
    SystemVerilogConstantValues& values, std::string& error)
{
    std::optional<Constant> value;
    if (record.kind == ExpressionKind::call) {
        const auto receiver = record.operands.front();
        const auto step = record.operands.size() > 1U
            ? values.operand(record.operands[1]) : std::nullopt;
        value = apply_method(*enumeration_literals(specialization, receiver),
            record.builtin_method, [&] { return values.operand(receiver); },
            record.operands.size() == 1U ? 1
                : step ? step->integer_value().value_or(-1) : -1, values);
    } else {
        const auto dotted = semantic::systemverilog_enumeration_methods(
            specialization, record);
        const auto& literals = *semantic::systemverilog_enumeration_literals(
            specialization, dotted->declaration);
        value = values.object(dotted->declaration);
        for (const auto method : dotted->methods) {
            value = apply_method(
                literals, method, [&] { return value; }, 1, values);
        }
    }
    if (!value) {
        error = "the enumeration method is not a constant";
    }
    return value;
}

std::optional<std::string> constant_enumeration_name(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId operand, SystemVerilogConstantValues& values)
{
    const auto* const literals = enumeration_literals(specialization, operand);
    const auto name = literals == nullptr ? std::nullopt
        : apply_method(*literals, Method::name,
              [&] { return values.operand(operand); }, 1, values);
    return name ? name->text : std::nullopt;
}

} // namespace fsim::elaboration
