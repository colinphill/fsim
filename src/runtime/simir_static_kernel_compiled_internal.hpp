// SPDX-License-Identifier: Apache-2.0
//
// Helpers shared by the compiled-tier translation units of the engine v4
// static kernel (simir_static_kernel_compiled*.cpp).
#pragma once

#include "simir_static_kernel_state.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsim::runtime::simir::static_kernel_compiled_detail {

using namespace static_kernel_detail;
namespace kw = kernel_word;


/// Behavioral operations at which a thread suspends: other threads may run
/// (and change any state) before it resumes.
template <typename T>
inline constexpr bool behavioral_suspension = std::is_same_v<T, WaitFor>
    || std::is_same_v<T, WaitOn> || std::is_same_v<T, WaitForever>
    || std::is_same_v<T, Fork> || std::is_same_v<T, ForkEnd>
    || std::is_same_v<T, Stop> || std::is_same_v<T, Pause>
    // A disable may end or move other threads, or this one.
    || std::is_same_v<T, DisableBlock>
    || std::is_same_v<T, DisableFork> || std::is_same_v<T, WaitFork>
    // await waits for another process; kill may end this thread or others.
    || std::is_same_v<T, ProcessAwait> || std::is_same_v<T, ProcessKill>
    // suspend may stop this thread; resume readies another.
    || std::is_same_v<T, ProcessSuspend> || std::is_same_v<T, ProcessResume>
    // A yield resumes in the next delta.
    || std::is_same_v<T, Yield>
    // Mailbox, semaphore and dynamic-event operations may block, and their
    // puts and triggers resume other threads (Impl::run_synchronization).
    || std::is_same_v<T, MailboxCreate> || std::is_same_v<T, MailboxPut>
    || std::is_same_v<T, MailboxGet> || std::is_same_v<T, MailboxNum>
    || std::is_same_v<T, SemaphoreCreate> || std::is_same_v<T, SemaphoreGet>
    || std::is_same_v<T, SemaphorePut> || std::is_same_v<T, DynamicEvent>
    // A move to a later scheduler region (IEEE 1800-2023 4.4.2, 16.4): other
    // processes run in the regions between.
    || std::is_same_v<T, WaitRegion>
    // An event-array element (7.4, 15.5): a wait suspends; a trigger
    // resumes other threads.
    || std::is_same_v<T, EventArrayElement>;

[[nodiscard]] inline bool comparison(const BinaryOperator operation) noexcept
{
    switch (operation) {
    case BinaryOperator::equal:
    case BinaryOperator::case_equal:
    case BinaryOperator::casez_equal:
    case BinaryOperator::casex_equal:
    case BinaryOperator::wildcard_equal:
    case BinaryOperator::not_equal:
    case BinaryOperator::less_unsigned:
    case BinaryOperator::less_equal_unsigned:
    case BinaryOperator::greater_unsigned:
    case BinaryOperator::greater_equal_unsigned:
    case BinaryOperator::less_signed:
    case BinaryOperator::less_equal_signed:
    case BinaryOperator::greater_signed:
    case BinaryOperator::greater_equal_signed:
    case BinaryOperator::vhdl_match_equal:
        return true;
    default:
        return false;
    }
}

/// A ReadSignal of the assertion services (IEEE 1800-2023 16.5.1, 16.9.3):
/// a sampled value, a sampled-value function ($past, $rose, ...) or a
/// clocked or gated history read. Its value is the host's sampled history,
/// not the signal's current value. `$future_gclk` (16.9.4) is the signal's
/// current value, a plain read whatever clock it names.
[[nodiscard]] inline bool sampled_read(const ReadSignal& read) noexcept
{
    if (read.kind == SignalReadKind::future) {
        return false;
    }
    return read.kind != SignalReadKind::current || read.ticks != 1U
        || read.clock || read.gate;
}

/// The width of a ReadSignal's result: $rose, $fell, $stable, $changed and
/// their future forms are one bit (run_sampled_read); every other read has
/// the signal's width.
[[nodiscard]] inline std::uint32_t sampled_read_width(const ReadSignal& read,
    const std::uint32_t signal_width) noexcept
{
    switch (read.kind) {
    case SignalReadKind::rose:
    case SignalReadKind::fell:
    case SignalReadKind::stable:
    case SignalReadKind::changed:
    case SignalReadKind::rising:
    case SignalReadKind::falling:
    case SignalReadKind::steady:
    case SignalReadKind::changing:
        return 1U;
    default:
        return signal_width;
    }
}

struct CompileFailure {
    const char* reason;
};

