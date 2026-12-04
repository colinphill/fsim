// SPDX-License-Identifier: Apache-2.0
#include "simir_execution_shared.hpp"

#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fsim::runtime::simir {

[[nodiscard]] PackedLogic4 resize_class_value(
    const PackedLogic4& value,
    const std::size_t width)
{
    PackedLogic4 result(width, Logic4::zero);
    for (std::size_t bit = 0; bit < std::min(width, value.width()); ++bit) {
        result.set(bit, value.get(bit));
    }
    return value.is_logic9() ? result.promoted_to_logic9() : result;
}

[[nodiscard]] SimulationTick normalized_dynamic_wait_delay(
    const WaitFor& wait,
    const PackedLogic4& payload)
{
    if (!wait.source || wait.source_width == 0
        || wait.source_width > 64
        || payload.width() != wait.source_width
        || wait.rounding_quantum == 0) {
        throw std::invalid_argument {
            "runtime WaitFor has invalid dynamic-delay metadata"
        };
    }
    if (frontend::is_real_scalar_kind(wait.source_kind)) {
        const auto decoded = decode_systemverilog_scalar_payload(
            payload, wait.source_kind);
        const auto number = decoded ? decoded.value.as_real() : std::nullopt;
        if (!number || !std::isfinite(*number)) {
            throw std::invalid_argument {
                "runtime WaitFor requires a finite real delay"
            };
        }
        const auto scaled_quanta = static_cast<long double>(*number)
            * static_cast<long double>(wait.delay)
            / static_cast<long double>(wait.rounding_quantum);
        if (!std::isfinite(scaled_quanta)) {
            throw std::overflow_error {
                "runtime WaitFor delay overflows simulation ticks"
            };
        }
        const auto rounded_quanta = std::round(scaled_quanta);
        if (rounded_quanta < 0.0L) {
            // A negative delay is its two's-complement value read as an
            // unsigned 64-bit time (IEEE 1364-2005 9.7.1, 1800-2017 9.4.1).
            if (rounded_quanta < static_cast<long double>(
                    std::numeric_limits<std::int64_t>::min())) {
                throw std::overflow_error {
                    "runtime WaitFor delay overflows simulation ticks"
                };
            }
            return static_cast<SimulationTick>(
                       static_cast<std::int64_t>(rounded_quanta))
                * wait.rounding_quantum;
        }
        const auto maximum_quanta = static_cast<long double>(
                                        std::numeric_limits<SimulationTick>::max())
            / static_cast<long double>(wait.rounding_quantum);
        if (rounded_quanta > maximum_quanta) {
            throw std::overflow_error {
                "runtime WaitFor delay overflows simulation ticks"
            };
        }
        return static_cast<SimulationTick>(rounded_quanta)
            * wait.rounding_quantum;
    }

    std::uint64_t magnitude = 0;
    if (wait.source_kind == SystemVerilogScalarKind::Time) {
        const auto decoded = decode_systemverilog_scalar_payload(
            payload, wait.source_kind);
        const auto ticks = decoded ? decoded.value.as_time() : std::nullopt;
        // An unknown or high-impedance delay is zero (IEEE 1800-2017
        // 9.4.1).
        magnitude = ticks ? *ticks : 0U;
    } else if (wait.source_kind == SystemVerilogScalarKind::None) {
        const auto word = payload.low_word();
        if (word.bval != 0) {
            // An unknown or high-impedance delay is zero (9.4.1).
            magnitude = 0U;
        } else if (wait.source_signed
            && payload.width() != 0 && payload.width() < 64U
            && ((word.aval >> (payload.width() - 1U)) & 1U) != 0) {
            // A negative delay is the two's-complement value read as an
            // unsigned 64-bit time (9.4.1).
            magnitude = word.aval
                | (~std::uint64_t { } << payload.width());
        } else {
            magnitude = word.aval;
        }
    } else {
        throw std::invalid_argument {
            "runtime WaitFor has an invalid delay value kind"
        };
    }
    if (magnitude != 0
        && wait.delay
            > std::numeric_limits<SimulationTick>::max() / magnitude) {
        throw std::overflow_error {
            "runtime WaitFor delay overflows simulation ticks"
        };
    }
    return magnitude * wait.delay;
}

