// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/simir_region_graph.hpp"
#include "fsim/runtime/simir_shared_body_scan.hpp"
#include "fsim/support/parallel_for.hpp"
#include "simir_region_graph_bindings.hpp"
#include "simir_region_graph_driver_class.hpp"
#include "simir_region_graph_program_access.hpp"

#include <unordered_map>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <typeinfo>
#include <type_traits>
#include <utility>

namespace fsim::runtime::simir {
namespace {

void require_signal(SignalId signal, std::size_t count)
{
    if (signal >= count) {
        throw std::invalid_argument("RegionGraph references a missing signal");
    }
}

RegionUpdateKind update_kind(SignalUpdateDomain domain)
{
    switch (domain) {
    case SignalUpdateDomain::generic:
        return RegionUpdateKind::generic;
    case SignalUpdateDomain::systemverilog_active:
        return RegionUpdateKind::systemverilog_active;
    case SignalUpdateDomain::systemverilog_nba:
        return RegionUpdateKind::systemverilog_nba;
    }
    return RegionUpdateKind::mixed_or_unknown;
}

bool plain_register_operation(const Operation& operation)
{
    return visit_operation([](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, DebugPoint>
            || std::is_same_v<T, LoadConstant>
            || std::is_same_v<T, CopyRegister>
            || std::is_same_v<T, ConvertToTwoState>
            || std::is_same_v<T, Shift>
            || std::is_same_v<T, Extract>
            || std::is_same_v<T, Concatenate>
            || std::is_same_v<T, ConditionalSelect>
            || std::is_same_v<T, UnaryNot>) {
            return true;
        } else if constexpr (std::is_same_v<T, Binary>) {
            return value.operation == BinaryOperator::bit_and
                || value.operation == BinaryOperator::bit_or
                || value.operation == BinaryOperator::bit_xor
                || value.operation == BinaryOperator::add_unsigned;
        } else if constexpr (std::is_same_v<T, Reduction>) {
            return value.operation == ReductionOperator::bit_and
                || value.operation == ReductionOperator::bit_or
                || value.operation == ReductionOperator::bit_xor;
        }
        return false;
    }, operation);
}

enum class ReadRegisterDefinitionKind : std::uint8_t {
    read_signal,
    copy_register,
    other,
};

enum class ReadRegisterUseKind : std::uint8_t {
    extract,
    copy_register,
    other,
};

struct ReadRegisterDefinition {
    std::size_t instruction { };
    ReadRegisterDefinitionKind kind { ReadRegisterDefinitionKind::other };
};

struct ReadRegisterUse {
    std::size_t instruction { };
    RegisterId destination { };
    ReadRegisterUseKind kind { ReadRegisterUseKind::other };
    std::uint32_t offset { };
    std::uint32_t width { };
};

struct StaticReadRange {
    std::uint32_t offset { };
    std::uint32_t width { };
};

struct ReadRegisterFlow {
    std::map<RegisterId, std::vector<ReadRegisterDefinition>> definitions;
    std::map<RegisterId, std::vector<ReadRegisterUse>> uses;
    std::map<std::size_t, ReadSignal> reads;
    bool complete { true };
};

ReadRegisterFlow build_read_register_flow(const OperationList& operations)
{
    ReadRegisterFlow flow;
    for (std::size_t instruction = 0U;
         instruction < operations.size(); ++instruction) {
        const auto& operation = operations.at(instruction);
        const auto define = [&](const RegisterId destination,
                                const ReadRegisterDefinitionKind kind
                                    = ReadRegisterDefinitionKind::other) {
            flow.definitions[destination].push_back({ instruction, kind });
        };
        const auto use = [&](const RegisterId source,
                             const ReadRegisterUseKind kind
                                 = ReadRegisterUseKind::other,
                             const RegisterId destination = 0U,
                             const std::uint32_t offset = 0U,
                             const std::uint32_t width = 0U) {
            flow.uses[source].push_back(
                { instruction, destination, kind, offset, width });
        };
        const auto note_register_effects = [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, ReadSignal>) {
                flow.reads.emplace(instruction, value);
                define(value.destination,
                    ReadRegisterDefinitionKind::read_signal);
            } else if constexpr (std::is_same_v<T, LoadConstant>) {
                define(value.destination);
            } else if constexpr (std::is_same_v<T, CopyRegister>) {
                define(value.destination,
                    ReadRegisterDefinitionKind::copy_register);
                use(value.source, ReadRegisterUseKind::copy_register,
                    value.destination);
            } else if constexpr (std::is_same_v<T, Extract>) {
                define(value.destination);
                use(value.source, ReadRegisterUseKind::extract,
                    value.destination, value.offset, value.width);
            } else if constexpr (std::is_same_v<T, DynamicExtract>) {
                define(value.destination);
                use(value.source);
                use(value.selection.index);
            } else if constexpr (std::is_same_v<T, DynamicPartSelect>) {
                define(value.destination);
                use(value.source);
                use(value.base);
            } else if constexpr (std::is_same_v<T, Concatenate>) {
                define(value.destination);
                for (const auto source : value.operands) {
                    use(source);
                }
            } else if constexpr (std::is_same_v<T, UnaryNot>
                || std::is_same_v<T, LogicalNot>
                || std::is_same_v<T, ConvertToTwoState>
                || std::is_same_v<T, Reduction>
                || std::is_same_v<T, CountOnes>
                || std::is_same_v<T, CountBits>
                || std::is_same_v<T, IntegerUnary>) {
                define(value.destination);
                use(value.source);
            } else if constexpr (std::is_same_v<T, IntegerCheck>) {
                use(value.source);
            } else if constexpr (std::is_same_v<T, Assert>) {
                use(value.condition);
            } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                // The copies name every caller register the program reads
                // or writes but those a window denotes.
                if (!value.windows.empty()) {
                    flow.complete = false;
                }
                for (const auto& copy : value.copies) {
                    if (copy.kind != SubprogramRegisterKind::packed) {
                        continue;
                    }
                    if (copy.out) {
                        define(copy.caller);
                    } else {
                        use(copy.caller);
                    }
                }
            } else if constexpr (std::is_same_v<T, Shift>) {
                define(value.destination);
                use(value.value);
                use(value.amount);
            } else if constexpr (std::is_same_v<T, Binary>
                || std::is_same_v<T, LogicalBinary>
                || std::is_same_v<T, IntegerBinary>
                || std::is_same_v<T, SystemVerilogScalarBinary>) {
                define(value.destination);
                use(value.lhs);
                use(value.rhs);
            } else if constexpr (std::is_same_v<T, SystemVerilogMath>) {
                define(value.destination);
                use(value.first);
                use(value.second);
            } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                define(value.destination);
                use(value.condition);
                use(value.when_true);
                use(value.when_false);
            } else if constexpr (std::is_same_v<T, Insert>) {
                define(value.destination);
                use(value.target);
                use(value.source);
            } else if constexpr (std::is_same_v<T, DynamicInsert>) {
                define(value.destination);
                use(value.target);
                use(value.source);
                use(value.selection.index);
            } else if constexpr (std::is_same_v<T, DynamicPartInsert>) {
                define(value.destination);
                use(value.target);
                use(value.source);
                use(value.selection.base);
            } else if constexpr (std::is_same_v<T, WriteBlocking>
                || std::is_same_v<T, WriteUpdate>
                || std::is_same_v<T, WriteAfter>
                || std::is_same_v<T, WriteInertial>
                || std::is_same_v<T, WriteProjected>) {
                use(value.source);
            } else if constexpr (std::is_same_v<T, WriteDelayed>) {
                use(value.source);
                for (const auto* wait : { &value.delay,
                         value.fall ? &*value.fall : nullptr,
                         value.turnoff ? &*value.turnoff : nullptr }) {
                    if (wait != nullptr && wait->source) {
                        use(*wait->source);
                    }
                }
            } else if constexpr (std::is_same_v<T, WriteBlockingSlice>
                || std::is_same_v<T, WriteUpdateSlice>
                || std::is_same_v<T, WriteAfterSlice>
                || std::is_same_v<T, WriteInertialSlice>
                || std::is_same_v<T, WriteNetDelay>
                || std::is_same_v<T, WriteProjectedSlice>) {
                use(value.source);
            } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
                || std::is_same_v<T, WriteUpdateDynamicSlice>
                || std::is_same_v<T, WriteAfterDynamicSlice>
                || std::is_same_v<T, WriteInertialDynamicSlice>
                || std::is_same_v<T, WriteProjectedDynamicSlice>) {
                use(value.source);
                use(value.selection.index);
            } else if constexpr (std::is_same_v<T,
                                 WriteBlockingDynamicPartSlice>
                || std::is_same_v<T, WriteUpdateDynamicPartSlice>
                || std::is_same_v<T, WriteAfterDynamicPartSlice>
                || std::is_same_v<T, WriteInertialDynamicPartSlice>) {
                use(value.source);
                use(value.selection.base);
            } else if constexpr (std::is_same_v<T, SignalEvent>
                || std::is_same_v<T, SignalLastValue>
                || std::is_same_v<T, SignalLastEvent>
                || std::is_same_v<T, SignalActive>
                || std::is_same_v<T, SignalLastActive>
                || std::is_same_v<T, SignalDriving>
                || std::is_same_v<T, SignalDrivingValue>
                || std::is_same_v<T, ReadSimulationTime>) {
                define(value.destination);
            } else if constexpr (std::is_same_v<T, Branch>) {
                use(value.condition);
            } else if constexpr (std::is_same_v<T, DebugPoint>
                || std::is_same_v<T, Jump>
                || std::is_same_v<T, WaitRegion>
                || std::is_same_v<T, WaitSensitivity>
                || std::is_same_v<T, WaitForever>
                || std::is_same_v<T, Yield>
                || std::is_same_v<T, Halt>
                || std::is_same_v<T, Pause>
                || std::is_same_v<T, Stop>) {
                // These operations carry no packed-register operands.
            } else if constexpr (std::is_same_v<T, WaitFor>
                || std::is_same_v<T, WaitOn>
                || std::is_same_v<T, WaitOrder>) {
                // These wait forms have optional or required register uses
                // and results. Until those fields are modeled, fail closed.
                flow.complete = false;
            } else {
                flow.complete = false;
            }
        };
        visit_operation(note_register_effects, operation);
    }
    return flow;
}

std::map<std::size_t, std::vector<StaticReadRange>>
infer_static_read_ranges(
    const ProcessProgramView& program,
    const std::span<const RegionSignalDescriptor> descriptors)
{
    const auto& operations = program.operations();
    std::map<std::size_t, std::vector<StaticReadRange>> ranges;
    const auto flow = build_read_register_flow(operations);
    if (!flow.complete) {
        return ranges;
    }

    const auto current_read = [](const ReadSignal& read) {
        return read.kind == SignalReadKind::current && read.ticks == 1U
            && !read.clock && !read.gate;
    };
    for (const auto& [instruction, read] : flow.reads) {
        if (!current_read(read)) {
            continue;
        }
        // Every definition of the register reads this signal: a process's
        // first run and its loop are two copies of one body that share
        // their registers. The ranges below are then those of every use of
        // either copy.
        const auto definition = flow.definitions.find(read.destination);
        if (definition == flow.definitions.end()
            || !std::ranges::all_of(definition->second,
                [&](const ReadRegisterDefinition& entry) {
                    if (entry.kind != ReadRegisterDefinitionKind::read_signal) {
                        return false;
                    }
                    const auto& other = flow.reads.at(entry.instruction);
                    return current_read(other)
                        && operations.signal(other.signal.id())
                            == operations.signal(read.signal.id());
                })) {
            continue;
        }

        const auto signal = operations.signal(read.signal.id());
        if (signal >= descriptors.size()) {
            continue;
        }
        std::vector<RegisterId> pending { read.destination };
        std::vector<RegisterId> visited;
        std::vector<StaticReadRange> candidate_ranges;
        bool exact = true;
        while (!pending.empty() && exact) {
            const auto source = pending.back();
            pending.pop_back();
            if (std::ranges::find(visited, source) != visited.end()) {
                continue;
            }
            visited.push_back(source);

            const auto uses = flow.uses.find(source);
            if (uses == flow.uses.end()) {
                continue;
            }
            for (const auto& use : uses->second) {
                if (use.kind == ReadRegisterUseKind::extract) {
                    const auto source_width = descriptors[signal].width;
                    if (use.width == 0U || use.offset >= source_width
                        || use.width > source_width - use.offset) {
                        exact = false;
                        break;
                    }
                    candidate_ranges.push_back({ use.offset, use.width });
                    continue;
                }
                if (use.kind != ReadRegisterUseKind::copy_register) {
                    exact = false;
                    break;
                }
                const auto destination
                    = flow.definitions.find(use.destination);
                // Every definition of the destination copies this register.
                if (destination == flow.definitions.end()
                    || !std::ranges::all_of(destination->second,
                        [&](const ReadRegisterDefinition& entry) {
                            return entry.kind
                                    == ReadRegisterDefinitionKind::copy_register
                                && std::ranges::any_of(uses->second,
                                    [&](const ReadRegisterUse& copy) {
                                        return copy.instruction
                                            == entry.instruction;
                                    });
                        })) {
                    exact = false;
                    break;
                }
                pending.push_back(use.destination);
            }
        }
        if (!exact || candidate_ranges.empty()) {
            continue;
        }
        const auto observed_register = [&](const auto& local) {
            return std::ranges::find(visited, local.register_id)
                != visited.end();
        };
        if (std::ranges::any_of(program.debug_locals(), observed_register)
            || std::ranges::any_of(program.call_results(),
                [&](const auto& local) {
                    return !is_system_call_value_slot(local)
                        && local.storage == DebugLocalStorage::packed
                        && observed_register(local);
                })) {
            continue;
        }
        ranges.emplace(instruction, std::move(candidate_ranges));
    }
    return ranges;
}

