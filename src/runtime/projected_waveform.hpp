// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/simir.hpp"

#include <boost/container/small_vector.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>

namespace fsim::runtime::simir {

/// Whether a projected assignment makes transactions after the current delta
/// (a delay, a rejection limit, transport delay, or a waveform), so its
/// driver may hold pending transactions (IEEE 1076-2008 10.5.2.2).
template<typename T>
[[nodiscard]] bool projects_transactions(const T& op)
{
    if constexpr (std::is_same_v<T, WriteProjected>
        || std::is_same_v<T, WriteProjectedSlice>
        || std::is_same_v<T, WriteProjectedDynamicSlice>) {
        return op.delay != 0U || op.rejection != 0U
            || op.mode != ProjectedDelayMode::inertial;
    } else if constexpr (std::is_same_v<T, WriteProjectedWaveform>
        || std::is_same_v<T, WriteProjectedWaveformSlice>
        || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
        return true;
    } else {
        return false;
    }
}

/// One transaction of a scalar element's projected output waveform in the
/// static kernel (IEEE 1076-2019 14.7.2): its time and its value as a
/// std_logic code character ('U', 'X', '0', '1', 'Z', 'W', 'L', 'H', '-').
struct ProjectedCode {
    SimulationTick time { };
    std::uint8_t code { };
};

/// The code of a null transaction (10.5.2.2) of a resolved slot's bus
/// driver, and of any register driver: no value. A plain slot's bus null is
/// the value 'Z', the resolution of no sources.
inline constexpr std::uint8_t projected_null_bus = 'N';
inline constexpr std::uint8_t projected_null_register = 'R';

/// Per old transaction of a driver, whether it stays in the projected output
/// waveform (1) or is deleted (0). Few per driver: no allocation.
using KeptTransactions = boost::container::small_vector<std::uint8_t, 8U>;

/// The old transactions a signal assignment keeps (IEEE 1076-2008 10.5.2.2),
/// the first of its new transactions being at `first_time`. `old_count` old
/// transactions precede that time: rule a) deletes the later ones.
/// `time_of(i)` gives the time of old transaction `i`, and
/// `same_as_next(i)` tells whether its value is that of the transaction after
/// it, which for the last one is the first new transaction. The transaction
/// of a zero-delay assignment made earlier in the same cycle is an old
/// transaction like any other. Without inertial delay all are kept; with it,
/// those stay that are earlier than the rejection limit before `first_time`,
/// and those that immediately precede a kept or new one of the same value.
template<typename TimeOf, typename SameAsNext>
[[nodiscard]] KeptTransactions kept_transactions(const std::size_t old_count,
    const SimulationTick first_time, const SimulationTick rejection,
    const ProjectedDelayMode mode, const TimeOf& time_of,
    const SameAsNext& same_as_next)
{
    KeptTransactions kept(old_count, std::uint8_t { 1U });
    if (mode != ProjectedDelayMode::inertial) {
        return kept;
    }
    const auto threshold = first_time - rejection;
    bool next_kept = true;
    for (std::size_t index = old_count; index-- > 0U;) {
        next_kept = time_of(index) < threshold
            || (next_kept && same_as_next(index));
        kept[index] = next_kept ? 1U : 0U;
    }
    return kept;
}

/// Removes the transactions `kept` does not hold from the front of `list`,
/// calling `removed(transaction)` for each.
template<typename List, typename Removed>
void delete_transactions(
    List& list, const KeptTransactions& kept, const Removed& removed)
{
    for (std::size_t index = kept.size(); index-- > 0U;) {
        if (kept[index] == 0U) {
            removed(list[index]);
            list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
        }
    }
}

/// The number of transactions of `list` before `time`.
template<typename List>
[[nodiscard]] std::size_t transactions_before(
    const List& list, const SimulationTick time)
{
    return static_cast<std::size_t>(std::ranges::lower_bound(list, time, { },
               [](const auto& transaction) { return transaction.time; })
        - list.begin());
}

/// Calls `edit(offset, count)` for each scalar subelement of the bits
/// [`first`, `first + width`) of a signal, `offset` relative to `first`: each
/// has a driver of its own (IEEE 1076-2008 10.5.2.2). `runs` are the signal's
/// scalars of more than one bit.
template<typename Edit>
void for_each_scalar_element(const std::span<const VhdlScalarRun> runs,
    const std::size_t first, const std::size_t width, const Edit& edit)
{
    auto run = std::ranges::upper_bound(runs, first, { }, &VhdlScalarRun::low);
    if (run != runs.begin()) {
        --run;
    }
    const auto end = first + width;
    for (auto bit = first; bit < end;) {
        while (run != runs.end()
            && bit >= run->low + std::size_t { run->stride } * run->count) {
            ++run;
        }
        std::size_t next = bit + 1U;
        if (run != runs.end() && bit >= run->low) {
            const auto within = (bit - run->low) % run->stride;
            if (within < run->width) {
                next = std::min(end, bit - within + run->width);
            }
        }
        edit(bit - first, next - bit);
        bit = next;
    }
}

/// The old transactions kept by an assignment of a VHDL scalar, whose bits keep or lose their transactions together: 10.5.2.2 compares the
/// values of transactions, not of bits. `bits(b)` is the list of bit `b`, and
/// `same(b, i)` whether transaction `i` of bit `b` has the value of the one
/// after it. Nothing when the bits do not hold the same transactions.
template<typename Bits, typename Same>
[[nodiscard]] std::optional<KeptTransactions> kept_scalar_transactions(
    const std::size_t width, const SimulationTick first_time,
    const SimulationTick rejection, const ProjectedDelayMode mode,
    const Bits& bits, const Same& same)
{
    const auto count = transactions_before(bits(0U), first_time);
    for (std::size_t bit = 1U; bit < width; ++bit) {
        if (transactions_before(bits(bit), first_time) != count) {
            return std::nullopt;
        }
        for (std::size_t index = 0U; index < count; ++index) {
            if (bits(bit)[index].time != bits(0U)[index].time) {
                return std::nullopt;
            }
        }
    }
    return kept_transactions(count, first_time, rejection, mode,
        [&](const std::size_t index) { return bits(0U)[index].time; },
        [&](const std::size_t index) {
            for (std::size_t bit = 0U; bit < width; ++bit) {
                if (!same(bit, index)) {
                    return false;
                }
            }
            return true;
        });
}

/// Applies 10.5.2.2 to the bits [`first`, `first + width`) an assignment
/// writes: calls `edit_bit(b, kept)` for each bit with the old transactions it
/// keeps. `bits(b)` and `same(b, i)` as in kept_scalar_transactions.
template<typename Bits, typename Same, typename EditBit>
void edit_projected_waveform(const std::span<const VhdlScalarRun> runs,
    const std::size_t first, const std::size_t width,
    const SimulationTick first_time, const SimulationTick rejection,
    const ProjectedDelayMode mode, const Bits& bits, const Same& same,
    const EditBit& edit_bit)
{
    for_each_scalar_element(runs, first, width,
        [&](const std::size_t low, const std::size_t count) {
            const auto edit = [&](const std::size_t from, const std::size_t size) {
                const auto kept = kept_scalar_transactions(size, first_time,
                    rejection, mode,
                    [&](const std::size_t bit) -> const auto& {
                        return bits(from + bit);
                    },
                    [&](const std::size_t bit, const std::size_t index) {
                        return same(from + bit, index);
                    });
                for (std::size_t bit = 0U; kept && bit < size; ++bit) {
                    edit_bit(from + bit, *kept);
                }
                return kept.has_value();
            };
            // Bits that hold different transactions (part of the scalar was
            // written by itself, as only a foreign model can) are edited alone.
            if (!edit(low, count)) {
                for (std::size_t bit = 0U; bit < count; ++bit) {
                    static_cast<void>(edit(low + bit, 1U));
                }
            }
        });
}

} // namespace fsim::runtime::simir
