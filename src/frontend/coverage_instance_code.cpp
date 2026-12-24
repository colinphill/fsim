// SPDX-License-Identifier: Apache-2.0
#include "coverage_instance_code.hpp"

#include "fsim/frontend/coverage_options.hpp"

#include <array>
#include <algorithm>
#include <utility>

namespace fsim::frontend {

bool is_new_expression(const Expression& expression)
{
    return expression.kind == ExpressionKind::Call
        && (expression.marker == support::ExpressionMarker::sv_new
            || expression.marker
                == support::ExpressionMarker::sv_new_constructor);
}

// The name of what a covergroup instance's constructor or sample formals
// became in its unit. No identifier of the source spells it (`<`), and it
// starts as a declaration's name does, not as a system name or literal.
std::string coverage_generated_name(
    const std::string_view instance,
    const std::string_view role)
{
    return "covergroup<" + std::string { instance } + ":" + std::string { role } + ">";
}

// The generated name of a formal of an instance's sample method: its own
// name could hide what a `ref` formal of the constructor denotes.
namespace {

    constexpr std::array covergroup_methods {
        std::pair { std::string_view { "sample" }, CovergroupMethod::sample },
        std::pair { std::string_view { "start" }, CovergroupMethod::start },
        std::pair { std::string_view { "stop" }, CovergroupMethod::stop },
        std::pair { std::string_view { "get_inst_coverage" },
            CovergroupMethod::get_inst_coverage },
        std::pair { std::string_view { "get_coverage" },
            CovergroupMethod::get_coverage },
    };

} // namespace

std::optional<CovergroupMethod> covergroup_method_named(
    const std::string_view name)
{
    const auto found = std::ranges::find(covergroup_methods, name,
        &decltype(covergroup_methods)::value_type::first);
    return found == covergroup_methods.end()
        ? std::nullopt : std::optional { found->second };
}

std::string_view covergroup_method_name(const CovergroupMethod method)
{
    return covergroup_methods.at(static_cast<std::size_t>(method)).first;
}

std::string coverage_sample_formal_name(
    const std::string_view instance,
    const std::string_view formal)
{
    return coverage_generated_name(
        instance, "sample:" + std::string { formal });
}

CoverageConstruction coverage_construction(
    const std::string_view instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const Expression* const construction,
    const SourceSpan& span)
{
    CoverageConstruction result;
    if (!declaration.constructor_function)
        return result;
    const auto& formals = declaration.constructor_function->arguments;
    std::vector<const Expression*> actuals(formals.size());
    for (std::size_t index = 0U; index < formals.size(); ++index) {
        if (formals[index].default_value)
            actuals[index] = &*formals[index].default_value;
    }
    if (construction != nullptr) {
        const auto& operands = construction->operands;
        for (std::size_t index = 0U; index < operands.size(); ++index) {
            auto formal = index;
            if (index < construction->call_argument_names.size()
                && !construction->call_argument_names[index].empty()) {
                formal = static_cast<std::size_t>(std::distance(
                    formals.begin(),
                    std::ranges::find(formals,
                        construction->call_argument_names[index],
                        &FunctionArgument::name)));
            }
            if (formal < formals.size() && operands[index].valid())
                actuals[formal] = &operands[index];
        }
    }
    for (std::size_t index = 0U; index < formals.size(); ++index) {
        const auto& formal = formals[index];
        if (actuals[index] == nullptr)
            continue;
        if (formal.reference) {
            result.formals.emplace(formal.name, *actuals[index]);
            continue;
        }
        const auto name = coverage_generated_name(instance, formal.name);
        const Expression variable {
            ExpressionKind::Identifier, name, { }, span
        };
        result.formals.emplace(formal.name, variable);
        result.variables.emplace_back(
            name, formal.type, std::nullopt, formal.span);
        Statement assignment;
        assignment.kind = StatementKind::Assignment;
        assignment.assignment_kind = AssignmentKind::Blocking;
        assignment.target = variable;
        assignment.value = *actuals[index];
        assignment.span = span;
        result.assignments.push_back(std::move(assignment));
    }
    return result;
}

// Replaces each identifier of `expression` that names a constructor
// formal by what the formal denotes.
void bind_constructor_formals(
    Expression& expression, const CoverageFormalBindings& formals)
{
    if (expression.kind == ExpressionKind::Identifier) {
        if (const auto found = formals.find(expression.text);
            found != formals.end()) {
            expression = found->second;
            return;
        }
        // A selected member of a formal.
        if (expression.name_components.size() > 1U) {
            auto& root = expression.name_components.front();
            const auto found = formals.find(root.name);
            if (found != formals.end()
                && found->second.kind == ExpressionKind::Identifier
                && found->second.name_components.empty()) {
                expression.text.replace(
                    0U, root.name.size(), found->second.text);
                root.name = found->second.text;
            }
        }
    }
    for (auto& operand : expression.operands)
        bind_constructor_formals(operand, formals);
}

// The statement that samples `instance`: its actuals are the values of
// the coverpoints in declaration order, then the values of the guards of
// each coverpoint and cross in declaration order, in the order of
// systemverilog_coverage_guards (IEEE 1800-2023 19.5, 19.6, 19.8).
Statement coverage_sample_statement(
    const std::string_view identity,
    const SystemVerilogCovergroupDeclaration& declaration,
    const CoverageFormalBindings& formals,
    const support::ExpressionMarker trigger,
    const SourceSpan& span)
{
    Statement sample;
    sample.kind = StatementKind::TaskCall;
    sample.task_marker = trigger;
    sample.task_marker_argument = identity;
    sample.span = span;
    const auto add = [&](Expression value) {
        bind_constructor_formals(value, formals);
        sample.task_arguments.push_back(std::move(value));
    };
    for (const auto& item : declaration.coverage_declarations) {
        if (item.expression)
            add(*item.expression);
    }
    for (const auto& item : declaration.coverage_declarations) {
        for (const auto& guard : item.guards) {
            // The truth of the guard as a condition (12.4).
            auto negated = Expression {
                ExpressionKind::Unary, "!", { guard }, guard.span
            };
            add(Expression { ExpressionKind::Unary, "!",
                { std::move(negated) }, guard.span });
        }
    }
    return sample;
}

std::optional<SystemVerilogCoverageOption> coverage_instance_option(
    const SystemVerilogCovergroupDeclaration& declaration,
    const std::uint32_t item, const std::string_view member,
    const std::string_view selected, const SourceSpan& span,
    std::vector<Diagnostic>& diagnostics)
{
    const auto option = systemverilog_coverage_option(member);
    const auto level = systemverilog_coverage_option_level(declaration, item);
    if (option && level
        && systemverilog_coverage_option_allowed(*option, *level)) {
        return option;
    }
    diagnostics.push_back({ DiagnosticSeverity::Error, "FSIM-SV-SEM-269",
        "'" + std::string { member } + "' is not an instance option of "
            + (item == 0U ? "covergroup" : "coverage item") + " '"
            + std::string { selected } + "'",
        span, span.expansion_stack });
    return std::nullopt;
}

bool check_coverage_option_assignment(const Statement& statement,
    const bool type_scope, const SystemVerilogCoverageOption option,
    const bool procedural, std::vector<Diagnostic>& diagnostics)
{
    std::string refused;
    if (!procedural) {
        refused = std::string { type_scope ? "covergroup type option '"
                                           : "covergroup option '" }
            + std::string { systemverilog_coverage_option_name(option) }
            + "' can only be set in the covergroup definition";
    } else if (statement.assignment_kind != AssignmentKind::Blocking
        && statement.assignment_kind != AssignmentKind::NonBlocking) {
        refused = "a covergroup option is set by a blocking or nonblocking "
                  "procedural assignment";
    } else if (statement.procedural_assignment_control
        != ProceduralAssignmentControl::None) {
        refused = "fsim does not apply an intra-assignment timing control to "
                  "a covergroup option assignment";
    } else {
        return true;
    }
    diagnostics.push_back({ DiagnosticSeverity::Error, "FSIM-SV-SEM-269",
        std::move(refused), statement.span, statement.span.expansion_stack });
    return false;
}

Expression coverage_option_literal(
    const std::uint64_t value, const SourceSpan& span)
{
    return Expression {
        ExpressionKind::IntegerLiteral, std::to_string(value), { }, span
    };
}

Expression coverage_option_read(const bool type_scope,
    const std::string& identity, const std::uint32_t item,
    const SystemVerilogCoverageOption option, const Expression* const object,
    const SourceSpan& span)
{
    std::vector<Expression> operands { coverage_option_literal(item, span),
        coverage_option_literal(static_cast<std::uint64_t>(option), span) };
    if (object != nullptr)
        operands.push_back(*object);
    auto read = marked_expression(
        type_scope ? support::ExpressionMarker::sv_coverage_type_option
                   : support::ExpressionMarker::sv_coverage_option,
        identity, std::move(operands), span);
    if (systemverilog_coverage_option_string(option)) {
        read.call_result_domain = ValueDomain::String;
        return read;
    }
    const bool bit = support::coverage_option_bit(option);
    read.call_result_width = bit ? 1U : 32U;
    read.call_result_domain = bit ? ValueDomain::Bit2 : ValueDomain::Integer;
    read.call_result_signed = !bit;
    return read;
}

Statement coverage_option_assignment(const std::string& identity,
    const bool type_scope, const std::uint32_t item,
    const SystemVerilogCoverageOption option, Expression value,
    const Expression* const object, const bool nonblocking,
    const SourceSpan& span)
{
    Statement assignment;
    assignment.kind = StatementKind::TaskCall;
    assignment.assignment_kind = nonblocking ? AssignmentKind::NonBlocking
                                             : AssignmentKind::Blocking;
    assignment.task_marker = type_scope
        ? support::ExpressionMarker::sv_coverage_type_option_assign
        : support::ExpressionMarker::sv_coverage_option_assign;
    assignment.task_marker_argument = identity;
    assignment.task_arguments.push_back(coverage_option_literal(item, span));
    assignment.task_arguments.push_back(
        coverage_option_literal(static_cast<std::uint64_t>(option), span));
    assignment.task_arguments.push_back(std::move(value));
    if (object != nullptr)
        assignment.task_arguments.push_back(*object);
    assignment.span = span;
    return assignment;
}

std::vector<Statement> coverage_definition_option_assignments(
    const SystemVerilogCovergroupDeclaration& declaration,
    const CoverageFormalBindings& formals, const std::string& identity,
    const Expression* const object, const SourceSpan& span,
    std::vector<Diagnostic>& diagnostics)
{
    std::vector<Statement> result;
    const auto assign = [&](const std::uint32_t item,
                            const SystemVerilogCovergroupOptionAssignment&
                                assignment) {
        if (assignment.scope != SystemVerilogCovergroupOptionScope::Instance
            || assignment.evaluated_value || assignment.evaluated_text
            || assignment.evaluated_real_bits) {
            return;
        }
        const auto option = systemverilog_coverage_option(assignment.name);
        if (!option)
            return;
        // The value is the expression the definition wrote (19.7), as the
        // parser read it.
        if (!assignment.value_expression.valid()) {
            diagnostics.push_back({ DiagnosticSeverity::Error,
                "FSIM-SV-SEM-269",
                "covergroup option '" + assignment.name
                    + "' has no value expression",
                assignment.span, assignment.span.expansion_stack });
            return;
        }
        auto value = assignment.value_expression;
        bind_constructor_formals(value, formals);
        result.push_back(coverage_option_assignment(identity, false, item,
            *option, std::move(value), object, false, span));
    };
    // The items without a value of their own take the covergroup's.
    const auto assign_default = [&](const SystemVerilogCoverageOption option) {
        const auto& items = declaration.coverage_declarations;
        for (std::uint32_t item = 1U; item <= items.size(); ++item) {
            const auto level = systemverilog_coverage_option_level(
                declaration, item);
            if (level && systemverilog_coverage_option_allowed(option, *level)
                && std::ranges::none_of(items[item - 1U].option_assignments,
                    [&](const auto& own) {
                        return own.scope
                            == SystemVerilogCovergroupOptionScope::Instance
                            && systemverilog_coverage_option(own.name) == option;
                    })) {
                result.push_back(coverage_option_assignment(identity, false,
                    item, option,
                    coverage_option_read(
                        false, identity, 0U, option, object, span),
                    object, false, span));
            }
        }
    };
    for (const auto& assignment : declaration.option_assignments) {
        const auto assigned = result.size();
        assign(0U, assignment);
        const auto option = systemverilog_coverage_option(assignment.name);
        if (result.size() != assigned && option
            && systemverilog_coverage_option_is_item_default(*option)) {
            assign_default(*option);
        }
    }
    for (std::size_t index = 0U;
        index < declaration.coverage_declarations.size(); ++index) {
        for (const auto& assignment :
            declaration.coverage_declarations[index].option_assignments) {
            assign(static_cast<std::uint32_t>(index + 1U), assignment);
        }
    }
    return result;
}

} // namespace fsim::frontend
