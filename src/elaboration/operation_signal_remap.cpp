// SPDX-License-Identifier: Apache-2.0
// Renaming the signals an operation names (systemverilog_template_bindings.hpp).
// Part of the elaborated-design model: SDF net-delay grafts at simulation
// time rewrite operations with it, so it is not in the elaborator.
#include "systemverilog_template_bindings.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace fsim::elaboration {

namespace {

/// How an operation names the objects of its instance: the one
/// classification that the renaming and the replay of a template read.
enum class SignalNaming {
    debug_scope,
    read,
    one_signal,
    invocation,
    /// In ways the renaming does not cover.
    uncovered,
    none,
};

template<class Type>
consteval SignalNaming signal_naming()
{
    using namespace runtime::simir;
    if constexpr (std::is_same_v<Type, DebugPoint>) {
        return SignalNaming::debug_scope;
    } else if constexpr (std::is_same_v<Type, ReadSignal>) {
        return SignalNaming::read;
    } else if constexpr (std::is_same_v<Type, InvokeSubprogram>) {
        return SignalNaming::invocation;
    } else if constexpr (std::is_same_v<Type, SignalEvent>
        || std::is_same_v<Type, SignalLastValue>
        || std::is_same_v<Type, SignalLastEvent>
        || std::is_same_v<Type, SignalActive>
        || std::is_same_v<Type, SignalLastActive>
        || std::is_same_v<Type, SignalDriving>
        || std::is_same_v<Type, SignalDrivingValue>
        || std::is_same_v<Type, WriteBlocking>
        || std::is_same_v<Type, WriteUpdate>
        || std::is_same_v<Type, WriteBlockingSlice>
        || std::is_same_v<Type, WriteUpdateSlice>
        || std::is_same_v<Type, WriteUpdateDynamicPartSlice>
        || std::is_same_v<Type, WriteProjected>
        || std::is_same_v<Type, WriteProjectedSlice>
        || std::is_same_v<Type, WriteProjectedDynamicSlice>
        || std::is_same_v<Type, WriteProjectedWaveformSlice>
        || std::is_same_v<Type, WriteProjectedWaveformDynamicSlice>
        || std::is_same_v<Type, WriteBlockingDynamicSlice>
        || std::is_same_v<Type, WriteUpdateDynamicSlice>) {
        return SignalNaming::one_signal;
    } else if constexpr (std::is_same_v<Type, WriteAfter>
        || std::is_same_v<Type, WriteInertial>
        || std::is_same_v<Type, WriteProjectedWaveform>
        || std::is_same_v<Type, WriteAfterSlice>
        || std::is_same_v<Type, WriteInertialSlice>
        || std::is_same_v<Type, WriteNetDelay>
        || std::is_same_v<Type, WriteAfterDynamicSlice>
        || std::is_same_v<Type, WriteBlockingDynamicPartSlice>
        || std::is_same_v<Type, WriteAfterDynamicPartSlice>
        || std::is_same_v<Type, WriteInertialDynamicSlice>
        || std::is_same_v<Type, WriteInertialDynamicPartSlice>
        || std::is_same_v<Type, WriteDelayed>
        || std::is_same_v<Type, ForceSignalSlice>
        || std::is_same_v<Type, ReleaseSignalSlice>
        || std::is_same_v<Type, VitalTimingCheck>
        || std::is_same_v<Type, VitalDelay>
        || std::is_same_v<Type, SignalStrengthText>
        || std::is_same_v<Type, WriteContainerObject>
        || std::is_same_v<Type, WriteContainerObjectElement>
        || std::is_same_v<Type, WriteContainerObjectString>
        || std::is_same_v<Type, WaitOn>
        || std::is_same_v<Type, WaitPla>
        || std::is_same_v<Type, WaitOrder>
        || std::is_same_v<Type, EventTriggered>
        || std::is_same_v<Type, EventAlias>
        || std::is_same_v<Type, EventArrayElement>) {
        return SignalNaming::uncovered;
    } else {
        return SignalNaming::none;
    }
}

} // namespace

bool operation_names_instance(const runtime::simir::Operation& operation)
{
    return runtime::simir::visit_operation([](const auto& value) {
        return signal_naming<std::decay_t<decltype(value)>>()
            != SignalNaming::none;
    }, operation);
}

