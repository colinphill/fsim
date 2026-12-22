// SPDX-License-Identifier: Apache-2.0
// The values a design element instance gives the actuals of a class type
// (IEEE 1800-2023 8.25, 23.2.2): `C #(N) c;` in a module reads the instance's
// N. The class specializer binds them (ClassSpecializationIndex::specialize).
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/support/systemverilog_real_text.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fsim::semantic::sv {

namespace {

std::atomic<SystemVerilogTypedConstant> shared_typed_constant { nullptr };

} // namespace

void set_systemverilog_typed_constant(
    const SystemVerilogTypedConstant evaluator) noexcept
{
    shared_typed_constant.store(evaluator, std::memory_order_release);
}

std::optional<ClassInstanceActual> class_scope_value(
    const SpecializedHirUnit& unit, const ExpressionId expression,
    const std::span<const SpecializedHirActualIdentity> actuals,
    const TypeReference* const declared)
{
    if (actuals.empty()) {
        return class_instance_value(unit, expression, declared);
    }
    const auto scope = unit.with_class_scope_actuals(actuals);
    return scope != nullptr
        ? class_instance_value(*scope, expression, declared)
        : std::nullopt;
}

std::optional<ClassInstanceActual> class_instance_value(
    const SpecializedHirUnit& unit, const ExpressionId expression,
    const TypeReference* const declared)
{
    if (const auto text = unit.evaluate_string_expression(expression)) {
        return ClassInstanceActual { expression, false, true, false, *text };
    }
    const auto evaluate = shared_typed_constant.load(std::memory_order_acquire);
    return evaluate != nullptr ? evaluate(unit, expression, declared)
                               : std::nullopt;
}

ClassInstanceValue class_values_in(const SpecializedHirUnit& unit)
{
    return [&unit](const ExpressionId expression,
               const std::span<const SpecializedHirActualIdentity> actuals,
               const TypeReference* const declared) {
        return class_scope_value(unit, expression, actuals, declared);
    };
}

ClassInstanceValue class_values_in(const SpecializedHirUnit& unit,
    const std::string_view declaration_identity)
{
    const auto* const declaration
        = unit.design().systemverilog_class_with_declaration_identity(
            declaration_identity);
    const auto* const scope = declaration != nullptr
        ? unit.design().find_scope(declaration->scope) : nullptr;
    return scope != nullptr && scope->unit == unit.unit()
        ? class_values_in(unit) : ClassInstanceValue { };
}

std::optional<ClassSpecializationId> specialize_in_instance(
    ClassSpecializationIndex& index, const SpecializedHirUnit& unit,
    const TypeReference& named,
    const std::optional<ClassSpecializationId> context,
    const SourceSpanId source, const bool or_running)
{
    const bool from_class = selected_from_class(named);
    if (named.class_identity.empty() && !from_class) {
        return std::nullopt;
    }
    // A typedef's own type is specialized as written (a qualified `p::k_t h`
    // whose actuals read the package's names, 26.3).
    const auto& type = named_class_type(unit.design().systemverilog_hir, named);
    const auto values = class_instance_actuals(unit, type);
    if (values.empty() && !or_running && &type == &named && !from_class
        && type.class_owner.empty()
        && index.generate_iterators(type.class_identity).empty()) {
        return std::nullopt;
    }
    return index.specialize(
        type, context, source, values, class_values_in(unit));
}

std::vector<ClassInstanceActual> class_instance_actuals(
    const SpecializedHirUnit& unit, const TypeReference& written)
{
    std::vector<ClassInstanceActual> values;
    // A typedef's actuals are read where it declares them (6.18).
    const auto& type
        = named_class_type(unit.design().systemverilog_hir, written);
    // Those of the class it is selected from, then its own.
    if (!type.class_owner.empty()) {
        values = class_instance_actuals(unit, type.class_owner.front());
    }
    if (selected_from_class(type)) {
        if (!type.class_owner.empty()) {
            return values;
        }
        const auto* const named
            = unit.design().systemverilog_hir.find_type(type.target.target);
        return named != nullptr
            ? class_instance_actuals(unit, named->base) : values;
    }
    if (type.class_identity.empty()
        || type.interface_parameter_actuals.empty()) {
        return values;
    }
    const auto& design = unit.design();
    // Any class of the design declaring the parameter (BD2 E1 R1b: the
    // hub's class-parameter index, exactly the old any-class walk).
    const auto class_parameter = [&](const DeclarationId id) {
        const bool result
            = design.systemverilog_class_parameter(id).has_value();
        return result;
    };
    // Whether the expression reads a parameter of the instance. Each
    // expression is visited once, so the walk ends on any finite graph.
    std::set<ExpressionId> visited;
    std::function<bool(ExpressionId)> reads_instance_parameter;
    reads_instance_parameter = [&](const ExpressionId id) {
        if (!visited.insert(id).second) {
            return false;
        }
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr) {
            return false;
        }
        const auto& expression = *record->systemverilog;
        // An actual written outside the instance's unit (a typedef of the
        // compilation unit or of a package, `typedef C #(A) u_t`) binds its
        // names where it is written (IEEE 1800-2023 3.12.1, 26.3): it reads
        // no parameter of the instance, wherever the typedef is used.
        if (const auto* const scope = design.find_scope(expression.scope);
            scope != nullptr && scope->unit != unit.unit()) {
            return false;
        }
        // A name linking left unbound (a constant of the compilation unit,
        // declared by another object) is looked up where it is used.
        std::optional<DeclarationId> selected = expression.referenced_name
            ? expression.referenced_name->selected
            : std::nullopt;
        if (!selected && expression.kind == ExpressionKind::name
            && expression.referenced_name) {
            selected = CompiledDesignResolver { unit }
                           .resolve_systemverilog_expression(id)
                           .unique();
        }
        if (selected) {
            const auto declaration = *selected;
            const auto view = unit.find_declaration(declaration);
            if (view && view->systemverilog != nullptr
                && (view->systemverilog->form == DeclarationForm::parameter
                    || view->systemverilog->form
                        == DeclarationForm::local_parameter)
                && !class_parameter(declaration)) {
                return true;
            }
        }
        // A call of a user constant function (IEEE 1800-2023 13.4.3) folds
        // in the instance, where the function's body is available.
        if (expression.kind == ExpressionKind::call
            && !expression.text.empty() && expression.call_kind != semantic::sv::CallKind::system
            && expression.marker == support::ExpressionMarker::none
            && expression.text.front() != '.') {
            return true;
        }
        return std::ranges::any_of(expression.operands,
            [&](const ExpressionId operand) {
                return reads_instance_parameter(operand);
            });
    };
    // A type actual written as a dependent name `V::t` (analysis marks it
    // class-scoped), V a type parameter of the instance rather than of a
    // class (whose specialization binds it): the type it denotes in the
    // instance, resolved in the unit V's class actuals derive (IEEE
    // 1800-2023 8.25.1, 6.20.3).
    const auto dependent_type = [&](const ExpressionId id)
        -> std::optional<ClassInstanceActual> {
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr
            || !record->systemverilog->referenced_name) {
            return std::nullopt;
        }
        const auto& expression = *record->systemverilog;
        const auto& name = *expression.referenced_name;
        if (name.selected || !name.class_scoped) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { unit };
        TypeReference reference;
        sv::set_type_target_path(reference, sv::name_path(name));
        reference.target.source = name.source;
        reference.named = true;
        reference.source_order = name.source_order;
        // What analysis stored for the dependent name's qualifier (gate BD2
        // K3): the type parameter V the typedef is selected through.
        reference.qualifier = name.qualifier;
        const auto scoped = resolver.systemverilog_class_scoped_typedef(
            reference, expression.scope);
        if (!scoped || !scoped->declared_type
            || class_parameter(scoped->formal)) {
            return std::nullopt;
        }
        auto type = resolver.systemverilog_dependent_type(
            name, expression.scope);
        if (!type) {
            return std::nullopt;
        }
        ClassInstanceActual actual;
        actual.expression = id;
        actual.type = std::move(*type);
        actual.scope_class = scoped->owner;
        actual.scoped_typedef = *scoped->declared_type;
        return actual;
    };
    // A type actual that names a type parameter of the instance rather
    // than of a class (`C #(U)` in `module m #(type U)`): the type U is
    // bound to in this instance (IEEE 1800-2023 8.25, 23.2.2, 6.20.3),
    // from the declaration analysis stored for the name.
    const auto instance_type_parameter = [&](const ExpressionId id)
        -> std::optional<ClassInstanceActual> {
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr
            || record->systemverilog->kind != ExpressionKind::name
            || !record->systemverilog->referenced_name) {
            return std::nullopt;
        }
        const auto& expression = *record->systemverilog;
        const CompiledDesignResolver resolver { unit };
        const auto selected = expression.referenced_name->selected
            ? expression.referenced_name->selected
            : resolver.resolve_systemverilog_expression(id).unique();
        if (!selected || class_parameter(*selected)) {
            return std::nullopt;
        }
        const auto view = unit.find_declaration(*selected);
        if (!view || view->systemverilog == nullptr
            || view->systemverilog->form != DeclarationForm::type_parameter) {
            return std::nullopt;
        }
        auto reference = named_type_reference(*view->systemverilog);
        reference.target.source = expression.source;
        auto type = resolver.effective_systemverilog_type(
            reference, expression.scope);
        if (!type) {
            return std::nullopt;
        }
        ClassInstanceActual actual;
        actual.expression = id;
        actual.type = std::move(*type);
        return actual;
    };
    // The class type an actual names through a typedef (`Q #(d_t)`): that
    // type's own actuals may read the instance's parameters.
    const auto typedef_type = [&](const ExpressionId id) -> const TypeReference* {
        const auto record = unit.find_expression(id);
        const auto selected = record && record->systemverilog != nullptr
                && record->systemverilog->kind == ExpressionKind::name
                && record->systemverilog->referenced_name
            ? record->systemverilog->referenced_name->selected : std::nullopt;
        const auto view = selected ? unit.find_declaration(*selected) : std::nullopt;
        return view && view->systemverilog != nullptr
                && view->systemverilog->form == DeclarationForm::typedef_declaration
                && view->systemverilog->type
                && view->systemverilog->type->value_form == TypeForm::class_handle
            ? &*view->systemverilog->type : nullptr;
    };
    std::function<void(const TypeReference&)> walk_type;
    walk_type = [&](const TypeReference& reference) {
        for (const auto& actual : named_class_type(
                 design.systemverilog_hir, reference).interface_parameter_actuals) {
            if (actual.type) {
                walk_type(*actual.type);
            }
            if (!actual.expression) {
                continue;
            }
            if (auto type = instance_type_parameter(*actual.expression)) {
                values.push_back(std::move(*type));
                continue;
            }
            if (auto type = dependent_type(*actual.expression)) {
                values.push_back(std::move(*type));
                continue;
            }
            if (const auto* const named = typedef_type(*actual.expression)) {
                walk_type(*named);
                continue;
            }
            visited.clear();
            if (reads_instance_parameter(*actual.expression)) {
                values.emplace_back().expression = *actual.expression;
            }
        }
    };
    walk_type(type);
    return values;
}

} // namespace fsim::semantic::sv
