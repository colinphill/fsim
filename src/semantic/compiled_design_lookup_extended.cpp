// SPDX-License-Identifier: Apache-2.0
// Gate BD2 E1 scan-free lookup indexes H1-H11 (scan audit 11-21), built per
// section on first use (gate BD2 E2: build_extended_lookup_section), read by
// accessors that never walk a table. Keys are positions, ids, owned strings,
// or views into HIR strings whose storage the section's currency check
// covers (lookup_section_current).
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <string>
#include <string_view>

namespace fsim::semantic {

namespace {

using support::normalized_library;

std::string library_key(const std::string_view library)
{
    return std::string { normalized_library(library) };
}

std::string library_name_key(
    const std::string_view library, const std::string_view name)
{
    std::string key { normalized_library(library) };
    key.push_back('\0');
    key.append(name);
    return key;
}

std::string type_reference_key(
    const SourceSpanId source, const std::string_view spelling)
{
    std::string key = std::to_string(source.value());
    key.push_back('\0');
    key.append(spelling);
    return key;
}

std::string scope_name_key(const ScopeId scope, const std::string_view name)
{
    std::string key = std::to_string(scope.value());
    key.push_back('\0');
    key.append(name);
    return key;
}

template <typename Map, typename Key>
std::span<const std::uint32_t> positions_at(const Map& map, const Key& key) noexcept
{
    const auto found = map.find(key);
    return found == map.end() ? std::span<const std::uint32_t> { }
                              : std::span<const std::uint32_t> { found->second };
}

template <typename Value>
std::span<const Value> vector_at(
    const std::vector<std::vector<Value>>& table, const std::uint32_t index) noexcept
{
    return index < table.size() ? std::span<const Value> { table[index] }
                                : std::span<const Value> { };
}

template <typename Value, typename Map>
std::optional<Value> value_at(const Map& map, const std::uint32_t key) noexcept
{
    const auto found = map.find(key);
    return found == map.end() ? std::optional<Value> { }
                              : std::optional<Value> { found->second };
}

} // namespace

bool CompiledDesign::build_extended_lookup_section(
    LookupIndexes& rebuilt, const LookupSection section) const
{
    const auto& scopes = semantics.scopes();
    const auto scope_count = scopes.size();
    const auto unit_of = [&](const ScopeId scope) -> std::optional<std::uint32_t> {
        if (!scope.valid() || scope.value() >= scope_count) {
            return std::nullopt;
        }
        const auto unit = scopes[scope.value()].unit;
        return unit.valid() && unit.value() < semantics.units().size()
            ? std::optional<std::uint32_t> { unit.value() }
            : std::nullopt;
    };
    const auto add_by_scope = [&](std::vector<std::vector<std::uint32_t>>& table,
                                  const ScopeId scope, const std::uint32_t position) {
        if (scope.valid() && scope.value() < scope_count) {
            table[scope.value()].push_back(position);
        }
    };
    const auto& sv = systemverilog_hir;
    const auto systemverilog_declaration_scopes = [&] {
        std::unordered_map<std::uint32_t, ScopeId> declaration_scopes;
        declaration_scopes.reserve(sv.declarations().size());
        for (const auto& declaration : sv.declarations()) {
            declaration_scopes.try_emplace(declaration.id.value(), declaration.scope);
        }
        return declaration_scopes;
    };
    const auto add_once = [](LookupPositions& positions, const std::uint32_t position) {
        if (positions.empty() || positions.back() != position) {
            positions.push_back(position);
        }
    };

    switch (section) {
    // H2 scope children.
    case LookupSection::scope_children: {
        rebuilt.scope_children.assign(scope_count, { });
        for (const auto& scope : scopes) {
            if (scope.parent && scope.parent->valid()
                && scope.parent->value() < scope_count) {
                rebuilt.scope_children[scope.parent->value()].push_back(scope.id);
            }
        }
        return true;
    }

    // H1 SV unit items.
    case LookupSection::systemverilog_unit_items: {
        rebuilt.systemverilog_unit_items.assign(semantics.units().size(), { });
        const auto add_items = [&](auto member, const auto& records, const auto scope_of) {
            for (std::uint32_t position { }; position < records.size(); ++position) {
                if (const auto unit = unit_of(scope_of(records[position]))) {
                    (rebuilt.systemverilog_unit_items[*unit].*member).push_back(position);
                }
            }
        };
        const auto own_scope = [](const auto& record) { return record.scope; };
        add_items(&CompiledSystemVerilogUnitItems::declarations, sv.declarations(), own_scope);
        add_items(&CompiledSystemVerilogUnitItems::expressions, sv.expressions(), own_scope);
        add_items(&CompiledSystemVerilogUnitItems::statements, sv.statements(), own_scope);
        add_items(&CompiledSystemVerilogUnitItems::processes, sv.processes(), own_scope);
        add_items(&CompiledSystemVerilogUnitItems::instances, sv.instances(), own_scope);
        add_items(&CompiledSystemVerilogUnitItems::classes, sv.classes(), own_scope);
        const auto sv_declaration_scopes = systemverilog_declaration_scopes();
        add_items(&CompiledSystemVerilogUnitItems::types, sv.types(),
            [&](const sv::TypeDefinition& type) {
                const auto found = sv_declaration_scopes.find(type.declaration.value());
                return found == sv_declaration_scopes.end() ? ScopeId { } : found->second;
            });
        return true;
    }

    // H2 per-scope expressions/processes.
    case LookupSection::systemverilog_scope_items: {
        rebuilt.systemverilog_expressions_by_scope.assign(scope_count, { });
        rebuilt.systemverilog_processes_by_scope.assign(scope_count, { });
        for (std::uint32_t position { }; position < sv.expressions().size(); ++position) {
            add_by_scope(rebuilt.systemverilog_expressions_by_scope,
                sv.expressions()[position].scope, position);
        }
        for (std::uint32_t position { }; position < sv.processes().size(); ++position) {
            add_by_scope(rebuilt.systemverilog_processes_by_scope,
                sv.processes()[position].scope, position);
        }
        return true;
    }
    case LookupSection::vhdl_scope_items: {
        rebuilt.vhdl_expressions_by_scope.assign(scope_count, { });
        rebuilt.vhdl_processes_by_scope.assign(scope_count, { });
        for (std::uint32_t position { }; position < vhdl_hir.expressions().size(); ++position) {
            add_by_scope(rebuilt.vhdl_expressions_by_scope,
                vhdl_hir.expressions()[position].scope, position);
        }
        for (std::uint32_t position { }; position < vhdl_hir.processes().size(); ++position) {
            add_by_scope(rebuilt.vhdl_processes_by_scope,
                vhdl_hir.processes()[position].scope, position);
        }
        return true;
    }

    // H3 classes (+ H9, H10 class keys).
    case LookupSection::systemverilog_classes: {
        const auto sv_declaration_scopes = systemverilog_declaration_scopes();
        for (std::uint32_t position { }; position < sv.classes().size(); ++position) {
            const auto& record = sv.classes()[position];
            rebuilt.systemverilog_classes_by_identity[record.canonical_identity]
                .push_back(position);
            rebuilt.systemverilog_classes_by_declaration_identity[
                sv::class_declaration_identity(record)].push_back(position);
            rebuilt.systemverilog_classes_by_name[record.name].push_back(position);
            if (record.scope.valid()) {
                rebuilt.systemverilog_classes_by_scope[record.scope.value()]
                    .push_back(position);
                rebuilt.systemverilog_classes_by_scope_and_name[
                    scope_name_key(record.scope, record.name)].push_back(position);
            }
            if (record.base && !record.base->declaration_identity.empty()) {
                rebuilt.systemverilog_classes_by_base[
                    record.base->declaration_identity].push_back(position);
            }
            rebuilt.systemverilog_classes_by_role[
                static_cast<std::uint32_t>(record.uvm_role)].push_back(position);
            const auto member_scope = [&](const DeclarationId id) {
                const auto found = sv_declaration_scopes.find(id.value());
                if (found != sv_declaration_scopes.end() && found->second.valid()) {
                    rebuilt.systemverilog_class_by_body_scope.try_emplace(
                        found->second.value(), position);
                }
            };
            for (const auto id : record.member_declarations) {
                member_scope(id);
            }
            for (std::uint32_t member { }; member < record.methods.size(); ++member) {
                const auto id = record.methods[member].declaration;
                if (id.valid()) {
                    rebuilt.systemverilog_class_members.try_emplace(id.value(),
                        CompiledSystemVerilogClassMember { position, member, true });
                    member_scope(id);
                }
            }
            for (std::uint32_t member { }; member < record.properties.size(); ++member) {
                const auto id = record.properties[member].declaration;
                if (id.valid()) {
                    rebuilt.systemverilog_class_members.try_emplace(id.value(),
                        CompiledSystemVerilogClassMember { position, member, false });
                    member_scope(id);
                }
            }
        }
        // H9.
        for (std::uint32_t position { }; position < sv.classes().size(); ++position) {
            const auto& record = sv.classes()[position];
            for (const auto& method : record.methods) {
                add_once(rebuilt.systemverilog_classes_by_method_name[method.name], position);
            }
            for (const auto& relation : record.implemented_interfaces) {
                add_once(rebuilt.systemverilog_classes_by_implemented[
                    relation.declaration_identity], position);
            }
            for (const auto& relation : record.extended_interfaces) {
                add_once(rebuilt.systemverilog_classes_by_extended_interface[
                    relation.declaration_identity], position);
            }
            for (std::uint32_t parameter { }; parameter < record.parameters.size(); ++parameter) {
                if (record.parameters[parameter].declaration.valid()) {
                    rebuilt.systemverilog_class_parameters.try_emplace(
                        record.parameters[parameter].declaration.value(),
                        position, parameter);
                }
            }
            for (std::uint32_t member { }; member < record.methods.size(); ++member) {
                if (record.methods[member].declaration.valid()) {
                    rebuilt.systemverilog_member_holders[
                        record.methods[member].declaration.value()].push_back(
                        CompiledSystemVerilogClassMember { position, member, true });
                }
            }
            for (std::uint32_t member { }; member < record.properties.size(); ++member) {
                if (record.properties[member].declaration.valid()) {
                    rebuilt.systemverilog_member_holders[
                        record.properties[member].declaration.value()].push_back(
                        CompiledSystemVerilogClassMember { position, member, false });
                }
            }
            for (std::uint32_t member { }; member < record.properties.size(); ++member) {
                rebuilt.systemverilog_class_properties_by_identity[
                    record.properties[member].canonical_identity].push_back(
                    CompiledSystemVerilogClassMember { position, member, false });
            }
            for (std::uint32_t member { }; member < record.methods.size(); ++member) {
                rebuilt.systemverilog_class_methods_by_identity[
                    record.methods[member].canonical_identity].push_back(
                    CompiledSystemVerilogClassMember { position, member, true });
            }
        }
        // H10 (W4).
        for (std::uint32_t position { }; position < sv.classes().size(); ++position) {
            const auto& record = sv.classes()[position];
            const std::string_view identity { record.canonical_identity };
            for (std::size_t at { }; at + 1U < identity.size(); ++at) {
                if (identity[at] == ':' && identity[at + 1U] == ':') {
                    rebuilt.systemverilog_class_identity_suffixes.emplace(
                        identity.substr(at));
                }
            }
            for (std::uint32_t member { }; member < record.methods.size(); ++member) {
                if (!record.methods[member].profile_identity.empty()) {
                    rebuilt.systemverilog_class_methods_by_profile[
                        record.methods[member].profile_identity].push_back(
                        CompiledSystemVerilogClassMember { position, member, true });
                }
            }
            if (record.generate_owner) {
                rebuilt.systemverilog_classes_by_generate_owner[
                    record.generate_owner->value()].push_back(position);
            }
        }
        return true;
    }

    // H4 units, UDPs, libraries (+ H10 export/bind units, H11 modports).
    case LookupSection::systemverilog_units: {
        for (std::uint32_t position { }; position < sv.units().size(); ++position) {
            const auto& unit = sv.units()[position];
            rebuilt.systemverilog_units_by_name[unit.name].push_back(position);
            rebuilt.systemverilog_units_by_library[library_key(unit.library)]
                .push_back(position);
            rebuilt.systemverilog_units_by_compilation_unit[
                library_name_key(unit.library, unit.compilation_unit_identity)]
                .push_back(position);
            rebuilt.logical_libraries.insert(library_key(unit.library));
        }
        for (std::uint32_t position { }; position < sv.udps().size(); ++position) {
            const auto& udp = sv.udps()[position];
            rebuilt.systemverilog_udps_by_name[library_name_key(udp.library, udp.name)]
                .push_back(position);
            rebuilt.logical_libraries.insert(library_key(udp.library));
        }
        for (std::uint32_t position { }; position < sv.units().size(); ++position) {
            const auto& unit = sv.units()[position];
            if (unit.kind == sv::UnitKind::package && !unit.exports.empty()) {
                rebuilt.systemverilog_export_packages.push_back(position);
            }
            if (unit.kind == sv::UnitKind::compilation_unit
                || unit.kind == sv::UnitKind::bind) {
                rebuilt.systemverilog_bind_units.push_back(position);
            }
        }
        for (const auto& unit : sv.units()) {
            if (unit.kind == sv::UnitKind::interface) {
                for (const auto& modport : unit.modports) {
                    rebuilt.systemverilog_modport_names.insert(modport.name);
                }
            }
        }
        return true;
    }

    // H5 references by owner.
    case LookupSection::references_by_owner: {
        rebuilt.references_by_owner.assign(semantics.units().size(), { });
        for (std::uint32_t position { }; position < references_.size(); ++position) {
            const auto owner = references_[position].owner;
            if (owner.valid() && owner.value() < rebuilt.references_by_owner.size()) {
                rebuilt.references_by_owner[owner.value()].push_back(position);
            }
        }
        return true;
    }

    // H7 reverse maps over both languages' declarations (VHDL first, as
    // the former build: the first owner of a child is kept).
    case LookupSection::declaration_owners: {
        for (const auto& declaration : vhdl_hir.declarations()) {
            for (const auto child : declaration.children) {
                rebuilt.declaration_owners.try_emplace(child.value(), declaration.id);
            }
            if (declaration.nested_scope && declaration.nested_scope->valid()
                && declaration.callable) {
                rebuilt.callables_by_scope.try_emplace(
                    declaration.nested_scope->value(), declaration.id);
            }
        }
        for (const auto& declaration : sv.declarations()) {
            for (const auto child : declaration.children) {
                rebuilt.declaration_owners.try_emplace(child.value(), declaration.id);
            }
            if (declaration.nested_scope && declaration.nested_scope->valid()
                && declaration.callable) {
                rebuilt.callables_by_scope.try_emplace(
                    declaration.nested_scope->value(), declaration.id);
            }
        }
        return true;
    }

    // H6 design-wide VHDL names, H7/H10/H11 VHDL declaration keys.
    case LookupSection::vhdl_declaration_maps: {
        for (const auto& declaration : vhdl_hir.declarations()) {
            rebuilt.vhdl_declarations_by_name[declaration.name].push_back(declaration.id);
            rebuilt.vhdl_declarations_by_folded_name[support::ascii_lower(declaration.name)]
                .push_back(declaration.id);
            if (declaration.initializer && declaration.initializer->valid()) {
                rebuilt.vhdl_declarations_by_initializer.try_emplace(
                    declaration.initializer->value(), declaration.id);
            }
        }
        for (const auto& declaration : vhdl_hir.declarations()) {
            if (declaration.declared_type) {
                rebuilt.vhdl_declarations_by_declared_type[
                    declaration.declared_type->value()].push_back(declaration.id);
            }
            if ((declaration.form == vhdl::DeclarationForm::generic_function_template
                    || declaration.form
                        == vhdl::DeclarationForm::generic_procedure_template)
                && declaration.nested_scope) {
                rebuilt.vhdl_template_scopes.insert(declaration.nested_scope->value());
            }
        }
        for (const auto& declaration : vhdl_hir.declarations()) {
            if (declaration.initializer && declaration.initializer->valid()) {
                rebuilt.vhdl_all_declarations_by_initializer[
                    declaration.initializer->value()].push_back(declaration.id);
            }
        }
        for (const auto& declaration : vhdl_hir.declarations()) {
            if (const auto* entry = vhdl_native_intrinsic(declaration.native_intrinsic)) {
                rebuilt.vhdl_declarations_by_native[
                    (static_cast<std::uint64_t>(entry->package_id) << 32U)
                    | static_cast<std::uint64_t>(entry->name)].push_back(declaration.id);
            }
        }
        return true;
    }

    // H6 design-wide SystemVerilog names, H7/H10 SystemVerilog declaration
    // keys.
    case LookupSection::systemverilog_declaration_maps: {
        for (const auto& declaration : sv.declarations()) {
            rebuilt.systemverilog_declarations_by_name[declaration.name]
                .push_back(declaration.id);
            if (declaration.declared_type && declaration.declared_type->valid()) {
                rebuilt.systemverilog_declarations_by_type[
                    declaration.declared_type->value()].push_back(declaration.id);
            }
        }
        const auto remember = [&](const std::optional<sv::TypeReference>& type) {
            if (type && type->target.target.valid() && type->target.source.valid()) {
                rebuilt.systemverilog_resolved_type_references.insert(
                    type_reference_key(type->target.source, type->target.spelling));
            }
        };
        for (const auto& declaration : sv.declarations()) {
            if (declaration.declared_type) {
                rebuilt.systemverilog_first_declaration_by_used_type.try_emplace(
                    declaration.declared_type->value(), declaration.id);
            }
            if (declaration.type) {
                rebuilt.systemverilog_first_declaration_by_used_type.try_emplace(
                    declaration.type->target.target.value(), declaration.id);
            }
            if (declaration.default_type) {
                rebuilt.systemverilog_first_declaration_by_used_type.try_emplace(
                    declaration.default_type->target.target.value(), declaration.id);
            }
            remember(declaration.type);
            remember(declaration.default_type);
            if (declaration.callable && declaration.nested_scope) {
                rebuilt.systemverilog_callables_by_nested_scope[
                    declaration.nested_scope->value()].push_back(declaration.id);
            }
        }
        return true;
    }

    // H7/H10 SystemVerilog type keys.
    case LookupSection::systemverilog_type_maps: {
        for (std::uint32_t position { }; position < sv.types().size(); ++position) {
            const auto& type = sv.types()[position];
            if (!type.name.empty()) {
                rebuilt.systemverilog_types_by_name[type.name].push_back(position);
            }
            if (type.declaration.valid()) {
                rebuilt.systemverilog_type_by_declaration.try_emplace(
                    type.declaration.value(), position);
            }
        }
        for (std::uint32_t position { }; position < sv.types().size(); ++position) {
            const auto& type = sv.types()[position];
            if (type.form != sv::TypeForm::enumeration) {
                continue;
            }
            for (const auto& literal : type.enumeration_literals) {
                rebuilt.systemverilog_enumeration_type_by_literal.try_emplace(
                    literal.declaration.value(), position);
            }
        }
        return true;
    }

    // H7/H9/H11 VHDL type keys.
    case LookupSection::vhdl_type_maps: {
        for (std::uint32_t position { }; position < vhdl_hir.types().size(); ++position) {
            const auto& type = vhdl_hir.types()[position];
            if (type.declaration.valid()) {
                rebuilt.vhdl_type_by_declaration.try_emplace(
                    type.declaration.value(), position);
            }
        }
        for (std::uint32_t position { }; position < vhdl_hir.types().size(); ++position) {
            const auto& type = vhdl_hir.types()[position];
            if (type.declaration.valid()) {
                rebuilt.vhdl_types_by_declaration[type.declaration.value()]
                    .push_back(position);
            }
        }
        for (std::uint32_t position { }; position < vhdl_hir.types().size(); ++position) {
            rebuilt.vhdl_types_by_form[static_cast<std::uint32_t>(
                vhdl_hir.types()[position].form)].push_back(position);
        }
        return true;
    }

    // H7/H11 loops by bound.
    case LookupSection::vhdl_loops: {
        for (std::uint32_t position { }; position < vhdl_hir.statements().size(); ++position) {
            const auto& statement = vhdl_hir.statements()[position];
            for (const auto& bound : { statement.loop_initial, statement.loop_limit }) {
                if (bound && bound->valid()) {
                    rebuilt.vhdl_loops_by_bound.try_emplace(bound->value(), position);
                }
            }
        }
        for (std::uint32_t position { }; position < vhdl_hir.statements().size(); ++position) {
            const auto& statement = vhdl_hir.statements()[position];
            for (const auto& bound : { statement.loop_initial, statement.loop_limit }) {
                if (bound && bound->valid()) {
                    auto& positions = rebuilt.vhdl_loops_by_any_bound[bound->value()];
                    if (positions.empty() || positions.back() != position) {
                        positions.push_back(position);
                    }
                }
            }
        }
        return true;
    }

    // H10 (W4).
    case LookupSection::systemverilog_instance_sources: {
        for (const auto& instance : sv.instances()) {
            rebuilt.systemverilog_instance_sources.insert(instance.source.value());
        }
        return true;
    }
    case LookupSection::systemverilog_statement_maps: {
        std::unordered_set<std::uint32_t> method_call_origins;
        for (const auto& statement : sv.statements()) {
            const bool deferred_cover = statement.kind == sv::StatementKind::conditional
                && statement.immediate_directive
                    == sv::Statement::ImmediateDirective::cover;
            if (statement.kind == sv::StatementKind::task_call
                && (statement.task_marker == support::ExpressionMarker::sv_task
                    || statement.task_marker
                        == support::ExpressionMarker::sv_static_task)
                && statement.origin.valid()) {
                method_call_origins.insert(statement.origin.value());
            }
            if ((statement.kind != sv::StatementKind::assertion && !deferred_cover)
                || !(statement.immediate_deferred || statement.immediate_final
                    || statement.delay || statement.output_postponed)) {
                continue;
            }
            const bool final_assertion
                = statement.immediate_final || statement.output_postponed;
            for (const auto id : statement.statements) {
                rebuilt.systemverilog_deferred_actions[id.value()] = final_assertion;
            }
            for (const auto id : statement.else_statements) {
                rebuilt.systemverilog_deferred_actions[id.value()] = final_assertion;
            }
        }
        if (!method_call_origins.empty()) {
            const auto& origins = semantics.origins();
            const auto copied = [&](const OriginId origin) {
                return origin.valid() && origin.value() < origins.size()
                    && origins[origin.value()].parent
                    && method_call_origins.contains(
                        origins[origin.value()].parent->value());
            };
            for (const auto& statement : sv.statements()) {
                if (copied(statement.origin)) {
                    rebuilt.systemverilog_method_copy_origins.insert(
                        statement.origin.value());
                }
            }
            for (const auto& declaration : sv.declarations()) {
                if (copied(declaration.origin)) {
                    rebuilt.systemverilog_method_copy_origins.insert(
                        declaration.origin.value());
                }
            }
        }
        return true;
    }
    case LookupSection::vhdl_generic_actuals: {
        for (const auto& instance : vhdl_hir.instances()) {
            for (const auto& association : instance.generic_map) {
                if (association.expression) {
                    rebuilt.vhdl_generic_association_actuals.insert(
                        association.expression->value());
                }
            }
        }
        return true;
    }
    case LookupSection::vhdl_external_paths: {
        for (const auto& expression : vhdl_hir.expressions()) {
            if (expression.kind == vhdl::ExpressionKind::call
                && expression.marker == support::ExpressionMarker::vhdl_external
                && !expression.operands.empty()) {
                rebuilt.vhdl_external_path_expressions.insert(
                    expression.operands.front().value());
            }
        }
        return true;
    }

    // H11.
    case LookupSection::model_declaration_names: {
        for (const auto& declaration : semantics.declarations()) {
            rebuilt.model_declarations_by_folded_name[
                support::ascii_lower(declaration.name)].push_back(declaration.id);
        }
        return true;
    }
    case LookupSection::vhdl_types_by_unit: {
        for (std::uint32_t position { }; position < vhdl_hir.types().size(); ++position) {
            const auto* declaration
                = vhdl_hir.find_declaration(vhdl_hir.types()[position].declaration);
            if (declaration == nullptr) {
                continue;
            }
            if (const auto* scope = find_by_id(semantics.scopes(), declaration->scope)) {
                rebuilt.vhdl_types_by_declaring_unit[scope->unit.value()].push_back(position);
            }
        }
        return true;
    }
    case LookupSection::model_scope_names: {
        for (const auto& scope : semantics.scopes()) {
            rebuilt.scopes_by_unit_and_folded_name[
                std::to_string(scope.unit.value()) + '\0'
                + support::ascii_lower(scope.name)].push_back(scope.id);
        }
        return true;
    }
    default:
        return false;
    }
}

const CompiledSystemVerilogUnitItems& CompiledDesign::systemverilog_unit_items(
    const UnitId unit) const noexcept
{
    static const CompiledSystemVerilogUnitItems none;
    const auto& items = lookup_section(LookupSection::systemverilog_unit_items).systemverilog_unit_items;
    return unit.valid() && unit.value() < items.size() ? items[unit.value()] : none;
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_expressions_in_scope(
    const ScopeId scope) const noexcept
{
    return scope.valid() ? vector_at(
               lookup_section(LookupSection::systemverilog_scope_items).systemverilog_expressions_by_scope,
               scope.value())
                         : std::span<const std::uint32_t> { };
}

std::span<const std::uint32_t> CompiledDesign::vhdl_expressions_in_scope(
    const ScopeId scope) const noexcept
{
    return scope.valid() ? vector_at(
               lookup_section(LookupSection::vhdl_scope_items).vhdl_expressions_by_scope, scope.value())
                         : std::span<const std::uint32_t> { };
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_processes_in_scope(
    const ScopeId scope) const noexcept
{
    return scope.valid() ? vector_at(
               lookup_section(LookupSection::systemverilog_scope_items).systemverilog_processes_by_scope,
               scope.value())
                         : std::span<const std::uint32_t> { };
}

std::span<const std::uint32_t> CompiledDesign::vhdl_processes_in_scope(
    const ScopeId scope) const noexcept
{
    return scope.valid() ? vector_at(
               lookup_section(LookupSection::vhdl_scope_items).vhdl_processes_by_scope, scope.value())
                         : std::span<const std::uint32_t> { };
}

std::span<const ScopeId> CompiledDesign::scope_children(
    const ScopeId scope) const noexcept
{
    return scope.valid()
        ? vector_at(lookup_section(LookupSection::scope_children).scope_children, scope.value())
        : std::span<const ScopeId> { };
}

std::span<const std::uint32_t>
CompiledDesign::systemverilog_classes_with_declaration_identity(
    const std::string_view identity) const noexcept
{
    const auto& map
        = lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_declaration_identity;
    const auto found = map.find(std::string { identity });
    return found == map.end() ? std::span<const std::uint32_t> { }
                              : std::span<const std::uint32_t> { found->second };
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_with_identity(
    const std::string_view canonical_identity) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_identity,
        canonical_identity);
}

const sv::ClassDeclaration* CompiledDesign::systemverilog_class(
    const std::string_view canonical_identity) const noexcept
{
    const auto positions = systemverilog_classes_with_identity(canonical_identity);
    return positions.size() == 1U ? &systemverilog_hir.classes()[positions.front()]
                                  : nullptr;
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_named(
    const std::string_view name) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_name, name);
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_in_scope(
    const ScopeId scope) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_scope,
        scope.value());
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_named_in_scope(
    const ScopeId scope, const std::string_view name) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_scope_and_name,
        scope_name_key(scope, name));
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_derived_from(
    const std::string_view base_canonical_identity) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_base,
        base_canonical_identity);
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_with_role(
    const support::UvmRole role) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_role,
        static_cast<std::uint32_t>(role));
}

