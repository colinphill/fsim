// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_strings.hpp"

#include "hierarchy_sv_constant_enumerations.hpp"
#include "hierarchy_sv_constant_operands.hpp"
#include "hierarchy_sv_constant_values.hpp"

#include "fsim/frontend/output_format.hpp"
#include "fsim/runtime/output_format.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/string_methods.hpp"
#include "fsim/semantic/systemverilog_enumeration_methods.hpp"
#include "fsim/support/builtin_method.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace fsim::elaboration {

namespace {

using semantic::sv::ExpressionKind;
using Constant = HirSystemVerilogConstant;
using Method = support::BuiltinMethod;
using Operation = runtime::simir::StringMethodOperator;

constexpr std::size_t maximum_severity_tasks = 4'096U;

// The run-time operation of a string method (6.16).
std::optional<Operation> method_operation(const Method method) noexcept
{
    switch (method) {
    case Method::putc: return Operation::putc;
    case Method::getc: return Operation::getc;
    case Method::toupper: return Operation::toupper;
    case Method::tolower: return Operation::tolower;
    case Method::compare: return Operation::compare;
    case Method::icompare: return Operation::icompare;
    case Method::substr: return Operation::substr;
    case Method::atoi: return Operation::atoi;
    case Method::atohex: return Operation::atohex;
    case Method::atooct: return Operation::atooct;
    case Method::atobin: return Operation::atobin;
    case Method::atoreal: return Operation::atoreal;
    case Method::itoa: return Operation::itoa;
    case Method::hextoa: return Operation::hextoa;
    case Method::octtoa: return Operation::octtoa;
    case Method::bintoa: return Operation::bintoa;
    case Method::realtoa: return Operation::realtoa;
    default: return std::nullopt;
    }
}

bool returns_string(const Method method) noexcept
{
    return method == Method::toupper || method == Method::tolower
        || method == Method::substr;
}

bool relational(const std::string_view op) noexcept
{
    return op == "==" || op == "!=" || op == "===" || op == "!=="
        || op == "<" || op == "<=" || op == ">" || op == ">=";
}

// Whether every operand from `first` on satisfies `kind`, or, with `any`, one.
template <typename Kind>
bool operands_are(const semantic::sv::Expression& record,
    const std::size_t first, const bool any, const Kind& kind)
{
    const auto operands = std::span { record.operands }.subspan(
        std::min(first, record.operands.size()));
    return any ? std::ranges::any_of(operands, kind)
               : !operands.empty() && std::ranges::all_of(operands, kind);
}

std::size_t first_part(const semantic::sv::Expression& record) noexcept
{
    return record.kind == ExpressionKind::replication ? 1U : 0U;
}

bool string_cast(const semantic::sv::Expression& record)
{
    return semantic::sv::systemverilog_cast_value_operand(record)
        && record.cast_target == support::SystemVerilogCastTarget::builtin
        && record.cast_builtin == support::SystemVerilogBuiltinType::string;
}

const semantic::sv::Expression* expression_record(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    const auto view = specialization.find_expression(expression);
    return view ? view->systemverilog : nullptr;
}

// An int argument of a method; none for one with x or z bits.
std::optional<std::int32_t> int_argument(const Constant& value)
{
    const auto integer = value.integer_value();
    return integer ? std::optional { static_cast<std::int32_t>(*integer) }
                   : std::nullopt;
}

} // namespace

bool hir_systemverilog_string_type(
    const semantic::sv::TypeReference& type) noexcept
{
    return !type.container_form && type.unpacked_dimensions.empty()
        && (type.value_form == semantic::sv::TypeForm::string
            || type.builtin == support::SystemVerilogBuiltinType::string);
}

