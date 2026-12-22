// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/index_distance.hpp"

#include <cstdint>
#include <limits>
#include <optional>

/// The rules of IEEE 1076 for the index range of an array value, on integers
/// only. (T'LOW and T'HIGH of a range are in fsim/support/vhdl_range_bounds.hpp.)
namespace fsim::semantic::vhdl_range {

/// A range as written or derived: its bounds, direction and nullness.
struct ArrayRange {
    std::int64_t left { };
    std::int64_t right { };
    bool descending { };
    bool null { };
};

/// An index subtype: S'LEFT, S'RIGHT, S'LOW, S'HIGH and S's direction.
struct IndexSubtype {
    std::int64_t left { };
    std::int64_t right { };
    std::int64_t minimum { };
    std::int64_t maximum { };
    bool descending { };
};

/// Whether `left to right` (or `left downto right`) is a null range (5.2.1).
[[nodiscard]] constexpr bool is_null(const std::int64_t left,
    const std::int64_t right, const bool descending) noexcept
{
    return descending ? left < right : left > right;
}

/// The bounds of a slice name (8.5): those of its discrete range, in the
/// written direction; a null range gives a null slice.
[[nodiscard]] constexpr ArrayRange slice(const std::int64_t left,
    const std::int64_t right, const bool descending) noexcept
{
    return { left, right, descending, is_null(left, right, descending) };
}

/// The range of `length` elements starting at the left bound of the index
/// subtype, in its direction (5.3.2.2, 9.2.5, 9.3.2). None for no element,
/// or when the right bound does not belong to the index subtype.
[[nodiscard]] constexpr std::optional<ArrayRange> leading(
    const IndexSubtype& index, const std::uint64_t length) noexcept
{
    constexpr auto lowest = std::numeric_limits<std::int64_t>::min();
    constexpr auto highest = std::numeric_limits<std::int64_t>::max();
    if (length == 0U
        || length - 1U > static_cast<std::uint64_t>(highest)) {
        return std::nullopt;
    }
    const auto offset = static_cast<std::int64_t>(length - 1U);
    if (index.descending ? index.left < lowest + offset
                         : index.left > highest - offset) {
        return std::nullopt;
    }
    const auto right = index.descending ? index.left - offset
                                        : index.left + offset;
    if (right < index.minimum || right > index.maximum) {
        return std::nullopt;
    }
    return ArrayRange { index.left, right, index.descending, false };
}

/// Whether `left` and `right` can be the bounds of the index range of a value
/// of `count` elements, in either direction. The bounds of a null range are
/// never equal (5.2.1).
[[nodiscard]] constexpr bool bounds_hold(const std::int64_t left,
    const std::int64_t right, const std::uint64_t count) noexcept
{
    return count == 0U ? left != right
                       : support::index_distance(left, right) == count - 1U;
}

/// Whether an array subtype with this index range takes a value of `count`
/// elements: a null range only an empty one (5.3.2.2, 9.3.6).
[[nodiscard]] constexpr bool holds(const std::int64_t left,
    const std::int64_t right, const bool descending,
    const std::uint64_t count) noexcept
{
    return is_null(left, right, descending)
        ? count == 0U
        : count != 0U && bounds_hold(left, right, count);
}

/// The index range of a concatenation of `length` elements in all (9.2.5):
/// when both operands are null arrays the result is the right operand;
/// otherwise its left bound and direction are those of the index subtype of
/// the result's type.
[[nodiscard]] constexpr std::optional<ArrayRange> concatenation(
    const IndexSubtype& index, const std::uint64_t length,
    const ArrayRange& right_operand) noexcept
{
    return length == 0U ? std::optional { right_operand }
                        : leading(index, length);
}

} // namespace fsim::semantic::vhdl_range
