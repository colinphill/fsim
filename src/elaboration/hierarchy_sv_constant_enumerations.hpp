// SPDX-License-Identifier: Apache-2.0
//
// Enumeration methods in constant expressions (IEEE 1800-2023 6.19.5),
// written as calls (`e.next(2)`) or without parentheses (`e.next.name`,
// 13.4.5).
#pragma once

#include "hierarchy_sv_constant_strings.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <string>

namespace fsim::elaboration {

/// Whether `record` applies an enumeration method to an object of an
/// enumerated type.
[[nodiscard]] bool enumeration_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record);

[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_enumeration_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record,
    SystemVerilogConstantValues& values, std::string& error);

/// The name of the literal whose value an operand of an enumerated type has:
/// empty for a value outside the enumeration (6.19.5.6), none for an operand
/// of another type.
[[nodiscard]] std::optional<std::string> constant_enumeration_name(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId operand, SystemVerilogConstantValues& values);

} // namespace fsim::elaboration
