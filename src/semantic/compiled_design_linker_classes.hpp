// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"

#include <cstdint>
#include <optional>
#include <unordered_map>

namespace fsim::semantic {

/// The first unit (table order) of each source file, keyed by the file id's
/// value; the last-resort class owner lookup (BD2 E1 R1c).
using FirstUnitByFile = std::unordered_map<std::uint32_t, UnitId>;

[[nodiscard]] FirstUnitByFile first_units_by_file(const CompiledDesign& design);

[[nodiscard]] std::optional<UnitId> compiled_class_owner(
    const CompiledDesign& design,
    const sv::ClassDeclaration& declaration,
    const FirstUnitByFile& units_by_file);

void append_compiled_class_references(
    const CompiledDesign& design,
    std::vector<CompiledReference>& references);

} // namespace fsim::semantic
