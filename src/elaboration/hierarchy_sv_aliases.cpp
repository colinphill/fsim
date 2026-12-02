// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"

namespace fsim::elaboration {

void HierarchyBuilder::add_systemverilog_alias_connections(
    const SystemVerilogAliasPlan& plan,
    const std::string_view path,
    const SignalMap& signals,
    SpecializationInfo& specialization,
    const std::optional<OccurrenceId> owner)
{
    std::size_t ordinal { };
    for (const auto& connection : plan.connections) {
        // The nets by their declarations (gate BE H6).
        const auto left = bound_systemverilog_object(signals,
            connection.left_declaration, connection.left, "alias connection");
        const auto right = bound_systemverilog_object(signals,
            connection.right_declaration, connection.right,
            "alias connection");
        if (!left || !right) {
            report(
                "FSIM-ELAB-SVALIAS-002",
                "cannot bind a SystemVerilog alias connection to its "
                "packed nets",
                connection.source);
            continue;
        }
        if (*left == *right
            && connection.left_offset == connection.right_offset) {
            continue;
        }
        const auto process_index = design_.process_count();
        const auto process_id = static_cast<ProcessId>(process_index);
        if (static_cast<std::size_t>(process_id) != process_index) {
            throw std::length_error { "too many SimIR processes" };
        }
        Process process;
        process.id = process_id;
        process.name = std::string { path } + ".$alias_"
            + std::to_string(ordinal++);
        process.origin = support::GeneratedObjectOrigin::alias_adapter;
        process.scheduling_domain
            = ProcessSchedulingDomain::systemverilog;
        process.switch_source = *left;
        process.switch_target = *right;
        process.switch_source_offset = connection.left_offset;
        process.switch_target_offset = connection.right_offset;
        process.switch_width = connection.width;
        process.switch_bidirectional = true;
        process.initialize = false;
        process.operations.emplace_back(Halt { });
        specialization.processes.push_back(process.id);
        design_.append_process_record(std::move(process), owner);
    }
    for (const auto& [left, right] : plan.joined_nets) {
        const auto process_index = design_.process_count();
        const auto process_id = static_cast<ProcessId>(process_index);
        if (static_cast<std::size_t>(process_id) != process_index) {
            throw std::length_error { "too many SimIR processes" };
        }
        Process process;
        process.id = process_id;
        process.name = std::string { path } + ".$alias_"
            + std::to_string(ordinal++);
        process.origin = support::GeneratedObjectOrigin::alias_adapter;
        process.scheduling_domain
            = ProcessSchedulingDomain::systemverilog;
        process.switch_source = left;
        process.switch_target = right;
        process.switch_bidirectional = true;
        process.initialize = false;
        process.operations.emplace_back(Halt { });
        specialization.processes.push_back(process.id);
        design_.append_process_record(std::move(process), owner);
    }
}

} // namespace fsim::elaboration
