// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"
#include "hierarchy_sv_interface_ports_internal.hpp"
#include "hierarchy_sv_parameters_internal.hpp"
#include "hierarchy_sv_type_layout_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace fsim::elaboration {

bool HierarchyBuilder::connect_compiled_systemverilog_interface_member(
    const std::string& source_name,
    const std::string_view formal_name,
    const std::string_view child_path,
    const std::string_view member,
    const bool input_direction,
    const bool clocking_event,
    SignalMap& child_aliases,
    const bool expression_port,
    const std::optional<std::optional<SignalId>> keyed_signal,
    const std::optional<OccurrenceId> member_owner)
{
    std::optional<SignalId> text_signal;
    if (!keyed_signal || semantic::lookup_verify_enabled()) {
        if (const auto signal = design_.signal_by_name_.find(source_name);
            signal != design_.signal_by_name_.end()) {
            text_signal = signal->second;
        } else if (const auto event
                   = systemverilog_clocking_event_signals_.find(source_name);
                   event != systemverilog_clocking_event_signals_.end()) {
            text_signal = event->second;
        }
    }
    if (keyed_signal && semantic::lookup_verify_enabled() && text_signal
        && text_signal != *keyed_signal) {
        std::fprintf(stderr,
            "interface member '%s': keyed %d, path %u\n", source_name.c_str(),
            *keyed_signal ? static_cast<int>(**keyed_signal) : -1,
            static_cast<unsigned>(*text_signal));
        semantic::lookup_mismatch("interface member source");
    }
    const auto chosen = keyed_signal ? *keyed_signal : text_signal;
    if (!chosen) {
        return false;
    }
    const auto signal_id = *chosen;
    const auto local_name = std::string { formal_name } + "."
        + std::string { member };
    const auto qualified_name = std::string { child_path } + "."
        + local_name;
    child_aliases.insert_or_assign(local_name, signal_id);
    child_aliases.insert_or_assign(qualified_name, signal_id);
    design_.signal_by_name_.insert_or_assign(qualified_name, signal_id);
    if (forwarded_interface_names_ != nullptr) { // gate BE H5
        forwarded_interface_names_->names.push_back({ qualified_name,
            expression_port ? std::nullopt
                : member_owner ? member_owner
                               : name_owner(source_name, design_.signal_owners_,
                                     signal_id),
            expression_port });
    }
    if (clocking_event) {
        systemverilog_clocking_event_signals_.insert_or_assign(
            qualified_name, signal_id);
    }
    if (input_direction
        || systemverilog_read_only_interface_member_paths_.contains(
            source_name)) {
        systemverilog_read_only_interface_member_paths_.insert(
            qualified_name);
    }
    return true;
}

std::optional<OccurrenceId> HierarchyBuilder::name_owner(
    const std::string& name, const std::vector<OccurrenceId>& owners,
    const std::size_t object) const
{
    if (const auto alias = design_.alias_owners_.find(name);
        alias != design_.alias_owners_.end()) {
        return alias->second;
    }
    return ElaboratedDesign::owner_of(owners, object);
}