bool hir_systemverilog_string_expression(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    const auto* const found = expression_record(specialization, expression);
    if (found == nullptr) {
        return false;
    }
    const auto& record = *found;
    const auto string = [&](const semantic::ExpressionId operand) {
        return hir_systemverilog_string_expression(specialization, operand);
    };
    if (record.kind == ExpressionKind::concatenation
        || record.kind == ExpressionKind::replication) {
        return operands_are(record, first_part(record), true, string);
    }
    if (semantic::sv::is_conditional(record)) {
        return operands_are(record, 1U, true, string);
    }
    if (record.system_tf == support::SystemTf::sformatf || string_cast(record)) {
        return true;
    }
    if (record.kind == ExpressionKind::name) {
        if (const auto dotted = semantic::systemverilog_enumeration_methods(
                specialization, record)) {
            return dotted->methods.back() == Method::name;
        }
        const auto selected = systemverilog_constant_name_declaration(
            specialization, record);
        const auto declaration = selected
            ? specialization.find_declaration(*selected) : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr) {
            return false;
        }
        // In a function its name is the result variable (13.4.1).
        const auto& named = *declaration->systemverilog;
        return named.callable
            ? hir_systemverilog_string_type(named.callable->return_type)
            : named.type && hir_systemverilog_string_type(*named.type);
    }
    if (record.kind == ExpressionKind::call
        && record.builtin_method != Method::none) {
        return record.builtin_method == Method::name
            || returns_string(record.builtin_method);
    }
    const auto* const function = constant_call_function(specialization, record);
    return function != nullptr
        && hir_systemverilog_string_type(function->callable->return_type);
}

bool hir_systemverilog_text_expression(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    const auto* const record = expression_record(specialization, expression);
    if (record == nullptr) {
        return false;
    }
    const auto text = [&](const semantic::ExpressionId operand) {
        return hir_systemverilog_text_expression(specialization, operand);
    };
    return record->kind == ExpressionKind::string_literal
        || ((record->kind == ExpressionKind::concatenation
                || record->kind == ExpressionKind::replication)
            && operands_are(*record, first_part(*record), false, text))
        || (semantic::sv::is_conditional(*record)
            && operands_are(*record, 1U, false, text))
        || hir_systemverilog_string_expression(specialization, expression);
}

Constant string_constant(std::string text)
{
    // The packed value of the same characters (5.9), for a reader that takes
    // the bits.
    const auto bytes = std::max<std::size_t>(text.size(), 1U);
    auto result = sv_constant_values::make_value(
        runtime::PackedLogic4 { bytes * 8U, runtime::Logic4::zero }, false,
        false);
    for (std::size_t at { }; at < text.size(); ++at) {
        const auto character
            = static_cast<unsigned char>(text[text.size() - 1U - at]);
        for (std::size_t bit { }; bit < 8U; ++bit) {
            if (((character >> bit) & 1U) != 0U) {
                result.packed.set(at * 8U + bit, runtime::Logic4::one);
            }
        }
    }
    result.text = std::move(text);
    return result;
}

std::optional<Constant> string_literal_constant(
    const std::string_view characters, std::string& error)
{
    if (characters.size() > hir_systemverilog_maximum_constant_width / 8U) {
        error = "string literal exceeds the constant width limit";
        return std::nullopt;
    }
    auto literal = string_constant(std::string { characters });
    literal.text.reset();
    return literal;
}

std::string constant_text(const Constant& value)
{
    if (value.text) {
        return *value.text;
    }
    std::string text;
    for (auto at = (value.packed.width() + 7U) / 8U; at-- != 0U;) {
        unsigned character { };
        for (std::size_t bit { };
             bit < 8U && at * 8U + bit < value.packed.width(); ++bit) {
            character |= value.packed.get(at * 8U + bit) == runtime::Logic4::one
                ? 1U << bit : 0U;
        }
        if (character != 0U) {
            text.push_back(static_cast<char>(character));
        }
    }
    return text;
}

bool string_operation(const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record)
{
    const auto string = [&](const semantic::ExpressionId operand) {
        return hir_systemverilog_string_expression(specialization, operand);
    };
    switch (record.kind) {
    case ExpressionKind::concatenation:
    case ExpressionKind::replication:
        return operands_are(record, first_part(record), true, string);
    case ExpressionKind::index:
        return record.operands.size() == 2U && string(record.operands.front());
    case ExpressionKind::binary:
        return record.operands.size() == 2U && relational(record.text)
            && operands_are(record, 0U, true, string);
    case ExpressionKind::call:
        return record.system_tf == support::SystemTf::sformatf
            || string_cast(record)
            || (semantic::sv::is_conditional(record)
                && operands_are(record, 1U, true, string))
            || ((record.builtin_method == Method::len
                    || method_operation(record.builtin_method))
                && !record.operands.empty() && string(record.operands.front()));
    default:
        return false;
    }
}