const sv::ClassDeclaration* CompiledDesign::systemverilog_class_of_body_scope(
    const ScopeId scope) const noexcept
{
    const auto position = value_at<std::uint32_t>(
        lookup_section(LookupSection::systemverilog_classes).systemverilog_class_by_body_scope, scope.value());
    return position && *position < systemverilog_hir.classes().size()
        ? &systemverilog_hir.classes()[*position]
        : nullptr;
}

std::optional<CompiledSystemVerilogClassMember>
CompiledDesign::systemverilog_class_member(const DeclarationId declaration) const noexcept
{
    return value_at<CompiledSystemVerilogClassMember>(
        lookup_section(LookupSection::systemverilog_classes).systemverilog_class_members, declaration.value());
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_units_named(
    const std::string_view name) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_units).systemverilog_units_by_name, name);
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_units_in_library(
    const std::string_view library) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_units).systemverilog_units_by_library,
        library_key(library));
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_units_of_compilation_unit(
    const std::string_view library,
    const std::string_view compilation_unit_identity) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::systemverilog_units).systemverilog_units_by_compilation_unit,
        library_name_key(library, compilation_unit_identity));
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_udps_named(
    const std::string_view library, const std::string_view name) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_units).systemverilog_udps_by_name,
        library_name_key(library, name));
}