// Access completeness is independent from the smaller pure-execution subset.
// The default stays opaque so a newly added operation cannot silently become
// proof that the whole signal inventory is complete.
// An invocation of a shared subprogram program (gate BF P1) accesses what
// the program does (`invoke`).
// `resolve` gives the design signal or container object an operand denotes
// (a contextual program's slot through its invocation's binding, REPLAN R3
// and R4).
template<typename FindContainer, typename Observe, typename ObserveRead,
    typename RecordWrite, typename RecordContainerWrite, typename Invoke,
    typename Resolve>
bool visit_known_region_accesses(
    const Operation& operation,
    FindContainer&& find_container,
    Observe&& observe,
    ObserveRead&& observe_read,
    RecordWrite&& record_write,
    RecordContainerWrite&& record_container_write,
    Invoke&& invoke,
    Resolve&& resolve)
{
    return visit_operation([&](const auto& value) -> bool {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, InvokeSubprogram>) {
            return invoke(value);
        } else if constexpr (std::is_same_v<T, ReturnSubprogram>) {
            return true;
        } else if constexpr (std::is_same_v<T, ReadSignal>) {
            observe_read(value, resolve(value.signal), value.kind == SignalReadKind::current
                    ? RegionObservation::none
                    : RegionObservation::previous | RegionObservation::events);
            if (value.clock) {
                observe(resolve(*value.clock), RegionObservation::events);
            }
            if (value.gate) {
                observe(resolve(*value.gate), RegionObservation::current);
            }
            return true;
        } else if constexpr (std::is_same_v<T, SignalEvent>) {
            observe(resolve(value.signal), RegionObservation::events);
            return true;
        } else if constexpr (std::is_same_v<T, SignalLastValue>) {
            observe(resolve(value.signal), RegionObservation::previous);
            return true;
        } else if constexpr (std::is_same_v<T, SignalLastEvent>
            || std::is_same_v<T, SignalActive>
            || std::is_same_v<T, SignalLastActive>) {
            observe(resolve(value.signal), RegionObservation::events);
            return true;
        } else if constexpr (std::is_same_v<T, SignalDriving>
            || std::is_same_v<T, SignalDrivingValue>) {
            observe(resolve(value.signal), RegionObservation::drivers);
            return true;
        } else if constexpr (std::is_same_v<T, WriteBlocking>
            || std::is_same_v<T, WriteUpdate>
            || std::is_same_v<T, WriteAfter>
            || std::is_same_v<T, WriteInertial>
            || std::is_same_v<T, WriteDelayed>
            || std::is_same_v<T, WriteProjected>
            || std::is_same_v<T, WriteProjectedWaveform>
            || std::is_same_v<T, WriteBlockingSlice>
            || std::is_same_v<T, WriteUpdateSlice>
            || std::is_same_v<T, WriteAfterSlice>
            || std::is_same_v<T, WriteInertialSlice>
            || std::is_same_v<T, WriteNetDelay>
            || std::is_same_v<T, WriteProjectedSlice>
            || std::is_same_v<T, WriteProjectedWaveformSlice>
            || std::is_same_v<T, WriteBlockingDynamicSlice>
            || std::is_same_v<T, WriteUpdateDynamicSlice>
            || std::is_same_v<T, WriteAfterDynamicSlice>
            || std::is_same_v<T, WriteInertialDynamicSlice>
            || std::is_same_v<T, WriteInertialDynamicPartSlice>
            || std::is_same_v<T, WriteProjectedDynamicSlice>
            || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>
            || std::is_same_v<T, WriteBlockingDynamicPartSlice>
            || std::is_same_v<T, WriteUpdateDynamicPartSlice>
            || std::is_same_v<T, WriteAfterDynamicPartSlice>) {
            record_write(resolve(value.signal));
            return true;
        } else if constexpr (std::is_same_v<T, ForceSignalSlice>
            || std::is_same_v<T, ReleaseSignalSlice>) {
            observe(resolve(value.signal), RegionObservation::mutation);
            return true;
        } else if constexpr (std::is_same_v<T, WaitOn>) {
            // (A contextual program waits on the signals its invocation
            // binds, REPLAN R3.)
            for (const auto signal : value.signals) {
                observe(resolve(signal), RegionObservation::events);
            }
            return true;
        } else if constexpr (std::is_same_v<T, WaitPla>) {
            for (const auto signal : signal_ids(value.signals)) {
                observe(signal, RegionObservation::events);
            }
            // The selected personality memory is outside the signal graph.
            return false;
        } else if constexpr (std::is_same_v<T, WaitOrder>) {
            for (const auto signal : signal_ids(value.events)) {
                observe(signal, RegionObservation::events);
            }
            return true;
        } else if constexpr (std::is_same_v<T, EventAlias>) {
            observe(resolve(value.target),
                RegionObservation::events | RegionObservation::mutation);
            if (value.has_source) {
                observe(resolve(value.source), RegionObservation::events);
            }
            return true;
        } else if constexpr (std::is_same_v<T, EventTriggered>) {
            observe(resolve(value.event), RegionObservation::events);
            return true;
        } else if constexpr (std::is_same_v<T, EventArrayElement>) {
            // Any element the index may select: a trigger reads and writes
            // it, a wait and the triggered state follow its events.
            const bool trigger = value.operation == EventArrayOperation::trigger
                || value.operation == EventArrayOperation::trigger_nonblocking;
            for (const auto signal : signal_ids(value.elements)) {
                if (trigger) {
                    observe(signal, RegionObservation::current);
                    record_write(signal);
                } else if (value.operation == EventArrayOperation::object) {
                    // Any holder of the handle triggers the event.
                    observe(signal,
                        RegionObservation::events | RegionObservation::mutation);
                } else {
                    observe(signal, RegionObservation::events);
                }
            }
            return true;
        } else if constexpr (std::is_same_v<T, MonitorInstall>) {
            for (const auto& item : value.values) {
                if (item.kind == MonitorValueKind::signal) {
                    observe(resolve(item.signal), RegionObservation::current);
                }
            }
            return true;
        } else if constexpr (std::is_same_v<T, VitalTimingCheck>) {
            observe(resolve(value.test_signal), RegionObservation::events);
            observe((value.reference_signal ? resolve(*value.reference_signal) : resolve(value.test_signal)),
                RegionObservation::events);
            if (value.trigger_signal) {
                observe(resolve(*value.trigger_signal), RegionObservation::events);
                record_write(resolve(*value.trigger_signal));
            }
            return true;
        } else if constexpr (std::is_same_v<T, VitalDelay>) {
            record_write(resolve(value.output));
            for (const auto mirror : signal_ids(value.wire->mirrors)) {
                record_write(mirror);
            }
            for (const auto& wire_source : value.wire->wire_sources) {
                observe(resolve(wire_source.shadow), RegionObservation::events);
            }
            return true;
        } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
            const auto* descriptor = find_container(resolve(value.object));
            if (descriptor == nullptr) {
                return false;
            }
            for (const auto& binding : descriptor->bindings) {
                if (binding.readable) {
                    observe(binding.signal, RegionObservation::none);
                }
            }
            return descriptor->complete;
        } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
            const auto* descriptor = find_container(resolve(value.object));
            if (descriptor != nullptr) {
                for (const auto& binding : descriptor->bindings) {
                    if (binding.writable) {
                        record_container_write(binding);
                    }
                }
            }
            if (value.transaction_signal) {
                record_write(resolve(*value.transaction_signal));
            }
            return descriptor != nullptr && descriptor->complete;
        } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>
            || std::is_same_v<T, WriteContainerObjectString>) {
            const auto* descriptor = find_container(value.object);
            if (descriptor != nullptr) {
                for (const auto& binding : descriptor->bindings) {
                    if (binding.writable) {
                        record_container_write(binding);
                    }
                }
            }
            if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                if (value.transaction_signal) {
                    record_write(resolve(*value.transaction_signal));
                }
            }
            return descriptor != nullptr && descriptor->complete;
        } else if constexpr (std::is_same_v<T, LoadConstant>
            || std::is_same_v<T, CopyRegister>
            || std::is_same_v<T, ConvertToTwoState>
            || std::is_same_v<T, UnaryNot>
            || std::is_same_v<T, LogicalNot>
            || std::is_same_v<T, LogicalBinary>
            || std::is_same_v<T, Reduction>
            || std::is_same_v<T, CountOnes>
            || std::is_same_v<T, CountBits>
            || std::is_same_v<T, Shift>
            || std::is_same_v<T, Extract>
            || std::is_same_v<T, DynamicExtract>
            || std::is_same_v<T, DynamicPartSelect>
            || std::is_same_v<T, Concatenate>
            || std::is_same_v<T, Binary>
            || std::is_same_v<T, Insert>
            || std::is_same_v<T, DynamicInsert>
            || std::is_same_v<T, DynamicPartInsert>
            || std::is_same_v<T, IntegerUnary>
            || std::is_same_v<T, IntegerBinary>
            || std::is_same_v<T, IntegerCheck>
            || std::is_same_v<T, SystemVerilogScalarBinary>
            || std::is_same_v<T, SystemVerilogMath>
            || std::is_same_v<T, ConditionalSelect>
            || std::is_same_v<T, ReadSimulationTime>
            // Register-only: draws from the process's own generator state and
            // optional bound registers; it has no signal access.
            || std::is_same_v<T, RandomValue>
            // Code coverage counter bumps: host data, no signal access.
            || std::is_same_v<T, CodeCoverageHit>
            || std::is_same_v<T, CodeCoverageToggle>
            || std::is_same_v<T, DebugPoint>
            || std::is_same_v<T, Jump>
            || std::is_same_v<T, Branch>
            || std::is_same_v<T, WaitFor>
            || std::is_same_v<T, WaitRegion>
            || std::is_same_v<T, WaitSensitivity>
            || std::is_same_v<T, WaitForever>
            || std::is_same_v<T, Yield>
            || std::is_same_v<T, Halt>
            || std::is_same_v<T, Pause>
            || std::is_same_v<T, Stop>) {
            return true;
        } else if constexpr (std::is_same_v<T, ResizeContainer>
            || std::is_same_v<T, CopyContainerRegister>
            || std::is_same_v<T, ConditionalContainerSelect>
            || std::is_same_v<T, CompareContainers>
            || std::is_same_v<T, ContainerSize>
            || std::is_same_v<T, ContainerReduction>
            || std::is_same_v<T, OrderContainer>
            || std::is_same_v<T, LocateContainer>
            || std::is_same_v<T, ContainerRead>
            || std::is_same_v<T, ContainerWrite>
            || std::is_same_v<T, ContainerStringRead>
            || std::is_same_v<T, ContainerStringWrite>
            || std::is_same_v<T, FormatContainerPattern>
            || std::is_same_v<T, ContainerElementRead>
            || std::is_same_v<T, ContainerElementWrite>
            || std::is_same_v<T, ContainerBitstream>
            || std::is_same_v<T, VhdlShaped>
            || std::is_same_v<T, ContainerAggregateRead>
            || std::is_same_v<T, ContainerAggregateWrite>
            || std::is_same_v<T, CopyContainerAggregateElement>
            || std::is_same_v<T, DeleteContainer>
            || std::is_same_v<T, ContainerExists>
            || std::is_same_v<T, TraverseContainer>
            || std::is_same_v<T, PushContainer>
            || std::is_same_v<T, AppendContainer>
            || std::is_same_v<T, PopContainer>) {
            // These operations address only this process's container-register
            // file. Object-ID operations remain opaque because an object can
            // be bound to signals through ContainerSignalAlias.
            return true;
        } else if constexpr (std::is_same_v<T, LoadStringConstant>
            || std::is_same_v<T, CopyStringRegister>
            || std::is_same_v<T, ConcatenateStrings>
            || std::is_same_v<T, CompareStrings>
            || std::is_same_v<T, StringLength>
            || std::is_same_v<T, StringIndex>
            || std::is_same_v<T, StringReplaceByte>
            || std::is_same_v<T, StringMethod>
            || std::is_same_v<T, PlusArgSelect>) {
            // These operations use process-local registers, plus PlusArgSelect's
            // interpreter-owned command-line snapshot. Shared StringObjectId
            // access (ReadStringObject/WriteStringObject) is classified
            // separately below.
            return true;
        } else if constexpr (std::is_same_v<T, Call>
            || std::is_same_v<T, Return>
            || std::is_same_v<T, CallableFramePush>
            || std::is_same_v<T, CallableFramePop>) {
            // Both fixed-register and runtime-owned call stacks are local to
            // this process. The complete operation stream is scanned, so a
            // call's statically addressed body contributes its own accesses.
            return true;
        } else if constexpr (std::is_same_v<T, Fork>
            || std::is_same_v<T, ForkEnd>
            || std::is_same_v<T, WaitFork>
            || std::is_same_v<T, DisableFork>
            || std::is_same_v<T, DisableBlock>) {
            // These operations change only the dynamic process/control graph.
            // Child instruction streams are cloned from this same immutable
            // program, whose fixed signal accesses are inventoried separately.
            // Fork-written signal ownership is marked uncertain by the graph
            // builder after its writer list has been assembled.
            return true;
        } else if constexpr (std::is_same_v<T, ReadStringObject>
            || std::is_same_v<T, WriteStringObject>) {
            // A StringObjectId names interpreter-owned text storage
            // (Interpreter::Impl::string_object_storage). It is either the
            // object's own text or, for a string port bound to a fixed
            // string-array element, that element of the aliased container's
            // string_elements. A string-element container can never be bound
            // to a signal: container_signal_bridge_width() has no width for
            // ContainerElementKind::String, and the direct, element and
            // aggregate alias registrations all require a bridge width or a
            // Packed/Scalar element kind (Interpreter::add_container_*_alias).
            // The access therefore reaches no design signal. The nonblocking
            // form only schedules a string store on the NBA queue.
            return true;
        } else if constexpr (std::is_same_v<T, VcdControl>) {
            // $dumpfile, $dumpvars and the other dump controls (IEEE
            // 1800-2023 21.7) name scopes, not signals: the dump observer
            // records signal changes through the host's trace hooks. A
            // design with dump controls keeps every signal observable
            // (the static kernel's observe_all; cone fusion refuses it).
            return true;
        } else if constexpr (std::is_same_v<T, LoadMemory>) {
            // $readmem/$writemem: the target is this process's container
            // register, the path a string register; the rest is the host
            // file system plus the warning/error report callback, which is
            // guarded like Report at its invocation boundary.
            return true;
        } else if constexpr (std::is_same_v<T, FileOpen>
            || std::is_same_v<T, FileClose>
            || std::is_same_v<T, FileWriteLiteral>
            || std::is_same_v<T, FileWriteFormatted>
            || std::is_same_v<T, FileWriteString>
            || std::is_same_v<T, FileEndOfFile>
            || std::is_same_v<T, FilePosition>
            || std::is_same_v<T, FileFlush>) {
            // Host file table and standard streams (simir_files.cpp
            // execute_file): operands and results are this process's
            // registers; no signal, string object or container object.
            return true;
        } else if constexpr (std::is_same_v<T, FileReadLine>) {
            // The only non-register destination is a packed signal, which
            // the reference evaluator writes through commit_driver.
            if (value.target_kind == FileTextTargetKind::packed_signal) {
                record_write(static_cast<SignalId>(value.target));
            }
            return true;
        } else if constexpr (std::is_same_v<T, FileErrorStatus>) {
            if (value.target_kind == FileTextTargetKind::packed_signal) {
                record_write(static_cast<SignalId>(value.target));
            }
            return true;
        } else if constexpr (std::is_same_v<T, FileScan>) {
            // Conversion targets are registers, string objects (no signal
            // access, see ReadStringObject) or packed signals written
            // through commit_driver. The source, format and success flag are
            // registers.
            for (const auto& conversion : value.conversions) {
                if (conversion.target.kind
                    == InputScanTargetKind::packed_signal) {
                    record_write(static_cast<SignalId>(conversion.target.id));
                }
            }
            return true;
        } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
            switch (value.target_kind) {
            case FileBinaryTargetKind::packed_signal:
                record_write(static_cast<SignalId>(value.target));
                return true;
            case FileBinaryTargetKind::container_object: {
                // read_container_object_value, then
                // write_container_object_value of the same object.
                const auto* descriptor = find_container(value.target);
                if (descriptor == nullptr) {
                    return false;
                }
                for (const auto& binding : descriptor->bindings) {
                    if (binding.readable) {
                        observe(binding.signal, RegionObservation::none);
                    }
                    if (binding.writable) {
                        record_container_write(binding);
                    }
                }
                return descriptor->complete;
            }
            case FileBinaryTargetKind::packed_register:
            case FileBinaryTargetKind::container_register:
                return true;
            }
            return false;
        } else if constexpr (std::is_same_v<T, ProcessSelf>
            || std::is_same_v<T, ProcessStatusQuery>
            || std::is_same_v<T, ProcessAwait>
            || std::is_same_v<T, ProcessKill>
            || std::is_same_v<T, ProcessSuspend>
            || std::is_same_v<T, ProcessResume>
            || std::is_same_v<T, ProcessGetRandState>
            || std::is_same_v<T, ProcessSetRandState>
            || std::is_same_v<T, ProcessSrandom>) {
            // Process handles (simir_fork.cpp handle_process_boundary):
            // register and string-register operands, and the execution or
            // random state of other processes. None reads or writes a
            // signal.
            return true;
        } else if constexpr (std::is_same_v<T, MailboxCreate>
            || std::is_same_v<T, MailboxPut>
            || std::is_same_v<T, MailboxGet>
            || std::is_same_v<T, MailboxNum>
            || std::is_same_v<T, SemaphoreCreate>
            || std::is_same_v<T, SemaphoreGet>
            || std::is_same_v<T, SemaphorePut>
            || std::is_same_v<T, DynamicEvent>) {
            // Mailboxes, semaphores and dynamic events
            // (simir_synchronization.cpp run_synchronization): register and
            // string-register operands, the host's object tables, and the
            // resumption of their waiters. None reads or writes a signal.
            return true;
        } else if constexpr (std::is_same_v<T, ClassAllocate>) {
            // An object whose lowered constructor the process runs itself
            // (a lowered constructor; the constructor's body follows as this
            // process's operations) is allocated with its property defaults
            // (Simulation::Impl::construct_class): the class heap, and the
            // host's $sv_class_heap_change, which no process writes. A
            // constructor the class services run reaches package-scope
            // signals and stays opaque.
            return value.construction == ClassConstruction::lowered_constructor;
        } else if constexpr (std::is_same_v<T, ClassPropertyWrite>
            || std::is_same_v<T, ClassStaticPropertyWrite>) {
            // The class heap or static store, and $sv_class_heap_change
            // (Simulation::Impl::notify_class_changes).
            return true;
        } else if constexpr (std::is_same_v<T, SvaOperation>) {
            // The concurrent-property monitor is interpreter state keyed by
            // (process, site) and fed by guard/start/disabled registers. The
            // sampled signal values reach those registers through the
            // ReadSignal operations that precede it, which are classified
            // individually (execute_sva in simir_sva.cpp).
            return true;
        } else if constexpr (std::is_same_v<T, TimeFormatControl>
            || std::is_same_v<T, RandomDistribution>
            // std::randomize (IEEE 1800-2023 18.12): register and container
            // register targets, and the process's random stream
            // (run_scope_randomize).
            || std::is_same_v<T, ScopeRandomize>
            // The stochastic analysis queues (IEEE 1800-2023 20.16):
            // registers and the interpreter's queue table.
            || std::is_same_v<T, StochasticQueueOperation>
            || std::is_same_v<T, VhdlAssertApi>
            // The PSL engine's state (gate BD2 F-K-V123): leaf and report
            // registers in, the std.env PSL results out (16.5.8).
            || std::is_same_v<T, VhdlPslApi>
            || std::is_same_v<T, VhdlPslSample>
            || std::is_same_v<T, VhdlReflectionApi>
            || std::is_same_v<T, VhdlEnvironmentTime>
            || std::is_same_v<T, VhdlEnvironmentTimeToString>
            || std::is_same_v<T, VhdlEnvironmentGetenv>
            || std::is_same_v<T, VhdlEnvironmentCallPath>
            || std::is_same_v<T, VhdlEnvironmentGetCallPath>
            || std::is_same_v<T, VhdlEnvironmentDirectory>
            || std::is_same_v<T, RuntimeStringFormat>) {
            // Register, string-register and container-register operands and
            // results, plus interpreter-global state ($timeformat profile,
            // VHDL assertion counters/formats, reflection mirror table) or
            // the host environment. None names a signal, string object or
            // container object (simir_execution_boundaries.cpp,
            // simir_random_distribution.cpp, simir_execution_part2.cpp).
            return true;
        } else if constexpr (std::is_same_v<T, SignalStrengthText>) {
            // Reads the signal's current value and the strength of every
            // driver (Interpreter::Impl::signal_strength_text).
            observe(resolve(value.signal),
                RegionObservation::current | RegionObservation::drivers);
            return true;
        } else if constexpr (std::is_same_v<T, ClassStaticMethodCall>) {
            // A static call runs a callee body (opaque).
            return false;
        } else if constexpr (std::is_same_v<T, ClassPropertyRead>
            || std::is_same_v<T, ClassStaticPropertyRead>
            || std::is_same_v<T, ClassPropertyContainerRead>) {
            // Reads of the class heap / static store only; no design signal
            // (application_simulation_impl_setup.cpp class_property_read_hook,
            // class_static_property_read_hook, class_property_container_hook
            // read branch). A virtual-interface member is lowered to explicit
            // ReadSignal operations over every candidate instance, so the
            // handle read here is a plain value. Mutations of the heap
            // (ClassAllocate, ClassPropertyWrite, ClassMethodCall, ...) and
            // static calls remain opaque: they run class bodies that reach
            // package-scope signals and toggle $sv_class_heap_change.
            return true;
        } else if constexpr (std::is_same_v<T, CoverageSample>
            || std::is_same_v<T, CoverageQuery>
            || std::is_same_v<T, CoverageOption>
            || std::is_same_v<T, CoverageControl>
            || std::is_same_v<T, CoverageAccess>
            || std::is_same_v<T, CoverageDatabaseControl>
            || std::is_same_v<T, SystemCommand>) {
            // The host's coverage database (sampled from register actuals)
            // and $system's shell: neither reads or writes a signal.
            return true;
        } else if constexpr (std::is_same_v<T, Assert>
            || std::is_same_v<T, Display>
            || std::is_same_v<T, HostRequest>
            || std::is_same_v<T, FormatDisplay>
            || std::is_same_v<T, StringDisplay>
            || std::is_same_v<T, TimeDisplay>
            || std::is_same_v<T, Report>
            || std::is_same_v<T, StringReport>) {
            // Operands are process-local registers, retained text, or time.
            // The arbitrary output/report callback is guarded at its runtime
            // invocation boundary, where every signal is materialized and
            // dependent certificates are invalidated. These operations stay
            // non-pure; they simply do not make signal-ID inventory opaque.
            return true;
        }
        return false;
    }, operation);
}

