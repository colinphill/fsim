// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace fsim::support {

/// T'LOW of a VHDL range (IEEE 1076-2008 16.2.2, 16.2.3): T'LEFT when the
/// range is ascending, T'RIGHT when it is descending. For a null range the
/// bounds are not reordered: (5 to 2)'LOW is 5 and (2 downto 5)'LOW is 5.
template <typename Bound>
[[nodiscard]] constexpr Bound vhdl_range_low(const Bound left,
    const Bound right, const bool descending) noexcept
{
    return descending ? right : left;
}

/// T'HIGH of a VHDL range (IEEE 1076-2008 16.2.2, 16.2.3): T'RIGHT when
/// the range is ascending, T'LEFT when it is descending.
template <typename Bound>
[[nodiscard]] constexpr Bound vhdl_range_high(const Bound left,
    const Bound right, const bool descending) noexcept
{
    return descending ? left : right;
}

/// Whether `value` belongs to the range: LOW <= value <= HIGH (IEEE
/// 1076-2008 5.2.1). No value belongs to a null range.
template <typename Bound>
[[nodiscard]] constexpr bool vhdl_range_contains(const Bound left,
    const Bound right, const bool descending, const Bound value) noexcept
{
    return vhdl_range_low(left, right, descending) <= value
        && value <= vhdl_range_high(left, right, descending);
}

} // namespace fsim::support
