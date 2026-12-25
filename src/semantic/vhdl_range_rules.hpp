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

    friend constexpr bool operator==(const ArrayRange&, const ArrayRange&) = default;
};

/// An index subtype: S'LEFT, S'RIGHT, S'LOW, S'HIGH, S's direction and the
/// lowest and highest value of its base type.
struct IndexSubtype {
    std::int64_t left { };
    std::int64_t right { };
    std::int64_t minimum { };
    std::int64_t maximum { };
    bool descending { };
    std::int64_t base_minimum { std::numeric_limits<std::int64_t>::min() };
    std::int64_t base_maximum { std::numeric_limits<std::int64_t>::max() };
    bool enumeration { }; ///< Its values are positions of an enumeration type.
};

/// Whether `left to right` (or `left downto right`) is a null range (5.2.1).
[[nodiscard]] constexpr bool is_null(const std::int64_t left,
    const std::int64_t right, const bool descending) noexcept
{
    return descending ? left < right : left > right;
}

/// The same of a range whose direction may be unknown: one element is never
/// null; otherwise a range of unknown direction may be.
[[nodiscard]] constexpr bool may_be_null(const std::int64_t left,
    const std::int64_t right, const std::optional<bool> descending) noexcept
{
    return left != right && (!descending || is_null(left, right, *descending));
}

/// The bounds of a slice name (8.5): those of its discrete range, in the
/// written direction; a null range gives a null slice.
[[nodiscard]] constexpr ArrayRange slice(const std::int64_t left,
    const std::int64_t right, const bool descending) noexcept
{
    return { left, right, descending, is_null(left, right, descending) };
}

/// The number of a range's values (5.2.1). The whole 64-bit range has one
/// more than the result holds, which no array has.
[[nodiscard]] constexpr std::uint64_t length(const ArrayRange& range) noexcept
{
    return range.null ? 0U : support::index_distance(range.left, range.right) + 1U;
}

/// Which index range the result of an operator or function of
/// one-dimensional arrays has: that of its (left) array operand (the
/// predefined operators, 9.2.2, 9.2.4), or the one a package's body declares
/// for its RESULT (vhdl_operator_result_form, vhdl_function_result_form).
enum class OperatorResultForm : std::uint8_t {
    operand,
    one_up, ///< `1 to L'LENGTH`
    zero_down, ///< `L'LENGTH - 1 downto 0`
    numeric, ///< As zero_down; without elements NAU or NAS, `0 downto 1`
};

/// The index range of such a result, of `length` elements.
[[nodiscard]] constexpr ArrayRange operator_result(const OperatorResultForm form,
    const ArrayRange& operand, const std::int64_t length) noexcept
{
    switch (form) {
    case OperatorResultForm::one_up: return slice(1, length, false);
    case OperatorResultForm::zero_down: return slice(length - 1, 0, true);
    case OperatorResultForm::numeric:
        return length == 0 ? slice(0, 1, true) : slice(length - 1, 0, true);
    case OperatorResultForm::operand: break;
    }
    return operand;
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

/// The range of a string or bit string literal of `length` elements (9.3.2):
/// that of a positional aggregate; a null one ends at the value to the left
/// of S'LEFT, or, when the base type has none, runs from the value to the
/// right of S'LEFT to S'LEFT. None when the base type has a single value.
[[nodiscard]] constexpr std::optional<ArrayRange> literal(
    const IndexSubtype& index, const std::uint64_t length) noexcept
{
    if (length != 0U) {
        return leading(index, length);
    }
    if (index.base_minimum == index.base_maximum) {
        return std::nullopt;
    }
    const std::int64_t step = index.descending ? -1 : 1;
    const bool first = index.left
        == (index.descending ? index.base_maximum : index.base_minimum);
    return first
        ? ArrayRange { index.left + step, index.left, index.descending, true }
        : ArrayRange { index.left, index.left - step, index.descending, true };
}

/// The index range of an aggregate of named associations (9.3.3.3): from the
/// smallest to the largest of its choices, which span `choices`, in the
/// direction of its index range. (A null choice's 'LOW is the greater, 16.2.2.)
[[nodiscard]] constexpr ArrayRange named_aggregate(const std::int64_t left,
    const std::int64_t right, const bool choices_descending,
    const bool descending) noexcept
{
    const auto low = choices_descending ? right : left;
    const auto high = choices_descending ? left : right;
    const bool null = is_null(left, right, choices_descending);
    return descending ? ArrayRange { high, low, true, null }
                      : ArrayRange { low, high, false, null };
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
