// SPDX-License-Identifier: Apache-2.0
//
// Which expressions are constant (IEEE 1800-2023 11.2.1), told from their form
// and the declarations they name, without their values.
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"

namespace fsim::elaboration {

/// A set membership `a inside {...}` (IEEE 1800-2023 11.4.13): its operands
/// are the value and the items.
[[nodiscard]] bool is_membership(
    const semantic::sv::Expression& expression) noexcept;

/// Return whether an expression uses only SystemVerilog constant-expression
/// forms. This is separate from evaluation: a variable with a constant
/// initializer is still not a constant expression.
[[nodiscard]] bool hir_systemverilog_constant_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

} // namespace fsim::elaboration
