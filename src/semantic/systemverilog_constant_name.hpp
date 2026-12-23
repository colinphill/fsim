// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace fsim::semantic {

/// The declaration a name written in a constant expression denotes in
/// `specialization`: the constant analysis selected, or, where the written
/// scope did not decide it (a bind actual, a class or package body), the one
/// the specialization has. `dotted_root` is what a dotted name starts with
/// (`P` of `P.m`, IEEE 1800-2023 7.2.1), empty for any other name.
[[nodiscard]] std::optional<DeclarationId> resolve_systemverilog_constant_name(
    const SpecializedHirUnit& specialization, const sv::Expression& expression,
    std::string_view dotted_root);

/// The classes from `derived` through its bases (IEEE 1800-2023 8.13) to
/// `owner`, or to the first that declares the parameter or property
/// `declaration`; empty when there is none.
[[nodiscard]] std::vector<const sv::ClassDeclaration*>
systemverilog_base_class_path(const CompiledDesign& design,
    const sv::ClassDeclaration& derived, const sv::ClassDeclaration& owner);
[[nodiscard]] std::vector<const sv::ClassDeclaration*>
systemverilog_base_class_path(const CompiledDesign& design,
    const sv::ClassDeclaration& derived, DeclarationId declaration);

} // namespace fsim::semantic
