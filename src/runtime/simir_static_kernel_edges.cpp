// SPDX-License-Identifier: Apache-2.0
//
// Edge detection of the engine v4 static kernel on kernel-owned signals: a
// signal's edge bit is compared with the last one seen when its pending
// changes are checked.
#include "fsim/runtime/simir_interpreter.hpp"
#include "simir_internal.hpp"
#include "simir_static_kernel_state.hpp"

namespace fsim::runtime::simir {

void Interpreter::Impl::StaticKernel::note_edge_change(const std::uint32_t slot)
{
    slots_[slot].trigger_pending = true;
    trigger_queue_.push_back(slot);
}

void Interpreter::Impl::StaticKernel::check_owned_edges()
{
    for (const auto slot_index : trigger_queue_) {
        auto& slot = slots_[slot_index];
        slot.trigger_pending = false;
        const auto before = slot.edge_seen;
        const auto after = slot_edge_bit(slot_index);
        slot.edge_seen = after;
        for (const auto& reader : slot.edges) {
            if (edge_matches(reader.edge, before, after)) {
                schedule_edge(reader.member);
            }
        }
    }
    trigger_queue_.clear();
}

} // namespace fsim::runtime::simir