bool CompiledDesign::has_logical_library(const std::string_view library) const noexcept
{
    // SystemVerilog units and UDPs: their normalized library equals the
    // query as written; VHDL units: normalized libraries equal ignoring
    // ASCII case (the elaborator's former table walks, exactly).
    return lookup_section(LookupSection::systemverilog_units)
               .logical_libraries.contains(std::string { library })
        || lookup_section(LookupSection::vhdl_units).vhdl_folded_libraries.contains(
            support::ascii_lower(normalized_library(library)));
}

std::span<const std::uint32_t> CompiledDesign::references_of(
    const UnitId owner) const noexcept
{
    return owner.valid()
        ? vector_at(lookup_section(LookupSection::references_by_owner).references_by_owner, owner.value())
        : std::span<const std::uint32_t> { };
}

std::span<const DeclarationId> CompiledDesign::vhdl_declarations_named(
    const std::string_view name) const noexcept
{
    const auto& map = lookup_section(LookupSection::vhdl_declaration_maps)
                          .vhdl_declarations_by_name;
    const auto found = map.find(name);
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const DeclarationId> CompiledDesign::vhdl_declarations_named_ignoring_case(
    const std::string_view name) const noexcept
{
    const auto& map = lookup_section(LookupSection::vhdl_declaration_maps)
                          .vhdl_declarations_by_folded_name;
    const auto found = map.find(support::ascii_lower(name));
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const DeclarationId> CompiledDesign::systemverilog_declarations_named(
    const std::string_view name) const noexcept
{
    const auto& map = lookup_section(LookupSection::systemverilog_declaration_maps).systemverilog_declarations_by_name;
    const auto found = map.find(name);
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_types_named(
    const std::string_view name) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_type_maps).systemverilog_types_by_name, name);
}

