// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace fsim::semantic {

/// Whether two subtype indications denote subtypes of one base type, which is
/// what an association needs of its formal and actual (IEEE 1076-2008 6.3,
/// 6.5.7): NATURAL and INTEGER, or STD_LOGIC and STD_ULOGIC, have one. False
/// when a base type is not known. Every edition mixes (owner 11-23).
[[nodiscard]] bool vhdl_same_base_type(const CompiledDesign& design,
    const vhdl::SubtypeIndication& left, const vhdl::SubtypeIndication& right);

/// The pairing of a default generic or port map aspect (IEEE 1076-2008
/// 7.3.3): for each local of the component the index in `formals` of the
/// entity formal of the same simple name (15.4: extended identifiers keep
/// their case). When a local has no such formal, which 7.3.3 makes an error,
/// lists of one size without a common name still pair by position (see the
/// definition); none otherwise.
[[nodiscard]] std::optional<std::vector<std::size_t>>
vhdl_default_binding_pairing(const CompiledDesign& design,
    std::span<const DeclarationId> locals,
    std::span<const DeclarationId> formals);

} // namespace fsim::semantic