std::optional<HierarchyBuilder::CompiledSystemVerilogInterfaceDiagnostic>
HierarchyBuilder::connect_compiled_systemverilog_modport_members(
    const semantic::sv::Unit& interface,
    const semantic::sv::Modport& modport,
    const std::string_view source_path,
    const std::string_view formal_name,
    const std::string_view child_path,
    SignalMap& child_aliases,
    const std::optional<OccurrenceId> source_occurrence)
{
    // A member of the instance, by its declaration in the interface's scope
    // (gate BE H6).
    const auto declared_member = [&](const std::string& name)
        -> std::optional<SignalId> {
        const auto declarations
            = compiled_->systemverilog_declarations_named_in_scope(
                interface.scope, name);
        if (!declarations || declarations->size() != 1U) {
            return std::nullopt;
        }
        const auto* const found = find_occurrence_storage(design_.occurrences_,
            design_.declaration_signals_, source_occurrence,
            declarations->front(), StorageRole::value);
        return found != nullptr ? std::optional { *found } : std::nullopt;
    };
    const auto clockvar = [&](const ClockvarKey& key, const auto& table)
        -> std::optional<SignalId> {
        const auto found = table.find(key);
        return found == table.end() ? std::nullopt
                                    : std::optional { found->second };
    };
    const auto connect_member = [&](const std::string_view member,
                                    const semantic::sv::Direction direction,
                                    const semantic::SourceSpanId source,
                                    const bool clocking_event = false,
                                    const std::string_view alias = { },
                                    const std::optional<std::optional<SignalId>>
                                        keyed
                                    = std::nullopt,
                                    const std::optional<OccurrenceId>
                                        member_owner
                                    = std::nullopt)
        -> std::optional<CompiledSystemVerilogInterfaceDiagnostic> {
        auto source_name = std::string { source_path } + "."
            + std::string { member };
        // An interface port forwarded from a modport with expressions
        // carries the expression's alias (IEEE 1800-2017 25.5.4); the key
        // names the instance's own object.
        if (!keyed && !alias.empty()
            && !design_.signal_by_name_.contains(source_name)
            && !systemverilog_clocking_event_signals_.contains(source_name)) {
            source_name = std::string { source_path } + "."
                + std::string { alias };
        }
        if (!connect_compiled_systemverilog_interface_member(
                source_name, formal_name, child_path,
                alias.empty() ? member : alias,
                direction == semantic::sv::Direction::input,
                clocking_event, child_aliases, !alias.empty(), keyed,
                member_owner)) {
            return CompiledSystemVerilogInterfaceDiagnostic {
                "FSIM-ELAB-SVIFACE-005",
                "interface member signal '" + source_name
                    + "' was not elaborated",
                source,
            };
        }
        return std::nullopt;
    };
    for (const auto& member : modport.members) {
        if (member.kind
            == semantic::sv::ModportMemberKind::signal) {
            std::optional<std::optional<SignalId>> keyed;
            if (source_occurrence) {
                if (!member.expression) {
                    keyed = declared_member(member.name.spelling);
                } else if (const auto specialization
                           = occurrence_interface_tables_.specializations.find(
                               source_occurrence->value());
                           specialization
                           != occurrence_interface_tables_.specializations
                                  .end()) {
                    // `.w(inner.val)`: the object of the nested instance.
                    SignalMap none;
                    keyed = systemverilog_named_signal(*specialization->second,
                        member.expression, none, source_occurrence, { },
                        "modport expression member");
                }
            }
            if (auto diagnostic = connect_member(
                    member.name.spelling,
                    member.direction,
                    member.source,
                    false,
                    member.alias,
                    keyed)) {
                return diagnostic;
            }
            continue;
        }
        if (member.kind
            != semantic::sv::ModportMemberKind::clocking) {
            continue;
        }
        const auto block = std::ranges::find(
            interface.clocking_blocks,
            member.name.spelling,
            &semantic::sv::ClockingBlock::name);
        if (block == interface.clocking_blocks.end()) {
            return CompiledSystemVerilogInterfaceDiagnostic {
                "FSIM-ELAB-CLOCK-007",
                "modport clocking member '" + member.name.spelling
                    + "' was not retained by interface '"
                    + interface.name + "'",
                member.source,
            };
        }
        // The block's pieces by the clockvar keys of the instance (gate BE
        // H6).
        const auto block_symbol = support::systemverilog_symbol(block->name);
        const auto keyed_piece = [&](const auto& table,
                                     const support::SymbolId member_symbol)
            -> std::optional<std::optional<SignalId>> {
            if (!source_occurrence) {
                return std::nullopt;
            }
            return clockvar(
                ClockvarKey { *source_occurrence, block_symbol, member_symbol },
                table);
        };
        if (auto diagnostic = connect_member(
                block->name,
                semantic::sv::Direction::input,
                block->source,
                true, { },
                keyed_piece(clocking_block_events_, support::SymbolId { }),
                source_occurrence)) {
            return diagnostic;
        }
        // The block's event is the flag it toggles after sampling, which
        // a wait through the port observes (IEEE 1800-2023 14.13, 25.5).
        const auto flag = "$clocking$" + block->name + "$event";
        (void)connect_compiled_systemverilog_interface_member(
            std::string { source_path } + "." + flag, formal_name,
            child_path, flag, true, false, child_aliases, false,
            keyed_piece(design_.clockvar_signals_, support::SymbolId { }));
        for (const auto& clocking_signal : block->signals) {
            if (auto diagnostic = connect_member(
                    block->name + "." + clocking_signal.name.spelling,
                    clocking_signal.direction,
                    clocking_signal.source, false, { },
                    keyed_piece(design_.clockvar_signals_,
                        support::systemverilog_symbol(
                            clocking_signal.name.spelling)))) {
                return diagnostic;
            }
        }
    }
    return std::nullopt;
}