std::optional<std::uint32_t> CompiledDesign::systemverilog_type_of(
    const DeclarationId declaration) const noexcept
{
    return value_at<std::uint32_t>(
        lookup_section(LookupSection::systemverilog_type_maps).systemverilog_type_by_declaration,
        declaration.value());
}

std::optional<std::uint32_t> CompiledDesign::vhdl_type_of(
    const DeclarationId declaration) const noexcept
{
    return value_at<std::uint32_t>(
        lookup_section(LookupSection::vhdl_type_maps).vhdl_type_by_declaration,
        declaration.value());
}

std::span<const DeclarationId> CompiledDesign::systemverilog_declarations_of_type(
    const TypeId type) const noexcept
{
    const auto& map = lookup_section(LookupSection::systemverilog_declaration_maps).systemverilog_declarations_by_type;
    const auto found = map.find(type.value());
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::optional<DeclarationId> CompiledDesign::declaration_owner(
    const DeclarationId child) const noexcept
{
    return value_at<DeclarationId>(
        lookup_section(LookupSection::declaration_owners).declaration_owners, child.value());
}

std::optional<DeclarationId> CompiledDesign::callable_of_scope(
    const ScopeId nested_scope) const noexcept
{
    return value_at<DeclarationId>(
        lookup_section(LookupSection::declaration_owners).callables_by_scope, nested_scope.value());
}

std::optional<DeclarationId> CompiledDesign::enclosing_callable(
    const ScopeId scope) const noexcept
{
    const auto& scopes = semantics.scopes();
    auto current = scope;
    // O(depth): one hash probe per enclosing scope.
    for (std::size_t depth { }; current.valid() && current.value() < scopes.size()
         && depth <= scopes.size(); ++depth) {
        if (const auto callable = callable_of_scope(current)) {
            return callable;
        }
        const auto& parent = scopes[current.value()].parent;
        if (!parent) {
            break;
        }
        current = *parent;
    }
    return std::nullopt;
}

std::optional<DeclarationId> CompiledDesign::vhdl_declaration_initialized_by(
    const ExpressionId expression) const noexcept
{
    return value_at<DeclarationId>(
        lookup_section(LookupSection::vhdl_declaration_maps)
            .vhdl_declarations_by_initializer,
        expression.value());
}

std::optional<std::uint32_t> CompiledDesign::vhdl_loop_bounded_by(
    const ExpressionId expression) const noexcept
{
    return value_at<std::uint32_t>(
        lookup_section(LookupSection::vhdl_loops).vhdl_loops_by_bound,
        expression.value());
}

std::span<const CompiledSystemVerilogClassMember>
CompiledDesign::systemverilog_class_properties_with_identity(
    const std::string_view canonical_identity) const noexcept
{
    const auto& map
        = lookup_section(LookupSection::systemverilog_classes).systemverilog_class_properties_by_identity;
    const auto found = map.find(std::string { canonical_identity });
    return found == map.end()
        ? std::span<const CompiledSystemVerilogClassMember> { }
        : std::span<const CompiledSystemVerilogClassMember> { found->second };
}

std::span<const CompiledSystemVerilogClassMember>
CompiledDesign::systemverilog_class_methods_with_identity(
    const std::string_view canonical_identity) const noexcept
{
    const auto& map
        = lookup_section(LookupSection::systemverilog_classes).systemverilog_class_methods_by_identity;
    const auto found = map.find(std::string { canonical_identity });
    return found == map.end()
        ? std::span<const CompiledSystemVerilogClassMember> { }
        : std::span<const CompiledSystemVerilogClassMember> { found->second };
}

std::span<const CompiledSystemVerilogClassMember>
CompiledDesign::systemverilog_classes_holding_member(
    const DeclarationId declaration) const noexcept
{
    const auto& map = lookup_section(LookupSection::systemverilog_classes).systemverilog_member_holders;
    const auto found = map.find(declaration.value());
    return found == map.end()
        ? std::span<const CompiledSystemVerilogClassMember> { }
        : std::span<const CompiledSystemVerilogClassMember> { found->second };
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_with_method_named(
    const std::string_view name) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_method_name,
        std::string { name });
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_implementing(
    const std::string_view interface_identity) const noexcept
{
    return positions_at(lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_implemented,
        std::string { interface_identity });
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_classes_extending_interface(
    const std::string_view interface_identity) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_extended_interface,
        std::string { interface_identity });
}

