// SPDX-License-Identifier: Apache-2.0
#include "coverage_class_objects.hpp"

#include "coverage_instance_code.hpp"
#include "fsim/frontend/coverage_identity.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/symbol.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace fsim::frontend {

namespace {

    using support::ExpressionMarker;

    [[nodiscard]] Type handle_type()
    {
        auto type = systemverilog_builtin_type(ValueDomain::Unknown,
            support::SystemVerilogBuiltinType::chandle, std::nullopt, false);
        type.systemverilog_scalar = SystemVerilogScalarKind::Chandle;
        return type;
    }

    [[nodiscard]] Expression named(const std::string& name, const SourceSpan& span)
    {
        return { ExpressionKind::Identifier, name, { }, span };
    }

    [[nodiscard]] const std::vector<FunctionArgument>& constructor_formals(
        const SystemVerilogCovergroupDeclaration& covergroup)
    {
        static const std::vector<FunctionArgument> none;
        return covergroup.constructor_function
            ? covergroup.constructor_function->arguments : none;
    }

    // What of the covergroup fsim does not construct; empty when it does. Such
    // a covergroup has no members, and its `new` is refused.
    [[nodiscard]] std::string_view not_constructed(
        const SystemVerilogCovergroupDeclaration& covergroup)
    {
        if (covergroup.extends_parent)
            return class_covergroup_extends;
        if (covergroup.sampling
            && covergroup.sampling->kind
                == SystemVerilogCovergroupSamplingKind::Event)
            return "a clocking event (IEEE 1800-2023 19.3)";
        if (std::ranges::any_of(constructor_formals(covergroup),
                &FunctionArgument::reference))
            return "a ref formal (IEEE 1800-2023 19.3)";
        return { };
    }

    // Whether the covergroup has members (declare_class_covergroups made them).
    [[nodiscard]] bool declared_object(
        const SystemVerilogClassDeclaration& declaration,
        const SystemVerilogCovergroupDeclaration& covergroup)
    {
        const auto sample = class_covergroup_method(covergroup.name, { }, CovergroupMethod::sample);
        return std::ranges::find(declaration.methods, sample,
                   &SystemVerilogClassMethod::name)
            != declaration.methods.end();
    }

    void add_property(SystemVerilogClassDeclaration& declaration,
        std::string name, Type type, const SourceSpan& span)
    {
        SystemVerilogClassProperty property;
        property.declaration = VariableDeclaration {
            std::move(name), std::move(type), std::nullopt, span };
        property.span = span;
        declaration.properties.push_back(std::move(property));
    }

    SystemVerilogClassMethod& add_method(
        SystemVerilogClassDeclaration& declaration, std::string name,
        Type result, const SourceSpan& span)
    {
        SystemVerilogClassMethod method;
        method.name = std::move(name);
        method.identity_path = declaration.identity_path.child(method.name);
        method.canonical_identity = support::spelled(method.identity_path);
        method.library = declaration.library;
        method.compilation_unit_identity
            = declaration.compilation_unit_identity;
        method.standard_revision = declaration.standard_revision;
        method.verilog_compatibility_profile
            = declaration.verilog_compatibility_profile;
        method.kind = SystemVerilogClassMethodKind::Function;
        method.lifetime = SystemVerilogClassLifetime::Automatic;
        method.return_type = std::move(result);
        method.span = span;
        declaration.methods.push_back(std::move(method));
        return declaration.methods.back();
    }