std::optional<Constant> evaluate_string_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record,
    SystemVerilogConstantValues& values, std::string& error)
{
    using sv_constant_values::make_known;
    const auto text = [&](const semantic::ExpressionId operand)
        -> std::optional<std::string> {
        const auto value = values.operand(operand);
        return value ? std::optional { constant_text(*value) } : std::nullopt;
    };
    if (record.kind == ExpressionKind::concatenation
        || record.kind == ExpressionKind::replication) {
        std::string part;
        for (auto at = first_part(record); at < record.operands.size(); ++at) {
            const auto operand = text(record.operands[at]);
            if (!operand) {
                return std::nullopt;
            }
            part += *operand;
        }
        if (record.kind == ExpressionKind::concatenation) {
            return string_constant(std::move(part));
        }
        const auto count = values.operand(record.operands.front());
        const auto times = count ? count->integer_value() : std::nullopt;
        if (!times || *times < 0
            || (!part.empty()
                && static_cast<std::uint64_t>(*times)
                    > runtime::simir::maximum_string_bytes / part.size())) {
            error = "a string replication needs a nonnegative count and a "
                    "result within the string length limit";
            return std::nullopt;
        }
        std::string result;
        result.reserve(part.size() * static_cast<std::size_t>(*times));
        for (std::int64_t at { }; at < *times && !part.empty(); ++at) {
            result += part;
        }
        return string_constant(std::move(result));
    }
    if (record.kind == ExpressionKind::binary) {
        const auto left = text(record.operands.front());
        const auto right = text(record.operands.back());
        if (!left || !right) {
            return std::nullopt;
        }
        const auto order = runtime::simir::string_compare(*left, *right, false);
        const auto& op = record.text;
        const bool holds = op == "==" || op == "===" ? order == 0
            : op == "!=" || op == "!=="              ? order != 0
            : op == "<"                              ? order < 0
            : op == "<="                             ? order <= 0
            : op == ">"                              ? order > 0
                                                     : order >= 0;
        return sv_constant_values::logical_result(holds
                ? sv_constant_values::Truth::true_value
                : sv_constant_values::Truth::false_value);
    }
    const auto byte = [](const std::uint32_t character) {
        return make_known(
            character, 8U, true, false, frontend::ValueDomain::Bit2);
    };
    if (record.kind == ExpressionKind::index) {
        const auto source = text(record.operands.front());
        const auto index = values.operand(record.operands.back());
        return source && index
            ? std::optional { byte(runtime::simir::string_getc(
                  *source, int_argument(*index))) }
            : std::nullopt;
    }
    if (semantic::sv::is_conditional(record)) {
        const auto condition = values.operand(record.operands.front());
        if (!condition) {
            return std::nullopt;
        }
        using sv_constant_values::Truth;
        const auto state = sv_constant_values::truth(*condition);
        auto first = state == Truth::false_value
            ? std::nullopt : text(record.operands[1]);
        const auto second = state == Truth::true_value
            ? std::nullopt : text(record.operands[2]);
        if ((state != Truth::false_value && !first)
            || (state != Truth::true_value && !second)) {
            return std::nullopt;
        }
        // An x or z condition gives "" for two different strings (11.4.11).
        return string_constant(state == Truth::true_value ? std::move(*first)
                : state == Truth::false_value || *first == *second ? *second
                                                                   : "");
    }
    if (const auto operand = semantic::sv::systemverilog_cast_value_operand(record)) {
        auto value = text(*operand);
        return value ? std::optional { string_constant(std::move(*value)) }
                     : std::nullopt;
    }
    if (record.system_tf == support::SystemTf::sformatf) {
        auto format = record.operands.empty()
            ? std::nullopt : text(record.operands.front());
        auto result = format
            ? format_constant_text(specialization, *format,
                  std::span { record.operands }.subspan(1U), values, error)
            : std::nullopt;
        return result ? std::optional { string_constant(std::move(*result)) }
                      : std::nullopt;
    }
    const auto method = record.builtin_method;
    const auto source = text(record.operands.front());
    if (!source) {
        return std::nullopt;
    }
    if (method == Method::len) {
        return make_known(source->size(), 32U, true, false,
            frontend::ValueDomain::Bit2);
    }
    const auto operation = method_operation(method);
    if (!operation || runtime::simir::string_method_changes_source(*operation)) {
        error = "a method that changes its string has no value";
        return std::nullopt;
    }
    std::string argument;
    std::optional<std::int32_t> numbers[2];
    for (std::size_t at = 1U; at < record.operands.size() && at < 3U; ++at) {
        const auto value = values.operand(record.operands[at]);
        if (!value) {
            return std::nullopt;
        }
        if (method == Method::compare || method == Method::icompare) {
            argument = constant_text(*value);
        } else {
            numbers[at - 1U] = int_argument(*value);
        }
    }
    auto result = runtime::simir::execute_string_method(*operation,
        std::string_view { *source }, argument, numbers[0], numbers[1]);
    if (result.string) {
        return string_constant(std::move(*result.string));
    }
    if (result.scalar_bits) {
        return sv_constant_values::real_value(
            std::bit_cast<double>(*result.scalar_bits),
            frontend::SystemVerilogScalarKind::Real);
    }
    if (!result.integer) {
        return std::nullopt;
    }
    // getc gives a byte, compare an int and the others an integer (6.16).
    return method == Method::getc ? byte(*result.integer)
        : make_known(*result.integer, 32U, true, false,
              method == Method::compare || method == Method::icompare
                  ? frontend::ValueDomain::Bit2
                  : frontend::ValueDomain::Logic4);
}