bool remap_operation_signals(
    runtime::simir::Operation& operation,
    const std::function<bool(runtime::simir::SignalId&)>& rename,
    const std::optional<std::pair<std::string_view, std::string_view>>
        hierarchy,
    bool* const operation_changed)
{
    using namespace runtime::simir;
    bool changed { };
    const auto map_signal = runtime::simir::signal_field_rewrite([&](SignalId& signal) {
        const auto previous = signal;
        if (!rename(signal)) {
            return false;
        }
        changed = changed || signal != previous;
        return true;
    });
    bool accepted { };
    visit_operation([&](auto& value) {
        using Type = std::decay_t<decltype(value)>;
        constexpr auto naming = signal_naming<Type>();
        if constexpr (naming == SignalNaming::debug_scope) {
            if (hierarchy && !value.scope.empty()) {
                const auto [from_hierarchy, to_hierarchy] = *hierarchy;
                const auto scope = std::string_view { value.scope };
                if (!scope.starts_with(from_hierarchy)
                    || (scope.size() > from_hierarchy.size()
                        && scope[from_hierarchy.size()] != '.')) {
                    return;
                }
                const auto remapped = std::string { to_hierarchy }
                    + std::string { scope.substr(from_hierarchy.size()) };
                changed = changed || value.scope != remapped;
                value.scope = remapped;
            }
            accepted = true;
        } else if constexpr (naming == SignalNaming::read) {
            accepted = map_signal(value.signal)
                && (!value.clock || map_signal(*value.clock))
                && (!value.gate || map_signal(*value.gate));
        } else if constexpr (naming == SignalNaming::one_signal) {
            accepted = map_signal(value.signal);
        } else if constexpr (naming == SignalNaming::uncovered) {
            // Names signals in ways this renaming does not cover.
            accepted = false;
        } else if constexpr (naming == SignalNaming::invocation) {
            // The signals the call binds the program's slots to (REPLAN R3);
            // the program names no instance's objects (its sharing key).
            accepted = std::ranges::all_of(value.signals,
                [&](auto& signal) { return map_signal(signal); });
        } else {
            // In place (no hierarchy), an operation that names no signal
            // keeps its meaning; a template moved to another hierarchy
            // takes only these.
            accepted = !hierarchy
                || std::is_same_v<Type, WaitSensitivity>
                || std::is_same_v<Type, CopyRegister>
                || std::is_same_v<Type, IntegerCheck>
                // A source location, a message and a condition register.
                || std::is_same_v<Type, Assert>
                // Output text and registers: text the lowering formats
                // from this instance's path (%m, 21.2.1.6) counts in
                // Lowerer::hir_instance_path_uses, which every template
                // store checks, so the text of a stored template names no
                // instance (REPLAN R5 S7).
                || std::is_same_v<Type, Display>
                || std::is_same_v<Type, FormatDisplay>
                || std::is_same_v<Type, StringDisplay>
                || std::is_same_v<Type, TimeDisplay>
                // $finish/$stop (20.2): an optional status register.
                || std::is_same_v<Type, Stop>
                || std::is_same_v<Type, LoadConstant>
                || std::is_same_v<Type, DynamicInsert>
                || std::is_same_v<Type, DynamicPartInsert>
                || std::is_same_v<Type, DynamicPartSelect>
                || std::is_same_v<Type, IntegerBinary>
                || std::is_same_v<Type, DynamicExtract>
                || std::is_same_v<Type, CallableFramePop>
                || std::is_same_v<Type, CallableFramePush>
                || std::is_same_v<Type, Call>
                || std::is_same_v<Type, Jump>
                // Constant drivers end in Halt (no signal or path).
                || std::is_same_v<Type, Halt>
                || std::is_same_v<Type, Binary>
                || std::is_same_v<Type, UnaryNot>
                || std::is_same_v<Type, LogicalNot>
                || std::is_same_v<Type, LogicalBinary>
                || std::is_same_v<Type, Reduction>
                || std::is_same_v<Type, Shift>
                || std::is_same_v<Type, Concatenate>
                || std::is_same_v<Type, ConditionalSelect>
                || std::is_same_v<Type, Branch>
                || std::is_same_v<Type, Insert>
                || std::is_same_v<Type, Return>
                || std::is_same_v<Type, Extract>;
        }
    }, operation);
    if (operation_changed != nullptr) {
        *operation_changed = changed;
    }
    return accepted;
}

} // namespace fsim::elaboration
