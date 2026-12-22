// SPDX-License-Identifier: Apache-2.0
//
// What the operands of a constant expression are, from their declarations
// alone: the function a call names, strings, and real, time and handle values.
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <utility>

namespace fsim::elaboration {

/// The static method a call marked sv_static_method selects, with the class
/// that declares it; null when there is none.
[[nodiscard]] std::pair<const semantic::sv::ClassDeclaration*,
    const semantic::sv::ClassMethod*>
constant_static_method(const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& call);

/// The function `call` names, with its return type and the scope that type
/// is named in (IEEE 1800-2023 13.4). Null for no call, and for a method whose
/// return type may read parameters of its class, which `specialization` does
/// not bind.
[[nodiscard]] const semantic::sv::Declaration* constant_call_function(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& call);

/// A relational operator on strings, compared in lexicographic order (IEEE
/// 1800-2023 6.16); none unless an operand has type string and both are
/// constant. Two string literals are packed values (5.9), not strings.
[[nodiscard]] std::optional<bool> compare_constant_strings(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& relation);

/// Return true when an expression contains real-family, time, or chandle HIR
/// that requires the scalar evaluator instead of the packed evaluator.
[[nodiscard]] bool hir_systemverilog_scalar_expression_applicable(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

} // namespace fsim::elaboration