    // `get_inst_coverage()` and `get_coverage()` of the item `item` (0 for the
    // covergroup), a real percentage (19.8, 19.9).
    void add_queries(SystemVerilogClassDeclaration& declaration,
        const SystemVerilogCovergroupDeclaration& covergroup,
        const std::string& type_identity, const std::string_view name,
        const std::size_t item)
    {
        const auto& span = covergroup.span;
        auto real = systemverilog_builtin_type(ValueDomain::Bit2,
            support::SystemVerilogBuiltinType::real, std::nullopt, true);
        real.systemverilog_scalar = SystemVerilogScalarKind::Real;
        for (const bool instance : { true, false }) {
            Expression query { ExpressionKind::Call, { }, { }, span };
            query.marker = instance ? ExpressionMarker::sv_coverage_query_instance
                                    : ExpressionMarker::sv_coverage_query_type;
            query.operands.push_back({ ExpressionKind::IntegerLiteral,
                std::to_string(item), { }, span });
            if (instance)
                query.operands.push_back(named(covergroup.name, span));
            else
                query.marker_argument = type_identity;
            query.call_result_width = 64;
            query.call_result_domain = ValueDomain::Bit2;
            query.systemverilog_scalar_kind = SystemVerilogScalarKind::Real;
            Statement result;
            result.kind = StatementKind::Return;
            result.value = std::move(query);
            result.span = span;
            auto& method = add_method(declaration,
                class_covergroup_method(covergroup.name, name,
                    instance ? CovergroupMethod::get_inst_coverage
                             : CovergroupMethod::get_coverage),
                real, span);
            method.is_static = !instance;
            method.statements.push_back(std::move(result));
        }
    }

    void construct_statements(SystemVerilogClassDeclaration& declaration,
        std::vector<Statement>& statements,
        std::vector<Diagnostic>& diagnostics);

    void construct_statement(SystemVerilogClassDeclaration& declaration,
        Statement& statement, std::vector<Diagnostic>& diagnostics)
    {
        construct_statements(declaration, statement.statements, diagnostics);
        construct_statements(declaration, statement.else_statements, diagnostics);
        construct_statements(declaration, statement.loop_initializations, diagnostics);
        for (auto& alternative : statement.case_alternatives)
            construct_statements(declaration, alternative.statements, diagnostics);
        if (statement.kind != StatementKind::Assignment
            || !is_new_expression(statement.value)
            || statement.target.kind != ExpressionKind::Identifier) {
            return;
        }
        // `cg` or `this.cg`.
        const auto& components = statement.target.name_components;
        if (components.size() > 2U
            || (components.size() == 2U
                && !support::systemverilog_this(components[0U].name))) {
            return;
        }
        const std::string_view target = components.empty()
            ? statement.target.text : components.back().name;
        const auto covergroup = std::ranges::find_if(declaration.covergroups,
            [&](const SystemVerilogCovergroupDeclaration& candidate) {
                return target == candidate.name
                    && (declared_object(declaration, candidate)
                        || !not_constructed(candidate).empty());
            });
        if (covergroup == declaration.covergroups.end())
            return;
        if (const auto what = not_constructed(*covergroup); !what.empty()) {
            report_class_covergroup_not_constructed(
                what, statement.span, diagnostics);
            statement.kind = StatementKind::Null;
            return;
        }
        covergroup->constructed = true;
        auto construction = coverage_construction(
            covergroup->name, *covergroup, &statement.value, statement.span);
        Statement block;
        block.kind = StatementKind::Block;
        block.span = statement.span;
        block.statements = std::move(construction.assignments);
        Expression object { ExpressionKind::Call, { }, { }, statement.span };
        object.marker = ExpressionMarker::sv_coverage_new;
        object.marker_argument = class_covergroup_identity(declaration.library,
            declaration.canonical_identity, covergroup->name);
        object.call_result_width = 64;
        object.call_result_domain = ValueDomain::Bit2;
        object.systemverilog_scalar_kind = SystemVerilogScalarKind::Chandle;
        statement.value = std::move(object);
        block.statements.push_back(std::move(statement));
        // The options the definition gives non-constant values are those of
        // the object just made (19.7).
        const auto handle = named(covergroup->name, block.span);
        std::ranges::move(coverage_definition_option_assignments(*covergroup,
                              construction.formals, { }, &handle, block.span,
                              diagnostics),
            std::back_inserter(block.statements));
        statement = std::move(block);
    }