[[nodiscard]] bool is_class_execution_boundary(const Operation& operation)
{
    return operation_holds<ClassAllocate>(operation)
        || operation_holds<ClassPropertyRead>(operation)
        || operation_holds<ClassPropertyWrite>(operation)
        || operation_holds<ClassPropertyContainerRead>(operation)
        || operation_holds<ClassPropertyContainerWrite>(operation)
        || operation_holds<ClassMethodCall>(operation)
        || operation_holds<ClassStaticPropertyRead>(operation)
        || operation_holds<ClassStaticPropertyWrite>(operation)
        || operation_holds<ClassStaticMethodCall>(operation)
        || operation_holds<CoverageSample>(operation)
        || operation_holds<CoverageQuery>(operation)
        || operation_holds<CoverageOption>(operation)
        || operation_holds<VhdlPslApi>(operation)
        || operation_holds<VhdlPslSample>(operation)
        || operation_holds<VhdlAssertApi>(operation)
        || operation_holds<VhdlReflectionApi>(operation)
        || operation_holds<CoverageControl>(operation)
        || operation_holds<CoverageAccess>(operation)
        || operation_holds<PlusArgSelect>(operation);
}

[[nodiscard]] bool is_immediate_process_boundary(const Operation& operation)
{
    const auto* read = operation_get_if<ReadSignal>(&operation);
    const auto* report = operation_get_if<Report>(&operation);
    const auto* disable_fork = operation_get_if<DisableFork>(&operation);
    const auto* signal_event = operation_get_if<SignalEvent>(&operation);
    const auto* signal_last_event
        = operation_get_if<SignalLastEvent>(&operation);
    const auto* signal_active = operation_get_if<SignalActive>(&operation);
    const auto* signal_last_active
        = operation_get_if<SignalLastActive>(&operation);
    const auto* signal_driving = operation_get_if<SignalDriving>(&operation);
    return (read && read->kind != SignalReadKind::current)
        || (signal_event && signal_event->selection)
        || (signal_last_event && signal_last_event->selection)
        || (signal_active && signal_active->selection)
        || (signal_last_active && signal_last_active->selection)
        || (signal_driving && signal_driving->selection)
        || operation_holds<SignalLastValue>(operation)
        || operation_holds<SignalDrivingValue>(operation)
        || operation_holds<FormatDisplay>(operation)
        || (report && report->severity == AssertionSeverity::failure)
        || (disable_fork && (disable_fork->site || disable_fork->deferred_reports))
        || operation_holds<ProcessSelf>(operation)
        || operation_holds<ProcessStatusQuery>(operation)
        || operation_holds<ProcessResume>(operation)
        || operation_holds<ProcessGetRandState>(operation)
        || operation_holds<ProcessSetRandState>(operation)
        || operation_holds<ProcessSrandom>(operation)
        || operation_holds<ScopeRandomize>(operation)
        || operation_holds<SystemCommand>(operation)
        || operation_holds<VcdControl>(operation)
        || operation_holds<CoverageDatabaseControl>(operation)
        || operation_holds<VhdlEnvironmentTime>(operation)
        || operation_holds<VhdlEnvironmentTimeToString>(operation)
        || operation_holds<VhdlEnvironmentDirectory>(operation)
        || operation_holds<VhdlEnvironmentGetenv>(operation)
        || operation_holds<SignalStrengthText>(operation)
        || operation_holds<RuntimeStringFormat>(operation)
        || operation_holds<ClassPropertyContainerRead>(operation)
        || operation_holds<ClassPropertyContainerWrite>(operation)
        || operation_holds<VhdlEnvironmentCallPath>(operation)
        || operation_holds<VhdlEnvironmentGetCallPath>(operation)
        || operation_holds<StochasticQueueOperation>(operation)
        || operation_holds<SvaOperation>(operation)
        || operation_holds<PlaEvaluate>(operation)
        || operation_holds<RandomDistribution>(operation)
        || operation_holds<TimeFormatControl>(operation)
        || operation_holds<EventTriggered>(operation)
        || operation_holds<EventAlias>(operation)
        || [&] {
               // A trigger or triggered state continues the process; a wait
               // suspends it.
               const auto* element = operation_get_if<EventArrayElement>(&operation);
               return element != nullptr
                   && element->operation != EventArrayOperation::wait;
           }()
        || operation_holds<DisableBlock>(operation);
}

