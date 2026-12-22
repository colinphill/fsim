// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/simir.hpp"

#include <cstdint>
#include <cstdlib>

namespace fsim::runtime::simir {

/// The strengths one bit of a net, or of one of its sources, may have
/// (IEEE 1800-2023 28.11, 28.12): every step from `low` to `high` on the scale
/// from supply0 (-7) over high impedance (0) to supply1 (7).
struct StrengthRange {
    int low { };
    int high { };

    /// The strongest 0 and 1 of the range, highz when it has none.
    [[nodiscard]] constexpr StrengthRank zero() const noexcept
    {
        return low < 0 ? static_cast<StrengthRank>(-low) : StrengthRank::highz;
    }
    [[nodiscard]] constexpr StrengthRank one() const noexcept
    {
        return high > 0 ? static_cast<StrengthRank>(high) : StrengthRank::highz;
    }
    [[nodiscard]] constexpr Logic4 value() const noexcept
    {
        return low == 0 && high == 0 ? Logic4::z
            : high < 0               ? Logic4::zero
            : low > 0                ? Logic4::one
                                     : Logic4::x;
    }
};

/// What a source with drive strength `strength` contributes for `value`: an
/// unknown value may have any strength between its 0 and its 1 (28.12.2).
[[nodiscard]] constexpr StrengthRange strength_range(
    const Logic4 value, const DriveStrength strength) noexcept
{
    const auto zero = -static_cast<int>(strength.zero);
    const auto one = static_cast<int>(strength.one);
    switch (value) {
    case Logic4::zero:
        return { zero, zero };
    case Logic4::one:
        return { one, one };
    case Logic4::x:
        return { zero, one };
    case Logic4::z:
        break;
    }
    return { };
}

/// Two contributions to a bit of a net of `kind`: the stronger one wins. A 0
/// and a 1 of one strength give 0 on a wired-and net and 1 on a wired-or net;
/// on every other net the result has all strengths between them (28.12.1,
/// 28.12.4). The result never decreases when a contribution increases, so the
/// ends of the ranges give the ends of the result.
[[nodiscard]] constexpr StrengthRange resolve_strengths(
    const StrengthRange left, const StrengthRange right,
    const ResolutionKind kind) noexcept
{
    const auto stronger = [](const int first, const int second,
                              const bool one_wins) {
        const auto first_rank = first < 0 ? -first : first;
        const auto second_rank = second < 0 ? -second : second;
        if (first_rank != second_rank) {
            return first_rank > second_rank ? first : second;
        }
        return (first > second) == one_wins ? first : second;
    };
    return {
        stronger(left.low, right.low, kind == ResolutionKind::sv_wor),
        stronger(left.high, right.high, kind != ResolutionKind::sv_wand),
    };
}

} // namespace fsim::runtime::simir
