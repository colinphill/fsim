// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace fsim::runtime {

/// A real delay of `value` time units in simulation ticks: `scale` ticks make
/// a time unit, and the delay is rounded to a multiple of `quantum` ticks, the
/// time precision of its design element (IEEE 1800-2023 3.14.1), halves away
/// from zero. Nullopt for a negative or non-finite value and when the ticks
/// do not fit.
[[nodiscard]] inline std::optional<std::uint64_t> rounded_delay_ticks(
    const double value, const std::uint64_t scale,
    const std::uint64_t quantum) noexcept
{
    if (!std::isfinite(value) || value < 0.0 || quantum == 0U) {
        return std::nullopt;
    }
    const auto quanta = std::round(static_cast<long double>(value)
        * static_cast<long double>(scale) / static_cast<long double>(quantum));
    if (!(quanta < 18446744073709551616.0L)) {
        return std::nullopt;
    }
    const auto count = static_cast<std::uint64_t>(quanta);
    if (count > std::numeric_limits<std::uint64_t>::max() / quantum) {
        return std::nullopt;
    }
    return count * quantum;
}

} // namespace fsim::runtime