std::optional<std::pair<std::uint32_t, std::uint32_t>>
CompiledDesign::systemverilog_class_parameter(const DeclarationId declaration) const noexcept
{
    const auto& map = lookup_section(LookupSection::systemverilog_classes).systemverilog_class_parameters;
    const auto found = map.find(declaration.value());
    if (found == map.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::span<const std::uint32_t> CompiledDesign::vhdl_types_declared_by(
    const DeclarationId declaration) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::vhdl_type_maps).vhdl_types_by_declaration,
        declaration.value());
}

std::span<const std::uint32_t> CompiledDesign::vhdl_units_named_ignoring_case(
    const std::string_view name) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::vhdl_units).vhdl_units_by_folded_name,
        support::ascii_lower(name));
}

std::span<const std::uint32_t>
CompiledDesign::vhdl_units_with_primary_name_ignoring_case(
    const std::string_view name) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::vhdl_units).vhdl_units_by_folded_primary_name,
        support::ascii_lower(name));
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_export_packages()
    const noexcept
{
    return lookup_section(LookupSection::systemverilog_units).systemverilog_export_packages;
}

std::span<const std::uint32_t> CompiledDesign::systemverilog_bind_units()
    const noexcept
{
    return lookup_section(LookupSection::systemverilog_units).systemverilog_bind_units;
}

