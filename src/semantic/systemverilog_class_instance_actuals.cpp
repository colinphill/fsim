// SPDX-License-Identifier: Apache-2.0
// The values a design element instance gives the actuals of a class type
// (IEEE 1800-2023 8.25, 23.2.2): `C #(N) c;` in a module reads the instance's
// N. The class specializer binds them (ClassSpecializationIndex::specialize).
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/support/systemverilog_real_text.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fsim::semantic::sv {

std::vector<ClassInstanceActual> class_instance_actuals(
    const SpecializedHirUnit& unit, const TypeReference& type,
    const std::function<std::optional<double>(ExpressionId)>& real_value)
{
    std::vector<ClassInstanceActual> values;
    if (selected_from_class(type)) {
        // The actuals are those of the class it is selected from.
        if (!type.class_owner.empty()) {
            return class_instance_actuals(
                unit, type.class_owner.front(), real_value);
        }
        const auto* const named
            = unit.design().systemverilog_hir.find_type(type.target.target);
        return named != nullptr
            ? class_instance_actuals(unit, named->base, real_value) : values;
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
            visited.clear();
            if (!reads_instance_parameter(*actual.expression)) {
                continue;
            }
            // The whole actual folds in this instance: a real value, an
            // integral value, a string, else a four-state one.
            if (const auto real = real_value
                    ? real_value(*actual.expression)
                    : std::nullopt) {
                values.push_back({ *actual.expression, false, false, true,
                    support::systemverilog_real_text(*real) });
            } else if (const auto value
                = unit.evaluate_integral_expression(*actual.expression)) {
                values.push_back({ *actual.expression, false, false, false,
                    std::to_string(*value) });
            } else if (const auto text
                = unit.evaluate_string_expression(*actual.expression)) {
                values.push_back({ *actual.expression, false, true, false, *text });
            } else if (const auto bits
                = unit.evaluate_systemverilog_bits_expression(
                    *actual.expression)) {
                values.push_back({ *actual.expression, true, false, false,
                    std::to_string(bits->size()) + "'b" + *bits });
            }
        }
    };
    walk_type(type);
    return values;
}

} // namespace fsim::semantic::sv
