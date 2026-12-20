// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "vhdl_lowering_index.hpp"

#include <source_location>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fsim::elaboration {

struct VhdlHirTypeValidationIssue {
    std::string code;
    std::string message;
    semantic::SourceSpanId source;
    /// The fsim source line that found it (FSIM_DIAGNOSTIC_ORIGIN).
    std::source_location origin { std::source_location::current() };
    /// A warning: the design is accepted (FSIM-ELAB-VHALIAS-006).
    bool warning { };
};

/// Whether a VHDL expression is locally static (IEEE 1076-2019 9.4.2). The
/// type validator owns this rule; other elaboration checks defer to it.
[[nodiscard]] bool vhdl_locally_static_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// Whether a VHDL expression is globally static (IEEE 1076-2019 9.4.3), by
/// the same rule with the primaries 9.4.3 adds.
[[nodiscard]] bool vhdl_globally_static_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// The expressions of an architecture (with its entity) or of a package
/// (the unit as both) that are evaluated before the run (owner decision
/// 11-26, option B; IEEE 1076-2019 14.3, 14.4, 14.5.3, 14.5.5, 14.7.5.2),
/// as ExpressionId values: only these report a static index, slice or
/// division error early, anything else is the run-time check of its
/// evaluation. The type validator owns this rule (evaluated_before_run);
/// the analysis rule groups defer to it.
[[nodiscard]] std::unordered_set<std::uint32_t>
vhdl_expressions_evaluated_before_run(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture);

[[nodiscard]] std::vector<VhdlHirTypeValidationIssue>
validate_vhdl_hir_types(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture,
    VhdlLoweringIndex* index = nullptr);

} // namespace fsim::elaboration