std::span<const CompiledSystemVerilogClassMember>
CompiledDesign::systemverilog_class_methods_with_profile(
    const std::string_view profile_identity) const noexcept
{
    const auto& map
        = lookup_section(LookupSection::systemverilog_classes).systemverilog_class_methods_by_profile;
    const auto found = map.find(std::string { profile_identity });
    return found == map.end()
        ? std::span<const CompiledSystemVerilogClassMember> { }
        : std::span<const CompiledSystemVerilogClassMember> { found->second };
}

bool CompiledDesign::systemverilog_class_identity_has_suffix(
    const std::string_view suffix) const noexcept
{
    return lookup_section(LookupSection::systemverilog_classes).systemverilog_class_identity_suffixes
        .contains(std::string { suffix });
}

bool CompiledDesign::systemverilog_resolved_type_reference(
    const SourceSpanId source, const std::string_view spelling) const noexcept
{
    return source.valid()
        && lookup_section(LookupSection::systemverilog_declaration_maps).systemverilog_resolved_type_references
               .contains(type_reference_key(source, spelling));
}

std::optional<DeclarationId>
CompiledDesign::systemverilog_first_declaration_using_type(
    const TypeId type) const noexcept
{
    return value_at<DeclarationId>(
        lookup_section(LookupSection::systemverilog_declaration_maps).systemverilog_first_declaration_by_used_type,
        type.value());
}

