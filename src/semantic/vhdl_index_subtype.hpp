// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vhdl_range_rules.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <cstddef>
#include <functional>
#include <optional>

/// The index subtype of an array type (IEEE 1076-2008 5.3.2.1): the one
/// answer for constants, elaboration and generated code.
namespace fsim::semantic {

/// The bounds and direction of a range constraint whose bounds may be
/// expressions, as the caller evaluates them; none when it cannot.
using VhdlRangeEvaluator = std::function<std::optional<vhdl_range::ArrayRange>(
    const vhdl::RangeConstraint&)>;

/// The evaluator for constraints whose bounds are already known values.
[[nodiscard]] std::optional<vhdl_range::ArrayRange> vhdl_stored_range(
    const vhdl::RangeConstraint& range);

/// The index subtype for index position `dimension` of the base type of the
/// array subtype `array`; without a position, that of a one-dimensional
/// array. None for any other type, or when a bound is not known.
[[nodiscard]] std::optional<vhdl_range::IndexSubtype> vhdl_array_index_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array,
    const VhdlRangeEvaluator& evaluate,
    std::optional<std::size_t> dimension = std::nullopt);

} // namespace fsim::semantic