bool fork_control_access_is_known(const Fork& fork,
    const std::size_t instruction, const std::size_t operation_count)
{
    // A child's copy of the register frame (isolate_register_frame) leaves
    // its signal access as the shared frame's would be.
    if ((fork.join != ForkJoinKind::all
            && fork.join != ForkJoinKind::any
            && fork.join != ForkJoinKind::none)
        || instruction + 1U >= operation_count) {
        return false;
    }
    for (std::size_t branch_index = 0U;
         branch_index < fork.branches.size(); ++branch_index) {
        const auto branch = fork.branches[branch_index];
        const auto earlier_branches_end = fork.branches.begin()
            + static_cast<std::ptrdiff_t>(branch_index);
        if (branch >= operation_count || branch <= instruction + 1U
            || std::ranges::find(
                   fork.branches.begin(), earlier_branches_end, branch)
                != earlier_branches_end) {
            return false;
        }
    }
    return true;
}

std::string static_loop_failure(const ProcessProgramView& process)
{
    const auto& operations = process.operations();
    if (operations.size() < 3U) return "size_lt3";
    if (process.static_sensitivity().empty()) return "no_static_sensitivity";
    if (process.final() || process.observed() || process.reactive()
        || process.postponed()) return "final_observed_reactive_postponed";
    if (process.switch_source() || process.switch_target()
        || process.switch_control() || process.switch_bidirectional()
        || process.switch_resistive()) return "switch";
    if (process.string_register_count() != 0U) return "string_registers";
    if (process.container_register_count() != 0U) return "container_registers";
    if (!process.debug_locals().empty()
        || has_function_results(process.call_results())
        || !process.debug_string_locals().empty()
        || !process.debug_container_locals().empty()) return "debug_locals";
    if (!process.static_trigger_regions().empty()) return "static_trigger_regions";
    const auto count = operations.size();
    const auto tail = operations.expanded(count - 1U);
    const auto* jump = operation_get_if<Jump>(&tail);
    if (jump == nullptr || jump->target != 0U) return "no_tail_jump";
    if (!operation_holds<WaitSensitivity>(operations.expanded(count - 2U)))
        return "no_wait_sensitivity";
    return "ok";
}

