// SPDX-License-Identifier: Apache-2.0
#include "lowerer_driver_regions.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>

namespace fsim::elaboration::elaboration_detail {

namespace {
// The longest static prefix of a target selected by a run-time index (IEEE
// 1076-2008 14.7.2, 8.1): `s(3 downto 0)(i)` drives s(3 downto 0), not all of
// s. The strict selection bounds the start of the written bits: offsets
// base_offset + [0, |left - right|], each writing `width` bits (an out-of-
// range index is a run-time error, never a write). The span is clamped to
// the signal; a span covering the signal is its whole driver.
runtime::simir::Process::DriverRegion projected_dynamic_region(
    const runtime::simir::SignalId signal,
    const std::span<const runtime::simir::Signal> signals,
    const runtime::simir::DynamicIndex& selection,
    const std::size_t width)
{
  using runtime::simir::Process;
  const Process::DriverRegion whole { signal, 0, 0, true };
  if (!selection.strict || signal >= signals.size() || width == 0U) {
    return whole;
  }
  const auto signal_width = static_cast<std::uint64_t>(
      signals[signal].initial_value.width());
  const auto span = static_cast<std::uint64_t>(
      selection.left >= selection.right
          ? selection.left - selection.right
          : selection.right - selection.left);
  const auto begin = static_cast<std::uint64_t>(selection.base_offset);
  const auto end = std::min(signal_width, begin + span + width);
  if ((begin == 0U && end == signal_width) || begin >= end) {
    return whole;
  }
  return Process::DriverRegion{
      signal,
      static_cast<std::uint32_t>(begin),
      static_cast<std::uint32_t>(end - begin),
      false};
}
} // namespace

void unique_driver_regions(
    std::vector<runtime::simir::Process::DriverRegion>& regions)
{
  using Region = runtime::simir::Process::DriverRegion;
  if (regions.size() < 2U) {
    return;
  }
  struct RegionHash {
    std::size_t operator()(const Region& region) const noexcept
    {
      auto mixed = static_cast<std::uint64_t>(region.signal);
      mixed = mixed * 0x9E3779B97F4A7C15ULL + region.offset;
      mixed = mixed * 0x9E3779B97F4A7C15ULL + region.width;
      mixed = mixed * 0x9E3779B97F4A7C15ULL
          + (region.whole ? 1U : 0U) + (region.dormant ? 2U : 0U);
      return static_cast<std::size_t>(mixed ^ (mixed >> 29U));
    }
  };
  std::unordered_set<Region, RegionHash> seen;
  seen.reserve(regions.size());
  const auto kept = std::ranges::remove_if(regions,
      [&](const Region& region) { return !seen.insert(region).second; });
  regions.erase(kept.begin(), kept.end());
}

runtime::simir::Process::DriverRegion bind_slot_driver_region(
    const SlotDriverRegion& region, const runtime::simir::SignalId signal,
    const std::span<const runtime::simir::Signal> signals)
{
  if (region.dynamic) {
    return projected_dynamic_region(
        signal, signals, *region.dynamic, region.dynamic_width);
  }
  return runtime::simir::Process::DriverRegion{
      signal, region.offset, region.width, region.whole};
}

std::vector<runtime::simir::Process::DriverRegion>
collect_driver_regions(
    const runtime::simir::Process& process,
    const std::span<const std::size_t> register_widths,
    const std::span<const runtime::simir::Signal> signals,
    std::vector<SlotDriverRegion>* const slots) {
  using namespace runtime::simir;
  std::vector<Process::DriverRegion> result;
  // A slot names the signal of each call (bind_slot_driver_region).
  const auto slot_of = [&](const SignalRef signal) -> std::optional<std::uint32_t> {
    if (!signal.is_slot()) {
      return std::nullopt;
    }
    if (slots == nullptr) {
      throw std::logic_error(
          "a signal slot write outside a contextual program");
    }
    return signal.slot_index().index;
  };
  const auto region = [&](const SignalRef signal, const std::uint32_t offset,
                          const std::uint32_t width, const bool whole) {
    if (const auto slot = slot_of(signal)) {
      slots->push_back(SlotDriverRegion{ *slot, offset, width, whole });
      return;
    }
    result.push_back(Process::DriverRegion{ signal.id(), offset, width, whole });
  };
  const auto whole = [&](const SignalRef signal) {
    region(signal, 0, 0, true);
  };
  const auto slice = [&](const SignalRef signal,
                         const RegisterId source,
                         const std::uint32_t offset) {
    if (source >= register_widths.size()
        || register_widths[source]
            > std::numeric_limits<std::uint32_t>::max()) {
      whole(signal);
      return;
    }
    region(signal, offset,
        static_cast<std::uint32_t>(register_widths[source]), false);
  };
  const auto projected_dynamic = [&](const SignalRef signal,
                                     const DynamicIndex& selection,
                                     const RegisterId source) {
    const auto width = source < register_widths.size()
        ? register_widths[source] : std::size_t { };
    if (const auto slot = slot_of(signal)) {
      slots->push_back(SlotDriverRegion{ *slot, 0, 0, true, selection,
          static_cast<std::uint32_t>(
              std::min<std::size_t>(width, std::numeric_limits<std::uint32_t>::max())) });
      return;
    }
    result.push_back(projected_dynamic_region(signal.id(), signals, selection, width));
  };
  // A write kind whose region names no slot (its target is a design signal).
  const auto direct = [&](const SignalRef signal) {
    if (slot_of(signal)) {
      throw std::logic_error(
          "a signal slot target of a write a contextual program cannot hold");
    }
    return signal.id();
  };
  for (const auto& operation : process.operations) {
    visit_operation(
        [&](const auto& value) {
          using OperationType = std::decay_t<decltype(value)>;
          if constexpr (
              std::is_same_v<OperationType, WriteBlocking>
              || std::is_same_v<OperationType, WriteUpdate>
              || std::is_same_v<OperationType, WriteAfter>
              || std::is_same_v<OperationType, WriteInertial>
              || std::is_same_v<OperationType, WriteDelayed>
              || std::is_same_v<OperationType, WriteProjected>
              || std::is_same_v<OperationType, WriteProjectedWaveform>
              || std::is_same_v<
                  OperationType, WriteBlockingDynamicSlice>
              || std::is_same_v<
                  OperationType, WriteUpdateDynamicSlice>
              || std::is_same_v<
                  OperationType, WriteAfterDynamicSlice>
              || std::is_same_v<
                  OperationType, WriteBlockingDynamicPartSlice>
              || std::is_same_v<
                  OperationType, WriteUpdateDynamicPartSlice>
              || std::is_same_v<
                  OperationType, WriteAfterDynamicPartSlice>
              || std::is_same_v<
                  OperationType, WriteInertialDynamicSlice>
              || std::is_same_v<
                  OperationType, WriteInertialDynamicPartSlice>) {
              whole(value.signal);
          } else if constexpr (std::is_same_v<
                                   OperationType, WriteProjectedDynamicSlice>) {
              projected_dynamic(value.signal, value.selection, value.source);
          } else if constexpr (std::is_same_v<OperationType,
                                   WriteProjectedWaveformDynamicSlice>) {
              if (value.elements.empty()) {
                  whole(value.signal);
              } else {
                  projected_dynamic(value.signal, value.selection,
                      value.elements.front().source);
              }
          } else if constexpr (
              std::is_same_v<OperationType, EventArrayElement>) {
              // A trigger through a run-time index drives each element it
              // may select (IEEE 1800-2023 15.5.1).
              if (value.operation == EventArrayOperation::trigger
                  || value.operation
                      == EventArrayOperation::trigger_nonblocking) {
                  for (const auto signal : value.elements) {
                      whole(SignalRef::direct(direct(signal)));
                  }
              }
          } else if constexpr (
              std::is_same_v<OperationType, VitalTimingCheck>) {
              // A Trigger element actual drives that element (the
              // longest static prefix of the actual, IEEE 1076-2008
              // 14.7.2).
              if (value.trigger_signal) {
                  const auto trigger = direct(*value.trigger_signal);
                  if (value.trigger_selection) {
                      result.push_back(Process::DriverRegion{
                          trigger,
                          value.trigger_selection->offset,
                          value.trigger_selection->width, false});
                  } else {
                      whole(SignalRef::direct(trigger));
                  }
              }
          } else if constexpr (std::is_same_v<OperationType, VitalDelay>) {
              // A call on one element of a bus drives that element.
              const auto drive = [&](const SignalId signal) {
                  if (value.wire->output_offset) {
                      result.push_back(Process::DriverRegion{
                          signal, *value.wire->output_offset, 1, false});
                  } else {
                      whole(SignalRef::direct(signal));
                  }
              };
              drive(direct(value.output));
              for (const auto mirror : value.wire->mirrors) {
                  drive(direct(mirror));
              }
          } else if constexpr (std::is_same_v<OperationType, WriteNetDelay>) {
              const auto target = SignalRef::direct(direct(value.signal));
              if (value.offset) {
                  slice(target, value.source, *value.offset);
              } else {
                  whole(target);
              }
          } else if constexpr (
              std::is_same_v<OperationType, WriteBlockingSlice>
              || std::is_same_v<OperationType, WriteUpdateSlice>
              || std::is_same_v<OperationType, WriteAfterSlice>
              || std::is_same_v<OperationType, WriteInertialSlice>
              || std::is_same_v<OperationType, WriteProjectedSlice>) {
              slice(value.signal, value.source, value.offset);
          } else if constexpr (std::is_same_v<
                                   OperationType,
                                   WriteProjectedWaveformSlice>) {
              if (value.elements.empty()) {
                  whole(value.signal);
              } else {
                  slice(
                      value.signal,
                      value.elements.front().source,
                      value.offset);
              }
          }
        },
        operation);
  }
  return result;
}
} // namespace fsim::elaboration::elaboration_detail
