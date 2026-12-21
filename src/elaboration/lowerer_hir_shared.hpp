// SPDX-License-Identifier: Apache-2.0
#pragma once

// Helpers the HIR lowering files share (one definition each; they were
// copied into lowerer_hir_capability.cpp and lowerer_hir_expression.cpp).

#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/trace.hpp"

#include <concepts>
#include <optional>
#include <source_location>
#include <string>

namespace fsim::elaboration {

// Reports a keyed hierarchical lookup that decided nothing, with the
// line that gave up, on the hir-hierarchical trace channel (gate BE H6:
// the text routes those lookups fall back to are being removed).
[[nodiscard]] inline std::nullopt_t hir_undecided(const char* what,
    const std::string& scope,
    const std::source_location where = std::source_location::current())
{
    if (support::trace_enabled(support::TraceChannel::hir_hierarchical)) {
        support::trace(support::TraceChannel::hir_hierarchical,
            std::string { "undecided " } + what + " at line "
                + std::to_string(where.line()) + " from '" + scope + "'");
    }
    return std::nullopt;
}

// Whether the attribute name `node` denotes one of `attributes`: the
// predefined attribute (16.2) typing stored for it (12.5). The designator
// is never compared again (gate BD2 K5); a node typing left without one
// denotes none of them.
template <std::same_as<semantic::vhdl::PredefinedAttribute>... Attributes>
[[nodiscard]] bool hir_attribute_is(const semantic::vhdl::Expression& node,
    const Attributes... attributes) noexcept
{
    return node.predefined_attribute
        && ((*node.predefined_attribute == attributes) || ...);
}

} // namespace fsim::elaboration