bool static_loop(const ProcessProgramView& process)
{
    const auto& operations = process.operations();
    if (operations.size() < 3U
        || process.static_sensitivity().empty()
        || process.final() || process.observed() || process.reactive()
        || process.postponed() || process.switch_source()
        || process.switch_target() || process.switch_control()
        || process.switch_bidirectional() || process.switch_resistive()
        || process.string_register_count() != 0U
        || process.container_register_count() != 0U
        || !process.debug_locals().empty()
        || has_function_results(process.call_results())
        || !process.debug_string_locals().empty()
        || !process.debug_container_locals().empty()
        || !process.static_trigger_regions().empty()) {
        return false;
    }
    const auto count = operations.size();
    const auto tail = operations.expanded(count - 1U);
    const auto* jump = operation_get_if<Jump>(&tail);
    return jump != nullptr && jump->target == 0U
        && operation_holds<WaitSensitivity>(operations.expanded(count - 2U));
}

template<typename FindContainer>
bool ownership_matches_operations(const ProcessProgramView& process,
    std::span<const RegionSignalDescriptor> signals,
    FindContainer&& find_container,
    bool& operation_write_ranges_exact)
{
    const auto& operations = process.operations();
    const auto& driver_regions = process.driver_regions();
    bool exact_ranges = true;
    std::vector<std::uint32_t> widths(process.register_count(), 0U);
    std::vector<bool> branch_entries(operations.size(), false);
    for (std::size_t index = 0; index < operations.size(); ++index) {
        const auto& operation = operations.at(index);
        if (const auto* fork = operation_get_if<Fork>(&operation)) {
            for (const auto branch : fork->branches) {
                if (branch >= branch_entries.size()) {
                    return false;
                }
                branch_entries[branch] = true;
            }
        }
    }
    // The fixpoint below visits every operation once per pass: expand each
    // one that has instance fields once. A plain register operation names no
    // signal, container or debug scope, so it is its own expansion.
    std::vector<std::optional<Operation>> expansions(operations.size());
    const auto expanded_at = [&](const std::size_t index) -> const Operation& {
        const auto& stored = operations.at(index);
        if (plain_register_operation(stored)
            && !operation_holds<DebugPoint>(stored)) {
            return stored;
        }
        auto& expansion = expansions[index];
        if (!expansion) {
            expansion = operations.expanded(index);
        }
        return *expansion;
    };
    // Flow-insensitive mode (set below) proves one agreed width per register
    // for the whole program, so a suspension boundary forgets nothing; there
    // a reset would also keep the fixpoint from converging.
    bool flow_insensitive = false;
    const auto forget_widths = [&] {
        if (!flow_insensitive) {
            std::ranges::fill(widths, 0U);
        }
        return true;
    };
    const auto width_of = [&](RegisterId id) {
        return id < widths.size() ? widths[id] : 0U;
    };
    // In flow-insensitive mode a register's width is the single width every
    // definition agrees on; a conflicting definition makes it unknown.
    bool widths_changed = false;
    std::vector<std::uint8_t> width_conflicts;
    const auto assign_width = [&](RegisterId id, std::uint64_t width) {
        if (id >= widths.size() || width == 0U
            || width > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        const auto narrowed = static_cast<std::uint32_t>(width);
        if (flow_insensitive) {
            if (width_conflicts[id] != 0U) {
                return true;
            }
            if (widths[id] != 0U && widths[id] != narrowed) {
                width_conflicts[id] = 1U;
                widths[id] = 0U;
                widths_changed = true;
                return true;
            }
            if (widths[id] != narrowed) {
                widths[id] = narrowed;
                widths_changed = true;
            }
            return true;
        }
        widths[id] = narrowed;
        return true;
    };
    const auto covered = [&](SignalId signal, std::uint32_t offset,
                             std::uint32_t width, bool whole) {
        if (signal >= signals.size() || width == 0U
            || offset >= signals[signal].width
            || width > signals[signal].width - offset
            || (whole && width != signals[signal].width)) {
            return false;
        }
        return std::ranges::any_of(driver_regions, [&](const auto& owner) {
            return owner.signal == signal && (owner.whole
                || (owner.offset <= offset
                    && std::uint64_t { offset } + width
                        <= std::uint64_t { owner.offset } + owner.width));
        });
    };
    const auto exact_driver_range = [&](const SignalId signal,
                                        const std::uint32_t offset,
                                        const std::uint32_t width) {
        if (signal >= signals.size() || width == 0U) {
            return false;
        }
        std::size_t exact_regions { };
        for (const auto& owner : driver_regions) {
            if (owner.signal != signal) {
                continue;
            }
            const bool exact = owner.whole
                ? offset == 0U && width == signals[signal].width
                : owner.offset == offset && owner.width == width;
            exact_regions += exact;
        }
        return exact_regions == 1U;
    };
    const auto step = [&](const std::size_t index) -> bool {
        const auto& stored_operation = operations.at(index);
        if (operation_holds<DebugPoint>(stored_operation)) {
            // Source markers do not define or consume register widths.
            return true;
        }
        const auto& operation = expanded_at(index);
        return visit_operation([&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, LoadConstant>) {
                return assign_width(value.destination, value.value.width());
            } else if constexpr (std::is_same_v<T, ReadSignal>) {
                return value.signal.id() < signals.size()
                    && assign_width(value.destination, signals[value.signal.id()].width);
            } else if constexpr (std::is_same_v<T, CopyRegister>
                || std::is_same_v<T, UnaryNot>) {
                return assign_width(value.destination, width_of(value.source));
            } else if constexpr (std::is_same_v<T, Shift>) {
                const auto value_width = width_of(value.value);
                const auto amount_width = width_of(value.amount);
                const auto valid_operation
                    = value.operation == ShiftOperator::logical_left
                    || value.operation == ShiftOperator::logical_right
                    || value.operation == ShiftOperator::arithmetic_right
                    || value.operation == ShiftOperator::arithmetic_left
                    || value.operation == ShiftOperator::rotate_left
                    || value.operation == ShiftOperator::rotate_right;
                return valid_operation && value_width != 0U
                    && amount_width != 0U
                    && assign_width(value.destination, value_width);
            } else if constexpr (std::is_same_v<T, Binary>) {
                const auto left = width_of(value.lhs);
                const auto right = width_of(value.rhs);
                const bool comparison
                    = value.operation == BinaryOperator::equal
                    || value.operation == BinaryOperator::case_equal
                    || value.operation == BinaryOperator::casez_equal
                    || value.operation == BinaryOperator::casex_equal
                    || value.operation == BinaryOperator::wildcard_equal
                    || value.operation == BinaryOperator::not_equal
                    || value.operation == BinaryOperator::less_unsigned
                    || value.operation == BinaryOperator::less_equal_unsigned
                    || value.operation == BinaryOperator::greater_unsigned
                    || value.operation
                        == BinaryOperator::greater_equal_unsigned
                    || value.operation == BinaryOperator::less_signed
                    || value.operation == BinaryOperator::less_equal_signed
                    || value.operation == BinaryOperator::greater_signed
                    || value.operation == BinaryOperator::greater_equal_signed
                    || value.operation == BinaryOperator::vhdl_match_equal;
                return left != 0U && right != 0U
                    && assign_width(value.destination,
                        comparison ? 1U : std::max(left, right));
            } else if constexpr (std::is_same_v<T, LogicalNot>) {
                return width_of(value.source) != 0U
                    && assign_width(value.destination, 1U);
            } else if constexpr (std::is_same_v<T, LogicalBinary>) {
                return width_of(value.lhs) != 0U && width_of(value.rhs) != 0U
                    && assign_width(value.destination, 1U);
            } else if constexpr (std::is_same_v<T, ConvertToTwoState>) {
                return assign_width(value.destination, width_of(value.source));
            } else if constexpr (std::is_same_v<T, Insert>) {
                const auto target = width_of(value.target);
                const auto source = width_of(value.source);
                return target != 0U && source != 0U
                    && value.offset < target && source <= target - value.offset
                    && assign_width(value.destination, target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                return width_of(value.condition) == 1U;
            } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                const auto when_true = width_of(value.when_true);
                const auto when_false = width_of(value.when_false);
                const auto destination = width_of(value.destination);
                return width_of(value.condition) == 1U
                    && when_true != 0U && when_true == when_false
                    && (destination == 0U || destination == when_true)
                    && assign_width(value.destination, when_true);
            } else if constexpr (std::is_same_v<T, Reduction>) {
                return width_of(value.source) != 0U
                    && assign_width(value.destination, 1U);
            } else if constexpr (std::is_same_v<T, Extract>) {
                const auto source = width_of(value.source);
                return value.offset < source && value.width <= source - value.offset
                    && assign_width(value.destination, value.width);
            } else if constexpr (std::is_same_v<T, Concatenate>) {
                std::uint64_t total { };
                for (const auto operand : value.operands) {
                    const auto width = width_of(operand);
                    if (width == 0U) {
                        return false;
                    }
                    total += width;
                }
                return total == value.width
                    && assign_width(value.destination, total);
            } else if constexpr (std::is_same_v<T, WriteBlocking>) {
                const auto valid_write = process.scheduling_domain()
                        == ProcessSchedulingDomain::systemverilog
                    && covered(value.signal.id(), 0U, width_of(value.source), true);
                if (valid_write && !exact_driver_range(value.signal.id(), 0U,
                        width_of(value.source))) {
                    exact_ranges = false;
                }
                return valid_write;
            } else if constexpr (std::is_same_v<T, WriteUpdate>
                || std::is_same_v<T, WriteProjected>) {
                const auto width = width_of(value.source);
                const auto valid_write
                    = covered(value.signal.id(), 0U, width, true);
                if (valid_write
                    && !exact_driver_range(value.signal.id(), 0U, width)) {
                    exact_ranges = false;
                }
                return valid_write;
            } else if constexpr (std::is_same_v<T, WriteUpdateSlice>
                || std::is_same_v<T, WriteProjectedSlice>) {
                const auto width = width_of(value.source);
                const auto valid_write = covered(value.signal.id(), value.offset,
                    width, false);
                if (valid_write && !exact_driver_range(value.signal.id(),
                        value.offset, width)) {
                    exact_ranges = false;
                }
                return valid_write;
            } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
                // (A contextual program's slot names no one object here.)
                const auto object = direct_object(value.object);
                const auto* container = object ? find_container(*object) : nullptr;
                return container != nullptr && container->complete;
            } else if constexpr (std::is_same_v<T, WriteContainerObject>
                || std::is_same_v<T, WriteContainerObjectElement>
                || std::is_same_v<T, WriteContainerObjectString>) {
                exact_ranges = false;
                // (A contextual program's slot names no one object here.)
                const auto object = direct_object(value.object);
                const auto* container = object ? find_container(*object) : nullptr;
                if (container == nullptr || !container->complete) {
                    return false;
                }
                for (const auto& binding : container->bindings) {
                    if (binding.writable
                        && !binding.indirect_write
                        && !covered(binding.signal, 0U,
                            signals[binding.signal].width, true)) {
                        return false;
                    }
                }
                if constexpr (!std::is_same_v<T, WriteContainerObjectString>) {
                    if (value.transaction_signal
                        && !std::ranges::any_of(driver_regions,
                            [&](const auto& writer) {
                                return writer.signal
                                    == value.transaction_signal->id();
                            })) {
                        return false;
                    }
                }
                return true;
            } else if constexpr (std::is_same_v<T, WaitSensitivity>) {
                return static_loop(process) && index + 2U == operations.size();
            } else if constexpr (std::is_same_v<T, Jump>) {
                return (static_loop(process) && index + 1U == operations.size()
                           && value.target == 0U)
                    || (value.target > index
                        && value.target < operations.size());
            } else if constexpr (std::is_same_v<T, Fork>
                || std::is_same_v<T, ForkEnd>
                || std::is_same_v<T, WaitFork>
                || std::is_same_v<T, DisableFork>
                || std::is_same_v<T, DisableBlock>
                || std::is_same_v<T, WaitFor>
                || std::is_same_v<T, Halt>) {
                // Forks share lexical registers. Prove writes only from
                // definitions in the same uninterrupted straight-line block;
                // never carry a width across a branch or suspension boundary.
                // This proves ownership, not eligibility for pure execution.
                return forget_widths();
            } else {
                return std::is_same_v<T, DebugPoint>;
            }
        }, operation);
    };
    const bool has_fork = std::ranges::any_of(branch_entries,
        [](const bool entry) { return entry; });
    const auto final_loop_jump = [&](const std::size_t index) {
        if (index + 1U != operations.size()) {
            return false;
        }
        const auto& tail = expanded_at(index);
        const auto* jump = operation_get_if<Jump>(&tail);
        return jump != nullptr && jump->target == 0U && static_loop(process);
    };
    bool has_control_flow = false;
    for (std::size_t index = 0; index < operations.size(); ++index) {
        const auto& stored = operations.at(index);
        if (operation_holds<Branch>(stored)
            || (operation_holds<Jump>(stored) && !final_loop_jump(index))) {
            has_control_flow = true;
            break;
        }
    }
    if (has_fork || !has_control_flow) {
        for (std::size_t index = 0; index < operations.size(); ++index) {
            if (branch_entries[index]) {
                forget_widths();
            }
            if (!step(index)) {
                return false;
            }
        }
        operation_write_ranges_exact = exact_ranges;
        return true;
    }
    // Forward branches without forks: widths are flow-insensitive. Iterate
    // definitions to a fixpoint, then validate every instruction against the
    // agreed widths. Each pass is linear in the program length.
    for (std::size_t index = 0; index < operations.size(); ++index) {
        const auto& operation = expanded_at(index);
        if (const auto* jump = operation_get_if<Jump>(&operation)) {
            if (!final_loop_jump(index)
                && (jump->target <= index
                    || jump->target >= operations.size())) {
                return false;
            }
        } else if (const auto* branch = operation_get_if<Branch>(&operation)) {
            if (branch->when_true <= index || branch->when_false <= index
                || branch->when_true >= operations.size()
                || branch->when_false >= operations.size()) {
                return false;
            }
        }
    }
    flow_insensitive = true;
    width_conflicts.assign(widths.size(), 0U);
    std::ranges::fill(widths, 0U);
    for (std::size_t pass = 0U; pass <= widths.size(); ++pass) {
        widths_changed = false;
        for (std::size_t index = 0; index < operations.size(); ++index) {
            (void)step(index);
        }
        if (!widths_changed) {
            break;
        }
    }
    exact_ranges = true;
    for (std::size_t index = 0; index < operations.size(); ++index) {
        if (!step(index)) {
            return false;
        }
    }
    operation_write_ranges_exact = exact_ranges;
    return true;
}

