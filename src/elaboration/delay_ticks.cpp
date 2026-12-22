// SPDX-License-Identifier: Apache-2.0
#include "delay_ticks.hpp"

#include "hierarchy_sv_constant_evaluator.hpp"

#include "fsim/runtime/delay_rounding.hpp"

#include <limits>

namespace fsim::elaboration {

namespace {

    DelayTicks scaled(const std::uint64_t scale, const std::int64_t value) noexcept
    {
        if (value < 0) {
            return { std::nullopt, DelayFailure::negative };
        }
        const auto count = static_cast<std::uint64_t>(value);
        if (count != 0U
            && scale > std::numeric_limits<std::uint64_t>::max() / count) {
            return { std::nullopt, DelayFailure::overflow };
        }
        return { scale * count };
    }

} // namespace

DelayTicks delay_ticks(
    const semantic::sv::DelayValue& delay, const std::int64_t value) noexcept
{
    return scaled(delay.magnitude, value);
}

DelayTicks delay_ticks(
    const semantic::sv::DelayValue& delay, const double value) noexcept
{
    if (value < 0.0) {
        return { std::nullopt, DelayFailure::negative };
    }
    const auto ticks = runtime::rounded_delay_ticks(
        value, delay.magnitude, delay.quantum);
    return ticks ? DelayTicks { *ticks }
                 : DelayTicks { std::nullopt, DelayFailure::overflow };
}

DelayTicks constant_delay_ticks(const semantic::sv::DelayValue& delay,
    const semantic::SpecializedHirUnit& specialization)
{
    if (!delay.expression) {
        return { delay.magnitude };
    }
    if (const auto value
        = specialization.evaluate_integral_expression(*delay.expression)) {
        return delay_ticks(delay, *value);
    }
    // A negative real delay is a two's complement time (9.4.1), which the wait
    // computes at run time.
    if (const auto value = evaluate_hir_systemverilog_real(
            specialization, *delay.expression);
        value && *value >= 0.0) {
        return delay_ticks(delay, *value);
    }
    return { std::nullopt, DelayFailure::not_constant };
}

DelayTicks constant_delay_ticks(const semantic::vhdl::DelayValue& delay,
    const semantic::SpecializedHirUnit& specialization)
{
    if (!delay.expression) {
        return { delay.magnitude };
    }
    const auto value
        = specialization.evaluate_integral_expression(*delay.expression);
    return value ? scaled(delay.magnitude, *value)
                 : DelayTicks { std::nullopt, DelayFailure::not_constant };
}

} // namespace fsim::elaboration
