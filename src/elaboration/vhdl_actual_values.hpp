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

/// Whether the default of the generic `formal` names a constant whose index
/// ranges are not the generic's: its elements then lie in the constant's
/// ranges and convert left to right (IEEE 1076-2019 9.3.6, 14.3.3.2).
[[nodiscard]] bool vhdl_named_constant_range_differs(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Declaration& formal);

} // namespace fsim::elaboration
