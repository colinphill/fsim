// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/simir.hpp"

#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

struct SignalHot;

namespace operation_list_detail {

/// Shared operation-body comparator used by Process and derived program views.
/// Shape/layout validation remains with the caller; this helper checks every
/// operation alternative and stores hierarchy-specific differences sparsely.
struct ShareAccess {
    [[nodiscard]] static bool shareable(const OperationList& operations);
    [[nodiscard]] static bool shareable_operation(const Operation& operation);
    /// shareable, or also invocations of design subprogram programs and
    /// their returns: lists share() can compare (with `shareable_checked`)
    /// though the process sharing that shareable() gates does not take them
    /// (the elaboration-time evaluation memo does).
    [[nodiscard]] static bool comparable(const OperationList& operations);
    [[nodiscard]] static bool comparable_operation(const Operation& operation);
    /// `shareable_checked`: both lists are known to be shareable.
    [[nodiscard]] static bool share(
        const OperationList& representative,
        OperationList& candidate,
        std::span<const Signal> signals,
        OperationList::Storage* recycled_operations = nullptr,
        bool shareable_checked = false);
    [[nodiscard]] static bool share(
        const OperationList& representative,
        OperationList& candidate,
        std::span<const SignalHot> signals,
        OperationList::Storage* recycled_operations = nullptr,
        bool shareable_checked = false);

    // Runtime-state codec access. An instance list is its shared body plus
    // per-instruction overrides plus debug-scope remaps (canonical scope of
    // the body to this instance's scope).

    /// Instructions whose operation differs from the shared body other than
    /// through a debug-scope remap, ascending.
    [[nodiscard]] static std::vector<OperationList::size_type>
    instance_override_indices(const OperationList& operations);
    [[nodiscard]] static std::size_t debug_scope_count(
        const OperationList& operations) noexcept;
    [[nodiscard]] static const InternedString& debug_scope_canonical(
        const OperationList& operations, std::size_t index);
    [[nodiscard]] static const InternedString& debug_scope_instance(
        const OperationList& operations, std::size_t index);
    [[nodiscard]] static InternedString& debug_scope_instance(
        OperationList& operations, std::size_t index);
    /// Whether instruction `index` has an operation or debug-point override.
    [[nodiscard]] static bool has_instruction_override(
        const OperationList& operations, OperationList::size_type index);
    /// Remap the debug scope `canonical` of the shared body to `instance`
    /// (replacing an existing remap of it).
    static void remap_debug_scope(OperationList& operations,
        const InternedString& canonical, InternedString instance);
    /// Install decoded debug-scope remaps; false (nothing changed) when a
    /// canonical scope is empty or repeated.
    [[nodiscard]] static bool set_debug_scopes(OperationList& operations,
        std::vector<std::pair<InternedString, InternedString>> scopes);
    /// An instance list's binding record (REPLAN R5 S2): the signal remap
    /// (canonical body signal to instance signal, ascending, identities
    /// left out) that rewrites the shared body's signal operands into this
    /// instance's, and the instructions whose overrides it does not
    /// explain (ascending). False when no remap of the body's signal
    /// operands reproduces the instance (its overrides then stand alone).
    [[nodiscard]] static bool binding_record(const OperationList& operations,
        std::vector<std::pair<SignalId, SignalId>>& remap,
        std::vector<OperationList::size_type>& unexplained);
    /// Rebuilds an instance list holding only its shared body from its
    /// binding record: the remapped signal operands, then the unexplained
    /// overrides. False (nothing changed) when the record is not canonical.
    [[nodiscard]] static bool apply_binding_record(OperationList& operations,
        const std::vector<std::pair<SignalId, SignalId>>& remap,
        std::vector<std::pair<OperationList::size_type, Operation>> unexplained);

    /// Whether two comparable lists hold the same operations, every signal
    /// the same signal (no remap), debug scopes aside.
    [[nodiscard]] static bool same_operations(
        const OperationList& first, const OperationList& second);

private:
    template<typename SignalRecord>
    [[nodiscard]] static bool share_impl(
        const OperationList& representative,
        OperationList& candidate,
        std::span<const SignalRecord> signals,
        OperationList::Storage* recycled_operations,
        bool shareable_checked,
        std::map<SignalId, SignalId>* assigned_signals = nullptr,
        bool check_signal_layouts = true);
};

} // namespace operation_list_detail
} // namespace fsim::runtime::simir
