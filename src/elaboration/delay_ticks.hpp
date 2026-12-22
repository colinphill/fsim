// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/simir.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace fsim::elaboration {

/// Why a delay has no constant number of simulation ticks.
enum class DelayFailure : std::uint8_t {
    none,
    /// Not a constant expression: its value is known at run time only.
    not_constant,
    negative,
    overflow,
};

struct DelayTicks {
    std::optional<runtime::SimulationTick> ticks;
    DelayFailure failure { DelayFailure::none };
};

/// Whether the delay's unit was converted to simulation ticks, which the
/// functions below take for granted.
template<typename DelayValue>
[[nodiscard]] bool delay_in_ticks(const DelayValue& delay) noexcept
{
    return delay.divisor == 1U && delay.unit.empty();
}

/// `value` time units in simulation ticks, for a delay value whose unit is
/// `delay.magnitude` ticks.
[[nodiscard]] DelayTicks delay_ticks(
    const semantic::sv::DelayValue& delay, std::int64_t value) noexcept;

/// The same for a real number of time units, rounded to the precision of the
/// design element that holds the delay (IEEE 1800-2023 3.14.1).
[[nodiscard]] DelayTicks delay_ticks(
    const semantic::sv::DelayValue& delay, double value) noexcept;

/// The simulation ticks of a delay whose expression, if it has one, is
/// constant.
[[nodiscard]] DelayTicks constant_delay_ticks(
    const semantic::sv::DelayValue& delay,
    const semantic::SpecializedHirUnit& specialization);
[[nodiscard]] DelayTicks constant_delay_ticks(
    const semantic::vhdl::DelayValue& delay,
    const semantic::SpecializedHirUnit& specialization);

/// The rise, fall and turn-off delays of a net, gate or continuous assignment
/// (IEEE 1800-2023 28.16): one value stands for all three, and of two values
/// the smaller is the turn-off delay. `ticks_of` gives the ticks of one value.
template<typename TicksOf>
[[nodiscard]] std::optional<runtime::simir::TransitionDelays>
transition_delays(const semantic::sv::Delay& delay, const TicksOf& ticks_of)
{
    if (delay.additional.size() > 2U) {
        return std::nullopt;
    }
    const std::optional<runtime::SimulationTick> rise = ticks_of(delay.primary);
    const auto fall = delay.additional.empty()
        ? rise
        : ticks_of(delay.additional[0].primary);
    if (!rise || !fall) {
        return std::nullopt;
    }
    const std::optional<runtime::SimulationTick> turnoff
        = delay.additional.size() > 1U
        ? ticks_of(delay.additional[1].primary)
        : std::optional { std::min(*rise, *fall) };
    if (!turnoff) {
        return std::nullopt;
    }
    return runtime::simir::TransitionDelays { *rise, *fall, *turnoff };
}

} // namespace fsim::elaboration