void canonicalize_accesses(std::vector<RegionAccess>& accesses)
{
    // Here the normalizer's grouping identity denotes a process, not a signal.
    // Its interval semantics are identical for both halves of the graph.
    std::vector<Sensitivity> intervals;
    intervals.reserve(accesses.size());
    for (const auto& access : accesses) {
        intervals.push_back({ access.process, access.edge, access.offset, access.width });
    }
    normalize_sensitivities(intervals);
    accesses.clear();
    for (const auto& interval : intervals) {
        accesses.push_back({ interval.signal, interval.offset, interval.width, interval.edge });
    }
}

void classify_drivers(RegionSignalNode& signal)
{
    signal.drivers = detail::classify_region_driver_class(signal,
        detail::RegionDriverClassificationMode::runtime_capabilities);
}

} // namespace

namespace detail {

RegionDriverClass classify_region_driver_class(
    const RegionSignalNode& signal,
    const RegionDriverClassificationMode mode)
{
    if (signal.writers_unknown || signal.dynamic_fork_writers) {
        return RegionDriverClass::unknown;
    }
    if (mode == RegionDriverClassificationMode::persisted_structure
        && !signal.descriptor.external_driver) {
        // RegionGraph has already computed this exact class in runtime mode;
        // reuse it unless the dynamic external-driver capability overrides it.
        return signal.drivers;
    }
    if (signal.descriptor.implicit_driver
        || (mode == RegionDriverClassificationMode::runtime_capabilities
            && signal.descriptor.external_driver)) {
        return RegionDriverClass::resolved;
    }
    if (signal.writers.empty()) {
        return RegionDriverClass::undriven;
    }
    if (signal.writers.size() == 1U) {
        const auto& writer = signal.writers.front();
        return writer.width == 0U
                || (writer.offset == 0U
                    && writer.width == signal.descriptor.width)
            ? RegionDriverClass::single_whole
            : RegionDriverClass::single_partial;
    }
    auto by_offset = signal.writers;
    std::ranges::sort(by_offset, {}, &RegionAccess::offset);
    std::uint64_t previous_end { };
    for (const auto& writer : by_offset) {
        if (writer.width == 0U || writer.offset < previous_end) {
            return RegionDriverClass::resolved;
        }
        previous_end = std::uint64_t { writer.offset } + writer.width;
    }
    return RegionDriverClass::disjoint_partial;
}

} // namespace detail

bool RegionSignalAliasFamilyDescriptor::project_range(
    const std::uint32_t offset,
    const std::uint32_t requested_width,
    std::vector<RegionSignalAliasRange>& ranges) const
{
    ranges.clear();
    if (!complete || width == 0U || leaves.empty() || offset >= width) {
        return false;
    }
    const auto range_width = requested_width == 0U
        ? width - offset
        : requested_width;
    if (range_width == 0U || range_width > width - offset) {
        return false;
    }
    const auto range_end = offset + range_width;
    std::uint64_t covered_width { };
    for (const auto& leaf : leaves) {
        if (leaf.width == 0U || leaf.offset >= width
            || leaf.width > width - leaf.offset) {
            return false;
        }
        const auto leaf_end = leaf.offset + leaf.width;
        const auto begin = std::max(offset, leaf.offset);
        const auto end = std::min(range_end, leaf_end);
        if (begin >= end) {
            continue;
        }
        ranges.push_back({ leaf.signal,
            static_cast<std::uint32_t>(begin - leaf.offset),
            static_cast<std::uint32_t>(end - begin) });
        covered_width += end - begin;
    }
    return covered_width == range_width;
}

RegionGraph RegionGraph::build(std::span<const Process* const> programs,
    std::span<const RegionSignalDescriptor> descriptors,
    const std::span<const RegionContainerDescriptor> container_descriptors,
    const std::span<const std::uint8_t> process_access_complete,
    const std::span<const RegionSignalAliasFamilyDescriptor>
        signal_alias_families)
{
    if (!process_access_complete.empty()
        && process_access_complete.size() != programs.size()) {
        throw std::invalid_argument(
            "RegionGraph executor-access inventory has the wrong size");
    }
    std::vector<ProcessProgramView> process_views;
    process_views.reserve(programs.size());
    for (const auto* program : programs) {
        if (program == nullptr) {
            process_views.emplace_back();
        } else {
            process_views.emplace_back(*program);
        }
    }
    return region_graph_detail::RegionGraphProgramBuilder::build(
        process_views, descriptors,
        container_descriptors, process_access_complete,
        signal_alias_families);
}

