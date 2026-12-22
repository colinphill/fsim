// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <vector>

namespace fsim::semantic {

class SpecializedHirUnit;

/// The literals of the enumerated type a declaration has, in declaration
/// order, or null (IEEE 1800-2023 6.19).
[[nodiscard]] const std::vector<sv::EnumerationLiteral>*
systemverilog_enumeration_literals(
    const SpecializedHirUnit& unit, DeclarationId declaration);

/// Enumeration methods written without parentheses on an object of an
/// enumerated type (`e.next.next`, IEEE 1800-2023 6.19.5, 13.4.5), first to
/// last.
struct SystemVerilogEnumerationMethods {
    std::vector<support::BuiltinMethod> methods;
    DeclarationId declaration;
};

/// The methods a name applies to the object analysis recorded for it.
[[nodiscard]] std::optional<SystemVerilogEnumerationMethods>
systemverilog_enumeration_methods(
    const SpecializedHirUnit& unit, const sv::Expression& name);

} // namespace fsim::semantic