bool HierarchyBuilder::forward_compiled_systemverilog_interface_port(
    const semantic::sv::Declaration& formal,
    const semantic::sv::Unit& child_unit,
    const semantic::SpecializedHirUnit& child_specialization,
    const std::string& source_path,
    const std::string& child_path,
    std::vector<CompiledSystemVerilogInterfaceDiagnostic>& diagnostics,
    const CompiledSystemVerilogSpecializationFactory specialize,
    SignalMap& child_aliases,
    const InterfacePortKey* const port_key,
    const std::optional<OccurrenceId> source_occurrence,
    const std::string* const source_restriction)
{
    const auto diagnose = [&](
                              std::string code,
                              std::string message,
                              const semantic::SourceSpanId source) {
        diagnostics.push_back(
            { std::move(code), std::move(message), source });
    };
    // The instance's handle, by its occurrence when the actual named one
    // (gate BE H6); the path only verifies it.
    const auto path_handle = !source_occurrence
            || semantic::lookup_verify_enabled()
        ? systemverilog_interface_handles_.find(source_path)
        : systemverilog_interface_handles_.end();
    std::optional<std::uint64_t> keyed_handle;
    if (source_occurrence) {
        if (const auto found = occurrence_interface_tables_.handles.find(
                source_occurrence->value());
            found != occurrence_interface_tables_.handles.end()) {
            keyed_handle = found->second;
        }
        if (semantic::lookup_verify_enabled()
            && (path_handle == systemverilog_interface_handles_.end()
                    ? std::optional<std::uint64_t> { }
                    : std::optional { path_handle->second })
                != keyed_handle) {
            semantic::lookup_mismatch("interface port forwarding handle");
        }
    } else if (path_handle != systemverilog_interface_handles_.end()) {
        keyed_handle = path_handle->second;
    }
    if (!keyed_handle) {
        return false;
    }
    const std::pair<const std::string&, std::uint64_t> handle_entry {
        source_path, *keyed_handle };
    const auto* const handle = &handle_entry;
    if (forwarded_interface_names_ != nullptr) { // gate BE H5
        if (const auto instance
            = design_.interface_handle_occurrences_.find(handle->second);
            instance != design_.interface_handle_occurrences_.end()) {
            forwarded_interface_names_->instance = instance->second;
        }
    }
    // The port of the child occurrence is bound to that interface instance
    // (gate BE H3, IEEE 1800-2023 25.5).
    if (port_key != nullptr) {
        design_.interface_port_handles_.insert_or_assign(
            *port_key, handle->second);
    }
    // The actual instance's type, by its occurrence when known (gate BE
    // H6).
    const SystemVerilogInterfaceInstanceType* actual_type { };
    if (source_occurrence) {
        if (const auto found = occurrence_interface_tables_.types.find(
                source_occurrence->value());
            found != occurrence_interface_tables_.types.end()) {
            actual_type = &found->second;
        }
    } else if (const auto found
               = systemverilog_interface_types_.find(source_path);
               found != systemverilog_interface_types_.end()) {
        actual_type = &found->second;
    }
    // The port's interface is the one of that name in the library of the
    // module that declares the port (3.13, 33); the actual must be an
    // instance of that definition.
    const auto formal_interface = formal.interface_type.empty()
        ? std::optional<semantic::CompiledUnitView> { }
        : compiled_->find_unit(semantic::UnitKind::systemverilog_interface,
              child_unit.library.empty() ? std::string_view { "work" }
                                         : std::string_view { child_unit.library },
              formal.interface_type);
    if (!formal.interface_type.empty()
        && actual_type != nullptr
        && (!formal_interface || formal_interface->systemverilog == nullptr
            || actual_type->unit != formal_interface->systemverilog->id)) {
        diagnose(
            "FSIM-ELAB-SVIFACE-003",
            "interface port '" + child_path + "."
                + formal.name + "' requires type '"
                + formal.interface_type + "' but actual '"
                + source_path + "' has type '"
                + actual_type->name + "'",
            formal.source);
        return false;
    }
    // The modport the actual restricts the instance to: the one the key
    // carries, else the path's (gate BE H6).
    std::string actual_restriction;
    if (source_restriction != nullptr) {
        actual_restriction = *source_restriction;
    } else if (const auto found
               = systemverilog_interface_modport_views_.find(source_path);
               found != systemverilog_interface_modport_views_.end()) {
        actual_restriction = found->second;
    }
    if (!actual_restriction.empty()
        && (formal.modport.empty()
            || formal.modport != actual_restriction)) {
        diagnose(
            "FSIM-ELAB-SVIFACE-011",
            "restricted interface actual '" + source_path
                + "' exposes modport '" + actual_restriction
                + "' and cannot bind "
                + (formal.modport.empty()
                        ? "an unrestricted interface port"
                        : "different modport '" + formal.modport + "'"),
            formal.source);
        return false;
    }
    auto view = formal.modport.empty() ? actual_restriction : formal.modport;
    if (port_key != nullptr) {
        interface_port_views_.insert_or_assign(*port_key, view);
    }
    const auto record_forwarded_interface = [&] {
        const auto target_path = child_path + "." + formal.name;
        systemverilog_interface_handles_.insert_or_assign(
            target_path, handle->second);
        if (const auto parameter_identity
            = systemverilog_interface_parameter_identities_.find(
                source_path);
            parameter_identity
            != systemverilog_interface_parameter_identities_.end()) {
            systemverilog_interface_parameter_identities_.insert_or_assign(
                target_path, parameter_identity->second);
        }
        if (const auto type = systemverilog_interface_types_.find(
                source_path);
            type != systemverilog_interface_types_.end()) {
            systemverilog_interface_types_.insert_or_assign(
                target_path, type->second);
        }
        systemverilog_interface_port_paths_.insert(target_path);
        systemverilog_interface_modport_views_.insert_or_assign(
            target_path, view);
    };

    if (view.empty()) {
        // Forward nested interface instances along with the root interface.
        // Otherwise a later `port(root.nested)` cannot resolve its nested
        // handle and may be mistaken for a modport of `root`.
        const auto source_prefix = source_path + ".";
        std::vector<std::string> nested_interfaces;
        // BD2 E1 R2c: the handle keys under `source_prefix` from the map's
        // ordered key index (ascending; the old walk was in hash order, and
        // the copies below do not depend on the order, see the report).
        for (const auto* const nested_path :
            systemverilog_interface_handles_.paths_with_prefix(
                source_prefix)) {
            nested_interfaces.push_back(*nested_path);
        }
        record_forwarded_interface();
        const auto target_prefix
            = child_path + "." + formal.name + ".";
        const auto copy_path_metadata = [](
                                            auto& values,
                                            const std::string& source,
                                            const std::string& target) {
            if (const auto selected = values.find(source);
                selected != values.end()) {
                auto value = selected->second;
                values.insert_or_assign(target, std::move(value));
            }
        };
        for (const auto& nested_path : nested_interfaces) {
            const auto handle_value
                = systemverilog_interface_handles_.find(nested_path);
            if (handle_value == systemverilog_interface_handles_.end()) {
                continue;
            }
            const auto target_path = target_prefix
                + nested_path.substr(source_prefix.size());
            const auto handle_id = handle_value->second;
            systemverilog_interface_handles_.insert_or_assign(
                target_path, handle_id);
            copy_path_metadata(systemverilog_interface_types_,
                nested_path, target_path);
            copy_path_metadata(
                systemverilog_interface_parameter_identities_,
                nested_path, target_path);
            copy_path_metadata(systemverilog_interface_modport_views_,
                nested_path, target_path);
            copy_path_metadata(systemverilog_interface_array_indices_,
                nested_path, target_path);
            if (systemverilog_interface_port_paths_.contains(nested_path)) {
                systemverilog_interface_port_paths_.insert(target_path);
            }
        }
        std::vector<std::pair<std::string, SignalId>> members;
        const auto& prefix = source_prefix;
        design_.signal_by_name_.for_each_with_prefix(prefix,
            [&](const std::string& name, const SignalId signal_id) {
                members.emplace_back(name.substr(prefix.size()), signal_id);
            });
        for (const auto& [member, signal_id] : members) {
            const auto source_name = prefix + member;
            const auto local_name = formal.name + "." + member;
            const auto qualified_name = child_path + "." + local_name;
            child_aliases.insert_or_assign(local_name, signal_id);
            child_aliases.insert_or_assign(qualified_name, signal_id);
            design_.signal_by_name_.insert_or_assign(
                qualified_name, signal_id);
            if (forwarded_interface_names_ != nullptr) { // gate BE H5
                forwarded_interface_names_->names.push_back({ qualified_name,
                    name_owner(source_name, design_.signal_owners_,
                        signal_id),
                    false });
            }
        }
        // String and unpacked-array members are objects of the instance,
        // named through the port the same way (IEEE 1800-2023 25.3).
        const auto forward_objects = [&](auto& objects,
                                         const std::vector<OccurrenceId>&
                                             owners) {
            std::vector<std::pair<std::string,
                typename std::decay_t<decltype(objects)>::mapped_type>>
                forwarded;
            objects.for_each_with_prefix(prefix,
                [&](const std::string& name, const auto& object) {
                    if (forwarded_interface_names_ != nullptr) { // gate BE H5
                        forwarded_interface_names_->names.push_back(
                            { child_path + "." + formal.name + "."
                                    + name.substr(prefix.size()),
                                name_owner(name, owners, object), false });
                    }
                    forwarded.emplace_back(child_path + "." + formal.name
                            + "." + name.substr(prefix.size()),
                        object);
                });
            for (auto& [name, object] : forwarded) {
                objects.insert_or_assign(std::move(name), object);
            }
        };
        forward_objects(design_.string_by_name_, design_.string_owners_);
        forward_objects(design_.container_by_name_, design_.container_owners_);
        return true;
    }

    const auto library = child_unit.library.empty()
        ? std::string_view { "work" }
        : std::string_view { child_unit.library };
    // A generic interface port (`interface.mp a`) has the connected
    // actual's interface type (25.4).
    const bool generic_port = formal.interface_type.empty()
        && actual_type != nullptr;
    const std::string& interface_type = generic_port
        ? actual_type->name
        : formal.interface_type;
    const auto interface_unit = generic_port
        ? compiled_->find_unit(actual_type->unit)
        : compiled_->find_unit(
              semantic::UnitKind::systemverilog_interface,
              library, interface_type);
    const auto* interface = interface_unit
            && interface_unit->systemverilog != nullptr
        ? interface_unit->systemverilog
        : nullptr;
    if (interface == nullptr) {
        diagnose(
            "FSIM-ELAB-SVIFACE-003",
            "unknown interface type '" + interface_type
                + "' for port '" + formal.name + "'",
            formal.source);
        return false;
    }
    const auto modport = std::ranges::find(
        interface->modports, view, &semantic::sv::Modport::name);
    if (modport == interface->modports.end()) {
        diagnose(
            "FSIM-ELAB-SVIFACE-004",
            "interface type '" + interface->name
                + "' has no modport '" + view + "'",
            formal.source);
        return false;
    }
    std::vector<semantic::SpecializedHirActualIdentity>
        source_interface_actuals;
    if (const auto identities
        = systemverilog_interface_parameter_identities_.find(
            source_path);
        identities != systemverilog_interface_parameter_identities_.end()) {
        source_interface_actuals.reserve(identities->second.size());
        for (const auto& [name, parameter_identity] : identities->second) {
            const auto matched_formal = std::ranges::find_if(
                interface->declarations,
                [&](const semantic::DeclarationId declaration_id) {
                    const auto declaration
                        = compiled_->find_declaration(declaration_id);
                    if (!declaration
                        || declaration->systemverilog == nullptr
                        || declaration->systemverilog->name != name) {
                        return false;
                    }
                    using Form = semantic::sv::DeclarationForm;
                    const auto form = declaration->systemverilog->form;
                    return form == Form::parameter
                        || form == Form::local_parameter
                        || form == Form::type_parameter;
                });
            if (matched_formal != interface->declarations.end()) {
                source_interface_actuals.push_back({
                    *matched_formal,
                    parameter_identity,
                    std::nullopt,
                    std::nullopt,
                    std::nullopt,
                    std::nullopt,
                });
                // The interface's published identities carry no form
                // record (F-BF-IFACE-FORM): the actual shares no template
                // entry.
                source_interface_actuals.back().form
                    = semantic::SpecializedHirActualForm::unclassified;
            }
        }
    }
    auto source_interface_specialization = specialize(
        validated_compiled_, interface->id, source_interface_actuals);
    std::unordered_set<std::string> imported_functions;
    std::unordered_set<std::string> imported_tasks;
    bool callable_members_valid = true;
    for (const auto& member : modport->members) {
        const bool function
            = member.kind == semantic::sv::ModportMemberKind::function_import
            || member.kind
                == semantic::sv::ModportMemberKind::function_export;
        const bool imported
            = member.kind == semantic::sv::ModportMemberKind::function_import
            || member.kind == semantic::sv::ModportMemberKind::task_import;
        const bool exported
            = member.kind == semantic::sv::ModportMemberKind::function_export
            || member.kind == semantic::sv::ModportMemberKind::task_export;
        if (!imported && !exported) {
            continue;
        }
        auto expected = member.name.selected
            ? source_interface_specialization
                ? source_interface_specialization->find_declaration(
                      *member.name.selected)
                : compiled_->find_declaration(*member.name.selected)
            : std::nullopt;
        if (!expected) {
            const auto declaration = std::ranges::find_if(
                interface->declarations,
                [&](const semantic::DeclarationId id) {
                    const auto candidate = source_interface_specialization
                        ? source_interface_specialization->find_declaration(id)
                        : compiled_->find_declaration(id);
                    return candidate
                        && candidate->systemverilog != nullptr
                        && candidate->systemverilog->name
                        == member.name.spelling
                        && candidate->systemverilog->callable
                        && candidate->systemverilog->callable->function
                        == function;
                });
            if (declaration != interface->declarations.end()) {
                expected = source_interface_specialization
                    ? source_interface_specialization->find_declaration(
                          *declaration)
                    : compiled_->find_declaration(*declaration);
            }
        }
        if (imported) {
            auto& visible = function ? imported_functions : imported_tasks;
            if (!visible.insert(member.name.spelling).second) {
                diagnose(
                    "FSIM-ELAB-SVIFACE-008",
                    "interface callable '" + formal.name + "."
                        + member.name.spelling + "' is visible more than once",
                    member.source);
                callable_members_valid = false;
                continue;
            }
            if (!expected || expected->systemverilog == nullptr
                || !expected->systemverilog->callable
                || expected->systemverilog->callable->function != function) {
                diagnose(
                    "FSIM-ELAB-SVIFACE-007",
                    "interface "
                        + std::string { function ? "function '" : "task '" }
                        + member.name.spelling + "' was not retained",
                    member.source);
                callable_members_valid = false;
            }
            continue;
        }
        const auto supplied = std::ranges::any_of(
            child_unit.declarations,
            [&](const semantic::DeclarationId declaration_id) {
                const auto declaration
                    = child_specialization.find_declaration(declaration_id);
                return expected && expected->systemverilog != nullptr
                    && declaration && declaration->systemverilog != nullptr
                    && declaration->systemverilog->name
                    == member.name.spelling
                    && declaration->systemverilog->callable
                    && declaration->systemverilog->callable->function
                    == function
                    && hierarchy_sv_interface_ports_detail::
                        compiled_systemverilog_callable_profile_matches(
                            *compiled_, source_interface_specialization,
                            child_specialization, *expected->systemverilog,
                            *declaration->systemverilog);
            });
        if (supplied) {
            // The instance's handle found above (gate BE H6).
            if (const auto* const interface_handle = handle) {
                auto key = std::to_string(interface_handle->second) + ":"
                    + member.name.spelling;
                const InterfaceExport exporter { child_path,
                    port_key != nullptr
                        ? design_.occurrences_.child(port_key->child)
                        : std::nullopt };
                if (!function && expected->systemverilog->callable
                    && expected->systemverilog->callable->extern_forkjoin) {
                    // Every module that exports an `extern forkjoin` task
                    // supplies one body of the call (IEEE 1800-2023
                    // 25.7.3); the first is keyed by the bare name, the
                    // others by `#n`, in elaboration order.
                    const auto base = key;
                    for (std::size_t slot { };; ++slot) {
                        if (slot != 0U) {
                            key = base + "#" + std::to_string(slot);
                        }
                        const auto existing
                            = systemverilog_interface_exports_.find(key);
                        if (existing
                            == systemverilog_interface_exports_.end()) {
                            systemverilog_interface_exports_.emplace(
                                key, exporter);
                            break;
                        }
                        if (existing->second.path == child_path) {
                            break;
                        }
                    }
                } else {
                    systemverilog_interface_exports_.insert_or_assign(
                        key, exporter);
                }
            }
        } else {
            diagnose(
                "FSIM-ELAB-SVIFACE-009",
                "modport export '" + member.name.spelling
                    + "' has no matching module callable",
                member.source);
            callable_members_valid = false;
        }
    }

    record_forwarded_interface();
    // The interface object each modport expression names, by its
    // port-visible name (25.5.4).
    if (port_key != nullptr) {
        for (const auto& member : modport->members) {
            if (member.kind != semantic::sv::ModportMemberKind::signal
                || member.alias.empty()) {
                continue;
            }
            if (member.expression) {
                design_.interface_port_alias_paths_.insert_or_assign(
                    InterfacePortAliasKey { *port_key,
                        support::systemverilog_symbol(member.alias) },
                    *member.expression);
                continue;
            }
            const auto declarations
                = compiled_->systemverilog_declarations_named_in_scope(
                    interface->scope, member.name.spelling);
            if (declarations && declarations->size() == 1U) {
                design_.interface_port_aliases_.insert_or_assign(
                    InterfacePortAliasKey { *port_key,
                        support::systemverilog_symbol(member.alias) },
                    declarations->front());
            }
        }
    }
    if (const auto diagnostic = connect_compiled_systemverilog_modport_members(
            *interface, *modport, source_path, formal.name,
            child_path, child_aliases, source_occurrence)) {
        diagnostics.push_back(*diagnostic);
        return false;
    }
    return callable_members_valid;
}

