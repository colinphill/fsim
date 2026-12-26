// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>

namespace fsim::elaboration {

/// The values elaboration gave the generic actuals of one instance, by the
/// actual's expression. An actual is evaluated once: a component's generic
/// takes its value, and the entity's generic associated with that generic
/// the same one (IEEE 1076-2019 14.3.3.2, 14.5.4), also when the actual
/// calls an impure function.
struct VhdlActualValues {
    std::unordered_map<std::uint32_t, std::int64_t> scalars;
    std::unordered_map<std::uint32_t,
        std::pair<semantic::vhdl::SubtypeIndication, runtime::PackedLogic4>>
        composites;
};

/// The value of `actual` in `values`, or what `evaluate` gives (an optional
/// value), which `values` then holds.
template <typename Value, typename Evaluate>
[[nodiscard]] std::optional<Value> evaluate_vhdl_actual_once(
    std::unordered_map<std::uint32_t, Value>& values,
    const semantic::ExpressionId actual, const Evaluate& evaluate)
{
    if (const auto held = values.find(actual.value()); held != values.end()) {
        return held->second;
    }
    std::optional<Value> value = evaluate();
    if (value) {
        values.emplace(actual.value(), *value);
    }
    return value;
}

/// Whether an actual calls a function, whose result an unconstrained formal
/// can only take its index ranges from once it is evaluated.
[[nodiscard]] bool vhdl_actual_calls_function(
    const semantic::SpecializedHirUnit& unit, semantic::ExpressionId actual);

/// The array type of `subtype` without its index ranges: what an object takes
/// its ranges from its value for (IEEE 1076-2019 5.3.2.2).
[[nodiscard]] semantic::vhdl::SubtypeIndication vhdl_without_index_ranges(
    const semantic::SpecializedHirUnit& unit, semantic::vhdl::SubtypeIndication subtype);

/// Whether two array subtypes have the same index ranges, each bound known.
[[nodiscard]] bool vhdl_same_index_ranges(const semantic::vhdl::SubtypeIndication& left,
    const semantic::vhdl::SubtypeIndication& right);

/// Whether the default of the generic `formal`, whose index ranges
/// or bits the unit's own text does not give, is evaluated when an instance
/// is elaborated (IEEE 1076-2019 14.3.3.2, 14.4.2.1): a call, an open index
/// range, or a constant (`names_object`: the default names an object) whose
/// index ranges are not the generic's. A scalar generic's constraints compare
/// as its range; its caller evaluates composites only.
[[nodiscard]] bool vhdl_default_needs_value(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Declaration& formal, bool names_object);

} // namespace fsim::elaboration