/// Register operands of the operations the kernel supports, for one
/// operation kind.
template <typename T>
inline void operation_registers_of(const T& op, std::vector<RegisterId>& reads,
    std::optional<RegisterId>& write)
{
    reads.clear();
    write.reset();
    {
        if constexpr (std::is_same_v<T, LoadConstant>
            || std::is_same_v<T, ReadSignal>
            // The attributes of a host signal (IEEE 1076-2019 16.2.4) store
            // their result through the kernel's operation step.
            || std::is_same_v<T, SignalEvent>
            || std::is_same_v<T, SignalActive>
            || std::is_same_v<T, SignalLastValue>
            || std::is_same_v<T, SignalLastEvent>
            || std::is_same_v<T, SignalLastActive>) {
            write = op.destination;
        } else if constexpr (std::is_same_v<T, CopyRegister>
            || std::is_same_v<T, UnaryNot>
            || std::is_same_v<T, ConvertToTwoState>
            || std::is_same_v<T, LogicalNot>
            || std::is_same_v<T, Reduction>
            || std::is_same_v<T, CountOnes>
            || std::is_same_v<T, CountBits>
            || std::is_same_v<T, Extract>) {
            reads.push_back(op.source);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Binary>
            || std::is_same_v<T, LogicalBinary>) {
            reads.push_back(op.lhs);
            reads.push_back(op.rhs);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Shift>) {
            reads.push_back(op.value);
            reads.push_back(op.amount);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, DynamicExtract>) {
            reads.push_back(op.source);
            reads.push_back(op.selection.index);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, DynamicPartSelect>) {
            reads.push_back(op.source);
            reads.push_back(op.base);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Insert>) {
            reads.push_back(op.target);
            reads.push_back(op.source);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, DynamicInsert>) {
            reads.push_back(op.target);
            reads.push_back(op.source);
            reads.push_back(op.selection.index);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, DynamicPartInsert>) {
            reads.push_back(op.target);
            reads.push_back(op.source);
            reads.push_back(op.selection.base);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Concatenate>) {
            reads.insert(reads.end(), op.operands.begin(), op.operands.end());
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
            reads.push_back(op.condition);
            reads.push_back(op.when_true);
            reads.push_back(op.when_false);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Branch>) {
            reads.push_back(op.condition);
        } else if constexpr (std::is_same_v<T, FormatDisplay>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, WriteAfter>
            || std::is_same_v<T, WriteAfterSlice>
            || std::is_same_v<T, WriteInertial>
            || std::is_same_v<T, WriteInertialSlice>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, WriteAfterDynamicSlice>) {
            reads.push_back(op.source);
            reads.push_back(op.selection.index);
        } else if constexpr (std::is_same_v<T, WriteAfterDynamicPartSlice>) {
            reads.push_back(op.source);
            reads.push_back(op.selection.base);
        } else if constexpr (std::is_same_v<T, WriteDelayed>) {
            // The value and the rise, fall and turn-off delay registers
            // (28.16).
            reads.push_back(op.source);
            for (const auto* wait : { &op.delay, op.fall ? &*op.fall : nullptr,
                     op.turnoff ? &*op.turnoff : nullptr }) {
                if (wait != nullptr && wait->source) {
                    reads.push_back(*wait->source);
                }
            }
        } else if constexpr (std::is_same_v<T, ForceSignalSlice>
            || std::is_same_v<T, ReleaseSignalSlice>) {
            if constexpr (std::is_same_v<T, ForceSignalSlice>) {
                reads.push_back(op.source);
            }
            if (op.selection) {
                reads.push_back(op.selection->index);
            }
        } else if constexpr (std::is_same_v<T, RuntimeStringFormat>) {
            // The packed arguments; a string argument is a string register.
            for (const auto& argument : op.arguments) {
                if (!argument.string) {
                    reads.push_back(argument.value);
                }
            }
        } else if constexpr (std::is_same_v<T, HostRequest>) {
            for (const auto& argument : op.arguments) {
                reads.push_back(argument.source);
            }
        } else if constexpr (std::is_same_v<T, CoverageQuery>) {
            write = op.destination;
            if (op.kind == CoverageQueryKind::covergroup_object) {
                reads.push_back(op.object);
            }
        } else if constexpr (std::is_same_v<T, CoverageOption>) {
            // An integral option's register; a string option's is a string
            // register.
            if (!support::coverage_option_string(op.option)) {
                if (op.write) {
                    reads.push_back(op.value);
                } else {
                    write = op.value;
                }
            }
            if (op.of_object()) {
                reads.push_back(op.object);
            }
        } else if constexpr (std::is_same_v<T, SvaOperation>) {
            // A concurrent assertion's monitor (IEEE 1800-2023 16.14): a tick
            // reads the packed guards, the start and disable flags and (at
            // its first tick) the delay and repetition bounds; an outcome
            // query reads nothing. Both write the 32 bit result.
            if (op.kind == SvaKind::tick) {
                if (op.guard_count != 0U) {
                    reads.push_back(op.guards);
                }
                reads.push_back(op.start);
                reads.push_back(op.disabled);
                reads.insert(reads.end(), op.bounds.begin(), op.bounds.end());
            }
            write = op.result;
        } else if constexpr (std::is_same_v<T, PlusArgSelect>
            || std::is_same_v<T, ProcessSelf>) {
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ProcessStatusQuery>) {
            reads.push_back(op.source);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ProcessGetRandState>
            || std::is_same_v<T, ProcessSetRandState>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, ProcessSrandom>) {
            reads.push_back(op.source);
            reads.push_back(op.seed);
        } else if constexpr (std::is_same_v<T, TimeFormatControl>) {
            reads.push_back(op.units);
            reads.push_back(op.precision);
            reads.push_back(op.minimum_width);
        } else if constexpr (std::is_same_v<T, StringMethod>) {
            // The reference's execute_string_method and execute_string_format
            // (StaticKernel::behavioral_step): which registers an operator
            // reads and which it writes.
            using M = StringMethodOperator;
            const auto method = op.operation;
            const bool dynamic_packed = method == M::format_packed_dynamic_field;
            const bool dynamic_string = method == M::format_string_dynamic_field;
            if (method == M::format_packed || dynamic_packed || dynamic_string
                || method == M::format_string || method == M::format_time
                || method == M::format_vhdl_time) {
                if (method == M::format_packed || dynamic_packed
                    || dynamic_string || method == M::format_vhdl_time
                    || (method == M::format_time && op.time_unit_femtoseconds != 0U)) {
                    reads.push_back(op.first);
                }
                if (dynamic_packed) {
                    reads.push_back(op.second);
                }
            } else {
                const bool element = method == M::vhdl_composite_element
                    || method == M::vhdl_character_element
                    || method == M::vhdl_string_fill;
                if (method == M::getc || method == M::putc || method == M::substr
                    || element || (method >= M::itoa && method <= M::realtoa)) {
                    reads.push_back(op.first);
                }
                if (method == M::putc || method == M::substr || element) {
                    reads.push_back(op.second);
                }
                if (method == M::getc || method == M::compare
                    || method == M::icompare || method == M::atoi
                    || method == M::atohex || method == M::atooct
                    || method == M::atobin || method == M::atoreal
                    || method == M::vhdl_enumeration_value
                    || method == M::vhdl_physical_value
                    || method == M::vhdl_integer_value) {
                    write = op.destination;
                }
            }
        } else if constexpr (std::is_same_v<T, StringLength>
            || std::is_same_v<T, CompareStrings>) {
            write = op.destination;
        } else if constexpr (std::is_same_v<T, StringIndex>) {
            reads.push_back(op.index);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, StringReport>) {
            // A VHDL report with a computed message: the severity register.
            reads.push_back(op.severity);
        } else if constexpr (std::is_same_v<T, StringReplaceByte>) {
            reads.push_back(op.index);
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, FileOpen>) {
            // The handle register is read as well (a VHDL file already open).
            reads.push_back(op.destination);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, FileClose>) {
            reads.push_back(op.handle);
            if (op.clear_handle) {
                write = op.handle;
            }
        } else if constexpr (std::is_same_v<T, FileWriteLiteral>
            || std::is_same_v<T, FileWriteString>) {
            reads.push_back(op.handle);
        } else if constexpr (std::is_same_v<T, FileFlush>) {
            if (!op.all) {
                reads.push_back(op.handle);
            }
        } else if constexpr (std::is_same_v<T, FileWriteFormatted>) {
            reads.push_back(op.handle);
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, FileEndOfFile>
            || std::is_same_v<T, FileErrorStatus>) {
            reads.push_back(op.handle);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, FileReadLine>) {
            reads.push_back(op.handle);
            if (op.kind == FileReadKind::unget) {
                reads.push_back(op.source);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, FileScan>) {
            // The handle of a file scan (a string source is a string
            // register); the targets are written (operation_written_registers).
            if (!op.string_source) {
                reads.push_back(op.handle);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, FilePosition>) {
            reads.push_back(op.handle);
            if (file_position_uses_operands(op.kind)) {
                reads.push_back(op.offset);
                reads.push_back(op.origin);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
            reads.push_back(op.handle);
            if (op.has_start) {
                reads.push_back(op.start);
            }
            if (op.has_count) {
                reads.push_back(op.count);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, SystemVerilogMath>) {
            // The time queries read no register.
            if (op.function < SystemVerilogMathFunction::Time) {
                reads.push_back(op.first);
                if (op.second_width != 0U) {
                    reads.push_back(op.second);
                }
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, SystemVerilogScalarBinary>) {
            reads.push_back(op.lhs);
            if (op.operation != SystemVerilogScalarBinaryOperator::Convert) {
                reads.push_back(op.rhs);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, RandomValue>) {
            if (op.maximum) {
                reads.push_back(*op.maximum);
            }
            if (op.minimum) {
                reads.push_back(*op.minimum);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, RandomDistribution>) {
            // $dist_* (IEEE 1800-2023 20.14.2): the seed variable's register
            // is also written back.
            reads.push_back(op.seed);
            reads.push_back(op.first);
            if (op.second) {
                reads.push_back(*op.second);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, Assert>) {
            reads.push_back(op.condition);
        } else if constexpr (std::is_same_v<T, CodeCoverageToggle>) {
            reads.push_back(op.previous);
            reads.push_back(op.current);
        } else if constexpr (std::is_same_v<T, IntegerBinary>) {
            reads.push_back(op.lhs);
            reads.push_back(op.rhs);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, IntegerUnary>) {
            reads.push_back(op.source);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, IntegerCheck>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, WriteBlocking>
            || std::is_same_v<T, WriteBlockingSlice>
            || std::is_same_v<T, WriteUpdate>
            || std::is_same_v<T, WriteUpdateSlice>
            || std::is_same_v<T, WriteProjected>
            || std::is_same_v<T, WriteProjectedSlice>
            || std::is_same_v<T, WriteNetDelay>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
            || std::is_same_v<T, WriteUpdateDynamicSlice>
            || std::is_same_v<T, WriteProjectedDynamicSlice>) {
            reads.push_back(op.source);
            reads.push_back(op.selection.index);
        } else if constexpr (std::is_same_v<T, WriteBlockingDynamicPartSlice>
            || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
            reads.push_back(op.source);
            reads.push_back(op.selection.base);
        } else if constexpr (std::is_same_v<T, WriteProjectedWaveform>
            || std::is_same_v<T, WriteProjectedWaveformSlice>
            || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
            // A waveform's values and run-time delays (IEEE 1076-2019
            // 10.5.2.1) and a dynamic target's index.
            for (const auto& element : op.elements) {
                reads.push_back(element.source);
                if (element.delay_source) {
                    reads.push_back(*element.delay_source);
                }
            }
            if constexpr (std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                reads.push_back(op.selection.index);
            }
        } else if constexpr (std::is_same_v<T, ContainerElementRead>
            || std::is_same_v<T, ContainerElementWrite>) {
            reads.push_back(op.index);
        } else if constexpr (std::is_same_v<T, ContainerAggregateRead>) {
            reads.push_back(op.index);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ContainerAggregateWrite>) {
            reads.push_back(op.index);
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, ContainerRead>) {
            // A string key is a string register.
            if (!op.string_index) {
                reads.push_back(op.index);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ClassAllocate>) {
            // The constructor's value actuals (a string actual is a string
            // register) and the new object's handle.
            for (std::size_t index = 0U; index < op.constructor_actuals.size(); ++index) {
                if (op.constructor_actual_kinds.empty()
                    || op.constructor_actual_kinds[index] != 1U) {
                    reads.push_back(op.constructor_actuals[index]);
                }
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ClassPropertyRead>) {
            reads.push_back(op.receiver);
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ClassPropertyWrite>) {
            reads.push_back(op.receiver);
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, ClassStaticPropertyRead>) {
            write = op.destination;
        } else if constexpr (std::is_same_v<T, ClassStaticPropertyWrite>) {
            reads.push_back(op.source);
        } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
            reads.push_back(op.index);
            reads.push_back(op.source);
            if (op.dynamic_part) {
                reads.push_back(op.dynamic_part->base);
            }
            for (const auto& level : op.levels) {
                reads.push_back(level.index);
            }
        } else if constexpr (std::is_same_v<T, VitalDelay>) {
            // E2 K1: the registers read_vital_delay_values and
            // read_vital_primitive_values read (KOp::vital_delay).
            if (op.kind == VitalDelayKind::primitive) {
                const auto& call = op.wire->primitive;
                for (const auto& input : call.inputs) {
                    reads.push_back(input.value);
                    for (std::size_t slot = 0U;
                         slot < input.delay_count && slot < input.delays.size(); ++slot) {
                        reads.push_back(input.delays[slot]);
                    }
                }
                reads.push_back(call.result_map);
            } else {
                reads.push_back(op.source);
                reads.insert(reads.end(), op.default_delays.begin(),
                    op.default_delays.end());
                if (op.shape == VitalDelayShape::delay01z) {
                    reads.push_back(op.output_map);
                }
                for (const auto& path : op.paths) {
                    reads.push_back(path.input_change_time);
                    reads.push_back(path.condition);
                    reads.insert(reads.end(), path.delays.begin(), path.delays.end());
                }
            }
        } else if constexpr (std::is_same_v<T, VitalTimingCheck>
            || std::is_same_v<T, VitalMemoryDeclare>) {
            // E2 K1: the violation flag and the memory handle
            // (KOp::vital_check, vital_memory); the load file is a string
            // register.
            write = op.destination;
            if constexpr (std::is_same_v<T, VitalTimingCheck>) {
                // A run-time CheckEnabled actual.
                if (op.check_enabled_register) {
                    reads.push_back(*op.check_enabled_register);
                }
                // Run-time limit actuals.
                for (const auto& limit : op.limit_registers) {
                    if (limit) {
                        reads.push_back(*limit);
                    }
                }
            }
        } else if constexpr (std::is_same_v<T, VhdlAssertApi>) {
            // KOp::vhdl_assert: the level and enable operands, and the
            // query's result or SetVhdlAssertFormat's Valid (one kind
            // writes at most one of them; formats are string registers).
            if (op.level) {
                reads.push_back(*op.level);
            }
            if (op.enable) {
                reads.push_back(*op.enable);
            }
            if (op.destination) {
                write = *op.destination;
            } else if (op.valid) {
                write = *op.valid;
            }
        } else if constexpr (std::is_same_v<T, VhdlPslApi>) {
            // KOp::vhdl_assert: SetPslCoverAssert's enable, a query's
            // BOOLEAN (IEEE 1076-2019 16.5.8).
            if (op.enable) {
                reads.push_back(*op.enable);
            }
            write = op.destination;
        } else if constexpr (std::is_same_v<T, VhdlPslSample>) {
            // KOp::vhdl_assert: the leaf truths (gate BD2 F-K-V123); the
            // report Strings are string registers.
            reads.insert(reads.end(), op.leaves.begin(), op.leaves.end());
        } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
            // A shared subprogram program's invocation (KOp::generic,
            // StaticKernel::invoke_subprogram): the packed registers it
            // copies in, and the first it copies back (every one in
            // operation_written_registers_of).
            for (const auto& copy : op.copies) {
                if (copy.kind != SubprogramRegisterKind::packed) {
                    continue;
                }
                if (!copy.out) {
                    reads.push_back(copy.caller);
                } else if (!write) {
                    write = copy.caller;
                }
            }
        } else if constexpr (std::is_same_v<T, VhdlShaped>) {
            // A VHDL array with run-time index ranges (IEEE 1076-2008
            // 5.3.2.2) in a reference-format register of a compiled member
            // (KOp::generic): the index, bound and scalar operands, and the
            // packed value each operation reads or writes.
            using Shaped = VhdlShapedOperation;
            reads.insert(reads.end(), op.operands.begin(), op.operands.end());
            switch (op.operation) {
            case Shaped::create:
            case Shaped::element_write:
            case Shaped::from_packed:
            case Shaped::slice_write:
                reads.push_back(op.value);
                break;
            case Shaped::query:
            case Shaped::element_read:
            case Shaped::to_packed:
            case Shaped::to_result:
            case Shaped::slice_read:
            case Shaped::slice_result:
            case Shaped::equal:
            case Shaped::equal_packed:
            case Shaped::numeric:
            case Shaped::numeric_relation:
                // A NUMERIC_STD body also writes its status (the bridge's
                // execute_container_operation), read at its own width.
                if (!vhdl_shaped_result_is_container(op)) {
                    write = op.value;
                }
                break;
            case Shaped::slice:
            case Shaped::assign:
            case Shaped::append:
            case Shaped::append_packed:
                break;
            }
        }
    }
}

/// Every numeric register an operation writes, with the width of the value
/// (the primary result of operation_registers_of, and the status, count and
/// target registers of the file operations the reference evaluator stores in
/// run_file).
template <typename T>
inline void operation_written_registers_of(const T& op,
    std::vector<WrittenRegister>& writes)
{
    writes.clear();
    if constexpr (std::is_same_v<T, FileOpen>) {
        writes.push_back({ op.destination, 32U });
        if (op.status) {
            writes.push_back({ *op.status, 2U });
        }
    } else if constexpr (std::is_same_v<T, FileClose>) {
        if (op.clear_handle) {
            writes.push_back({ op.handle, 32U });
        }
    } else if constexpr (std::is_same_v<T, FileEndOfFile>) {
        writes.push_back({ op.destination, op.lookahead ? 1U : 32U });
    } else if constexpr (std::is_same_v<T, FileReadLine>
        || std::is_same_v<T, FileErrorStatus>) {
        writes.push_back({ op.destination, 32U });
        if (op.target_kind == FileTextTargetKind::packed_register) {
            writes.push_back({ op.target, op.target_width });
        }
    } else if constexpr (std::is_same_v<T, FileScan>) {
        writes.push_back({ op.destination, 32U });
        if (op.success) {
            writes.push_back({ *op.success, 1U });
        }
        for (const auto& conversion : op.conversions) {
            if (!conversion.suppress
                && conversion.target.kind == InputScanTargetKind::packed_register) {
                writes.push_back({ conversion.target.id, conversion.target.width });
            }
        }
    } else if constexpr (std::is_same_v<T, FilePosition>) {
        writes.push_back({ op.destination, 32U });
    } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
        writes.push_back({ op.destination, 32U });
        if (op.target_kind == FileBinaryTargetKind::packed_register) {
            writes.push_back({ op.target, op.width });
        }
    } else if constexpr (std::is_same_v<T, RandomDistribution>) {
        // $dist_* writes the seed variable back (IEEE 1800-2023 20.14.2).
        writes.push_back({ op.destination, 32U });
        writes.push_back({ op.seed, 32U });
    } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
        // The results and out formals a shared subprogram program's
        // invocation copies back (gate BF P1).
        for (const auto& copy : op.copies) {
            if (copy.kind == SubprogramRegisterKind::packed && copy.out) {
                writes.push_back({ copy.caller, copy.width });
            }
        }
    } else {
        // (Kept, so a generic operation per run step allocates nothing.)
        thread_local std::vector<RegisterId> reads;
        std::optional<RegisterId> write;
        operation_registers_of(op, reads, write);
        if (write) {
            writes.push_back({ *write, 0U });
        }
    }
}

/// The numeric registers of the container operations the generic bridge
/// runs only on reference-format registers (reference_format_container,
/// dynamic_containers_reason): an index (a string key is a string
/// register), a value and a result. Whether `T` is one of them.
template <typename T>
inline bool reference_container_registers_of(const T& op,
    std::vector<RegisterId>& reads, std::vector<WrittenRegister>& writes)
{
    reads.clear();
    writes.clear();
    if constexpr (std::is_same_v<T, ContainerWrite>) {
        if (!op.string_index) {
            reads.push_back(op.index);
        }
        reads.push_back(op.source);
    } else if constexpr (std::is_same_v<T, ContainerStringRead>
        || std::is_same_v<T, ContainerStringWrite>) {
        if (!op.string_index) {
            reads.push_back(op.index);
        }
    } else if constexpr (std::is_same_v<T, ContainerExists>) {
        if (!op.string_index) {
            reads.push_back(op.index);
        }
        writes.push_back({ op.destination, 0U });
    } else if constexpr (std::is_same_v<T, DeleteContainer>) {
        if (op.index && !op.string_index) {
            reads.push_back(*op.index);
        }
    } else if constexpr (std::is_same_v<T, TraverseContainer>) {
        // next and prev start from the index and every traversal writes
        // the key it finds there (IEEE 1800-2023 7.9.4 - 7.9.7).
        writes.push_back({ op.destination, 0U });
        if (!op.string_index) {
            reads.push_back(op.index);
            writes.push_back({ op.index, 0U });
        }
    } else if constexpr (std::is_same_v<T, ContainerSize>
        || std::is_same_v<T, PopContainer>) {
        writes.push_back({ op.destination, 0U });
    } else if constexpr (std::is_same_v<T, PushContainer>) {
        reads.push_back(op.source);
        if (op.index) {
            reads.push_back(*op.index);
        }
    } else if constexpr (std::is_same_v<T, ResizeContainer>) {
        reads.push_back(op.size);
    } else if constexpr (std::is_same_v<T, AppendContainer>) {
        if (op.value) {
            reads.push_back(*op.value);
        }
    } else if constexpr (std::is_same_v<T, ContainerElementRead>
        || std::is_same_v<T, ContainerElementWrite>) {
        if (!op.string_index) {
            reads.push_back(op.index);
        }
    } else if constexpr (std::is_same_v<T, ReadContainerObject>
        || std::is_same_v<T, WriteContainerObject>
        || std::is_same_v<T, CopyContainerRegister>
        || std::is_same_v<T, FormatContainerPattern>) {
        // Container and string registers only.
    } else {
        return false;
    }
    return true;
}

inline void operation_written_registers(const Operation& operation,
    std::vector<WrittenRegister>& writes)
{
    visit_operation([&](const auto& op) {
        operation_written_registers_of(op, writes);
    }, operation);
}

/// The registers a generic instruction's step reads and writes (the
/// bytecode's execute_generic and the operation helpers'
/// execute_generic_kind): a container operation runs generically only on a
/// reference-format or rebound register (dynamic_containers_reason), with
/// its registers listed apart, so the native lowering's operand checks keep
/// their own lists.
template <typename T>
inline void generic_registers_of(const T& op, std::vector<RegisterId>& reads,
    std::optional<RegisterId>& write, std::vector<WrittenRegister>& writes)
{
    write.reset();
    if (reference_container_registers_of(op, reads, writes)) {
        if (!writes.empty()) {
            write = writes.front().reg;
        }
        return;
    }
    operation_registers_of(op, reads, write);
    operation_written_registers_of(op, writes);
}

/// Every register an operation reads, and the one it writes, for the
/// analyses over a member's operations (liveness, definitions): the
/// operands the native lowering lists and those of a container operation
/// the generic bridge runs (reference_container_registers_of), so a value
/// only such an operation reads is not taken for dead.
inline void complete_operation_registers(const Operation& operation,
    std::vector<RegisterId>& reads, std::optional<RegisterId>& write)
{
    thread_local std::vector<RegisterId> container_reads;
    thread_local std::vector<WrittenRegister> container_writes;
    visit_operation([&](const auto& op) {
        operation_registers_of(op, reads, write);
        if (reference_container_registers_of(op, container_reads, container_writes)) {
            reads.insert(reads.end(), container_reads.begin(), container_reads.end());
            if (!write && !container_writes.empty()) {
                write = container_writes.front().reg;
            }
        }
    }, operation);
}

/// Register operands of the operations the kernel supports.
inline void operation_registers(const Operation& operation,
    std::vector<RegisterId>& reads, std::optional<RegisterId>& write)
{
    visit_operation([&](const auto& op) {
        operation_registers_of(op, reads, write);
    }, operation);
}

/// Bits [offset, offset + width) of a Logic4 value (a Logic9 value goes
/// through kernel_word::logic9_uword).
[[nodiscard]] inline kw::Word packed_field(const PackedLogic4& value,
    const std::uint32_t offset, const std::uint32_t width)
{
    const auto a = value.aval_words();
    const auto b = value.bval_words();
    const auto word = offset / 64U;
    const auto shift = offset % 64U;
    if (word >= a.size()) {
        return kw::all_x(width);
    }
    auto value_a = a[word] >> shift;
    auto value_b = b[word] >> shift;
    if (shift != 0U && shift + width > 64U && word + 1U < a.size()) {
        value_a |= a[word + 1U] << (64U - shift);
        value_b |= b[word + 1U] << (64U - shift);
    }
    const auto m = kw::mask(width);
    return { value_a & m, value_b & m };
}

/// The operands build_native binds to slots (bind_slot), in binding order:
/// the field, and whether it holds the slot's arena offset (else its index;
/// in a canonical body, the binding; in a contextual program's body, a
/// bound field's slot k, CompiledBody::bound_fields).
template <typename Inst, typename Visit>
inline void visit_slot_operands(Inst& inst, Visit&& visit)
{
    switch (inst.op) {
    case KOp::load_slot:
        visit(inst.x, true);
        break;
    case KOp::load_field:
    case KOp::load_slot9:
    case KOp::load_field9:
        visit(inst.x, false);
        break;
    case KOp::wide_load:
        // Sub 3 reads a host signal (bound as load_host's); sub 4 and 5 the
        // sampled words and rings.
        if (inst.sub < 3U) {
            visit(inst.x, false);
        }
        break;
    case KOp::dynamic_extract:
    case KOp::dynamic_part_select:
        if (inst.sub == 1U) {
            visit(inst.x, false);
        }
        break;
    case KOp::store_slot:
    case KOp::store_slot_nba:
    case KOp::store_slot_dynamic:
    case KOp::store_slot_part:
    case KOp::store_vhdl:
        visit(inst.d, false);
        break;
    case KOp::wide_store:
        // Sub 3 writes a host signal (bound as store_host's).
        if (inst.sub != 3U) {
            visit(inst.d, false);
        }
        break;
    case KOp::wide_move:
        visit(inst.d, false);
        visit(inst.x, false);
        break;
    default:
        break;
    }
}

/// `inst` with its bound fields (CompiledBody::bound_fields `mask`) taken
/// from a contextual activation's table: per slot k, its kernel slot's arena
/// offset and index (Member::bound_slots).
[[nodiscard]] inline KInst with_bound_slots(KInst inst, const std::uint8_t mask,
    const std::uint32_t* slots) noexcept
{
    if ((mask & bound_field_history) != 0U) {
        // The actual's history record (the instance form, aux 16).
        inst.x = slots[2U * inst.x];
        inst.aux = 16U;
        return inst;
    }
    visit_slot_operands(inst, [&](std::uint32_t& field, const bool offset) {
        const bool bound = &field == &inst.d ? (mask & bound_field_d) != 0U
                                             : (mask & bound_field_x) != 0U;
        if (bound) {
            field = slots[2U * field + (offset ? 0U : 1U)];
        }
    });
    return inst;
}

/// Instructions whose static bit offset a canonical template may take from a
/// per-unit binding instead (StaticKernel::build_native, step 2):
/// load_field (then sub 1, binding y), load_field9 and static store_vhdl
/// (then z, the binding plus one; not to a resolved slot, whose generated
/// code needs the bit offset: store_vhdl aux is its width, see net_shape).
[[nodiscard]] inline bool binding_offset_field(const KInst& inst) noexcept
{
    return (inst.op == KOp::load_field && inst.sub == 0U)
        || inst.op == KOp::load_field9
        || (inst.op == KOp::store_vhdl && inst.sub == 0U && inst.aux == 0U);
}

/// `inst` with its bit offset resolved from the unit's bindings when a
/// canonical template takes it from there (load_field9, store_vhdl).
[[nodiscard]] inline KInst with_bound_offset(const KInst& inst,
    const std::uint32_t* bindings) noexcept
{
    auto resolved = inst;
    if (inst.z != 0U && binding_offset_field(inst)) {
        resolved.offset = bindings[2U * (inst.z - 1U)];
        resolved.z = 0U;
    }
    return resolved;
}

/// Registers a compiled instruction reads and writes, and its successors:
/// `def` the register it writes, `also` a second one (a traversal's key,
/// which it also reads: a missing key leaves it unchanged).
inline void kinst_flow(const KInst& inst, const std::uint32_t at,
    const CompiledBody& body, const std::vector<Operation>& operations,
    const std::uint32_t stop, std::vector<std::uint32_t>& use,
    std::optional<std::uint32_t>& def, std::optional<std::uint32_t>& also,
    std::vector<std::uint32_t>& next)
{
    use.clear();
    def.reset();
    also.reset();
    next.clear();
    const auto size = static_cast<std::uint32_t>(body.code.size());
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    const auto fall = [&] { next.push_back(at + 1U); };
    // A chunked wide register by its storage index.
    const auto named = [&](const std::uint32_t reg) {
        return reg < body.wide_base.size() && body.wide_base[reg] != 0U
            ? body.wide_base[reg] & ~wide_unknown_flag : reg;
    };
    switch (inst.op) {
    case KOp::step:
        // Operation tier: the operation's static successors.
        if (inst.z >= 1U) {
            next.push_back(inst.d);
        }
        if (inst.z >= 2U) {
            next.push_back(inst.y);
        }
        if (inst.offset != 0U) {
            next.insert(next.end(), body.return_targets.begin(),
                body.return_targets.end());
        }
        break;
    case KOp::nop:
    case KOp::mark:
    case KOp::mem_bind:
    case KOp::suspend:
    case KOp::sva_report:
        fall();
        break;
    case KOp::constant:
    case KOp::load_slot:
    case KOp::load_slot9:
    case KOp::load_field:
    case KOp::load_field9:
    case KOp::load_host:
        def = inst.d;
        fall();
        break;
    case KOp::copy:
    case KOp::reduce:
    case KOp::unary_not:
    case KOp::logical_not:
    case KOp::two_state:
    case KOp::integer_unary:
    case KOp::extract:
        use.push_back(inst.x);
        def = inst.d;
        fall();
        break;
    case KOp::binary:
    case KOp::logical_binary:
    case KOp::insert:
    case KOp::shift:
    case KOp::integer_binary:
        use.push_back(inst.x);
        use.push_back(inst.y);
        def = inst.d;
        fall();
        break;
    case KOp::concat:
        for (std::uint32_t index = 0U; index < inst.x; ++index) {
            use.push_back(body.concat[inst.aux + index].reg);
        }
        def = inst.d;
        fall();
        break;
    case KOp::conditional:
    case KOp::dynamic_insert:
    case KOp::dynamic_part_insert:
        use.push_back(inst.x);
        use.push_back(inst.y);
        use.push_back(inst.z);
        def = inst.d;
        fall();
        break;
    case KOp::dynamic_extract:
    case KOp::dynamic_part_select:
        if (inst.sub != 1U) {
            use.push_back(inst.x);
        }
        use.push_back(inst.y);
        def = inst.d;
        fall();
        break;
    case KOp::mem_read:
        use.push_back(inst.y);
        if (inst.sub == 2U) {
            // An in-place part read: the part's base.
            use.push_back(inst.z);
        }
        def = inst.d;
        fall();
        break;
    case KOp::mem_write:
        use.push_back(inst.x);
        use.push_back(inst.y);
        if (inst.aux != 0U) {
            use.push_back(inst.z);
        }
        fall();
        break;
    case KOp::mem_copy:
        fall();
        break;
    case KOp::dyn: {
        const auto op = static_cast<DynOp>(inst.sub);
        if (dyn_reads_source(op)) {
            use.push_back(inst.x);
        }
        if (dyn_reads_index(inst) || dyn_writes_index(inst)) {
            use.push_back(inst.y);
        }
        if (dyn_writes_destination(op)) {
            def = inst.d;
        }
        if (dyn_writes_index(inst)) {
            also = inst.y;
        }
        fall();
        break;
    }
    case KOp::scalar:
        use.push_back(inst.x);
        if (scalar_fields(inst.imm_a).has_second) {
            use.push_back(inst.y);
        }
        def = inst.d;
        fall();
        break;
    case KOp::coverage:
        if ((inst.sub & coverage_toggle) != 0U) {
            use.push_back(inst.x);
            use.push_back(inst.y);
        }
        fall();
        break;
    case KOp::random:
        if ((inst.imm_a & 1U) != 0U) {
            use.push_back(inst.x);
        }
        if ((inst.imm_a & 2U) != 0U) {
            use.push_back(inst.y);
        }
        def = inst.d;
        fall();
        break;
    case KOp::str: {
        // String register fields name no kernel register.
        const auto op = static_cast<StrOp>(inst.sub);
        if (str_reads_index(op)) {
            use.push_back(inst.y);
        }
        if (str_reads_byte(op) || str_format_reads_narrow(inst)) {
            use.push_back(inst.x);
        }
        if (str_format_reads_width(inst) || str_method_reads_second(inst)) {
            use.push_back(inst.y);
        }
        if (str_method_reads_first(inst)) {
            use.push_back(inst.x);
        }
        if (str_inst_writes_register(inst)) {
            def = inst.d;
        }
        fall();
        break;
    }
    case KOp::wide_move:
        if (inst.sub == 1U) {
            use.push_back(inst.y);
        }
        fall();
        break;
    case KOp::store_host:
        use.push_back(inst.x);
        if (inst.aux != 0U) {
            // A write through a dynamic index (offset 0) or part base
            // (offset 1) in register y.
            use.push_back(inst.y);
        }
        fall();
        break;
    case KOp::store_slot:
    case KOp::store_slot_nba:
    case KOp::integer_check:
    case KOp::assert_check:
        use.push_back(inst.x);
        fall();
        break;
    case KOp::store_slot_dynamic:
    case KOp::store_slot_part:
        use.push_back(inst.x);
        use.push_back(inst.y);
        fall();
        break;
    case KOp::store_vhdl:
        use.push_back(inst.x);
        if (inst.sub == 1U || inst.sub == 3U) {
            use.push_back(inst.y);
        }
        fall();
        break;
    // E2 K2: a file operation or a computed report reads and writes the
    // registers of its SimIR operation, as a generic instruction does.
    case KOp::file:
    case KOp::string_report:
    case KOp::generic: {
        operation_registers(operations[inst.x], reads, write);
        for (const auto reg : reads) {
            use.push_back(named(inst.y + reg));
        }
        if (write) {
            def = named(inst.y + *write);
        }
        fall();
        break;
    }
    case KOp::net_delay:
        use.push_back(named(inst.x));
        fall();
        break;
    // E2 K1: the dedicated instructions read and write the operation's
    // registers at their base, as a generic instruction does.
    case KOp::vital_delay:
    case KOp::vital_check:
    case KOp::vital_memory:
    case KOp::host_attribute:
    case KOp::vhdl_assert:
    case KOp::shaped: {
        operation_registers(operations[inst.x], reads, write);
        for (const auto reg : reads) {
            use.push_back(named(inst.y + reg));
        }
        if (write) {
            def = named(inst.y + *write);
        }
        fall();
        break;
    }
    case KOp::sva_tick: {
        // The tick reads the monitor's operands (guards, start, disabled,
        // bounds) from the register file and defines its result.
        operation_registers(operations[inst.x], reads, write);
        for (const auto reg : reads) {
            use.push_back(named(inst.y + reg));
        }
        def = inst.d;
        fall();
        break;
    }
    case KOp::sva_outcome:
    case KOp::sva_sampled_load:
        def = inst.d;
        fall();
        break;
    case KOp::wide_load:
    case KOp::wide_const:
        def = inst.d;
        fall();
        break;
    case KOp::wide_copy:
        use.push_back(inst.x);
        def = inst.d;
        fall();
        break;
    case KOp::wide_concat:
        for (std::uint32_t index = 0U; index < inst.x; ++index) {
            use.push_back(body.concat[inst.aux + index].reg);
        }
        def = inst.d;
        fall();
        break;
    case KOp::wide_store:
        use.push_back(inst.x);
        if (inst.sub == 3U && inst.imm_a != 0U) {
            // A host signal's write through a dynamic index (or part base).
            use.push_back(inst.y);
        }
        fall();
        break;
    case KOp::wide_part_insert:
        use.push_back(inst.x);
        use.push_back(inst.y);
        use.push_back(inst.z);
        def = inst.d;
        fall();
        break;
    case KOp::wide_alu:
        // The operands of the family; the destination (a chunked register's
        // first storage index, or a narrow register) is the definition.
        use.push_back(inst.x);
        switch (static_cast<WideFamily>(inst.offset)) {
        case WideFamily::binary:
        case WideFamily::shift:
        case WideFamily::logical_binary:
        case WideFamily::insert:
        case WideFamily::dynamic_part_select:
            use.push_back(inst.y);
            break;
        case WideFamily::conditional:
        case WideFamily::dynamic_insert:
            use.push_back(inst.y);
            use.push_back(inst.z);
            break;
        case WideFamily::unary_not:
        case WideFamily::reduce:
        case WideFamily::logical_not:
        case WideFamily::two_state:
        case WideFamily::extract:
            break;
        }
        def = inst.d;
        fall();
        break;
    case KOp::jump:
        next.push_back(std::min(inst.d, size));
        break;
    case KOp::branch:
        use.push_back(inst.x);
        next.push_back(std::min(inst.y, size));
        next.push_back(std::min(inst.z, size));
        break;
    case KOp::call:
        if (inst.z != 0U) {
            use.push_back(inst.x);
        }
        next.push_back(std::min(inst.d, size));
        break;
    case KOp::frame_push:
        // Reads the registers it saves (and its depth word).
        use.push_back(inst.x);
        for (auto item = body.frame_saves[inst.aux].item_begin;
             item < body.frame_saves[inst.aux].item_end; ++item) {
            for (std::uint32_t index = 0U; index < body.frame_items[item].count;
                 ++index) {
                use.push_back(body.frame_items[item].index + index);
            }
        }
        fall();
        break;
    case KOp::frame_pop:
        use.push_back(inst.x);
        fall();
        break;
    case KOp::ret:
        if (inst.z != 0U) {
            use.push_back(inst.x);
            for (std::uint32_t slot = 0U; slot < inst.z; ++slot) {
                use.push_back(inst.y + slot);
            }
        }
        for (const auto target : body.return_targets) {
            next.push_back(target == stop ? size
                                                     : std::min(target, size));
        }
        break;
    case KOp::sampled_snapshot:
        // Arena words only; no register.
        fall();
        break;
    }
}

/// Bytes of each size class in BodyWriter::group.
inline constexpr std::array<unsigned, 4U> group_sizes { 0U, 1U, 4U, 8U };

/// Compiled member bodies as bytes: scalars as LEB128 varints, arrays four
/// values to a group (group), field by field (most are small or zero). They
/// are read back only by the same build (the cache key includes
/// static_kernel_compiler_identity).
class BodyWriter {
public:
    explicit BodyWriter(std::string& out) : out_ { out } { }

    /// FSIM_PROFILE_PHASES: the bytes, and the all-zero groups, that the
    /// bodies written take per field (what a record is made of).
    struct FieldBytes {
        static constexpr std::array<const char*, 8U> names { "code", "registers",
            "widths", "containers", "wide_base", "wide_constants", "u_operands", "other" };
        std::array<std::uint64_t, 8U> bytes { };
        std::array<std::uint64_t, 8U> zero_groups { };
        /// One line, "name=bytes/zero_groups ...".
        [[nodiscard]] std::string line() const
        {
            std::string text;
            for (std::size_t kind = 0U; kind < names.size(); ++kind) {
                text += std::string { kind == 0U ? "" : " " } + names[kind] + '='
                    + std::to_string(bytes[kind]) + '/' + std::to_string(zero_groups[kind]);
            }
            return text;
        }
    };
    void count_fields(FieldBytes* const fields) noexcept { fields_ = fields; }

    void put(std::uint64_t value)
    {
        // (Built on the stack and appended once: a fresh kernel's recording
        // writes millions of these, C4 first run.)
        std::array<char, 10U> bytes;
        std::size_t count = 0U;
        while (value >= 0x80U) {
            bytes[count++] = static_cast<char>((value & 0x7fU) | 0x80U);
            value >>= 7U;
        }
        bytes[count++] = static_cast<char>(value);
        out_.append(bytes.data(), count);
    }
    void put_signed(const std::int64_t value)
    {
        // Zigzag: small negative values stay short.
        put((static_cast<std::uint64_t>(value) << 1U)
            ^ static_cast<std::uint64_t>(value >> 63));
    }
    template <typename T, typename F>
    void list(const std::vector<T>& values, F&& each)
    {
        put(values.size());
        for (const auto& value : values) {
            each(value);
        }
    }
    template <typename T>
    void integers(const std::vector<T>& values)
    {
        list(values, [&](const T value) { put(static_cast<std::uint64_t>(value)); });
    }
    /// Four values led by a byte of their size classes, two bits each:
    /// zero, one byte, four bytes or eight (little-endian). About as short as
    /// varints, and BodyReader::group decodes it without a branch per byte.
    void group(const std::array<std::uint64_t, 4U>& values)
    {
        const auto size_class = [](const std::uint64_t value) -> unsigned {
            return value == 0U ? 0U
                : value <= 0xffU ? 1U
                : value <= 0xffffffffU ? 2U : 3U;
        };
        unsigned classes { };
        for (std::size_t index = 0U; index < values.size(); ++index) {
            classes |= size_class(values[index]) << (2U * index);
        }
        std::array<char, 1U + 4U * 8U> bytes;
        std::size_t count = 0U;
        zero_groups_ += classes == 0U ? 1U : 0U;
        bytes[count++] = static_cast<char>(classes);
        for (std::size_t index = 0U; index < values.size(); ++index) {
            for (unsigned byte = 0U; byte < group_sizes[(classes >> (2U * index)) & 3U];
                 ++byte) {
                bytes[count++] = static_cast<char>(values[index] >> (8U * byte));
            }
        }
        out_.append(bytes.data(), count);
    }
    /// The count, then the values four at a time (the last group padded with
    /// zeros). In a zeroed vector (ZeroedRegisterAllocator: register files,
    /// register widths, wide tables, mostly zero) a run of all-zero groups
    /// is one zero class byte and the count of the run's further groups.
    template <typename T, typename Allocator>
        requires std::is_integral_v<T> && (!std::is_same_v<T, bool>)
    void grouped(const std::vector<T, Allocator>& values)
    {
        put(values.size());
        const auto four_at = [&](const std::size_t group_index) {
            std::array<std::uint64_t, 4U> four { };
            const auto index = group_index * 4U;
            for (std::size_t lane = 0U; lane < 4U && index + lane < values.size(); ++lane) {
                four[lane] = static_cast<std::uint64_t>(values[index + lane]);
            }
            return four;
        };
        zero_runs((values.size() + 3U) / 4U, four_at,
            !std::is_same_v<Allocator, std::allocator<T>>);
    }
    template <typename Allocator>
    void grouped(const std::vector<kernel_word::Word, Allocator>& words)
    {
        put(words.size());
        const auto four_at = [&](const std::size_t group_index) {
            std::array<std::uint64_t, 4U> four { };
            const auto index = group_index * 2U;
            four[0] = words[index].a;
            four[1] = words[index].b;
            if (index + 1U < words.size()) {
                four[2] = words[index + 1U].a;
                four[3] = words[index + 1U].b;
            }
            return four;
        };
        zero_runs((words.size() + 1U) / 2U, four_at,
            !std::is_same_v<Allocator, std::allocator<kernel_word::Word>>);
    }
    /// `groups` groups (four_at); with `runs`, each run of all-zero ones as
    /// its zero class byte and the count of the run's further groups.
    template <typename F>
    void zero_runs(const std::size_t groups, F&& four_at, const bool runs)
    {
        constexpr std::array<std::uint64_t, 4U> zero { };
        for (std::size_t group_index = 0U; group_index < groups;) {
            const auto four = four_at(group_index);
            if (!runs || four != zero) {
                group(four);
                ++group_index;
                continue;
            }
            std::size_t more = 0U;
            while (group_index + 1U + more < groups && four_at(group_index + 1U + more) == zero) {
                ++more;
            }
            out_.push_back('\0');
            put(more);
            zero_groups_ += 1U + more;
            group_index += 1U + more;
        }
    }
    /// A body's instructions: their encoded bytes as they are while not
    /// decoded (KInstCode), else encoded.
    void grouped(const static_kernel_detail::KInstCode& code)
    {
        if (const auto* encoded = code.encoded()) {
            out_.append(*encoded);
            return;
        }
        grouped(code.values());
    }
    /// Instructions: three groups each (opcode, sub, flags, width; d, x, y,
    /// z; offset, aux and the two immediates).
    void grouped(const std::vector<KInst>& code)
    {
        put(code.size());
        for (const auto& inst : code) {
            group({ static_cast<std::uint64_t>(inst.op), inst.sub, inst.flags, inst.width });
            group({ inst.d, inst.x, inst.y, inst.z });
            group({ inst.offset, inst.aux, inst.imm_a, inst.imm_b });
        }
    }
    /// Bytes as they are.
    void raw(const std::vector<std::uint8_t>& values)
    {
        put(values.size());
        out_.append(reinterpret_cast<const char*>(values.data()), values.size());
    }
    void body(const static_kernel_detail::CompiledBody& body)
    {
        const auto body_begin = out_.size();
        const auto body_zeros = zero_groups_;
        std::uint64_t counted = 0U;
        std::uint64_t counted_zeros = 0U;
        // The field `kind` that `write` writes (count_fields).
        const auto field = [&](const std::size_t kind, auto&& write) {
            const auto begin = out_.size();
            const auto zeros = zero_groups_;
            write();
            if (fields_ != nullptr) {
                fields_->bytes[kind] += out_.size() - begin;
                fields_->zero_groups[kind] += zero_groups_ - zeros;
                counted += out_.size() - begin;
                counted_zeros += zero_groups_ - zeros;
            }
        };
        field(0U, [&] { grouped(body.code); });
        // 2: a canonical template's register count, without values
        // (canonicalize_unit); 1: all-zero values, by count; 0: the values.
        const bool count_only = body.registers.empty() && body.template_register_count != 0U;
        const bool zero = !count_only && std::ranges::all_of(body.registers,
            [](const kernel_word::Word& word) { return word.a == 0U && word.b == 0U; });
        put(count_only ? 2U : zero ? 1U : 0U);
        field(1U, [&] {
            if (count_only) {
                put(body.template_register_count);
            } else if (zero) {
                put(body.registers.size());
            } else {
                grouped(body.registers);
            }
        });
        field(2U, [&] { grouped(body.register_widths); });
        list(body.indices, [&](const DynamicIndex& index) {
            put(index.index);
            put_signed(index.left);
            put_signed(index.right);
            put(index.base_offset);
            put(index.strict ? 1U : 0U);
        });
        list(body.parts, [&](const DynamicPartIndex& part) {
            put_signed(part.left);
            put_signed(part.right);
            put(part.base);
            put(part.base_offset);
            put(part.width);
            put(part.increasing ? 1U : 0U);
            put(part.source_descending ? 1U : 0U);
        });
        list(body.concat, [&](const ConcatOperand& operand) {
            put(operand.reg);
            put(operand.width);
            put(operand.unknown);
        });
        field(3U, [&] { grouped(body.containers); });
        put(body.entry);
        list(body.wide_registers, [&](const PackedLogic4& value) { packed(value); });
        field(4U, [&] { grouped(body.wide_base); });
        field(5U, [&] { grouped(body.wide_constants); });
        grouped(body.string_operands);
        text(body.string_bytes);
        grouped(body.coverage_counters);
        grouped(body.string_formats);
        grouped(body.predicate_words);
        grouped(body.return_targets);
        grouped(body.live_at_entry);
        put(body.shadow_base);
        put(body.weak);
        raw(body.tracked);
        raw(body.u_mode);
        // The statements a watching observer flushes at; part of the
        // template's code key, so a restored body must carry them.
        raw(body.statement_starts);
        // A contextual program's bound fields (bind_contextual_fields): its
        // instructions are stored rewritten, so a restored body needs them.
        raw(body.bound_fields);
        put(body.bound_slot_count);
        grouped(body.variable_stores);
        grouped(body.container_publishes);
        field(6U, [&] {
            grouped(body.u_operand_begin);
            grouped(body.u_operands);
        });
        put(body.call_stack_base);
        grouped(body.resume_entries);
        list(body.elided_loads, [&](const std::pair<std::uint32_t, std::uint32_t>& load) {
            put(load.first);
            put(load.second);
        });
        list(body.alias_slots, [&](const CompiledBody::AliasSlot& alias) {
            put(alias.first);
            put(alias.pairs);
            put(alias.slot);
            put(alias.inout);
        });
        put(body.frame_stack_base);
        list(body.frame_saves, [&](const CompiledBody::FrameSave& save) {
            put(save.identity);
            put(save.item_begin);
            put(save.item_end);
            put(save.pairs);
            put(save.register_begin);
            put(save.register_end);
            put(save.pc);
            put(save.wide_begin);
            put(save.wide_end);
        });
        grouped(body.frame_wide);
        list(body.frame_items, [&](const CompiledBody::FrameItem& item) {
            put(item.index);
            put(item.count);
            put(item.offset);
        });
        grouped(body.frame_registers);
        // The plans of the generated attempt automata (KOp::sva_tick, z the
        // index plus one): a restored body compiles its ticks from them.
        list(body.sva_plans, [&](const SvaNativePlan& plan) {
            list(plan.sequences, [&](const SvaNativeSequence& sequence) {
                list(sequence.code, [&](const SvaNativeStep& step) {
                    put(static_cast<std::uint64_t>(step.op));
                    put(step.a);
                    put(step.b);
                    put(step.c);
                    put_signed(step.lo);
                    put_signed(step.hi);
                    put(step.line);
                    put(step.column);
                    put_signed(step.lo_slot);
                    put_signed(step.hi_slot);
                });
                put(sequence.counters);
                put(sequence.locals_base);
                put(sequence.state_base);
            });
            list(plan.properties, [&](const SvaNativeProperty& property) {
                put(static_cast<std::uint64_t>(property.kind));
                put(property.overlapped ? 1U : 0U);
                put(property.synchronous ? 1U : 0U);
                put(property.strong ? 1U : 0U);
                put(property.clock);
                put(property.sequence);
                put_signed(property.child);
                list(property.children,
                    [&](const std::int32_t child) { put_signed(child); });
                put(property.guard);
                put_signed(property.lo);
                put_signed(property.lo_slot);
                put_signed(property.hi);
                put_signed(property.hi_slot);
                put(property.line);
                put(property.column);
                put(property.guard_expression ? 1U : 0U);
                grouped(property.initializers);
                grouped(property.instances);
            });
            put(plan.root);
            put(plan.every_match ? 1U : 0U);
            grouped(plan.clock_guards);
            list(plan.guard_positions,
                [&](const std::pair<std::uint32_t, std::uint32_t>& position) {
                    put(position.first);
                    put(position.second);
                });
            grouped(plan.local_offset);
            grouped(plan.local_size);
            grouped(plan.local_width);
            put(plan.locals_words);
            grouped(plan.expression_target);
            list(plan.local_sets,
                [&](const std::vector<std::uint32_t>& set) { grouped(set); });
            put(plan.memo_stride);
        });
        if (fields_ != nullptr) {
            fields_->bytes[7U] += out_.size() - body_begin - counted;
            fields_->zero_groups[7U] += zero_groups_ - body_zeros - counted_zeros;
        }
    }
    /// Width plus the raw bit planes (two four-state, four logic9).
    void packed(const PackedLogic4& value)
    {
        const bool logic9 = value.is_logic9();
        put(logic9 ? 1U : 0U);
        put(value.width());
        const auto word = [&](const std::uint64_t bits) {
            out_.append(reinterpret_cast<const char*>(&bits), sizeof(bits));
        };
        if (logic9) {
            for (std::size_t plane = 0; plane < 4U; ++plane) {
                for (const auto bits : value.logic9_plane_words(plane)) {
                    word(bits);
                }
            }
        } else {
            for (const auto bits : value.aval_words()) {
                word(bits);
            }
            for (const auto bits : value.bval_words()) {
                word(bits);
            }
        }
    }
    void text(const std::string_view value)
    {
        put(value.size());
        out_.append(value);
    }

private:
    std::string& out_;
    FieldBytes* fields_ { };
    std::uint64_t zero_groups_ { };
};

class BodyReader {
public:
    explicit BodyReader(std::string_view bytes) : bytes_ { bytes } { }

    bool get(std::uint64_t& value)
    {
        const auto* data = reinterpret_cast<const unsigned char*>(bytes_.data());
        // Most values are one byte.
        if (at_ < bytes_.size() && data[at_] < 0x80U) {
            value = data[at_++];
            return true;
        }
        value = 0U;
        // A varint takes at most ten bytes; with that many left, no bounds
        // check per byte.
        const bool room = bytes_.size() - at_ >= 10U;
        for (unsigned shift = 0U; shift < 64U; shift += 7U) {
            if (!room && at_ == bytes_.size()) {
                return false;
            }
            const auto byte = data[at_++];
            value |= static_cast<std::uint64_t>(byte & 0x7fU) << shift;
            if ((byte & 0x80U) == 0U) {
                return true;
            }
        }
        return false;
    }
    template <typename T>
        requires std::is_integral_v<T> || std::is_enum_v<T>
    bool get(T& value)
    {
        std::uint64_t raw { };
        if (!get(raw)) {
            return false;
        }
        if constexpr (std::is_same_v<T, bool>) {
            if (raw > 1U) {
                return false;
            }
            value = raw != 0U;
        } else if constexpr (std::is_enum_v<T>) {
            using U = std::underlying_type_t<T>;
            if (raw > std::numeric_limits<U>::max()) {
                return false;
            }
            value = static_cast<T>(static_cast<U>(raw));
        } else {
            if (raw > static_cast<std::uint64_t>(std::numeric_limits<T>::max())) {
                return false;
            }
            value = static_cast<T>(raw);
        }
        return true;
    }
    bool get_signed(std::int64_t& value)
    {
        std::uint64_t raw { };
        if (!get(raw)) {
            return false;
        }
        value = static_cast<std::int64_t>(raw >> 1U) ^ -static_cast<std::int64_t>(raw & 1U);
        return true;
    }
    /// A signed value of a narrower field; one outside its range is corrupt.
    bool get_narrow(std::int32_t& value)
    {
        std::int64_t wide { };
        if (!get_signed(wide) || wide < std::numeric_limits<std::int32_t>::min()
            || wide > std::numeric_limits<std::int32_t>::max()) {
            return false;
        }
        value = static_cast<std::int32_t>(wide);
        return true;
    }
    /// A count beyond the remaining bytes is corrupt (each item takes one).
    template <typename T, typename F>
    bool list(std::vector<T>& values, F&& each)
    {
        std::uint64_t count { };
        if (!get(count) || count > bytes_.size() - at_) {
            return false;
        }
        values.resize(static_cast<std::size_t>(count));
        for (auto& value : values) {
            if (!each(value)) {
                return false;
            }
        }
        return true;
    }
    template <typename T>
    bool integers(std::vector<T>& values)
    {
        return list(values, [&](T& value) { return get(value); });
    }
    /// BodyWriter::group. The bytes come from the same build, so each value
    /// fits the field it is read into.
    bool group(std::array<std::uint64_t, 4U>& values)
    {
        // The longest group: its class byte and four eight-byte values. With
        // that many bytes left each value is one unaligned load, masked.
        constexpr std::size_t longest = 1U + 4U * 8U;
        static constexpr std::array<std::uint64_t, 4U> masks {
            0U, 0xffU, 0xffffffffU, ~std::uint64_t { 0 } };
        const auto* data = bytes_.data();
        if (bytes_.size() - at_ >= longest + 8U) {
            const auto classes = static_cast<unsigned char>(data[at_++]);
            for (std::size_t index = 0U; index < values.size(); ++index) {
                const auto size_class = (classes >> (2U * index)) & 3U;
                std::uint64_t word { };
                std::memcpy(&word, data + at_, sizeof(word));
                values[index] = word & masks[size_class];
                at_ += group_sizes[size_class];
            }
            return true;
        }
        if (at_ == bytes_.size()) {
            return false;
        }
        const auto classes = static_cast<unsigned char>(data[at_++]);
        for (std::size_t index = 0U; index < values.size(); ++index) {
            const auto size = group_sizes[(classes >> (2U * index)) & 3U];
            if (bytes_.size() - at_ < size) {
                return false;
            }
            values[index] = 0U;
            for (unsigned byte = 0U; byte < size; ++byte) {
                values[index] |= static_cast<std::uint64_t>(
                    static_cast<unsigned char>(data[at_++])) << (8U * byte);
            }
        }
        return true;
    }
    template <typename T, typename Allocator>
        requires std::is_integral_v<T> && (!std::is_same_v<T, bool>)
    bool grouped(std::vector<T, Allocator>& values)
    {
        // A zeroed vector (ZeroedRegisterAllocator) leaves its zero entries
        // unwritten, so their pages stay untouched (C2), and its runs of
        // zero groups are skipped (BodyWriter::grouped).
        constexpr bool zeroed = !std::is_same_v<Allocator, std::allocator<T>>;
        std::uint64_t count { };
        // Each group of four takes at least one byte; a zeroed vector's
        // run takes two for any length, and its values are registers'
        // (fewer than 2^32).
        if (!get(count)
            || (zeroed ? count >= (std::uint64_t { 1 } << 32U)
                       : count / 4U > bytes_.size() - at_)) {
            return false;
        }
        values.clear();
        values.resize(static_cast<std::size_t>(count));
        const auto groups = (values.size() + 3U) / 4U;
        std::array<std::uint64_t, 4U> four { };
        for (std::size_t index = 0U; index < values.size(); index += 4U) {
            if (const auto run = zeroed ? zero_run(index / 4U, groups) : std::nullopt) {
                if (*run == 0U) {
                    return false;
                }
                index += 4U * (*run - 1U);
                continue;
            }
            if (!group(four)) {
                return false;
            }
            for (std::size_t lane = 0U; lane < 4U && index + lane < values.size(); ++lane) {
                if (!zeroed || four[lane] != 0U) {
                    values[index + lane] = static_cast<T>(four[lane]);
                }
            }
        }
        return true;
    }
    template <typename Allocator>
    bool grouped(std::vector<kernel_word::Word, Allocator>& words)
    {
        // (As the integers' form: a zeroed vector's runs of zero groups.)
        constexpr bool zeroed = !std::is_same_v<Allocator, std::allocator<kernel_word::Word>>;
        std::uint64_t count { };
        if (!get(count)
            || (zeroed ? count >= (std::uint64_t { 1 } << 32U)
                       : count / 2U > bytes_.size() - at_)) {
            return false;
        }
        words.clear();
        words.resize(static_cast<std::size_t>(count));
        const auto groups = (words.size() + 1U) / 2U;
        std::array<std::uint64_t, 4U> four { };
        // A zero word stays unwritten (C2: a register file's untouched
        // pages stay out of resident memory, ZeroedRegisterAllocator).
        const auto put_word = [&](const std::size_t at, const std::uint64_t a,
                                  const std::uint64_t b) {
            if ((a | b) != 0U) {
                words[at] = { a, b };
            }
        };
        for (std::size_t index = 0U; index < words.size(); index += 2U) {
            if (const auto run = zeroed ? zero_run(index / 2U, groups) : std::nullopt) {
                if (*run == 0U) {
                    return false;
                }
                index += 2U * (*run - 1U);
                continue;
            }
            if (!group(four)) {
                return false;
            }
            put_word(index, four[0], four[1]);
            if (index + 1U < words.size()) {
                put_word(index + 1U, four[2], four[3]);
            }
        }
        return true;
    }
    /// At a vector's group `group_index` of `groups`: none unless a run of
    /// zero groups starts here (BodyWriter::zero_runs), else its length in
    /// groups, 0 when the run is corrupt (longer than the vector).
    std::optional<std::uint64_t> zero_run(const std::size_t group_index,
        const std::size_t groups)
    {
        if (at_ >= bytes_.size() || bytes_[at_] != '\0') {
            return std::nullopt;
        }
        ++at_;
        std::uint64_t more { };
        if (!get(more) || more >= groups - group_index) {
            return 0U;
        }
        return more + 1U;
    }
    bool grouped(std::vector<KInst>& code)
    {
        std::uint64_t count { };
        // Each instruction takes at least three bytes.
        if (!get(count) || count > (bytes_.size() - at_) / 3U) {
            return false;
        }
        code.resize(static_cast<std::size_t>(count));
        std::array<std::uint64_t, 4U> four { };
        for (auto& inst : code) {
            if (!group(four)) {
                return false;
            }
            inst.op = static_cast<KOp>(four[0]);
            inst.sub = static_cast<std::uint8_t>(four[1]);
            inst.flags = static_cast<std::uint8_t>(four[2]);
            inst.width = static_cast<std::uint32_t>(four[3]);
            if (!group(four)) {
                return false;
            }
            inst.d = static_cast<std::uint32_t>(four[0]);
            inst.x = static_cast<std::uint32_t>(four[1]);
            inst.y = static_cast<std::uint32_t>(four[2]);
            inst.z = static_cast<std::uint32_t>(four[3]);
            if (!group(four)) {
                return false;
            }
            inst.offset = static_cast<std::uint32_t>(four[0]);
            inst.aux = static_cast<std::uint32_t>(four[1]);
            inst.imm_a = four[2];
            inst.imm_b = four[3];
        }
        return true;
    }
    bool raw(std::vector<std::uint8_t>& values)
    {
        std::uint64_t count { };
        if (!get(count) || count > bytes_.size() - at_) {
            return false;
        }
        values.assign(bytes_.data() + at_, bytes_.data() + at_ + count);
        at_ += static_cast<std::size_t>(count);
        return true;
    }
    /// A body's instructions, kept encoded (KInstCode): read past, their
    /// bytes kept.
    bool grouped(static_kernel_detail::KInstCode& code)
    {
        const auto begin = at_;
        std::uint64_t count { };
        // Each instruction takes at least three bytes.
        if (!get(count) || count > (bytes_.size() - at_) / 3U) {
            return false;
        }
        std::array<std::uint64_t, 4U> four { };
        std::bitset<256> operations;
        for (std::uint64_t inst = 0U; inst < count * 3U; ++inst) {
            if (!group(four)) {
                return false;
            }
            // The first group of an instruction leads with its operation.
            if (inst % 3U == 0U) {
                if (four[0] >= operations.size()) {
                    return false;
                }
                operations.set(static_cast<std::size_t>(four[0]));
            }
        }
        code.hold_encoded(std::string { bytes_.substr(begin, at_ - begin) },
            static_cast<std::size_t>(count), operations);
        return true;
    }
    bool body(static_kernel_detail::CompiledBody& body)
    {
        std::uint64_t form { };
        if (!grouped(body.code) || !get(form) || form > 2U) {
            return false;
        }
        if (form != 0U) {
            std::uint64_t registers { };
            if (!get(registers) || registers >= (std::uint64_t { 1 } << 32U)) {
                return false;
            }
            if (form == 2U) {
                body.template_register_count = static_cast<std::uint32_t>(registers);
            } else {
                body.registers.assign(static_cast<std::size_t>(registers), { });
            }
        } else if (!grouped(body.registers)) {
            return false;
        }
        return grouped(body.register_widths)
            && list(body.indices, [&](DynamicIndex& index) {
                   return get(index.index) && get_signed(index.left)
                       && get_signed(index.right) && get(index.base_offset)
                       && get(index.strict);
               })
            && list(body.parts, [&](DynamicPartIndex& part) {
                   return get_signed(part.left) && get_signed(part.right)
                       && get(part.base) && get(part.base_offset) && get(part.width)
                       && get(part.increasing) && get(part.source_descending);
               })
            && list(body.concat, [&](ConcatOperand& operand) {
                   return get(operand.reg) && get(operand.width)
                       && get(operand.unknown);
               })
            && grouped(body.containers) && get(body.entry)
            && list(body.wide_registers, [&](PackedLogic4& value) { return packed(value); })
            && grouped(body.wide_base) && grouped(body.wide_constants)
            && grouped(body.string_operands) && text(body.string_bytes)
            && grouped(body.coverage_counters)
            && grouped(body.string_formats)
            && grouped(body.predicate_words)
            && grouped(body.return_targets) && grouped(body.live_at_entry)
            && get(body.shadow_base) && get(body.weak) && raw(body.tracked)
            && raw(body.u_mode) && raw(body.statement_starts)
            && raw(body.bound_fields) && get(body.bound_slot_count)
            && grouped(body.variable_stores)
            && grouped(body.container_publishes)
            && grouped(body.u_operand_begin)
            && grouped(body.u_operands) && get(body.call_stack_base)
            && grouped(body.resume_entries)
            && list(body.elided_loads, [&](std::pair<std::uint32_t, std::uint32_t>& load) {
                   return get(load.first) && get(load.second);
               })
            && list(body.alias_slots, [&](CompiledBody::AliasSlot& alias) {
                   return get(alias.first) && get(alias.pairs) && get(alias.slot)
                       && get(alias.inout);
               })
            && get(body.frame_stack_base)
            && list(body.frame_saves, [&](CompiledBody::FrameSave& save) {
                   return get(save.identity) && get(save.item_begin)
                       && get(save.item_end) && get(save.pairs)
                       && get(save.register_begin) && get(save.register_end)
                       && get(save.pc) && get(save.wide_begin) && get(save.wide_end);
               })
            && grouped(body.frame_wide)
            && list(body.frame_items, [&](CompiledBody::FrameItem& item) {
                   return get(item.index) && get(item.count) && get(item.offset);
               })
            && grouped(body.frame_registers)
            && list(body.sva_plans, [&](SvaNativePlan& plan) {
                   return list(plan.sequences, [&](SvaNativeSequence& sequence) {
                              return list(sequence.code, [&](SvaNativeStep& step) {
                                         return get(step.op) && get(step.a)
                                             && get(step.b) && get(step.c)
                                             && get_signed(step.lo)
                                             && get_signed(step.hi)
                                             && get(step.line) && get(step.column)
                                             && get_narrow(step.lo_slot)
                                             && get_narrow(step.hi_slot);
                                     })
                                  && get(sequence.counters)
                                  && get(sequence.locals_base)
                                  && get(sequence.state_base);
                          })
                       && list(plan.properties, [&](SvaNativeProperty& property) {
                              return get(property.kind) && get(property.overlapped)
                                  && get(property.synchronous)
                                  && get(property.strong)
                                  && get(property.clock)
                                  && get(property.sequence)
                                  && get_narrow(property.child)
                                  && list(property.children,
                                      [&](std::int32_t& child) {
                                          return get_narrow(child);
                                      })
                                  && get(property.guard)
                                  && get_signed(property.lo)
                                  && get_narrow(property.lo_slot)
                                  && get_signed(property.hi)
                                  && get_narrow(property.hi_slot)
                                  && get(property.line) && get(property.column)
                                  && get(property.guard_expression)
                                  && grouped(property.initializers)
                                  && grouped(property.instances);
                          })
                       && get(plan.root) && get(plan.every_match)
                       && grouped(plan.clock_guards)
                       && list(plan.guard_positions,
                           [&](std::pair<std::uint32_t, std::uint32_t>& position) {
                               return get(position.first) && get(position.second);
                           })
                       && grouped(plan.local_offset) && grouped(plan.local_size)
                       && grouped(plan.local_width) && get(plan.locals_words)
                       && grouped(plan.expression_target)
                       && list(plan.local_sets,
                           [&](std::vector<std::uint32_t>& set) { return grouped(set); })
                       && get(plan.memo_stride);
               });
    }
    bool packed(PackedLogic4& value)
    {
        bool logic9 { };
        std::uint64_t width { };
        if (!get(logic9) || !get(width)) {
            return false;
        }
        if (width == 0U) {
            value = logic9 ? PackedLogic4::from_logic9_msb_string({ })
                           : PackedLogic4::from_msb_string({ });
            return true;
        }
        const std::uint64_t planes = logic9 ? 4U : 2U;
        const std::uint64_t remaining = bytes_.size() - at_;
        // Check the bytes exist before any width-sized allocation.
        if (width > remaining * 8U) {
            return false;
        }
        const std::uint64_t words = (width + 63U) / 64U;
        if (words > remaining / 8U / planes) {
            return false;
        }
        std::vector<std::uint64_t> storage(
            static_cast<std::size_t>(words * planes));
        std::memcpy(storage.data(), bytes_.data() + at_,
            storage.size() * sizeof(std::uint64_t));
        at_ += storage.size() * sizeof(std::uint64_t);
        const auto plane = [&](const std::uint64_t index) {
            return std::span<const std::uint64_t> {
                storage.data() + index * words,
                static_cast<std::size_t>(words) };
        };
        value = logic9
            ? PackedLogic4::from_logic9_word_planes(
                static_cast<std::size_t>(width), plane(0U),
                plane(1U), plane(2U), plane(3U))
            : PackedLogic4::from_word_planes(
                static_cast<std::size_t>(width), plane(0U),
                plane(1U));
        return true;
    }
    bool text(std::string& value)
    {
        std::uint64_t size { };
        if (!get(size) || size > bytes_.size() - at_) {
            return false;
        }
        value.assign(bytes_.data() + at_, static_cast<std::size_t>(size));
        at_ += static_cast<std::size_t>(size);
        return true;
    }
    [[nodiscard]] std::size_t remaining() const noexcept
    {
        return bytes_.size() - at_;
    }
    [[nodiscard]] bool done() const noexcept { return at_ == bytes_.size(); }

private:
    std::string_view bytes_;
    std::size_t at_ { };
};

} // namespace fsim::runtime::simir::static_kernel_compiled_detail