bool hierarchy_sv_interface_ports_detail::
    compiled_systemverilog_callable_profile_matches(
        const semantic::CompiledDesign& compiled,
        const std::optional<semantic::SpecializedHirUnit>&
            expected_specialization,
        const semantic::SpecializedHirUnit& actual_specialization,
        const semantic::sv::Declaration& expected,
        const semantic::sv::Declaration& actual)
{
    const auto same_type_profile = [](
                                       const semantic::SpecializedHirUnit& expected_specialization,
                                       const semantic::sv::Declaration& expected,
                                       const semantic::SpecializedHirUnit& actual_specialization,
                                       const semantic::sv::Declaration& actual) {
        if (expected.type.has_value() != actual.type.has_value()) {
            return false;
        }
        if (!expected.type) {
            return true;
        }
        if (hierarchy_sv_parameters_detail::
                compiled_systemverilog_type_identity(*expected.type)
            == hierarchy_sv_parameters_detail::
                compiled_systemverilog_type_identity(*actual.type)) {
            return true;
        }
        const auto expected_width
            = hierarchy_sv_type_layout_detail::
                systemverilog_declaration_width(
                    expected_specialization, expected);
        const auto actual_width
            = hierarchy_sv_type_layout_detail::
                systemverilog_declaration_width(
                    actual_specialization, actual);
        return expected_width && actual_width
            && *expected_width == *actual_width
            && expected.type->target.spelling
            == actual.type->target.spelling
            && expected.type->value_form == actual.type->value_form
            && expected.type->container_form
            == actual.type->container_form
            && expected.type->signed_value == actual.type->signed_value
            && expected.type->four_state == actual.type->four_state;
    };

    if (!expected.callable || !actual.callable
        || expected.callable->function != actual.callable->function
        || expected.callable->formals.size()
            != actual.callable->formals.size()) {
        return false;
    }
    if (expected.callable->function) {
        auto expected_result = expected;
        auto actual_result = actual;
        expected_result.type = expected.callable->return_type;
        actual_result.type = actual.callable->return_type;
        if (!expected_specialization
            || !same_type_profile(
                *expected_specialization, expected_result,
                actual_specialization, actual_result)) {
            return false;
        }
    }
    for (std::size_t index = 0U;
        index < expected.callable->formals.size(); ++index) {
        const auto expected_formal = expected_specialization
            ? expected_specialization->find_declaration(
                  expected.callable->formals[index])
            : compiled.find_declaration(expected.callable->formals[index]);
        const auto actual_formal = actual_specialization.find_declaration(
            actual.callable->formals[index]);
        if (!expected_formal
            || expected_formal->systemverilog == nullptr
            || !actual_formal
            || actual_formal->systemverilog == nullptr) {
            return false;
        }
        const auto& expected_record = *expected_formal->systemverilog;
        const auto& actual_record = *actual_formal->systemverilog;
        if (expected_record.direction != actual_record.direction
            || expected_record.const_reference
                != actual_record.const_reference
            || expected_record.static_reference
                != actual_record.static_reference
            || !expected_specialization
            || !same_type_profile(
                *expected_specialization, expected_record,
                actual_specialization, actual_record)) {
            return false;
        }
    }
    return true;
}

} // namespace fsim::elaboration