    void construct_statements(SystemVerilogClassDeclaration& declaration,
        std::vector<Statement>& statements,
        std::vector<Diagnostic>& diagnostics)
    {
        if (!support::stack_growth_detail::has_room()) {
            return support::with_stack([&] {
                return construct_statements(declaration, statements, diagnostics);
            });
        }
        for (auto& statement : statements)
            construct_statement(declaration, statement, diagnostics);
    }

} // namespace

void report_class_covergroup_not_constructed(const std::string_view what,
    const SourceSpan& span, std::vector<Diagnostic>& diagnostics)
{
    diagnostics.push_back({ DiagnosticSeverity::Error, "FSIM-SV-SEM-244",
        "fsim does not construct a covergroup of a class with "
            + std::string { what },
        span, span.expansion_stack });
}

std::string class_covergroup_method(const std::string_view covergroup,
    const std::string_view item, const CovergroupMethod method)
{
    return coverage_generated_name(covergroup,
        item.empty() ? std::string { covergroup_method_name(method) }
                     : std::string { item } + ":"
                + std::string { covergroup_method_name(method) });
}

void declare_class_covergroups(SystemVerilogClassDeclaration& declaration)
{
    for (const auto& covergroup : declaration.covergroups) {
        if (declared_object(declaration, covergroup)
            || !not_constructed(covergroup).empty())
            continue;
        const auto& span = covergroup.span;
        const auto& formals = constructor_formals(covergroup);
        add_property(declaration, covergroup.name, handle_type(), span);
        CoverageFormalBindings bindings;
        for (const auto& formal : formals) {
            const auto name = coverage_generated_name(covergroup.name, formal.name);
            bindings.emplace(formal.name, named(name, formal.span));
            add_property(declaration, name, formal.type, formal.span);
        }
        const auto procedural = covergroup.sampling
            && covergroup.sampling->kind
                == SystemVerilogCovergroupSamplingKind::WithFunctionSample;
        auto sample = coverage_sample_statement({ }, covergroup, bindings,
            procedural ? ExpressionMarker::sv_coverage_sample_procedural
                       : ExpressionMarker::sv_coverage_sample_explicit,
            span);
        sample.task_arguments.insert(
            sample.task_arguments.begin(), named(covergroup.name, span));
        Type result;
        set_systemverilog_type_keyword(result, "void");
        auto& method = add_method(declaration,
            class_covergroup_method(covergroup.name, { }, CovergroupMethod::sample),
            result, span);
        if (covergroup.sample_function)
            method.arguments = covergroup.sample_function->arguments;
        for (auto& argument : method.arguments) {
            if (argument.default_value)
                bind_constructor_formals(*argument.default_value, bindings);
        }
        method.statements.push_back(std::move(sample));
        for (const bool start : { true, false }) {
            Statement control;
            control.kind = StatementKind::TaskCall;
            control.span = span;
            control.task_marker = start
                ? ExpressionMarker::sv_coverage_control_start
                : ExpressionMarker::sv_coverage_control_stop;
            control.task_arguments.push_back(named(covergroup.name, span));
            add_method(declaration,
                class_covergroup_method(
                    covergroup.name, { }, start ? CovergroupMethod::start
                                                 : CovergroupMethod::stop),
                result, span)
                .statements.push_back(std::move(control));
        }
        const auto identity = class_covergroup_identity(declaration.library,
            declaration.canonical_identity, covergroup.name);
        add_queries(declaration, covergroup, identity, { }, 0U);
        const auto& items = covergroup.coverage_declarations;
        for (std::size_t index = 0U; index < items.size(); ++index) {
            if (!items[index].name.empty())
                add_queries(declaration, covergroup, identity,
                    items[index].name, index + 1U);
        }
    }
}

void construct_class_covergroups(SystemVerilogClassDeclaration& declaration,
    std::vector<Diagnostic>& diagnostics)
{
    if (declaration.covergroups.empty())
        return;
    for (auto& method : declaration.methods)
        construct_statements(declaration, method.statements, diagnostics);
}

} // namespace fsim::frontend