[[nodiscard]] bool is_synchronization_boundary(const Operation& operation)
{
    return operation_holds<MailboxCreate>(operation)
        || operation_holds<MailboxPut>(operation)
        || operation_holds<MailboxGet>(operation)
        || operation_holds<MailboxNum>(operation)
        || operation_holds<DynamicEvent>(operation)
        || operation_holds<SemaphoreCreate>(operation)
        || operation_holds<SemaphoreGet>(operation)
        || operation_holds<SemaphorePut>(operation);
}

[[nodiscard]] bool is_dynamic_callable_boundary(const Operation& operation)
{
    const auto* call = operation_get_if<Call>(&operation);
    const auto* return_operation = operation_get_if<Return>(&operation);
    return (call && call->stack.capacity == 0)
        || (return_operation && return_operation->stack.capacity == 0)
        || operation_holds<CallableFramePush>(operation)
        || operation_holds<CallableFramePop>(operation);
}

[[nodiscard]] double known_real(
    const PackedLogic4& value,
    const char* name)
{
    if (value.width() != 64U || value.is_logic9()) {
        throw std::invalid_argument {
            std::string { "STD.ENV " } + name
            + " is not a binary64 REAL"
        };
    }
    const auto word = value.low_word();
    const auto result = std::bit_cast<double>(word.aval);
    if (word.bval != 0U || !std::isfinite(result)) {
        throw std::invalid_argument {
            std::string { "STD.ENV " } + name
            + " must be a known finite REAL"
        };
    }
    return result;
}

[[nodiscard]] PackedLogic4 real_value(const double value)
{
    if (!std::isfinite(value)) {
        throw std::invalid_argument {
            "STD.ENV date/time conversion produced a non-finite REAL"
        };
    }
    return PackedLogic4::from_aval_bval(
        64U, std::bit_cast<std::uint64_t>(value), 0U);
}

[[nodiscard]] bool vhdl_path_below_root(
    const std::filesystem::path& root,
    const std::filesystem::path& candidate)
{
    auto root_part = root.begin();
    auto candidate_part = candidate.begin();
    for (; root_part != root.end(); ++root_part, ++candidate_part) {
        if (candidate_part == candidate.end()
            || *root_part != *candidate_part) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::optional<std::filesystem::path> vhdl_directory_path(
    const std::filesystem::path& root,
    const std::filesystem::path& working,
    const std::string_view text,
    std::error_code& error)
{
    error.clear();
    if (text.empty()) {
        error = std::make_error_code(std::errc::permission_denied);
        return std::nullopt;
    }
    std::filesystem::path requested;
    try {
        requested = fsim::support::path_from_utf8(text);
    } catch (const std::exception&) {
        error = std::make_error_code(std::errc::invalid_argument);
        return std::nullopt;
    }
    // An operating-system directory name (IEEE 1076-2019 16.5.6): an
    // absolute one is used as written, `..` included (owner 12-02, gate BE
    // NGF 56); a relative one is relative to the working directory. The
    // workspace root and the working directory's chain stay protected from
    // DIR_DELETEDIR by its caller.
    const bool absolute = requested.is_absolute() || requested.has_root_name();
    if (!absolute && (root.empty() || working.empty())) {
        error = std::make_error_code(std::errc::permission_denied);
        return std::nullopt;
    }
    auto candidate = absolute ? requested : working / requested;
    candidate = support::native_fs::weakly_canonical(candidate, error);
    if (error) {
        return std::nullopt;
    }
    return candidate;
}

[[nodiscard]] bool vhdl_access_denied(const std::error_code& error)
{
    return error == std::errc::permission_denied
        || error == std::errc::operation_not_permitted;
}

} // namespace fsim::runtime::simir