RegionGraph region_graph_detail::RegionGraphProgramBuilder::build(
    std::span<const ProcessProgramView> programs,
    std::span<const RegionSignalDescriptor> descriptors,
    const std::span<const RegionContainerDescriptor> container_descriptors,
    const std::span<const std::uint8_t> process_access_complete,
    const std::span<const RegionSignalAliasFamilyDescriptor>
        signal_alias_families,
    const std::span<const Process> subprograms)
{
    if (!process_access_complete.empty()
        && process_access_complete.size() != programs.size()) {
        throw std::invalid_argument(
            "RegionGraph executor-access inventory has the wrong size");
    }
    RegionGraph graph;
    graph.signals_.resize(descriptors.size());
    graph.processes_.resize(programs.size());
    constexpr auto no_alias_family = std::numeric_limits<std::size_t>::max();
    graph.signal_alias_family_by_signal_.assign(
        descriptors.size(), no_alias_family);
    graph.signal_alias_is_proxy_.assign(descriptors.size(), 0U);
    graph.signal_alias_families_.assign(signal_alias_families.begin(),
        signal_alias_families.end());
    std::set<ContainerObjectId> unique_alias_objects;
    for (std::size_t family_index = 0U;
         family_index < graph.signal_alias_families_.size();
         ++family_index) {
        const auto& family = graph.signal_alias_families_[family_index];
        if (!family.complete || !family.proxy_readable
            || family.width == 0U || family.leaves.empty()) {
            throw std::invalid_argument(
                "RegionGraph alias family is incomplete");
        }
        if (!unique_alias_objects.insert(family.object).second) {
            throw std::invalid_argument(
                "RegionGraph alias objects are duplicated");
        }
        require_signal(family.proxy, descriptors.size());
        if (descriptors[family.proxy].width != family.width
            || descriptors[family.proxy].value_kind != ValueKind::logic4
            || graph.signal_alias_family_by_signal_[family.proxy]
                != no_alias_family) {
            throw std::invalid_argument(
                "RegionGraph alias proxy identity or shape is invalid");
        }
        graph.signal_alias_family_by_signal_[family.proxy] = family_index;
        graph.signal_alias_is_proxy_[family.proxy] = 1U;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> intervals;
        intervals.reserve(family.leaves.size());
        std::set<SignalId> unique_leaves;
        for (std::size_t ordinal = 0U; ordinal < family.leaves.size(); ++ordinal) {
            const auto& leaf = family.leaves[ordinal];
            require_signal(leaf.signal, descriptors.size());
            if (leaf.signal == family.proxy || leaf.width == 0U
                || leaf.ordinal != ordinal
                || descriptors[leaf.signal].width != leaf.width
                || descriptors[leaf.signal].value_kind != ValueKind::logic4
                || graph.signal_alias_family_by_signal_[leaf.signal]
                    != no_alias_family
                || !unique_leaves.insert(leaf.signal).second
                || leaf.offset >= family.width
                || leaf.width > family.width - leaf.offset) {
                throw std::invalid_argument(
                    "RegionGraph alias leaf identity or shape is invalid");
            }
            graph.signal_alias_family_by_signal_[leaf.signal] = family_index;
            intervals.emplace_back(leaf.offset, leaf.offset + leaf.width);
        }
        std::ranges::sort(intervals);
        std::uint32_t next_offset { };
        for (const auto& [begin, end] : intervals) {
            if (begin != next_offset || end <= begin) {
                throw std::invalid_argument(
                    "RegionGraph alias leaves do not exactly cover the proxy");
            }
            next_offset = end;
        }
        if (next_offset != family.width) {
            throw std::invalid_argument(
                "RegionGraph alias leaves do not exactly cover the proxy");
        }
    }
    std::map<ContainerObjectId, const RegionContainerDescriptor*>
        containers_by_id;
    for (const auto& container : container_descriptors) {
        if (!containers_by_id.emplace(container.object, &container).second) {
            throw std::invalid_argument(
                "RegionGraph container identities are duplicated");
        }
        for (const auto& binding : container.bindings) {
            require_signal(binding.signal, descriptors.size());
        }
    }
    for (const auto& family : graph.signal_alias_families_) {
        const auto found = containers_by_id.find(family.object);
        if (found == containers_by_id.end() || !found->second->complete) {
            throw std::invalid_argument(
                "RegionGraph alias family has no complete container binding");
        }
        const auto& bindings = found->second->bindings;
        const auto proxy_binding = std::ranges::find_if(bindings,
            [&](const RegionContainerSignalBinding& binding) {
                return binding.signal == family.proxy;
            });
        if (proxy_binding == bindings.end() || !proxy_binding->readable
            || !proxy_binding->indirect_write || !proxy_binding->writable) {
            throw std::invalid_argument(
                "RegionGraph alias proxy binding is inconsistent");
        }
        for (const auto& leaf : family.leaves) {
            const auto leaf_binding = std::ranges::find_if(bindings,
                [&](const RegionContainerSignalBinding& binding) {
                    return binding.signal == leaf.signal;
                });
            if (leaf_binding == bindings.end() || !leaf_binding->readable
                || !leaf_binding->writable || leaf_binding->indirect_write) {
                throw std::invalid_argument(
                    "RegionGraph alias leaf binding is inconsistent");
            }
        }
    }
    for (std::size_t index = 0; index < descriptors.size(); ++index) {
        graph.signals_[index].descriptor = descriptors[index];
        graph.signals_[index].observations = descriptors[index].observations;
        if (descriptors[index].width == 0U) {
            graph.signals_[index].observations = graph.signals_[index].observations
                | RegionObservation::unknown;
            graph.signals_[index].writers_unknown = true;
            graph.signals_[index].writes_undeclared = true;
        }
    }
    for (const auto& family : graph.signal_alias_families_) {
        auto family_observations = graph.signals_[family.proxy].observations;
        for (const auto& leaf : family.leaves) {
            family_observations = family_observations
                | graph.signals_[leaf.signal].observations;
        }
        graph.signals_[family.proxy].observations = family_observations;
        for (const auto& leaf : family.leaves) {
            graph.signals_[leaf.signal].observations = family_observations;
        }
    }
    // Diagnostic-only purity census (FSIM_PROFILE_REGION_PURITY): records
    // the first reason each process loses region purity.
    static const bool purity_profile
        = std::getenv("FSIM_PROFILE_REGION_PURITY") != nullptr;
    std::map<std::string, std::pair<std::uint64_t, std::string>> purity_reasons;
    // Static read ranges depend only on the operations and the widths of the
    // signals they read; processes sharing an operation body share both
    // (sharing requires equal widths and value kinds), so the analysis runs
    // once per body.
    // Debug metadata remains in the program, but contributes no graph
    // access, dependency, or purity facts; a plain register operation has no
    // signal, container or fork access and is supported, so it records
    // nothing (and has no instance field to expand).
    SharedBodyOperationScan graph_operations { [](const Operation& stored) {
        return !operation_holds<DebugPoint>(stored)
            && !plain_register_operation(stored);
    } };
    // Each process's node is built on the --jobs threads. What it records
    // in the shared signal nodes is logged in the order it records it and
    // applied after, in process order: every node's readers and writers keep
    // the serial order, and its flags are unions.
    enum class SignalEffectKind : std::uint8_t {
        observe,
        undeclared_write,
        unproven_ranges,
        partial_projected,
        dynamic_fork_writer,
        reader,
        writer,
    };
    struct SignalEffect {
        SignalId signal { };
        SignalEffectKind kind { };
        RegionObservation observations { };
        RegionAccess access { };
    };
    std::vector<std::vector<SignalEffect>> signal_effects(programs.size());
    std::vector<std::string> impurities(purity_profile ? programs.size() : 0U);
    // Static read ranges are inferred once per body, from its first program,
    // ahead of the processes; a failure is rethrown where that program would
    // have raised it.
    std::unordered_map<const void*, std::size_t> body_read_range_slot;
    std::vector<std::size_t> body_first_program;
    for (std::size_t index = 0; index < programs.size(); ++index) {
        if (!programs[index].valid()) {
            continue;
        }
        const auto* const body = programs[index].operations().body_identity();
        if (body != nullptr
            && body_read_range_slot.emplace(body, body_first_program.size())
                   .second) {
            body_first_program.push_back(index);
        }
    }
    std::vector<std::map<std::size_t, std::vector<StaticReadRange>>>
        body_read_ranges(body_first_program.size());
    std::vector<std::exception_ptr> body_read_range_failures(
        body_first_program.size());
    support::parallel_for(body_first_program.size(),
        [&](std::size_t, const std::size_t slot) {
        try {
            body_read_ranges[slot] = infer_static_read_ranges(
                programs[body_first_program[slot]], descriptors);
        } catch (...) {
            body_read_range_failures[slot] = std::current_exception();
        }
    }, 16U);
    std::vector worker_graph_operations(
        support::parallel_workers(programs.size()), graph_operations);
    std::vector<std::vector<std::uint32_t>> worker_subprogram_seen(
        support::parallel_workers(programs.size()),
        std::vector<std::uint32_t>(subprograms.size(), 0U));
    support::parallel_for(programs.size(),
        [&](const std::size_t worker, const std::size_t index) {
        const auto& program = programs[index];
        auto& effects = signal_effects[index];
        const auto effect = [&](const SignalId signal, const SignalEffectKind kind,
                                const RegionAccess access = { }) {
            effects.push_back({ signal, kind, RegionObservation::none, access });
        };
        const auto observe_effect = [&](const SignalId signal,
                                        const RegionObservation observations) {
            effects.push_back({ signal, SignalEffectKind::observe, observations, { } });
        };
        std::vector<SignalId> full_writes;
        // The contextual program invocations visited (program, binding).
        // (Its container binding, REPLAN R4, follows its signal binding.)
        std::set<std::tuple<SubprogramId, std::vector<SignalId>,
            std::vector<ContainerObjectId>>> contextual_seen;
        std::string first_impurity;
        const auto note_impurity = [&](const bool pure_now, std::string reason) {
            if (purity_profile && !pure_now && first_impurity.empty()) {
                first_impurity = std::move(reason);
            }
        };
        if (!program.valid() || program.id() != index) {
            throw std::invalid_argument("RegionGraph process identities are not dense");
        }
        auto& node = graph.processes_[index];
        node.process = program.id();
        node.scheduling_domain = program.scheduling_domain();
        node.dependencies_unknown = !process_access_complete.empty()
            && process_access_complete[index] == 0U;
        node.sensitivities = program.static_sensitivity();
        normalize_sensitivities(node.sensitivities);
        node.reads = node.sensitivities;
        node.writes = program.driver_regions();
        node.pure = static_loop(program);
        if (purity_profile) {
            note_impurity(node.pure, "not_static_loop:" + static_loop_failure(program));
        }
        const bool has_static_loop = node.pure;
        bool has_dynamic_fork { };
        bool ownership_complete = true;
        bool has_update_kind { };
        const auto record_update_kind = [&](SignalId signal, RegionUpdateKind kind) {
            if (!std::ranges::any_of(node.writes, [signal](const auto& writer) {
                    return writer.signal == signal;
                })) {
                ownership_complete = false;
                effect(signal, SignalEffectKind::undeclared_write);
            }
            if (!has_update_kind) {
                node.update_kind = kind;
                has_update_kind = true;
            } else if (node.update_kind != kind) {
                node.update_kind = RegionUpdateKind::mixed_or_unknown;
            }
        };
        const auto add_alias_read_access = [&](const SignalId signal,
                                               const std::uint32_t offset,
                                               const std::uint32_t width) {
            if (signal >= graph.signal_alias_family_by_signal_.size()) {
                return;
            }
            const auto family_index
                = graph.signal_alias_family_by_signal_[signal];
            if (family_index == std::numeric_limits<std::size_t>::max()
                || graph.signal_alias_is_proxy_[signal] == 0U) {
                return;
            }
            const auto& family = graph.signal_alias_families_[family_index];
            std::vector<RegionSignalAliasRange> projected;
            if (!family.project_range(offset, width, projected)) {
                observe_effect(signal, RegionObservation::unknown);
                for (const auto& leaf : family.leaves) {
                    observe_effect(leaf.signal, RegionObservation::unknown);
                }
                node.dependencies_unknown = true;
                return;
            }
            for (const auto& range : projected) {
                effect(range.signal, SignalEffectKind::reader,
                    { node.process, range.offset, range.width, EdgeKind::any });
            }
        };
        const auto observe_alias_family = [&](const SignalId signal,
                                              const RegionObservation capability) {
            if (signal >= graph.signal_alias_family_by_signal_.size()) {
                return;
            }
            const auto family_index
                = graph.signal_alias_family_by_signal_[signal];
            if (family_index == std::numeric_limits<std::size_t>::max()) {
                return;
            }
            const auto& family = graph.signal_alias_families_[family_index];
            observe_effect(family.proxy, capability);
            for (const auto& leaf : family.leaves) {
                observe_effect(leaf.signal, capability);
            }
        };
        const auto observe_access = [&](SignalId signal,
                                        RegionObservation capability,
                                        const std::uint32_t offset,
                                        const std::uint32_t width) {
            require_signal(signal, graph.signals_.size());
            observe_effect(signal, capability);
            observe_alias_family(signal, capability);
            node.reads.push_back({ signal, EdgeKind::any, offset, width });
            add_alias_read_access(signal, offset, width);
        };
        const auto observe = [&](SignalId signal,
                                 RegionObservation capability) {
            observe_access(signal, capability, 0U, 0U);
        };
        const auto* const body = program.operations().body_identity();
        std::map<std::size_t, std::vector<StaticReadRange>> own_read_ranges;
        const auto& read_ranges = [&]()
            -> const std::map<std::size_t, std::vector<StaticReadRange>>& {
            if (body == nullptr) {
                own_read_ranges = infer_static_read_ranges(program, descriptors);
                return own_read_ranges;
            }
            const auto slot = body_read_range_slot.at(body);
            if (body_read_range_failures[slot]) {
                std::rethrow_exception(body_read_range_failures[slot]);
            }
            return body_read_ranges[slot];
        }();
        const auto& operations = program.operations();
        std::size_t current_instruction { };
        const auto observe_read = [&](const ReadSignal& read,
                                      const SignalId read_signal,
                                      const RegionObservation capability) {
            static_cast<void>(read);
            require_signal(read_signal, descriptors.size());
            const auto found = read_ranges.find(current_instruction);
            if (found != read_ranges.end()) {
                const auto width = descriptors[read_signal].width;
                if (std::ranges::any_of(found->second,
                        [width](const StaticReadRange& range) {
                            return range.width == 0U || range.offset >= width
                                || range.width > width - range.offset;
                        })) {
                    observe_access(read_signal, capability, 0U, 0U);
                    return;
                }
                for (const auto& range : found->second) {
                    observe_access(read_signal, capability,
                        range.offset,
                        range.offset == 0U && range.width == width
                            ? 0U : range.width);
                }
            } else {
                observe_access(read_signal, capability, 0U, 0U);
            }
        };
        const auto record_write_access = [&](SignalId signal) {
            require_signal(signal, graph.signals_.size());
            if (!std::ranges::any_of(node.writes, [signal](const auto& writer) {
                    return writer.signal == signal;
                })) {
                ownership_complete = false;
                effect(signal, SignalEffectKind::undeclared_write);
            }
        };
        const auto record_container_write_access = [&](
            const RegionContainerSignalBinding& binding) {
            const auto signal = binding.signal;
            require_signal(signal, descriptors.size());
            const auto width = descriptors[signal].width;
            const bool owns_full_signal = !binding.indirect_write
                && width != 0U && std::ranges::any_of(
                node.writes, [signal, width](const auto& writer) {
                    return writer.signal == signal
                        && (writer.whole || (writer.offset == 0U
                            && writer.width == width));
                });
            if (!owns_full_signal) {
                ownership_complete = false;
                effect(signal, SignalEffectKind::undeclared_write);
            }
            // Only this process's own full accesses, which this records,
            // can be among the signal's writers so far.
            if (std::ranges::find(full_writes, signal) == full_writes.end()) {
                full_writes.push_back(signal);
                effect(signal, SignalEffectKind::writer, { node.process, 0U, 0U });
            }
        };
        const auto find_container = [&](ContainerObjectId object) {
            const auto found = containers_by_id.find(object);
            return found == containers_by_id.end() ? nullptr : found->second;
        };
        for (const auto endpoint : { program.switch_source(),
                 program.switch_target(), program.switch_control() }) {
            if (endpoint) {
                observe(*endpoint, RegionObservation::unknown);
            }
        }
        for (const auto& sensitivity : node.sensitivities) {
            require_signal(sensitivity.signal, graph.signals_.size());
            const auto width = descriptors[sensitivity.signal].width;
            if (sensitivity.width != 0U
                && (sensitivity.offset >= width
                    || sensitivity.width > width - sensitivity.offset)) {
                throw std::invalid_argument("RegionGraph sensitivity range is invalid");
            }
            if (sensitivity.edge != EdgeKind::any) {
                observe(sensitivity.signal, RegionObservation::events);
                node.pure = false;
                note_impurity(false, "edge_sensitivity");
            } else {
                add_alias_read_access(sensitivity.signal,
                    sensitivity.offset, sensitivity.width);
            }
        }
        worker_graph_operations[worker].visit(operations,
            [&](const std::size_t instruction,
                                               const Operation& operation) {
            current_instruction = instruction;
            bool fork_control_known = true;
            if (const auto* fork = operation_get_if<Fork>(&operation)) {
                fork_control_known = fork_control_access_is_known(
                    *fork, instruction, operations.size());
            }
            has_dynamic_fork = has_dynamic_fork
                || operation_holds<Fork>(operation);
            const bool loop_tail = has_static_loop
                && instruction + 2U >= operations.size();
            bool supported = loop_tail || plain_register_operation(operation);
            visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    supported = value.kind == SignalReadKind::current
                        && value.ticks == 1U && !value.clock && !value.gate;
                } else if constexpr (std::is_same_v<T, WriteBlocking>) {
                    require_signal(value.signal.id(), descriptors.size());
                    record_update_kind(value.signal.id(),
                        RegionUpdateKind::systemverilog_active);
                    supported = node.scheduling_domain
                        == ProcessSchedulingDomain::systemverilog;
                } else if constexpr (std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>) {
                    require_signal(value.signal.id(), descriptors.size());
                    record_update_kind(value.signal.id(), update_kind(value.domain));
                    supported = value.domain == SignalUpdateDomain::systemverilog_active
                        || value.domain == SignalUpdateDomain::generic;
                } else if constexpr (std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedWaveform>
                    || std::is_same_v<T, WriteProjectedSlice>
                    || std::is_same_v<T, WriteProjectedWaveformSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>
                    || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                    require_signal(value.signal.id(), descriptors.size());
                    record_update_kind(value.signal.id(), RegionUpdateKind::vhdl_projected);
                    if constexpr (std::is_same_v<T, WriteProjectedSlice>
                        || std::is_same_v<T, WriteProjectedWaveformSlice>
                        || std::is_same_v<T, WriteProjectedDynamicSlice>
                        || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                        effect(value.signal.id(), SignalEffectKind::partial_projected);
                    }
                    if constexpr (std::is_same_v<T, WriteProjected>
                        || std::is_same_v<T, WriteProjectedSlice>) {
                        supported = value.delay == 0U && value.rejection == 0U
                            && value.mode == ProjectedDelayMode::inertial;
                    } else {
                        // The waveform and dynamically selected forms retain
                        // ordered or partial projected transactions. They are
                        // graph-visible VHDL effects, but not one scalar
                        // publication that a region can stage safely.
                        supported = false;
                    }
                }
            }, operation);
            // A shared subprogram program's accesses are the invoking
            // process's (its reads; the lowering leaves it no writes), each
            // program visited once per process.
            // A contextual program (REPLAN R3) accesses the signals its
            // invocation binds: visited once per process and binding.
            auto& subprogram_seen = worker_subprogram_seen[worker];
            const auto stamp = static_cast<std::uint32_t>(index) + 1U;
            const auto resolve_in = [](const std::span<const SignalId> binding,
                                       const SignalRef ref) -> SignalId {
                if (!ref.is_slot()) {
                    return ref.id();
                }
                if (ref.slot_index().index >= binding.size()) {
                    throw std::runtime_error(
                        "signal slot without a binding in a subprogram program");
                }
                return binding[ref.slot_index().index];
            };
            const auto resolve_container_in
                = [](const std::span<const ContainerObjectId> binding,
                      const ContainerRef ref) -> ContainerObjectId {
                if (!ref.is_slot()) {
                    return ref.id();
                }
                if (ref.slot_index().index >= binding.size()) {
                    throw std::runtime_error(
                        "container slot without a binding in a subprogram program");
                }
                return binding[ref.slot_index().index];
            };
            const auto invoked = [&](const auto& self,
                                     const InvokeSubprogram& invoke,
                                     const std::span<const SignalId> caller,
                                     const std::span<const ContainerObjectId>
                                         caller_containers)
                -> bool {
                if (invoke.callee >= subprograms.size()) {
                    return false;
                }
                std::vector<SignalId> binding;
                binding.reserve(invoke.signals.size());
                for (const auto operand : invoke.signals) {
                    binding.push_back(resolve_in(caller, operand));
                }
                std::vector<ContainerObjectId> containers;
                containers.reserve(invoke.containers.size());
                for (const auto operand : invoke.containers) {
                    containers.push_back(
                        resolve_container_in(caller_containers, operand));
                }
                if (binding.empty() && containers.empty()) {
                    if (subprogram_seen[invoke.callee] == stamp) {
                        return true;
                    }
                    subprogram_seen[invoke.callee] = stamp;
                } else if (!contextual_seen.emplace(invoke.callee, binding,
                                containers).second) {
                    return true;
                }
                const auto& callee = subprograms[invoke.callee].operations;
                Operation callee_scratch;
                for (std::size_t at = 0U; at < callee.size(); ++at) {
                    if (!visit_known_region_accesses(
                            callee.expanded_ref(at, callee_scratch),
                            find_container, observe, observe_read,
                            record_write_access, record_container_write_access,
                            [&](const InvokeSubprogram& nested) {
                                return self(self, nested,
                                    std::span<const SignalId> { binding },
                                    std::span<const ContainerObjectId> {
                                        containers });
                            },
                            [&](const auto ref) {
                                if constexpr (std::is_same_v<
                                                  std::decay_t<decltype(ref)>,
                                                  ContainerRef>) {
                                    return resolve_container_in(containers, ref);
                                } else {
                                    return resolve_in(binding, ref);
                                }
                            })) {
                        return false;
                    }
                }
                return true;
            };
            const bool access_known = fork_control_known
                && visit_known_region_accesses(
                operation, find_container, observe, observe_read,
                record_write_access,
                record_container_write_access,
                [&](const InvokeSubprogram& invoke) {
                    return invoked(invoked, invoke, std::span<const SignalId> { },
                        std::span<const ContainerObjectId> { });
                },
                [](const auto ref) { return ref.id(); });
            if (!access_known) {
                node.dependencies_unknown = true;
                if (node.unknown_dependency_instruction
                    == std::numeric_limits<std::uint32_t>::max()) {
                    node.unknown_dependency_instruction
                        = static_cast<std::uint32_t>(instruction);
                }
                // Preserve a local invalidation edge when an opaque operation
                // still names one fixed signal, while keeping the whole-graph
                // inventory fail-closed for arbitrary hidden accesses.
                visit_operation([&](const auto& value) {
                    if constexpr (requires { value.signal; }) {
                        observe(value.signal.id(), RegionObservation::unknown);
                    }
                }, operation);
            }
            if (purity_profile && node.pure && !supported) {
                note_impurity(false, "operation:" + std::string {
                    visit_operation([](const auto& value) {
                        return std::string_view { typeid(value).name() };
                    }, operation) }
                    + visit_operation([](const auto& value) -> std::string {
                        using T = std::decay_t<decltype(value)>;
                        if constexpr (std::is_same_v<T, Binary>) {
                            return ":" + std::to_string(
                                static_cast<int>(value.operation));
                        }
                        return {};
                    }, operation));
            }
            node.pure = node.pure && supported;
        });
        if (node.pure && ownership_complete && !has_update_kind
            && node.writes.empty()
            && node.scheduling_domain == ProcessSchedulingDomain::systemverilog) {
            // A pure reader has no update operation to classify. Its explicit
            // SV scheduling domain still permits exact Active-region execution
            // alongside its producers, with no driver or publication invented.
            node.update_kind = RegionUpdateKind::systemverilog_active;
            has_update_kind = true;
        }
        if (!ownership_complete || !has_update_kind
            || (node.scheduling_domain == ProcessSchedulingDomain::systemverilog
                && node.update_kind != RegionUpdateKind::systemverilog_active)
            || node.update_kind == RegionUpdateKind::mixed_or_unknown) {
            note_impurity(!node.pure,
                !ownership_complete ? "ownership_incomplete"
                : !has_update_kind ? "no_update_kind"
                : "update_kind_mismatch");
            node.pure = false;
        }
        normalize_sensitivities(node.reads);
        for (const auto& read : node.reads) {
            if (descriptors[read.signal].width == 0U) {
                node.pure = false;
            }
            effect(read.signal, SignalEffectKind::reader,
                { node.process, read.offset, read.width, read.edge });
        }
        for (const auto& write : node.writes) {
            require_signal(write.signal, descriptors.size());
            const auto width = descriptors[write.signal].width;
            if (width == 0U) {
                node.pure = false;
            }
            if (!write.whole && (write.width == 0U || write.offset >= width
                    || write.width > width - write.offset)) {
                throw std::invalid_argument("RegionGraph driver range is invalid");
            }
            const RegionAccess access { node.process,
                write.whole ? 0U : write.offset,
                write.whole ? 0U : write.width };
            const auto family_index
                = graph.signal_alias_family_by_signal_[write.signal];
            if (family_index != std::numeric_limits<std::size_t>::max()
                && graph.signal_alias_is_proxy_[write.signal] != 0U) {
                const auto& family
                    = graph.signal_alias_families_[family_index];
                std::vector<RegionSignalAliasRange> projected;
                if (!family.project_range(access.offset, access.width,
                        projected)) {
                    effect(write.signal, SignalEffectKind::undeclared_write);
                    for (const auto& leaf : family.leaves) {
                        effect(leaf.signal, SignalEffectKind::undeclared_write);
                    }
                } else {
                    for (const auto& range : projected) {
                        effect(range.signal, SignalEffectKind::writer,
                            { node.process, range.offset, range.width });
                    }
                }
            } else {
                effect(write.signal, SignalEffectKind::writer, access);
            }
        }
        if (has_dynamic_fork) {
            // The immutable body bounds child accesses, but its future
            // ProcessIds are not part of the current writer inventory. Keep
            // this separate from unproven accesses/ranges: structural regions
            // reject both, while existing cohorts can use the proven current
            // owners until spawn invalidates them before a child is runnable.
            for (const auto& write : node.writes) {
                const auto family_index
                    = graph.signal_alias_family_by_signal_[write.signal];
                if (family_index != std::numeric_limits<std::size_t>::max()
                    && graph.signal_alias_is_proxy_[write.signal] != 0U) {
                    const auto& family
                        = graph.signal_alias_families_[family_index];
                    std::vector<RegionSignalAliasRange> projected;
                    if (family.project_range(write.whole ? 0U : write.offset,
                            write.whole ? 0U : write.width, projected)) {
                        for (const auto& range : projected) {
                            effect(range.signal,
                                SignalEffectKind::dynamic_fork_writer);
                        }
                    } else {
                        for (const auto& leaf : family.leaves) {
                            effect(leaf.signal,
                                SignalEffectKind::dynamic_fork_writer);
                        }
                    }
                } else {
                    effect(write.signal, SignalEffectKind::dynamic_fork_writer);
                }
            }
        }
        if (!node.writes.empty()) {
            bool operation_write_ranges_exact { };
            if (!ownership_matches_operations(program, descriptors,
                    find_container, operation_write_ranges_exact)) {
                note_impurity(!node.pure, "ownership_mismatch");
                node.pure = false;
                // The writes stay those the driver regions declare (an
                // undeclared one is writes_undeclared); only their ranges
                // are unproven. Nothing new observes the signals.
                for (const auto& write : node.writes) {
                    effect(write.signal, SignalEffectKind::unproven_ranges);
                }
            } else {
                node.operation_write_ranges_exact
                    = operation_write_ranges_exact;
            }
        }
        if (purity_profile) {
            impurities[index] = std::move(first_impurity);
        }
    });
    // The effects, in the order the processes made them.
    for (std::size_t index = 0; index < programs.size(); ++index) {
        for (const auto& logged : signal_effects[index]) {
            auto& target = graph.signals_[logged.signal];
            switch (logged.kind) {
            case SignalEffectKind::observe:
                target.observations = target.observations | logged.observations;
                break;
            case SignalEffectKind::undeclared_write:
                target.writers_unknown = true;
                target.writes_undeclared = true;
                target.observations = target.observations
                    | RegionObservation::unknown;
                break;
            case SignalEffectKind::unproven_ranges:
                target.writers_unknown = true;
                break;
            case SignalEffectKind::partial_projected:
                target.partial_projected_transactions = true;
                break;
            case SignalEffectKind::dynamic_fork_writer:
                target.dynamic_fork_writers = true;
                break;
            case SignalEffectKind::reader:
                target.readers.push_back(logged.access);
                break;
            case SignalEffectKind::writer:
                target.writers.push_back(logged.access);
                break;
            }
        }
        if (purity_profile && !impurities[index].empty()) {
            auto& entry = purity_reasons[impurities[index]];
            if (entry.first++ == 0U) {
                entry.second = std::to_string(programs[index].id());
            }
        }
    }
    if (purity_profile) {
        for (const auto& [reason, entry] : purity_reasons) {
            std::cerr << "fsim-profile: region-purity reason=" << reason
                      << " processes=" << entry.first
                      << " example=" << entry.second << '\n';
        }
    }

    // Retain all ownership and observation edges in the inventory. For pure
    // region ordering, cut sequential, opaque and language/publication-domain
    // boundaries. Feedback through a register is not a combinational cycle.
    // The traversal remains bipartite: never expand a writer-reader product.
    struct Dependency {
        ProcessSchedulingDomain scheduling_domain;
        RegionUpdateKind update_kind;
        std::size_t pending_writers { };
        std::vector<ProcessId> readers;
    };
    std::vector<Dependency> dependencies;
    std::vector<std::size_t> pending_process(programs.size());
    std::vector<std::vector<std::size_t>> outputs(programs.size());
    for (auto& signal : graph.signals_) {
        canonicalize_accesses(signal.readers);
        canonicalize_accesses(signal.writers);
        classify_drivers(signal);
        const auto first_dependency = dependencies.size();
        const auto dependency_for = [&](const RegionProcessNode& process) {
            for (auto index = first_dependency; index < dependencies.size(); ++index) {
                if (dependencies[index].scheduling_domain == process.scheduling_domain
                    && dependencies[index].update_kind == process.update_kind) {
                    return index;
                }
            }
            dependencies.push_back({ process.scheduling_domain, process.update_kind, 0U, { } });
            return dependencies.size() - 1U;
        };
        for (const auto& access : signal.writers) {
            const auto& process = graph.processes_[access.process];
            if (process.pure) {
                const auto dependency = dependency_for(process);
                ++dependencies[dependency].pending_writers;
                outputs[access.process].push_back(dependency);
            }
        }
        for (const auto& access : signal.readers) {
            const auto& process = graph.processes_[access.process];
            if (process.pure) {
                const auto dependency = dependency_for(process);
                if (dependencies[dependency].pending_writers != 0U) {
                    dependencies[dependency].readers.push_back(access.process);
                    ++pending_process[access.process];
                }
            }
        }
    }
    std::priority_queue<ProcessId, std::vector<ProcessId>, std::greater<>> ready;
    for (std::size_t process = 0; process < programs.size(); ++process) {
        if (graph.processes_[process].pure && pending_process[process] == 0U) {
            ready.push(static_cast<ProcessId>(process));
        }
    }
    while (!ready.empty()) {
        const auto process = ready.top();
        ready.pop();
        // Canonical entries can include several disjoint ranges per owner.
        // Each contributes one pending edge and is retired exactly once.
        for (const auto dependency_id : outputs[process]) {
            auto& dependency = dependencies[dependency_id];
            if (--dependency.pending_writers == 0U) {
                for (const auto reader : dependency.readers) {
                    if (--pending_process[reader] == 0U) {
                        ready.push(reader);
                    }
                }
            }
        }
    }
    for (std::size_t process = 0; process < programs.size(); ++process) {
        graph.processes_[process].cyclic_or_dependent_on_cycle
            = graph.processes_[process].pure && pending_process[process] != 0U;
    }
    graph.access_inventory_complete_ = std::ranges::none_of(
        graph.processes_, &RegionProcessNode::dependencies_unknown);
    return graph;
}

