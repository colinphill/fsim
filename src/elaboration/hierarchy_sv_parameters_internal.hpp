// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace fsim::elaboration::hierarchy_sv_parameters_detail {

[[nodiscard]] const char* systemverilog_parameter_diagnostic_code(
    semantic::SpecializedHirAssociationDiagnostic diagnostic);


[[nodiscard]] std::string compiled_systemverilog_integral_identity(
    const semantic::sv::Declaration& declaration,
    std::string_view display);
// `form` is what `display` encodes on entry and what the result encodes on
// return (a constant identity: SpecializedHirActualForm::value).
[[nodiscard]] std::string compiled_systemverilog_integral_identity(
    const semantic::sv::Declaration& declaration,
    std::string_view display, semantic::SpecializedHirActualForm& form);

// The identity, and what it encodes, of the value the SystemVerilog parameter
// `formal` gets from an expression of the VHDL unit `actual_scope`: the text
// of a STRING, the integer of a scalar, or a vector of an array's elements,
// the leftmost one the most significant and signed as a SIGNED. None for an
// actual that is not static.
[[nodiscard]] std::optional<std::pair<std::string, semantic::SpecializedHirActualForm>>
systemverilog_value_of_vhdl_actual(
    const semantic::SpecializedHirUnit& actual_scope,
    const semantic::sv::Declaration& formal,
    semantic::ExpressionId actual);

// Whether a parameter actual cannot be assigned to its formal (IEEE
// 1800-2017 6.16): a `string` formal needs a string value, and a value of
// type string needs a `string` formal. A string literal is integral (5.9),
// so it suits either.
[[nodiscard]] bool systemverilog_string_actual_incompatible(
    const semantic::SpecializedHirUnit& actual_scope,
    const semantic::sv::Declaration& formal,
    semantic::ExpressionId actual);

[[nodiscard]] bool compiled_systemverilog_string_declaration(
    const semantic::sv::Declaration& declaration) noexcept;
// A type that names a typedef or type parameter, not a built-in type.
[[nodiscard]] bool systemverilog_named_type(
    const semantic::sv::TypeReference& type);
// Also a declaration whose type parameter the specialization binds to
// `string` (IEEE 1800-2017 6.20.3).
[[nodiscard]] bool compiled_systemverilog_string_declaration(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Declaration& declaration);

[[nodiscard]] std::string compiled_systemverilog_type_identity(
    const semantic::sv::TypeReference& type);

} // namespace fsim::elaboration::hierarchy_sv_parameters_detail