void assign_character(
    std::string& target, const Constant& index, const Constant& character)
{
    static_cast<void>(runtime::simir::execute_string_method(Operation::putc,
        target, { }, int_argument(index), int_argument(character)));
}

bool execute_string_method_call(const semantic::sv::Expression& call,
    std::string& target, SystemVerilogConstantValues& values,
    std::string& error)
{
    const auto operation = method_operation(call.builtin_method);
    if (!operation || !runtime::simir::string_method_changes_source(*operation)) {
        error = "the call is no method that changes a string";
        return false;
    }
    std::optional<std::int32_t> numbers[2];
    std::optional<std::uint64_t> real_bits;
    for (std::size_t at = 1U; at < call.operands.size() && at < 3U; ++at) {
        const auto value = values.operand(call.operands[at]);
        if (!value) {
            return false;
        }
        numbers[at - 1U] = int_argument(*value);
        if (call.builtin_method == Method::realtoa) {
            const auto real = value->scalar ? value->scalar->real()
                : numbers[0] ? std::optional { static_cast<double>(*numbers[0]) }
                             : std::nullopt;
            if (real) {
                real_bits = std::bit_cast<std::uint64_t>(*real);
            }
        }
    }
    static_cast<void>(runtime::simir::execute_string_method(
        *operation, target, { }, numbers[0], numbers[1], real_bits));
    return true;
}

