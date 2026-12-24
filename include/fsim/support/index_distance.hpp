// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>

namespace fsim::support {

/// The number of index steps between two bounds, in either direction,
/// without signed overflow.
[[nodiscard]] constexpr std::uint64_t index_distance(
    const std::int64_t left, const std::int64_t right) noexcept
{
    return left >= right
        ? static_cast<std::uint64_t>(left) - static_cast<std::uint64_t>(right)
        : static_cast<std::uint64_t>(right) - static_cast<std::uint64_t>(left);
}

/// The distance of an index from the right bound of its range, none when it
/// is outside the range.
[[nodiscard]] constexpr std::optional<std::uint64_t> offset_from_right(
    const std::int64_t left, const std::int64_t right,
    const std::int64_t index) noexcept
{
    const bool inside = left >= right ? index <= left && index >= right
                                      : index >= left && index <= right;
    return inside ? std::optional { index_distance(index, right) }
                  : std::nullopt;
}

} // namespace fsim::support
