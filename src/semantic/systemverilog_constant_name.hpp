// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <string_view>

namespace fsim::semantic {

/// The declaration a name written in a constant expression denotes in
/// `specialization`: the constant analysis selected, or, where the written
/// scope did not decide it (a bind actual, a class or package body), the one
/// the specialization has. `dotted_root` is what a dotted name starts with
/// (`P` of `P.m`, IEEE 1800-2023 7.2.1), empty for any other name.
[[nodiscard]] std::optional<DeclarationId> resolve_systemverilog_constant_name(
    const SpecializedHirUnit& specialization, const sv::Expression& expression,
    std::string_view dotted_root);

} // namespace fsim::semantic
