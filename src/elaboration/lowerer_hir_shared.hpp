// SPDX-License-Identifier: Apache-2.0
#pragma once

// Helpers the HIR lowering files share (one definition each; they were
// copied into lowerer_hir_capability.cpp and lowerer_hir_expression.cpp).

#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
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

// 'LEFT, 'RIGHT, 'LOW or 'HIGH (16.2.2, 16.2.3).
[[nodiscard]] inline bool hir_scalar_bound_attribute(
    const semantic::vhdl::Expression& node) noexcept
{
    using Attribute = semantic::vhdl::PredefinedAttribute;
    return hir_attribute_is(node, Attribute::left, Attribute::right,
        Attribute::low, Attribute::high);
}

// STD_LOGIC_SIGNED (true) or STD_LOGIC_UNSIGNED (false) when `native` is a
// declaration of one of them: those packages interpret their
// STD_LOGIC_VECTOR operands as SIGNED or UNSIGNED; none for any other
// callee.
[[nodiscard]] inline std::optional<bool> vhdl_synopsys_vector_signedness(
    const semantic::VhdlNativeIntrinsic* native) noexcept
{
    if (native == nullptr) {
        return std::nullopt;
    }
    if (native->package_id
        == semantic::VhdlNativePackage::ieee_std_logic_signed) {
        return true;
    }
    if (native->package_id
        == semantic::VhdlNativePackage::ieee_std_logic_unsigned) {
        return false;
    }
    return std::nullopt;
}

} // namespace fsim::elaboration