std::optional<std::uint32_t>
CompiledDesign::systemverilog_first_enumeration_type_of_literal(
    const DeclarationId literal) const noexcept
{
    return value_at<std::uint32_t>(
        lookup_section(LookupSection::systemverilog_type_maps).systemverilog_enumeration_type_by_literal,
        literal.value());
}

bool CompiledDesign::systemverilog_instance_with_source(
    const SourceSpanId source) const noexcept
{
    return lookup_section(LookupSection::systemverilog_instance_sources).systemverilog_instance_sources.contains(
        source.value());
}

std::optional<bool> CompiledDesign::systemverilog_deferred_action_statement(
    const StatementId statement) const noexcept
{
    return value_at<bool>(
        lookup_section(LookupSection::systemverilog_statement_maps).systemverilog_deferred_actions,
        statement.value());
}

std::span<const DeclarationId>
CompiledDesign::systemverilog_callables_with_nested_scope(
    const ScopeId scope) const noexcept
{
    const auto& map
        = lookup_section(LookupSection::systemverilog_declaration_maps).systemverilog_callables_by_nested_scope;
    const auto found = map.find(scope.value());
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const DeclarationId> CompiledDesign::vhdl_declarations_of_type(
    const TypeId type) const noexcept
{
    const auto& map = lookup_section(LookupSection::vhdl_declaration_maps)
                          .vhdl_declarations_by_declared_type;
    const auto found = map.find(type.value());
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

bool CompiledDesign::systemverilog_has_method_copy_origins() const noexcept
{
    return !lookup_section(LookupSection::systemverilog_statement_maps).systemverilog_method_copy_origins.empty();
}

bool CompiledDesign::systemverilog_method_copy_origin(
    const std::uint32_t origin) const noexcept
{
    return lookup_section(LookupSection::systemverilog_statement_maps).systemverilog_method_copy_origins.contains(
        origin);
}

std::span<const std::uint32_t>
CompiledDesign::systemverilog_classes_with_generate_owner(
    const DeclarationId declaration) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::systemverilog_classes).systemverilog_classes_by_generate_owner,
        declaration.value());
}