namespace detail {

template<typename SignalRecord>
RegionGraphContainerBindings build_region_graph_container_bindings_impl(
    const std::span<const SignalRecord> signals,
    const std::span<const ContainerObject> objects,
    const std::span<const ContainerSignalAlias> direct_aliases,
    const std::span<const ContainerElementSignalAlias> element_aliases,
    const std::span<const ContainerAggregateSignalAlias> aggregate_aliases)
{
    RegionGraphContainerBindings result;
    result.containers.reserve(objects.size());
    result.complete_alias_member.assign(signals.size(), 0U);

    std::vector<std::vector<const ContainerSignalAlias*>> direct_by_object(
        objects.size());
    std::vector<std::vector<const ContainerElementSignalAlias*>>
        elements_by_object(objects.size());
    std::vector<std::vector<const ContainerAggregateSignalAlias*>>
        aggregate_by_object(objects.size());
    std::vector<std::vector<ContainerObjectId>> direct_by_signal(
        signals.size());
    std::vector<std::optional<std::pair<ContainerObjectId, std::size_t>>>
        element_by_signal(signals.size());
    std::vector<std::optional<ContainerObjectId>> aggregate_by_signal(
        signals.size());
    std::vector<std::uint8_t> duplicate_element_signal(signals.size(), 0U);
    std::vector<std::uint8_t> duplicate_aggregate_signal(
        signals.size(), 0U);

    for (const auto& alias : direct_aliases) {
        if (alias.object >= objects.size() || alias.signal >= signals.size()) {
            throw std::invalid_argument(
                "RegionGraph direct container alias is invalid");
        }
        direct_by_object[alias.object].push_back(&alias);
        direct_by_signal[alias.signal].push_back(alias.object);
    }
    for (const auto& alias : element_aliases) {
        if (alias.object >= objects.size() || alias.signal >= signals.size()) {
            throw std::invalid_argument(
                "RegionGraph element container alias is invalid");
        }
        elements_by_object[alias.object].push_back(&alias);
        if (element_by_signal[alias.signal]) {
            duplicate_element_signal[alias.signal] = 1U;
        } else {
            element_by_signal[alias.signal]
                = std::pair { alias.object,
                    static_cast<std::size_t>(alias.ordinal) };
        }
    }
    for (const auto& alias : aggregate_aliases) {
        if (alias.object >= objects.size() || alias.signal >= signals.size()) {
            throw std::invalid_argument(
                "RegionGraph aggregate container alias is invalid");
        }
        aggregate_by_object[alias.object].push_back(&alias);
        if (aggregate_by_signal[alias.signal]) {
            duplicate_aggregate_signal[alias.signal] = 1U;
        } else {
            aggregate_by_signal[alias.signal] = alias.object;
        }
    }

    for (ContainerObjectId object = 0U; object < objects.size(); ++object) {
        const auto& value = objects[object];
        RegionContainerDescriptor descriptor;
        descriptor.object = object;
        descriptor.complete = true;
        if (value.slice_alias) {
            // A view of a range of an earlier object (an array slice
            // connected to a port, IEEE 1800-2023 23.3.3.5): it is that
            // object's storage, so its access is the root's, a superset of
            // the selected range's.
            const auto root = value.slice_alias->object;
            if (root >= object) {
                throw std::invalid_argument(
                    "RegionGraph container slice alias is invalid");
            }
            const auto& backing = result.containers[root];
            descriptor.complete = backing.complete;
            descriptor.bindings = backing.bindings;
        }
        for (const auto* alias : direct_by_object[object]) {
            descriptor.bindings.push_back({
                alias->signal, alias->readable, alias->writable });
        }
        for (const auto* alias : elements_by_object[object]) {
            descriptor.bindings.push_back({
                alias->signal, alias->readable, alias->writable });
        }
        for (const auto* alias : aggregate_by_object[object]) {
            descriptor.bindings.push_back({
                alias->signal, alias->readable, true, true });
        }
        result.containers.push_back(std::move(descriptor));

        if (aggregate_by_object[object].size() != 1U
            || !direct_by_object[object].empty()) {
            continue;
        }
        const auto& aggregate = *aggregate_by_object[object].front();
        const auto& type = value.initial_value.type;
        const auto& elements = elements_by_object[object];
        if (value.slice_alias || !type.fixed || type.dimensions.empty()
            || type.element_kind != ContainerElementKind::Packed
            || (type.two_state
                && signals[aggregate.signal].resolution
                    != ResolutionKind::user_function)
            || type.element_width == 0U
            || !aggregate.readable || aggregate.object != object
            || elements.empty()
            || elements.size() != value.initial_value.elements.size()) {
            continue;
        }

        const auto bridge_width = container_signal_bridge_width(type);
        if (aggregate.signal >= signals.size() || !bridge_width
            || *bridge_width / type.element_width != elements.size()
            || *bridge_width % type.element_width != 0U
            || *bridge_width != signals[aggregate.signal].initial_value.width()
            || *bridge_width > std::numeric_limits<std::uint32_t>::max()
            || signals[aggregate.signal].value_kind != ValueKind::logic4
            || signals[aggregate.signal].initial_value.is_logic9()
            || (signals[aggregate.signal].resolution != ResolutionKind::sv_wire
                && signals[aggregate.signal].resolution
                    != ResolutionKind::user_function)
            || duplicate_aggregate_signal[aggregate.signal]
            || aggregate_by_signal[aggregate.signal]
                != std::optional<ContainerObjectId> { object }
            || duplicate_element_signal[aggregate.signal]
            || element_by_signal[aggregate.signal]
            || !direct_by_signal[aggregate.signal].empty()) {
            continue;
        }

        std::vector<const ContainerElementSignalAlias*> by_ordinal(
            elements.size());
        bool valid = true;
        for (const auto* element : elements) {
            if (element->object != object
                || element->ordinal >= by_ordinal.size()
                || by_ordinal[element->ordinal]
                || !element->readable || !element->writable) {
                valid = false;
                break;
            }
            by_ordinal[element->ordinal] = element;
        }
        if (!valid) {
            continue;
        }

        RegionSignalAliasFamilyDescriptor family;
        family.object = object;
        family.proxy = aggregate.signal;
        family.width = static_cast<std::uint32_t>(*bridge_width);
        family.complete = true;
        family.proxy_readable = aggregate.readable;
        family.proxy_writable = aggregate.writable;
        family.leaves.reserve(by_ordinal.size());
        for (std::size_t ordinal = 0U; ordinal < by_ordinal.size(); ++ordinal) {
            const auto* element = by_ordinal[ordinal];
            if (element == nullptr
                || duplicate_element_signal[element->signal]
                || element_by_signal[element->signal]
                    != std::optional<std::pair<ContainerObjectId, std::size_t>> {
                        std::pair { object, ordinal } }
                || duplicate_aggregate_signal[element->signal]
                || aggregate_by_signal[element->signal]
                || !direct_by_signal[element->signal].empty()) {
                valid = false;
                break;
            }
            const auto& signal = signals[element->signal];
            if (signal.initial_value.width() != type.element_width
                || signal.value_kind != ValueKind::logic4
                || signal.initial_value.is_logic9()
                // The elements of an array of nettype nets resolve each by
                // the nettype's function (IEEE 1800-2023 6.6.7).
                || signal.resolution
                    != signals[aggregate.signal].resolution) {
                valid = false;
                break;
            }
            const auto offset = (by_ordinal.size() - ordinal - 1U)
                * static_cast<std::size_t>(type.element_width);
            if (offset > std::numeric_limits<std::uint32_t>::max()) {
                valid = false;
                break;
            }
            family.leaves.push_back({ element->signal,
                static_cast<std::uint32_t>(ordinal),
                static_cast<std::uint32_t>(offset), type.element_width });
        }
        if (!valid) {
            continue;
        }
        result.complete_alias_member[family.proxy] = 1U;
        for (const auto& leaf : family.leaves) {
            result.complete_alias_member[leaf.signal] = 1U;
        }
        result.alias_families.push_back(std::move(family));
    }
    return result;
}

RegionGraphContainerBindings build_region_graph_container_bindings(
    const std::span<const Signal> signals,
    const std::span<const ContainerObject> objects,
    const std::span<const ContainerSignalAlias> direct_aliases,
    const std::span<const ContainerElementSignalAlias> element_aliases,
    const std::span<const ContainerAggregateSignalAlias> aggregate_aliases)
{
    return build_region_graph_container_bindings_impl(signals, objects,
        direct_aliases, element_aliases, aggregate_aliases);
}

RegionGraphContainerBindings build_region_graph_container_bindings(
    const std::span<const SignalHot> signals,
    const std::span<const ContainerObject> objects,
    const std::span<const ContainerSignalAlias> direct_aliases,
    const std::span<const ContainerElementSignalAlias> element_aliases,
    const std::span<const ContainerAggregateSignalAlias> aggregate_aliases)
{
    return build_region_graph_container_bindings_impl(signals, objects,
        direct_aliases, element_aliases, aggregate_aliases);
}

} // namespace detail

} // namespace fsim::runtime::simir
