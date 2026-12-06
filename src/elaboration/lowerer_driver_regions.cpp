// SPDX-License-Identifier: Apache-2.0
#include "lowerer_driver_regions.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace fsim::elaboration::elaboration_detail {

std::vector<runtime::simir::Process::DriverRegion>
collect_driver_regions(
    const runtime::simir::Process& process,
    const std::span<const std::size_t> register_widths,
    const std::span<const runtime::simir::Signal> signals) {
  using namespace runtime::simir;
  std::vector<Process::DriverRegion> result;
  const auto whole = [&](const SignalId signal) {
    result.push_back(Process::DriverRegion{
        signal, 0, 0, true});
  };
  const auto slice = [&](const SignalId signal,
                         const RegisterId source,
                         const std::uint32_t offset) {
    if (source >= register_widths.size()
        || register_widths[source]
            > std::numeric_limits<std::uint32_t>::max()) {
      whole(signal);
      return;
    }
    result.push_back(Process::DriverRegion{
        signal,
        offset,
        static_cast<std::uint32_t>(register_widths[source]),
        false});
  };
  // A VHDL signal assignment whose target is selected by a run-time index
  // drives the longest static prefix of its target name (IEEE 1076-2008
  // 14.7.2, 8.1): `s(3 downto 0)(i)` drives s(3 downto 0), not all of s.
  // The strict selection bounds the start of the written bits: offsets
  // base_offset + [0, |left - right|], each writing `width` bits (an out-of-
  // range index is a run-time error, never a write). The span is clamped to
  // the signal; a span covering the signal is its whole driver.
  const auto projected_dynamic = [&](const SignalId signal,
                                     const DynamicIndex& selection,
                                     const RegisterId source) {
    if (!selection.strict || signal >= signals.size()
        || source >= register_widths.size()
        || register_widths[source] == 0U) {
      whole(signal);
      return;
    }
    const auto signal_width = static_cast<std::uint64_t>(
        signals[signal].initial_value.width());
    const auto span = static_cast<std::uint64_t>(
        selection.left >= selection.right
            ? selection.left - selection.right
            : selection.right - selection.left);
    const auto begin = static_cast<std::uint64_t>(selection.base_offset);
    const auto end = std::min(
        signal_width, begin + span + register_widths[source]);
    if (begin == 0U && end == signal_width) {
      whole(signal);
      return;
    }
    if (begin >= end) {
      whole(signal);
      return;
    }
    result.push_back(Process::DriverRegion{
        signal,
        static_cast<std::uint32_t>(begin),
        static_cast<std::uint32_t>(end - begin),
        false});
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
              whole(value.signal.id());
          } else if constexpr (std::is_same_v<
                                   OperationType, WriteProjectedDynamicSlice>) {
              projected_dynamic(value.signal.id(), value.selection, value.source);
          } else if constexpr (std::is_same_v<OperationType,
                                   WriteProjectedWaveformDynamicSlice>) {
              if (value.elements.empty()) {
                  whole(value.signal.id());
              } else {
                  projected_dynamic(value.signal.id(), value.selection,
                      value.elements.front().source);
              }
          } else if constexpr (
              std::is_same_v<OperationType, EventArrayElement>) {
              // A trigger through a run-time index drives each element it
              // may select (IEEE 1800-2023 15.5.1).
              if (value.operation == EventArrayOperation::trigger
                  || value.operation
                      == EventArrayOperation::trigger_nonblocking) {
                  for (const auto signal : signal_ids(value.elements)) {
                      whole(signal);
                  }
              }
          } else if constexpr (
              std::is_same_v<OperationType, VitalTimingCheck>) {
              // A Trigger element actual drives that element (the
              // longest static prefix of the actual, IEEE 1076-2008
              // 14.7.2).
              if (value.trigger_signal) {
                  if (value.trigger_selection) {
                      result.push_back(Process::DriverRegion{
                          value.trigger_signal->id(),
                          value.trigger_selection->offset,
                          value.trigger_selection->width, false});
                  } else {
                      whole(value.trigger_signal->id());
                  }
              }
          } else if constexpr (std::is_same_v<OperationType, VitalDelay>) {
              // A call on one element of a bus drives that element.
              const auto drive = [&](const SignalId signal) {
                  if (value.wire->output_offset) {
                      result.push_back(Process::DriverRegion{
                          signal, *value.wire->output_offset, 1, false});
                  } else {
                      whole(signal);
                  }
              };
              drive(value.output.id());
              for (const auto mirror : signal_ids(value.wire->mirrors)) {
                  drive(mirror);
              }
          } else if constexpr (std::is_same_v<OperationType, WriteNetDelay>) {
              if (value.offset) {
                  slice(value.signal.id(), value.source, *value.offset);
              } else {
                  whole(value.signal.id());
              }
          } else if constexpr (
              std::is_same_v<OperationType, WriteBlockingSlice>
              || std::is_same_v<OperationType, WriteUpdateSlice>
              || std::is_same_v<OperationType, WriteAfterSlice>
              || std::is_same_v<OperationType, WriteInertialSlice>
              || std::is_same_v<OperationType, WriteProjectedSlice>) {
              slice(value.signal.id(), value.source, value.offset);
          } else if constexpr (std::is_same_v<
                                   OperationType,
                                   WriteProjectedWaveformSlice>) {
              if (value.elements.empty()) {
                  whole(value.signal.id());
              } else {
                  slice(
                      value.signal.id(),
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
