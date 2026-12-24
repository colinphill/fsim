// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <string_view>
#include <vector>

namespace fsim::frontend {

/// A covergroup variable's `get_inst_coverage()` or `get_coverage()`, or
/// that of one of its coverpoints or crosses (IEEE 1800-2023 19.8, 19.9),
/// becomes, once the variable is bound to its instance, a call marked
/// `sv_coverage_query_instance` (payload: the instance's runtime identity)
/// or `sv_coverage_query_type` (payload: the covergroup's declaration
/// identity) whose one operand is the item: 0 for the covergroup, n for its
/// coverage declaration n - 1.
[[nodiscard]] constexpr bool is_coverage_query(
    const support::ExpressionMarker marker) noexcept
{
    return marker == support::ExpressionMarker::sv_coverage_query_instance
        || marker == support::ExpressionMarker::sv_coverage_query_type;
}

/// A coverage query or the `new` of a class's covergroup (19.4): the calls
/// the coverage service answers.
[[nodiscard]] constexpr bool is_coverage_call(
    const support::ExpressionMarker marker) noexcept
{
    return is_coverage_query(marker)
        || marker == support::ExpressionMarker::sv_coverage_new;
}

/// The marked task calls of functional coverage: a sample (19.8), start()
/// and stop(), and the assignment of an option (19.7, 19.7.1).
[[nodiscard]] constexpr bool is_coverage_task(
    const support::ExpressionMarker marker) noexcept
{
    using Marker = support::ExpressionMarker;
    return marker == Marker::sv_coverage_sample_procedural
        || marker == Marker::sv_coverage_sample_explicit
        || marker == Marker::sv_coverage_sample_event
        || marker == Marker::sv_coverage_control_start
        || marker == Marker::sv_coverage_control_stop
        || marker == Marker::sv_coverage_option_assign
        || marker == Marker::sv_coverage_type_option_assign;
}

/// Resolve SystemVerilog covergroup types, coverage references, constructor
/// and sample profiles, and deterministic instance identities in one merged
/// project snapshot. Source-owned tokens remain unchanged.
[[nodiscard]] bool resolve_systemverilog_covergroups(
    ParsedDesign& design,
    std::vector<Diagnostic>& diagnostics);

} // namespace fsim::frontend
