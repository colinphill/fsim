// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"
#include "lowerer_internal.hpp"
#include "fsim/semantic/vhdl_block_guard.hpp"

#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {

void HierarchyBuilder::append_generated_vhdl_processes(Lowerer& source,
    const semantic::vhdl::Unit& owner, SpecializationInfo& specialization)
{
    auto generated_processes = source.take_generated_processes();
    record_lowering_census(
        vhdl_lowerer_generated_processes_, generated_processes.size());
    for (auto& [generated, generated_owner] : generated_processes) {
        generated.language_standard = owner.standard;
        generated.compatibility_profile = owner.compatibility_profile;
        canonicalize_process_operations(generated);
        specialization.processes.push_back(generated.id);
        design_.append_process_record(std::move(generated), generated_owner);
    }
}

void HierarchyBuilder::append_vhdl_foreign_architecture_process(
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture,
    const semantic::SpecializedHirUnit& specialized,
    const SignalMap& signals,
    const std::string_view path,
    SpecializationInfo& specialization,
    const std::optional<OccurrenceId> owner)
{
    if (!semantic::vhdl::foreign_architecture_binding(architecture)) {
        return;
    }
    Process placeholder;
    placeholder.id = static_cast<ProcessId>(design_.process_count());
    placeholder.name = std::string { path }
        + std::string { vhdl_foreign_architecture_process_suffix };
    placeholder.language_standard = architecture.standard;
    placeholder.compatibility_profile = architecture.compatibility_profile;
    // The model's execution function acts through the drivers a VHPI
    // program creates for it (vhpi_create, vhpi_schedule_transaction); the
    // process itself never runs a statement.
    placeholder.operations.emplace_back(WaitForever { });
    const auto drive = [&](const semantic::vhdl::Unit& owner,
                           const bool ports) {
        for (const auto declaration_id : owner.declarations) {
            const auto declaration = specialized.find_declaration(
                declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            const auto& object = *declaration->vhdl;
            const bool driven = ports
                ? object.form == semantic::vhdl::DeclarationForm::port
                    && (object.direction == semantic::vhdl::Direction::output
                        || object.direction
                            == semantic::vhdl::Direction::inout
                        || object.direction
                            == semantic::vhdl::Direction::buffer)
                : object.form == semantic::vhdl::DeclarationForm::signal;
            if (!driven) {
                continue;
            }
            const auto found = std::ranges::find_if(signals,
                [&](const auto& entry) {
                    return support::equal_ignoring_ascii_case(
                        entry.first, object.name);
                });
            if (found == signals.end()
                || found->second >= design_.signals_.size()) {
                continue;
            }
            const auto width = design_.signals_[found->second]
                                   .initial_value.width();
            if (width == 0U) {
                continue;
            }
            // An out, inout or buffer port of the instance is a source of
            // its actual whether or not it has a driver (IEEE 1076-2019
            // 6.4.2.3); with none it drives its default (14.7.3.2 e)), the
            // value a driver created for it holds until its first
            // transaction (14.7.2), so the placeholder drives it from the
            // start. A signal of the architecture has only drivers as
            // sources: its region stays dormant until the elaboration
            // function creates a driver for it (vhpi_create, 20.4.2, 23.6).
            placeholder.driver_regions.push_back(Process::DriverRegion {
                found->second, 0U, static_cast<std::uint32_t>(width), true,
                !ports });
        }
    };
    drive(entity, true);
    drive(architecture, false);
    canonicalize_process_operations(placeholder);
    specialization.processes.push_back(placeholder.id);
    design_.append_process_record(std::move(placeholder), owner);
}

bool HierarchyBuilder::report_vhdl_unspecified_inference(
    const std::optional<semantic::SourceSpanId> failure)
{
    if (!failure) {
        return false;
    }
    report(
        "FSIM-ELAB-VHUNSPEC-001",
        "VHDL-2019 unspecified interface types do not infer one "
        "consistent callable profile",
        compiled_source_span(*compiled_, *failure));
    return true;
}

bool HierarchyBuilder::lower_compiled_vhdl_generated_processes(
    std::vector<VhdlHirMaterialization>& materializations,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture,
    StringMap& string_objects,
    ReadOnlyStringSet& read_only_strings,
    ContainerMap& container_objects,
    ReadOnlyContainerSet& read_only_containers,
    SpecializationInfo& specialization,
    std::size_t& concurrent_order,
    std::vector<std::size_t>* const deferred,
    const std::vector<std::size_t>* const only)
{
    // With `deferred`, a generated region that contains an external name is
    // collected there and lowered, through `only`, once the architecture's
    // instances exist (IEEE 1076-2008 8.7, 14.5).
    const auto external_spans = deferred != nullptr
        ? compiled_vhdl_external_name_spans(architecture)
        : std::vector<const semantic::SourceSpan*> { };
    const auto names_external = [&](const semantic::SourceSpanId source) {
        return compiled_source_encloses(source, external_spans);
    };

    for (std::size_t materialization_index { };
         materialization_index < materializations.size();
         ++materialization_index) {
        auto& materialization = materializations[materialization_index];
        if (only != nullptr
            && std::ranges::find(*only, materialization_index)
                == only->end()) {
            continue;
        }
        if (!external_spans.empty()
            && names_external(materialization.region->source)) {
            deferred->push_back(materialization_index);
            continue;
        }
        Lowerer generated_lowerer {
            design_,
            materialization.signals,
            materialization.read_only_signals,
            string_objects,
            read_only_strings,
            container_objects,
            read_only_containers,
            diagnostics_,
        };
        generated_lowerer.set_vhdl_lowering_index(
            &vhdl_lowering_index_);
        generated_lowerer.set_specialized_hir_unit(
            &materialization.specialization);
        generated_lowerer.set_occurrence(materialization.occurrence);
        // A generate or block region names the same package objects as its
        // architecture (IEEE 1076-2019 14.4.2, 12.3): a composite package
        // constant is read from its design-wide storage there too.
        generated_lowerer.set_package_constant_signal(
            [&](const semantic::DeclarationId constant) {
                return compiled_vhdl_package_constant_signal(
                    materialization.specialization, constant);
            });
        if (materialization.region->kind
                == semantic::vhdl::GenerateKind::block
            && materialization.region->condition
            && !generated_lowerer.diagnose_hir_vhdl_block_guard(
                *materialization.region->condition)) {
            return false;
        }
        // An inout block port associated by subelements has both an input
        // and an output adapter (materialize_compiled_vhdl_generated_block):
        // it is split as an instance's inout formal is, its effective value
        // the conversion of its actuals and its driving value its own
        // drivers' (the mirror), which the output adapter reads (IEEE
        // 1076-2019 6.5.7.1, 14.7.3.2-3).
        std::unordered_set<SignalId> split_block_ports;
        for (const auto& adapter : materialization.block_output_adapters) {
            split_block_ports.insert(adapter.port);
        }
        for (const auto& adapter :
            materialization.block_input_adapters) {
            record_lowering_census(
                vhdl_generated_input_actual_occurrences_);
            const bool split = split_block_ports.contains(adapter.destination);
            if (lower_compiled_vhdl_input_conversion(generated_lowerer,
                    materialization.specialization, adapter.expression,
                    adapter.destination, materialization.path,
                    adapter.subtype, architecture)) {
                append_generated_vhdl_processes(
                    generated_lowerer, architecture, specialization);
                if (split) {
                    add_vhdl_formal_driving_mirror(adapter.destination);
                }
                continue;
            }
            if (split) {
                report(
                    "FSIM-ELAB-VHBLOCK-002",
                    "inout block port associated by subelements requires "
                    "each part's actual to be a signal name, a conversion "
                    "of one, or a literal",
                    compiled_source_span(*compiled_, adapter.source));
                return false;
            }
            auto lowered = generated_lowerer.lower_hir_input_actual(
                adapter.expression,
                adapter.destination,
                frontend::Language::Vhdl2008,
                materialization.path,
                concurrent_order++,
                adapter.subtype);
            if (!lowered) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "compiled VHDL block input default could not be "
                    "lowered from HIR",
                    compiled_source_span(*compiled_, adapter.source));
                return false;
            }
            lowered->language_standard = architecture.standard;
            lowered->compatibility_profile
                = architecture.compatibility_profile;
            canonicalize_process_operations(*lowered);
            specialization.processes.push_back(lowered->id);
            design_.append_process_record(
                std::move(*lowered), generated_lowerer.occurrence());
            append_generated_vhdl_processes(
                generated_lowerer, architecture, specialization);
        }
        for (const auto& adapter :
            materialization.block_output_adapters) {
            record_lowering_census(vhdl_port_output_actual_occurrences_);
            auto lowered = generated_lowerer.lower_hir_output_actual(
                adapter.port,
                adapter.expression,
                frontend::Language::Vhdl2008,
                materialization.path,
                concurrent_order++);
            if (!lowered) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "compiled VHDL block output port actual could not be "
                    "lowered from HIR",
                    compiled_source_span(*compiled_, adapter.source));
                return false;
            }
            // The out side of a split inout port reads its driving value.
            if (vhdl_formal_driving_mirrors_.contains(adapter.port)) {
                read_vhdl_formal_driving_values(*lowered);
            }
            lowered->language_standard = architecture.standard;
            lowered->compatibility_profile
                = architecture.compatibility_profile;
            canonicalize_process_operations(*lowered);
            specialization.processes.push_back(lowered->id);
            design_.append_process_record(
                std::move(*lowered), generated_lowerer.occurrence());
            append_generated_vhdl_processes(
                generated_lowerer, architecture, specialization);
        }
        // Each scalar part of a mode-view port copies one way: an input
        // part follows its actual signal, an output part drives it (IEEE
        // 1076-2019 6.5.2, 6.5.7.1).
        for (const auto& route : materialization.block_view_routes) {
            if (route.from >= design_.signals_.size()
                || route.to >= design_.signals_.size()
                || route.width == 0U) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "compiled VHDL mode-view block port route names an "
                    "invalid signal",
                    compiled_source_span(*compiled_,
                        materialization.region->source));
                return false;
            }
            Process copy;
            copy.id = static_cast<ProcessId>(design_.process_count());
            copy.name = materialization.path + ".port_view_"
                + std::to_string(copy.id);
            copy.language_standard = architecture.standard;
            copy.compatibility_profile = architecture.compatibility_profile;
            // A part of a record of mixed kinds (an INTEGER element of a
            // record held as STD_ULOGIC values) is converted to the value
            // kind of the signal it drives (IEEE 1076-2019 6.5.7.1).
            const auto from_kind = design_.signals_[route.from].value_kind;
            const auto to_kind = design_.signals_[route.to].value_kind;
            const bool convert = from_kind != to_kind;
            copy.register_count = convert ? 3U : 2U;
            copy.register_value_kinds.assign(2U, from_kind);
            if (convert) {
                copy.register_value_kinds.push_back(to_kind);
            }
            const auto source_width = design_.signals_[route.from]
                                          .initial_value.width();
            copy.static_sensitivity.push_back(Sensitivity {
                route.from, EdgeKind::any,
                route.from_offset == 0U && route.width == source_width
                    ? 0U : route.from_offset,
                route.from_offset == 0U && route.width == source_width
                    ? 0U : route.width });
            copy.operations.emplace_back(ReadSignal { 0U, route.from });
            copy.operations.emplace_back(Extract {
                1U, 0U, route.from_offset, route.width });
            if (convert) {
                copy.operations.emplace_back(CopyRegister { 2U, 1U });
            }
            copy.operations.emplace_back(WriteUpdateSlice {
                route.to, convert ? 2U : 1U, route.to_offset });
            copy.operations.emplace_back(WaitSensitivity { });
            copy.operations.emplace_back(Jump { 0U });
            copy.driver_regions.push_back(Process::DriverRegion {
                route.to, route.to_offset, route.width, false });
            canonicalize_process_operations(copy);
            specialization.processes.push_back(copy.id);
            design_.append_process_record(
                std::move(copy), generated_lowerer.occurrence());
        }
        for (const auto statement_id :
            materialization.region->concurrent_statements) {
            const auto statement
                = materialization.specialization.find_statement(
                    statement_id);
            const auto statement_source = statement
                    && statement->vhdl != nullptr
                ? statement->vhdl->source
                : materialization.region->source;
            if (report_vhdl_unspecified_inference(
                    generated_lowerer.hir_vhdl_unspecified_inference_failure(
                        statement_id))) {
                return false;
            }
            record_lowering_census(vhdl_generated_concurrent_occurrences_);
            if (lower_compiled_vhdl_formal_conversion(generated_lowerer,
                    statement_id, materialization.path, architecture)) {
                ++concurrent_order;
                continue;
            }
            const auto guard = materialization.region->kind
                    == semantic::vhdl::GenerateKind::block
                ? materialization.region->condition
                : std::nullopt;
            if (!guard) {
                // Instances with equal specializations repeat these
                // statements; the template cache replays them.
                auto occurrence = lower_cached_vhdl_occurrence(
                    entity, architecture, materialization.specialization,
                    generated_lowerer, statement_id, materialization.path,
                    concurrent_order++, std::nullopt,
                    materialization.generate_relative_discriminator,
                    architecture.declarations,
                    materialization.signal_declarations);
                if (!occurrence) {
                    report("FSIM-ELAB-HIR-001",
                        std::string {
                            "compiled generated VHDL concurrent statement "
                            "could not be lowered from HIR" }
                            + hir_lowering_rejection_detail(
                                generated_lowerer),
                        compiled_source_span(
                            *compiled_, statement_source));
                    return false;
                }
                if (occurrence->instance) {
                    auto& instance = *occurrence->instance;
                    canonicalize_process_operations(
                        occurrence->common, instance);
                    specialization.processes.push_back(instance.id);
                    // The statement it was lowered from names the process (VHPI
                    // vhpiEqProcessStmt, IEEE 1076-2019 11.1).
                    if (statement && statement->vhdl != nullptr) {
                        specialization.statement_sources.emplace_back(
                            instance.id, statement->vhdl->source);
                    }
                    design_.append_process_instance_record(
                        std::move(occurrence->common), std::move(instance),
                    generated_lowerer.occurrence());
                } else {
                    auto& process_instance = *occurrence->process;
                    process_instance.language_standard = architecture.standard;
                    process_instance.compatibility_profile
                        = architecture.compatibility_profile;
                    canonicalize_process_operations(process_instance);
                    specialization.processes.push_back(process_instance.id);
                    // The statement it was lowered from names the process (VHPI
                    // vhpiEqProcessStmt, IEEE 1076-2019 11.1).
                    if (statement && statement->vhdl != nullptr) {
                        specialization.statement_sources.emplace_back(
                            process_instance.id, statement->vhdl->source);
                    }
                    design_.append_process_record(
                std::move(process_instance), generated_lowerer.occurrence());
                }
                append_generated_vhdl_processes(
                    generated_lowerer, architecture, specialization);
                continue;
            }
            // The block's implicit GUARD is updated by the kernel process
            // in the update phase of each cycle in which a signal of the
            // guard condition is active (IEEE 1076-2019 14.7.4): its
            // assignment is a resolver program over those signals, which
            // also gives its initial value (14.7.5.2), not a process.
            if (const auto guard_declaration
                = semantic::vhdl::block_guard_declaration(
                    *materialization.region,
                    [&](const semantic::DeclarationId id)
                        -> const semantic::vhdl::Declaration* {
                        const auto found = materialization.specialization
                                               .find_declaration(id);
                        return found ? found->vhdl : nullptr;
                    })) {
                if (auto lowered_guard = generated_lowerer.lower_hir_vhdl_block_guard(
                        statement_id, *guard_declaration, materialization.path)) {
                    if (lowered_guard->constant) {
                        // A condition that reads no signal leaves GUARD at
                        // its initial value, the condition's (14.7.4,
                        // 14.7.5.2).
                        design_.signals_[lowered_guard->signal].initial_value
                            = PackedLogic4(1U, *lowered_guard->constant
                                    ? Logic4::one
                                    : Logic4::zero);
                        ++concurrent_order;
                        continue;
                    }
                    auto& guard_program = *lowered_guard->program;
                    auto& guard_process = guard_program.program.process;
                    guard_process.language_standard = architecture.standard;
                    guard_process.compatibility_profile
                        = architecture.compatibility_profile;
                    canonicalize_process_operations(guard_process);
                    const auto guard_process_id = guard_process.id;
                    design_.append_process_record(
                std::move(guard_process), generated_lowerer.occurrence());
                    VhdlSignalResolver resolver { guard_process_id,
                        guard_program.program.input, guard_program.program.output, { } };
                    resolver.sources = std::move(guard_program.sources);
                    design_.signals_[lowered_guard->signal].vhdl_resolver
                        = std::move(resolver);
                    append_generated_vhdl_processes(
                        generated_lowerer, architecture, specialization);
                    ++concurrent_order;
                    continue;
                }
            }
            auto lowered = generated_lowerer
                               .lower_hir_concurrent_statement(
                                   statement_id,
                                   frontend::Language::Vhdl2008,
                                   materialization.path,
                                   concurrent_order++,
                                   guard);
            if (!lowered) {
                report("FSIM-ELAB-HIR-001",
                    std::string {
                        "compiled generated VHDL concurrent statement "
                        "could not be lowered from HIR" }
                        + hir_lowering_rejection_detail(generated_lowerer),
                    compiled_source_span(
                        *compiled_, statement_source));
                return false;
            }
            lowered->language_standard = architecture.standard;
            lowered->compatibility_profile
                = architecture.compatibility_profile;
            canonicalize_process_operations(*lowered);
            specialization.processes.push_back(lowered->id);
            // The statement it was lowered from names the process (VHPI
            // vhpiEqProcessStmt, IEEE 1076-2019 11.1).
            if (statement && statement->vhdl != nullptr) {
                specialization.statement_sources.emplace_back(
                    lowered->id, statement->vhdl->source);
            }
            design_.append_process_record(
                std::move(*lowered), generated_lowerer.occurrence());
            append_generated_vhdl_processes(
                generated_lowerer, architecture, specialization);
        }
        for (const auto process_id :
            materialization.region->processes) {
            const auto process
                = materialization.specialization.find_process(process_id);
            const auto process_source = process
                    && process->vhdl != nullptr
                ? process->vhdl->source
                : materialization.region->source;
            if (report_vhdl_unspecified_inference(
                    generated_lowerer.hir_vhdl_unspecified_inference_failure(
                        process_id))) {
                return false;
            }
            record_lowering_census(vhdl_generated_process_lower_requests_);
            auto lowered = lower_cached_vhdl_occurrence(
                entity, architecture, materialization.specialization,
                generated_lowerer, semantic::StatementId { },
                materialization.path, concurrent_order++, process_id,
                materialization.generate_relative_discriminator,
                architecture.declarations,
                materialization.signal_declarations);
            if (!lowered) {
                report("FSIM-ELAB-HIR-001",
                    "compiled generated VHDL process could not be "
                    "lowered from HIR",
                    compiled_source_span(*compiled_, process_source));
                return false;
            }
            const bool anonymous_process = process
                && process->vhdl != nullptr
                && unnamed_process_scope(*compiled_, process->vhdl->scope);
            if (lowered->instance) {
                auto& instance = *lowered->instance;
                if (anonymous_process) {
                    instance.name = materialization.path;
                }
                canonicalize_process_operations(
                    lowered->common, instance);
                specialization.processes.push_back(instance.id);
                specialization.semantic_processes.emplace_back(
                    instance.id, process_id);
                design_.append_process_instance_record(
                    std::move(lowered->common), std::move(instance),
                    generated_lowerer.occurrence());
            } else {
                auto& process_instance = *lowered->process;
                if (anonymous_process) {
                    process_instance.name = materialization.path;
                }
                process_instance.language_standard = architecture.standard;
                process_instance.compatibility_profile
                    = architecture.compatibility_profile;
                canonicalize_process_operations(process_instance);
                specialization.processes.push_back(process_instance.id);
                specialization.semantic_processes.emplace_back(
                    process_instance.id, process_id);
                design_.append_process_record(
                std::move(process_instance), generated_lowerer.occurrence());
            }
            append_generated_vhdl_processes(
                generated_lowerer, architecture, specialization);
        }
    }
    return true;
}

} // namespace fsim::elaboration