bool CompiledDesign::vhdl_generic_template_scope(
    const ScopeId scope) const noexcept
{
    return lookup_section(LookupSection::vhdl_declaration_maps)
        .vhdl_template_scopes.contains(scope.value());
}

bool CompiledDesign::vhdl_generic_association_actual(
    const ExpressionId expression) const noexcept
{
    return lookup_section(LookupSection::vhdl_generic_actuals)
        .vhdl_generic_association_actuals.contains(expression.value());
}

bool CompiledDesign::vhdl_external_path_expression(
    const ExpressionId expression) const noexcept
{
    return lookup_section(LookupSection::vhdl_external_paths)
        .vhdl_external_path_expressions.contains(expression.value());
}

std::span<const std::uint32_t> CompiledDesign::vhdl_loops_with_bound(
    const ExpressionId expression) const noexcept
{
    return positions_at(
        lookup_section(LookupSection::vhdl_loops).vhdl_loops_by_any_bound,
        expression.value());
}

std::span<const std::uint32_t> CompiledDesign::vhdl_types_of_form(
    const vhdl::TypeForm form) const noexcept
{
    return positions_at(lookup_section(LookupSection::vhdl_type_maps).vhdl_types_by_form,
        static_cast<std::uint32_t>(form));
}

bool CompiledDesign::systemverilog_modport_declared(
    const std::string_view name) const noexcept
{
    return lookup_section(LookupSection::systemverilog_units).systemverilog_modport_names.contains(
        std::string { name });
}

std::span<const DeclarationId> CompiledDesign::vhdl_declarations_initialized_by(
    const ExpressionId expression) const noexcept
{
    const auto& map = lookup_section(LookupSection::vhdl_declaration_maps)
                          .vhdl_all_declarations_by_initializer;
    const auto found = map.find(expression.value());
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const DeclarationId> CompiledDesign::model_declarations_named_ignoring_case(
    const std::string_view name) const noexcept
{
    const auto& map = lookup_section(LookupSection::model_declaration_names).model_declarations_by_folded_name;
    const auto found = map.find(support::ascii_lower(name));
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const DeclarationId> CompiledDesign::vhdl_declarations_with_native_key(
    const std::uint64_t key) const noexcept
{
    const auto& map = lookup_section(LookupSection::vhdl_declaration_maps)
                          .vhdl_declarations_by_native;
    const auto found = map.find(key);
    return found == map.end() ? std::span<const DeclarationId> { }
                              : std::span<const DeclarationId> { found->second };
}

std::span<const std::uint32_t> CompiledDesign::vhdl_types_of_declaring_unit(
    const UnitId unit) const noexcept
{
    return positions_at(lookup_section(LookupSection::vhdl_types_by_unit).vhdl_types_by_declaring_unit,
        unit.value());
}

std::span<const ScopeId> CompiledDesign::scopes_of_unit_named_ignoring_case(
    const UnitId unit, const std::string_view name) const noexcept
{
    const auto& map = lookup_section(LookupSection::model_scope_names).scopes_by_unit_and_folded_name;
    const auto found = map.find(
        std::to_string(unit.value()) + '\0' + support::ascii_lower(name));
    return found == map.end() ? std::span<const ScopeId> { }
                              : std::span<const ScopeId> { found->second };
}

} // namespace fsim::semantic
