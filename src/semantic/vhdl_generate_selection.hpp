// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"

#include <string>

namespace fsim::semantic {

/// The arm an if or case generate statement elaborates (IEEE 1076-2008 11.8).
struct VhdlGenerateArm {
    /// The region itself (the arm under its own condition), its else region,
    /// or the region of the selected alternative; none when no arm is taken.
    const vhdl::GenerateRegion* body { };
    /// Set when the arm cannot be decided, or the statement is in error.
    std::string code;
    std::string message;
    SourceSpanId source { };
};

/// The one decision of a generate condition's truth and of a case generate's
/// alternative. `unit` carries the hierarchy identities of the occurrence.
[[nodiscard]] VhdlGenerateArm select_vhdl_generate_arm(
    const SpecializedHirUnit& unit, const vhdl::GenerateRegion& region);

/// The else (or elsif) region of an if generate statement, or none.
[[nodiscard]] const vhdl::GenerateRegion* vhdl_else_generate(
    const vhdl::GenerateRegion& region);

} // namespace fsim::semantic