std::optional<std::string> format_constant_text(
    const semantic::SpecializedHirUnit& specialization,
    const std::string_view format,
    const std::span<const semantic::ExpressionId> arguments,
    SystemVerilogConstantValues& values, std::string& error)
{
    using runtime::simir::RuntimeFormatArgument;
    using Format = frontend::OutputFormat;
    const auto parsed = frontend::parse_output_format(format);
    if (!parsed.valid
        || std::ranges::any_of(parsed.conversions, [](const auto& conversion) {
               return conversion.format == Format::Hierarchy
                   || conversion.format == Format::Library
                   || conversion.format == Format::Time;
           })) {
        error = "the format is malformed or shows a place or time of the "
                "simulation, which a constant has not";
        return std::nullopt;
    }
    std::vector<Constant> operands;
    runtime::simir::RuntimeStringFormat operation;
    for (std::size_t at { }; at < arguments.size(); ++at) {
        auto value = values.operand(arguments[at]);
        if (!value) {
            return std::nullopt;
        }
        RuntimeFormatArgument argument;
        argument.value = static_cast<std::uint32_t>(at);
        argument.string = value->text.has_value();
        argument.is_signed = value->signed_value;
        if (value->scalar) {
            argument.scalar_kind = value->scalar->kind;
            auto bits = runtime::PackedLogic4::from_aval_bval(64U,
                value->scalar->bits, 0U);
            value->packed = std::move(bits);
        }
        argument.width = static_cast<std::uint32_t>(value->packed.width());
        operation.arguments.push_back(argument);
        operands.push_back(std::move(*value));
    }
    try {
        return runtime::simir::format_runtime_string(operation, format,
            [&](const RuntimeFormatArgument& argument) {
                return operands[argument.value].packed;
            },
            [&](const RuntimeFormatArgument& argument) {
                return *operands[argument.value].text;
            },
            0U, runtime::simir::SystemVerilogTimeFormat { },
            [&](const RuntimeFormatArgument& argument) {
                // A value outside the enumeration shows as a number.
                auto name = constant_enumeration_name(
                    specialization, arguments[argument.value], values);
                return name && !name->empty() ? std::move(name) : std::nullopt;
            });
    } catch (const std::logic_error& problem) {
        error = problem.what();
        return std::nullopt;
    }
}

bool SeverityTaskRecord::record(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Statement& task,
    SystemVerilogConstantValues& values, std::string& error)
{
    if (effects.size() >= maximum_severity_tasks) {
        error = "a constant function reports too many messages";
        return false;
    }
    std::vector<semantic::ExpressionId> arguments;
    // The format literal is both the text and the first value.
    const auto* const first = task.value
        ? expression_record(specialization, *task.value) : nullptr;
    if (task.value
        && !(first != nullptr && first->kind == ExpressionKind::string_literal
            && first->decoded_string == task.output_text)) {
        arguments.push_back(*task.value);
    }
    for (const auto& argument : task.task_arguments) {
        if (argument.actual) {
            arguments.push_back(*argument.actual);
        }
    }
    const auto text
        = format_constant_text(
            specialization, task.output_text, arguments, values, error);
    if (!text) {
        return false;
    }
    using Severity = semantic::sv::AssertionSeverity;
    const auto severity = task.assertion_severity;
    const std::string_view name = severity == Severity::note ? "$info"
        : severity == Severity::warning                       ? "$warning"
        : severity == Severity::failure                       ? "$fatal"
                                                              : "$error";
    auto& effect = effects.emplace_back();
    effect.severity = static_cast<semantic::SpecializedHirConstantEffectSeverity>(
        severity);
    effect.code = code;
    effect.message = std::string { name } + " during " + std::string { context };
    if (!text->empty()) {
        effect.message += ": " + *text;
    }
    effect.source = task.source;
    return true;
}

std::optional<std::string> evaluate_hir_systemverilog_string(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    std::string error;
    const auto value
        = evaluate_hir_systemverilog_value(specialization, expression, error);
    return value && !value->scalar
            && (value->text
                || hir_systemverilog_text_expression(specialization, expression))
        ? std::optional { constant_text(*value) }
        : std::nullopt;
}

std::optional<std::string> evaluate_hir_systemverilog_string_declaration(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::DeclarationId declaration)
{
    const auto view = specialization.find_declaration(declaration);
    if (!view || view->systemverilog == nullptr
        || !specialization.design().systemverilog_constant_declaration(
            declaration)) {
        return std::nullopt;
    }
    std::string error;
    const auto value = evaluate_hir_systemverilog_declaration_value(
        specialization, declaration, error);
    const auto& record = *view->systemverilog;
    return value && !value->scalar
            && (value->text
                || (record.initializer
                    && (!record.type || record.type->type_of_value())
                    && hir_systemverilog_text_expression(
                        specialization, *record.initializer)))
        ? std::optional { constant_text(*value) }
        : std::nullopt;
}

} // namespace fsim::elaboration
