// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_constant_name.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"

#include <algorithm>
#include <vector>

namespace fsim::semantic {
namespace {

/// Whether `scope` lies in a class or package body: one lowered for a
/// caller's specialization (a method called through a handle, a package
/// subprogram) keeps its lexical constants (IEEE 1800-2017 8.10, 26.3).
[[nodiscard]] bool class_or_package_body(
    const SpecializedHirUnit& specialization,
    const ScopeId scope)
{
    const auto& design = specialization.design();
    std::optional<ScopeId> current { scope };
    // Each step moves to the parent scope, so the walk ends.
    while (current) {
        const auto* record = design.find_scope(*current);
        if (record == nullptr) {
            return false;
        }
        // BD2 E1 R2: any class declared in this scope.
        if (!design.systemverilog_classes_in_scope(record->id).empty()) {
            return true;
        }
        const auto unit = design.find_unit(record->unit);
        if (unit && unit->systemverilog != nullptr
            && unit->systemverilog->kind
                == sv::UnitKind::package) {
            return true;
        }
        current = record->parent;
    }
    return false;
}

/// Whether an expression is written in an instance of a bind directive: it
/// originates from the directive (IEEE 1800-2023 23.11).
[[nodiscard]] bool bind_actual(const CompiledDesign& design,
    const sv::Expression& expression)
{
    const auto* const scope = design.find_scope(expression.scope);
    const auto unit = scope != nullptr
        ? design.find_unit(scope->unit) : std::nullopt;
    if (!unit || unit->systemverilog == nullptr
        || unit->systemverilog->binds.empty()) {
        return false;
    }
    const auto& origins = design.semantics.origins();
    std::optional<OriginId> origin { expression.origin };
    // Each step moves to the parent origin, so the walk ends.
    while (origin && origin->valid() && origin->value() < origins.size()) {
        if (std::ranges::any_of(unit->systemverilog->binds,
                [&](const sv::BindDirective& bind) {
                    return bind.origin == *origin;
                })) {
            return true;
        }
        origin = origins[origin->value()].parent;
    }
    return false;
}

/// Whether `declaration`, a formal argument or variable, is known to end
/// before `expression`: only then does it hide a constant of its name (IEEE
/// 1800-2023 6.21, 23.9). `function [w-1:0] f; input [w-1:0] w;` reads the
/// constant w twice. Positions in different files or macro expansions have no
/// known order.
[[nodiscard]] bool precedes_reference(const CompiledDesign& design,
    const sv::Declaration& declaration, const sv::Expression& expression)
{
    const auto* const declared
        = find_source_span(design.semantics, declaration.source);
    const auto* const written
        = find_source_span(design.semantics, expression.source);
    return declared != nullptr && written != nullptr
        && declared->file == written->file
        && declared->expansion == written->expansion
        && declared->end <= written->begin;
}

} // namespace

std::optional<DeclarationId> resolve_systemverilog_constant_name(
    const SpecializedHirUnit& specialization, const sv::Expression& expression,
    const std::string_view dotted_root)
{
    const auto selected = expression.referenced_name
        ? expression.referenced_name->selected
        : std::optional<DeclarationId> { };
    if (selected
        && specialization.design().systemverilog_constant_declaration(
            *selected)) {
        // The actuals of a bind instance are read as if the instantiation
        // were written in its target (IEEE 1800-2023 23.11).
        if (!bind_actual(specialization.design(), expression)) {
            return selected;
        }
        const auto rebound = CompiledDesignResolver { specialization }
                                 .resolve_systemverilog_constant(
                                     sv::expression_path(expression),
                                     specialization.scope(),
                                     sv::reference_order(expression))
                                 .unique();
        if (rebound) {
            return rebound;
        }
        return selected;
    }

    // A bind actual is parsed in the directive's lexical scope before its
    // target occurrence is known. A target parameter name can consequently
    // carry an implicit-net placeholder in the immutable HIR. Re-resolve only
    // such a net, any other name of a bind actual (23.11) and a name not
    // declared yet in the effective target specialization: a formal argument
    // or variable hides a constant of the same name (23.9), and real lexical
    // and package constants retain their linked declaration. A class
    // or package body resolves from its own scope first, then (for names a
    // compilation-unit import provides) from the specialization's.
    if (selected && !bind_actual(specialization.design(), expression)) {
        const auto declaration = specialization.find_declaration(*selected);
        if (declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->form != sv::DeclarationForm::net
            && precedes_reference(specialization.design(),
                *declaration->systemverilog, expression)) {
            return selected;
        }
    }
    const auto source_order = sv::reference_order(expression);
    std::vector<ScopeId> lookup_scopes;
    if (class_or_package_body(specialization, expression.scope)) {
        lookup_scopes.push_back(expression.scope);
    }
    lookup_scopes.push_back(specialization.scope());
    for (const auto lookup_scope : lookup_scopes) {
        if (const auto rebound
            = CompiledDesignResolver { specialization }
                  .resolve_systemverilog_constant(
                      sv::expression_path(expression), lookup_scope, source_order)
                  .unique()) {
            return rebound;
        }
    }
    // `P.m` selects a member of the structure constant P (IEEE 1800-2017
    // 7.2.1); evaluate_name slices the member.
    if (!selected && !dotted_root.empty()) {
        for (const auto lookup_scope : lookup_scopes) {
            if (const auto prefix
                = CompiledDesignResolver { specialization }
                      .resolve_systemverilog_constant(
                          sv::root_path(expression, dotted_root),
                          lookup_scope, source_order)
                      .unique()) {
                return prefix;
            }
        }
    }
    return selected;
}

namespace {

    template <typename Wanted>
    [[nodiscard]] std::vector<const sv::ClassDeclaration*> base_class_path(
        const CompiledDesign& design, const sv::ClassDeclaration& derived,
        const Wanted& wanted)
    {
        std::vector<const sv::ClassDeclaration*> path { &derived };
        while (!wanted(*path.back())) {
            const auto& base = path.back()->base;
            const auto* const next = base
                ? design.systemverilog_class_with_declaration_identity(
                      base->declaration_identity)
                : nullptr;
            if (next == nullptr
                || std::ranges::find(path, next) != path.end()) {
                return { };
            }
            path.push_back(next);
        }
        return path;
    }

} // namespace

std::vector<const sv::ClassDeclaration*> systemverilog_base_class_path(
    const CompiledDesign& design, const sv::ClassDeclaration& derived,
    const sv::ClassDeclaration& owner)
{
    return base_class_path(design, derived,
        [&](const sv::ClassDeclaration& base) { return &base == &owner; });
}

std::vector<const sv::ClassDeclaration*> systemverilog_base_class_path(
    const CompiledDesign& design, const sv::ClassDeclaration& derived,
    const DeclarationId declaration)
{
    return base_class_path(design, derived, [&](const sv::ClassDeclaration& base) {
        return std::ranges::find(base.parameters, declaration,
                   &sv::ClassParameter::declaration) != base.parameters.end()
            || std::ranges::find(base.properties, declaration,
                   &sv::ClassProperty::declaration) != base.properties.end();
    });
}

} // namespace fsim::semantic
