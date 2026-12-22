// SPDX-License-Identifier: Apache-2.0
//
// Edge detection of the engine v4 static kernel on kernel-owned signals.
#include "fsim/runtime/simir_interpreter.hpp"
#include "simir_internal.hpp"
#include "simir_static_kernel_edges.hpp"
#include "simir_static_kernel_state.hpp"

#include <algorithm>
#include <optional>

namespace fsim::runtime::simir {

using static_kernel_detail::dispatch_group_tag;
using static_kernel_detail::no_slot;
using static_kernel_detail::WriterRegion;

void Interpreter::Impl::StaticKernel::note_edge_change(const std::uint32_t slot_index)
{
    auto& slot = slots_[slot_index];
    // A replayed change carries the edge bit its write left.
    const auto now = replay_edge_ != 0U ? static_cast<Logic4>(replay_edge_ - 1U)
                                        : slot_edge_bit(slot_index);
    std::optional<ProcessId> writer;
    if (scratch().running_member == no_slot
        && scratch().running_partition == no_slot) {
        writer = last_writer_[slot_index];
        if (!slot.tracks_writer && slot.writers.size() > 1U) {
            // Disjoint writers: the one of the edge bit.
            const auto found = std::ranges::find_if(slot.writers,
                [](const WriterRegion& region) { return region.offset == 0U; });
            writer = found != slot.writers.end() ? found->process : *writer;
        }
    }
    if (!slot.trigger_pending) {
        slot.trigger_pending = true;
        slot.trigger_position
            = trigger_queue_.queue(slot_index, slot.edge_seen, now, writer);
    } else {
        trigger_queue_.change(slot.trigger_position, now, writer);
    }
}

void Interpreter::Impl::StaticKernel::check_owned_edges()
{
    if (trigger_queue_.empty()) {
        return;
    }
    trigger_queue_.take(checked_edges_);
    for (const auto& pending : checked_edges_) {
        auto& slot = slots_[pending.slot];
        slot.trigger_pending = false;
        const auto before = slot.edge_seen;
        const auto after = slot_edge_bit(pending.slot);
        slot.edge_seen = after;
        for (const auto& reader : slot.edges) {
            if (edge_matches(reader.edge, before, after)) {
                schedule_edge(reader.member);
                continue;
            }
            for (const auto& step : pending.steps) {
                if (edge_matches(reader.edge, step.from, step.to)) {
                    schedule_passed_edge(reader.member, step.writer);
                }
            }
        }
    }
}

// A process does not wait for its event control while it runs, so it does
// not hear an edge it made and undid itself (IEEE 1800-2023 9.4.2).
void Interpreter::Impl::StaticKernel::schedule_passed_edge(
    const std::uint32_t id, const ProcessId writer)
{
    if ((id & dispatch_group_tag) == 0U) {
        if (member_process_[id] != writer) {
            schedule_edge(id);
        }
        return;
    }
    const auto& members = dispatch_groups_[id & ~dispatch_group_tag].members;
    if (std::ranges::none_of(members, [&](const std::uint32_t member) {
            return member_process_[member] == writer;
        })) {
        schedule_edge(id);
        return;
    }
    for (const auto member : members) {
        if (member_process_[member] != writer) {
            schedule(member);
        }
    }
}

} // namespace fsim::runtime::simir
