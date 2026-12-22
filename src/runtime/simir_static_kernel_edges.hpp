// SPDX-License-Identifier: Apache-2.0
//
// The edges an engine v4 static kernel owes its sequential members: which
// kernel-owned signals changed since the last check, and the values each one
// went through. An edge exists even when a later write of the same
// activation undoes it (IEEE 1800-2023 4.3, 9.4.2), so the values before and
// after the activation do not decide it.
#pragma once

#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_ids.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace fsim::runtime::simir::static_kernel_detail {

struct EdgeReader {
    std::uint32_t member { };
    EdgeKind edge { EdgeKind::posedge };
};

/// One change of a signal's edge bit by the process `writer`.
struct EdgeStep {
    Logic4 from { Logic4::x };
    Logic4 to { Logic4::x };
    ProcessId writer { };

    friend bool operator==(const EdgeStep&, const EdgeStep&) = default;
};

/// A signal that waits for its edge check. The steps are kept from its
/// second change on: one change is what its first and last value say.
struct PendingEdge {
    std::uint32_t slot { };
    Logic4 last { Logic4::x };
    /// The first change; none when combinational logic made it.
    std::optional<EdgeStep> first;
    std::vector<EdgeStep> steps;
};

class PendingEdges {
public:
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }

    /// Queues a signal's first change since its last check; the position
    /// is the one `change` takes. `writer` is none for combinational logic,
    /// whose values before it settles depend on the evaluation order.
    [[nodiscard]] std::uint32_t queue(const std::uint32_t slot,
        const Logic4 from, const Logic4 to,
        const std::optional<ProcessId> writer)
    {
        auto& entry = entries_.emplace_back();
        entry.slot = slot;
        entry.last = to;
        if (writer) {
            entry.first = EdgeStep { from, to, *writer };
        }
        return static_cast<std::uint32_t>(entries_.size() - 1U);
    }

    void change(const std::uint32_t position, const Logic4 to,
        const std::optional<ProcessId> writer)
    {
        auto& entry = entries_[position];
        const auto from = std::exchange(entry.last, to);
        if (entry.first) {
            entry.steps.push_back(*std::exchange(entry.first, std::nullopt));
        }
        if (writer && from != to) {
            const EdgeStep step { from, to, *writer };
            if (std::ranges::find(entry.steps, step) == entry.steps.end()) {
                entry.steps.push_back(step);
            }
        }
    }

    /// The queued signals, in the order they first changed; none remain.
    void take(std::vector<PendingEdge>& taken)
    {
        taken.clear();
        std::swap(taken, entries_);
    }

private:
    std::vector<PendingEdge> entries_;
};

} // namespace fsim::runtime::simir::static_kernel_detail
