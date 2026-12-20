// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "simir_execution_context.hpp"
#include "simir_execution_shared.hpp"
#include "simir_internal.hpp"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>


namespace fsim::runtime::simir {

Interpreter::Impl::Impl(
    SchedulerOptions options,
    const std::uint64_t seed)
    : scheduler(options)
    , root_seed(seed)
    , process_profile_enabled(std::getenv("FSIM_PROFILE_PROCESSES") != nullptr)
    , update_profile_enabled(std::getenv("FSIM_PROFILE_UPDATES") != nullptr)
    , commit_signal_profile_enabled(
          std::getenv("FSIM_PROFILE_COMMIT_SIGNALS") != nullptr)
    , native_phase_profile_enabled(
          std::getenv("FSIM_PROFILE_NATIVE_PHASE") != nullptr)
    , native_process_count_profile_enabled(
          std::getenv("FSIM_PROFILE_NATIVE_PROCESS_COUNTS") != nullptr)
    , native_update_profile_enabled(
          std::getenv("FSIM_PROFILE_NATIVE_UPDATES") != nullptr)
    , jit_skip_callable_frames(
          std::getenv("FSIM_JIT_SKIP_CALLABLE_FRAMES") != nullptr)
    , profile_static_cohorts_enabled(
          std::getenv("FSIM_PROFILE_STATIC_COHORTS") != nullptr)
    , profile_processes_all_enabled(
          std::getenv("FSIM_PROFILE_PROCESSES_ALL") != nullptr)
    , fanout_cohort_grouping_enabled(
          std::getenv("FSIM_DISABLE_FANOUT_COHORT_GROUPING") == nullptr)
    , static_phase_batches_enabled(
          std::getenv("FSIM_DISABLE_STATIC_PHASE_BATCH") == nullptr)
    , direct_word_commit_disabled(
          std::getenv("FSIM_DISABLE_DIRECT_WORD_COMMIT") != nullptr)
    , logic9_batch_profile_enabled(
          std::getenv("FSIM_PROFILE_LOGIC9_BATCH") != nullptr)
{
    output_hook.owner = this;
    report_hook.owner = this;
    scheduler_discard_hook = scheduler.add_discard_hook(
        this, +[](void* context) noexcept {
            static_cast<Impl*>(context)->discard_scheduler_work();
        });
    scheduler.set_slot_start_hook([this](Scheduler&) {
        if (requires_sampled_values) {
            if (sampled_value_dependency_mask.size() != signals.size()) {
                sampled_value_dependencies_unknown = true;
            }
            for (std::size_t signal = 0U;
                 signal < signals.size();
                 ++signal) {
                if ((!sampled_value_dependencies_unknown
                        && sampled_value_dependency_mask[signal] == 0U)
                    || sampled_value_in_kernel(static_cast<SignalId>(signal))) {
                    continue;
                }
                sampled_values[signal]
                    = logical_signal_value(static_cast<SignalId>(signal));
                store_sampled_value_words(static_cast<SignalId>(signal));
            }
            // The signals that sample an object's property take the
            // property's Preponed value (IEEE 1800-2023 16.5.1).
            refresh_sampled_properties(scheduler.now());
        }
        // The static kernel's Preponed values (IEEE 1800-2023 4.4.2.1): its
        // own signals' snapshot, and the copies of the host's values above.
        if (static_kernel != nullptr) {
            kernel_sampled_slot_start();
        }
        // The concurrent assertion monitors that evaluate at this time step
        // without a clock tick (IEEE 1800-2023 16.12, 16.12.14), after the
        // sampled values of the time step are taken.
        if (sva_wakes_due) {
            wake_sva_monitors();
        }
    });
}

Interpreter::Impl::~Impl()
{
    scheduler.remove_discard_hook(scheduler_discard_hook);
    // An executor may read any part of this object when it goes (the static
    // kernel's report reads the subprograms): before the members do.
    for (auto& process : processes) {
        process.executor.reset();
    }
}

void Interpreter::Impl::run_stochastic_queue(VhdlApiStorage& storage,
    const StochasticQueueOperation& operation, const SimulationTick now)
{
    const auto read_i32 = [&](const RegisterId id,
                              const std::string_view role) {
        const auto value = storage.packed(id, 32U);
        const auto word = value.low_word();
        if (value.width() != 32U || word.bval != 0) {
            storage.fail(
                std::string { "stochastic queue " } + std::string { role }
                    + " must be a known 32-bit integer");
        }
        return std::bit_cast<std::int32_t>(
            static_cast<std::uint32_t>(word.aval));
    };
    const auto write_i32 = [&](const RegisterId id, const std::int32_t value) {
        storage.write_packed(id,
            PackedLogic4::from_aval_bval(
                32U, std::bit_cast<std::uint32_t>(value), 0));
    };
    const auto write_status = [&](const std::int32_t value) {
        write_i32(operation.status, value);
    };
    const auto required = [&](const auto& value,
                              const std::string_view role) {
        if (!value) {
            storage.fail(
                std::string { "stochastic queue operation is missing " }
                    + std::string { role });
        }
        return *value;
    };
    const auto saturating_add = [](const SimulationTick lhs,
                                    const SimulationTick rhs) {
        return rhs > std::numeric_limits<SimulationTick>::max() - lhs
            ? std::numeric_limits<SimulationTick>::max()
            : lhs + rhs;
    };
    const auto queue_id = read_i32(operation.queue_id, "queue ID");

    if (operation.kind == StochasticQueueKind::initialize) {
        const auto queue_type = read_i32(
            required(operation.queue_type, "queue type"), "queue type");
        const auto maximum_length = read_i32(
            required(operation.maximum_length, "maximum length"),
            "maximum length");
        if (queue_type != 1 && queue_type != 2) {
            write_status(4);
            return;
        }
        if (maximum_length <= 0) {
            write_status(5);
            return;
        }
        if (stochastic_queues.contains(queue_id)) {
            write_status(6);
            return;
        }
        if (stochastic_queues.size()
            >= maximum_container_storage_bytes
                / sizeof(StochasticQueueState)) {
            write_status(7);
            return;
        }
        try {
            StochasticQueueState state;
            state.lifo = queue_type == 2;
            state.maximum_length
                = static_cast<std::uint32_t>(maximum_length);
            stochastic_queues.emplace(queue_id, std::move(state));
        } catch (const std::bad_alloc&) {
            write_status(7);
            return;
        }
        write_status(0);
        return;
    }

    const auto found = stochastic_queues.find(queue_id);
    if (found == stochastic_queues.end()) {
        if (operation.job_id)
            write_i32(*operation.job_id, 0);
        if (operation.information_id)
            write_i32(*operation.information_id, 0);
        if (operation.statistic_value)
            write_i32(*operation.statistic_value, 0);
        if (operation.result)
            write_i32(*operation.result, 0);
        write_status(2);
        return;
    }
    auto& queue = found->second;

    if (operation.kind == StochasticQueueKind::add) {
        if (queue.entries.size() >= queue.maximum_length) {
            write_status(1);
            return;
        }
        const auto job = read_i32(
            required(operation.job_id, "job ID"), "job ID");
        const auto information = read_i32(
            required(operation.information_id, "information ID"),
            "information ID");
        const auto maximum_entries = maximum_container_storage_bytes
            / sizeof(StochasticQueueEntry);
        std::size_t stored_entries { };
        for (const auto& [id, state] : stochastic_queues) {
            (void)id;
            if (state.entries.size() > maximum_entries - stored_entries) {
                write_status(7);
                return;
            }
            stored_entries += state.entries.size();
        }
        if (stored_entries >= maximum_entries) {
            write_status(7);
            return;
        }
        try {
            queue.entries.push_back(
                { job, information, now });
        } catch (const std::bad_alloc&) {
            write_status(7);
            return;
        }
        if (queue.last_arrival) {
            queue.total_interarrival = saturating_add(
                queue.total_interarrival,
                now - *queue.last_arrival);
        }
        queue.last_arrival = now;
        ++queue.arrivals;
        queue.maximum_occupancy = std::max<std::uint64_t>(
            queue.maximum_occupancy, queue.entries.size());
        write_status(0);
        return;
    }

    if (operation.kind == StochasticQueueKind::remove) {
        const auto job = required(operation.job_id, "job ID output");
        const auto information = required(
            operation.information_id, "information ID output");
        if (queue.entries.empty()) {
            write_i32(job, 0);
            write_i32(information, 0);
            write_status(3);
            return;
        }
        const auto entry = queue.lifo
            ? queue.entries.back()
            : queue.entries.front();
        if (queue.lifo)
            queue.entries.pop_back();
        else
            queue.entries.pop_front();
        const auto wait = now - entry.arrival;
        queue.shortest_wait = queue.shortest_wait
            ? std::min(*queue.shortest_wait, wait)
            : wait;
        queue.total_removed_wait = saturating_add(
            queue.total_removed_wait, wait);
        ++queue.removals;
        write_i32(job, entry.job_id);
        write_i32(information, entry.information_id);
        write_status(0);
        return;
    }

    if (operation.kind == StochasticQueueKind::full) {
        write_i32(
            required(operation.result, "$q_full result"),
            queue.entries.size() >= queue.maximum_length ? 1 : 0);
        write_status(0);
        return;
    }

    if (operation.kind != StochasticQueueKind::examine) {
        storage.fail("stochastic queue operation kind is invalid");
    }
    const auto code = read_i32(
        required(operation.statistic_code, "statistic code"),
        "statistic code");
    std::uint64_t statistic { };
    switch (code) {
    case 1:
        statistic = queue.entries.size();
        break;
    case 2:
        statistic = queue.arrivals > 1
            ? queue.total_interarrival / (queue.arrivals - 1U)
            : 0;
        break;
    case 3:
        statistic = queue.maximum_occupancy;
        break;
    case 4:
        statistic = queue.shortest_wait.value_or(0);
        break;
    case 5:
        for (const auto& entry : queue.entries) {
            statistic = std::max<std::uint64_t>(
                statistic, now - entry.arrival);
        }
        break;
    case 6:
        statistic = queue.removals != 0
            ? queue.total_removed_wait / queue.removals
            : 0;
        break;
    default:
        statistic = 0;
        break;
    }
    write_i32(
        required(operation.statistic_value, "statistic output"),
        std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(statistic)));
    write_status(0);
}

void Interpreter::Impl::execute_pla(
    ProcessState& process,
    const PlaEvaluate& operation)
{
    const auto& personality = read_container_object_value(operation.memory);
    const auto packed_memory
        = personality.type.element_kind == ContainerElementKind::Packed
        || personality.type.element_kind == ContainerElementKind::Scalar;
    if (!personality.type.fixed || !packed_memory
        || personality.type.dimensions.size() != 1U
        || personality.type.element_width != operation.input_width
        || personality.elements.size() != operation.output_width
        || operation.input_width == 0U || operation.output_width == 0U) {
        fail(
            process,
            "PLA personality memory must be a one-dimensional fixed packed array with one input-width word per output bit");
    }
    const auto input = process.executor
        ? process.executor->read_register(operation.input, operation.input_width)
        : get_register(process, operation.input);
    if (input.width() != operation.input_width) {
        fail(process, "PLA input register width does not match its personality");
    }
    const bool and_plane = operation.logic == PlaLogicKind::and_logic
        || operation.logic == PlaLogicKind::nand_logic;
    const bool invert = operation.logic == PlaLogicKind::nand_logic
        || operation.logic == PlaLogicKind::nor_logic;
    auto output = PackedLogic4(operation.output_width, Logic4::x);
    for (std::size_t row = 0; row < personality.elements.size(); ++row) {
        const auto& word = personality.elements[row];
        if (word.width() != operation.input_width) {
            fail(process, "PLA personality word has an invalid packed width");
        }
        auto result = and_plane ? Logic4::one : Logic4::zero;
        for (std::size_t bit = 0; bit < operation.input_width; ++bit) {
            const auto personality_bit = word.get(bit);
            std::optional<Logic4> selected;
            if (!operation.plane) {
                if (personality_bit == Logic4::one) {
                    selected = input.get(bit);
                } else if (personality_bit != Logic4::zero) {
                    selected = Logic4::x;
                }
            } else {
                switch (personality_bit) {
                case Logic4::zero:
                    selected = logic_not(input.get(bit));
                    break;
                case Logic4::one:
                    selected = input.get(bit);
                    break;
                case Logic4::x:
                    selected = Logic4::x;
                    break;
                case Logic4::z:
                    break;
                }
            }
            if (selected) {
                result = and_plane
                    ? logic_and(result, *selected)
                    : logic_or(result, *selected);
            }
        }
        if (invert) {
            result = logic_not(result);
        }
        // Fixed-array storage is declared-left first, while packed bit zero is
        // the declared-right term for the required ascending PLA profiles.
        output.set(operation.output_width - 1U - row, result);
    }
    write_process_register(process, operation.output, output);
}

void Interpreter::Impl::request_channel_update(
    const ProcessId process_id,
    const std::uint64_t channel)
{
    auto& process = get_process(process_id);
    if (!process.executor) {
        throw std::logic_error {
            "primitive-channel update requires an alternate executor"
        };
    }
    if (!pending_channel_updates.insert(channel).second) {
        return;
    }
    // SystemC primitive-channel updates belong to the co-simulated SystemC
    // kernel, which cannot be saved: a pending one refuses the save
    // (FSIM-SAVE-0004).
    auto callback = host_closure_task("SystemC primitive-channel update",
        [this, process_id, channel](Scheduler&) {
            auto& state = get_process(process_id);
            ExecutionContext context { *this, process_id };
            try {
                state.executor->update_channel(channel, context);
            } catch (...) {
                pending_channel_updates.erase(channel);
                throw;
            }
            pending_channel_updates.erase(channel);
        });
    const auto phase = scheduler.current_phase();
    if (phase
        && (*phase == SchedulerPhase::update
            || *phase == SchedulerPhase::observed
            || *phase >= SchedulerPhase::re_update)) {
        scheduler.schedule_next_delta(
            SchedulerPhase::update, channel, std::move(callback));
    } else {
        scheduler.schedule(
            SchedulerPhase::update, channel, std::move(callback));
    }
}

void Interpreter::Impl::execute_dynamic_call(
    ProcessState& process,
    const Call& operation)
{
    if (operation.stack.capacity != 0
        || operation.stack.pointer != 0
        || operation.stack.entries != 0) {
        fail(process, "dynamic call stack has fixed-register metadata");
    }
    auto& cold = process.cold();
    if (cold.dynamic_call_stack.size()
        >= maximum_container_storage_bytes / sizeof(InstructionIndex)) {
        fail(process, "dynamic call stack exceeds its owning-storage budget");
    }
    if (operation.target >= process.program().operations().size()
        || operation.return_target >= process.program().operations().size()) {
        fail(process, "call target is outside the operation stream");
    }
    cold.dynamic_call_stack.push_back(operation.return_target);
    process.pc = operation.target;
}

void Interpreter::Impl::execute_dynamic_return(
    ProcessState& process,
    const Return& operation)
{
    if (operation.stack.capacity != 0
        || operation.stack.pointer != 0
        || operation.stack.entries != 0) {
        fail(process, "dynamic call stack has fixed-register metadata");
    }
    auto& cold = process.cold();
    if (cold.dynamic_call_stack.empty()) {
        fail(process, "call-stack underflow");
    }
    const auto target = cold.dynamic_call_stack.back();
    cold.dynamic_call_stack.pop_back();
    if (target >= process.program().operations().size()) {
        fail(process, "call-stack return target is invalid");
    }
    process.pc = target;
}

namespace {

// One SubprogramCopy between an activation's frames (gate BF P1).
template <typename Frame, typename Fail>
void copy_subprogram_register(const SubprogramCopy& entry, Frame& from,
    Frame& to, const std::uint32_t source, const std::uint32_t target,
    const bool move, const Fail& fail)
{
    switch (entry.kind) {
    case SubprogramRegisterKind::packed:
        if (source >= from.registers.size() || target >= to.registers.size()) {
            fail("subprogram copy names an invalid register");
        }
        to.registers[target] = from.registers[source];
        return;
    case SubprogramRegisterKind::string:
        if (source >= from.string_registers.size()
            || target >= to.string_registers.size()) {
            fail("subprogram copy names an invalid string register");
        }
        if (move) {
            to.string_registers[target] = std::move(from.string_registers[source]);
        } else {
            to.string_registers[target] = from.string_registers[source];
        }
        return;
    case SubprogramRegisterKind::container:
        if (source >= from.container_registers.size()
            || target >= to.container_registers.size()) {
            fail("subprogram copy names an invalid container register");
        }
        if (move) {
            to.container_registers[target]
                = std::move(from.container_registers[source]);
        } else {
            to.container_registers[target] = from.container_registers[source];
        }
        return;
    }
    fail("subprogram copy has an invalid register kind");
}

} // namespace

void Interpreter::Impl::invoke_subprogram(
    ProcessState& process,
    const InvokeSubprogram& operation)
{
    if (operation.callee >= subprograms.size()) {
        fail(process, "invoked subprogram program is not in the design");
    }
    static const bool profile = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    if (profile) {
        if (invoked_subprogram_programs.size() != subprograms.size()) {
            invoked_subprogram_programs.resize(subprograms.size(), 0U);
        }
        invoked_subprogram_programs[operation.callee] = 1U;
    }
    auto& cold = process.cold();
    constexpr std::size_t maximum_depth { 2000U };
    if (cold.subprogram_activations.size() >= maximum_depth) {
        fail(process, "subprogram calls nest deeper than "
            + std::to_string(maximum_depth) + " activations");
    }
    const auto& callee = *subprograms[operation.callee];
    const ProcessProgramView program { process.cold().program(), callee };
    auto frame = std::make_shared<ProcessFrame>();
    frame->registers.assign(program.register_count(), PackedLogic4 { });
    frame->string_registers.assign(program.string_register_count(), { });
    frame->container_registers.reserve(program.container_register_count());
    for (const auto& type : process_layout_detail::ProcessLayoutAccess::view(
             program.container_register_types())) {
        frame->container_registers.push_back(default_container_register(type));
    }
    auto& caller = ensure_process_frame(process);
    const auto failure = [&](const char* message) { fail(process, message); };
    const auto& copies = operation.copies;
    for (std::size_t index { }; index < copies.size(); ++index) {
        const auto& entry = copies[index];
        if (entry.out) {
            continue;
        }
        // A container copied in and back (its out copy next) moves: the
        // caller's register is overwritten when the activation returns.
        // (An actual in a window of the caller is the register it denotes.)
        const auto from
            = resolve_frame_register(caller, entry.kind, entry.caller);
        copy_subprogram_register(entry, *from.frame, *frame, from.reg,
            entry.callee,
            entry.kind == SubprogramRegisterKind::container
                && subprogram_copy_moves(copies, index),
            failure);
    }
    // Its window registers denote the registers of the enclosing activation
    // the caller names: its own, or what its windows denote (REPLAN R4
    // static link, IEEE 1076-2008 12.1).
    if (!callee.windows.empty()) {
        if (operation.windows.size() != callee.windows.size()) {
            fail(process, "subprogram invocation binds another number of windows");
        }
        frame->windowed = &callee;
        frame->windows.reserve(callee.windows.size());
        for (std::size_t index { }; index < callee.windows.size(); ++index) {
            const auto kind = callee.windows[index].kind;
            const auto target = resolve_frame_register(
                caller, kind, operation.windows[index]);
            const auto size = kind == SubprogramRegisterKind::packed
                ? target.frame->registers.size()
                : kind == SubprogramRegisterKind::string
                ? target.frame->string_registers.size()
                : target.frame->container_registers.size();
            if (target.reg >= size) {
                fail(process, "subprogram window binds an invalid register");
            }
            frame->windows.push_back(target);
        }
    } else if (!operation.windows.empty()) {
        fail(process, "subprogram invocation binds another number of windows");
    }
    // The callee's slots denote what the caller's operands denote, resolved
    // now through the caller's binding (IEEE 1076-2008 4.2.2.3).
    const auto caller_binding = cold.signal_binding_base;
    const auto callee_binding = cold.signal_bindings.size();
    if (callee_binding > std::numeric_limits<std::uint32_t>::max()
            - operation.signals.size()) {
        fail(process, "subprogram signal bindings overflow");
    }
    for (const auto operand : operation.signals) {
        const auto signal = signal_of(process, operand);
        cold.signal_bindings.push_back(signal);
    }
    const auto caller_containers = cold.container_binding_base;
    const auto callee_containers = cold.container_bindings.size();
    if (callee_containers > std::numeric_limits<std::uint32_t>::max()
            - operation.containers.size()) {
        fail(process, "subprogram container bindings overflow");
    }
    for (const auto operand : operation.containers) {
        const auto object = container_object_of(process, operand);
        cold.container_bindings.push_back(object);
    }
    // The program runs in the process's own loop (Impl::execute) from its
    // first operation, under the process's identity; ReturnSubprogram
    // (return_subprogram) comes back here.
    // The caller's callable frames stay with its frame: a suspension inside
    // the program captures the program's own (snapshot_callable_context).
    cold.subprogram_activations.push_back(ProcessColdState::SubprogramActivation {
        std::move(process.frame), cold.invoked_program, process.pc,
        caller_binding, caller_containers, std::move(cold.callable_frames),
        std::exchange(cold.callable_frame_storage_bytes, std::size_t { }),
        cold.dynamic_call_stack.size() });
    cold.callable_frames.clear();
    cold.signal_binding_base = static_cast<std::uint32_t>(callee_binding);
    cold.container_binding_base
        = static_cast<std::uint32_t>(callee_containers);
    process.frame = std::move(frame);
    cold.invoked_program = &callee;
    process.pc = 0U;
}

SignalId Interpreter::Impl::bound_signal(
    const ProcessState& process, const SignalSlot slot) const
{
    const auto& cold = process.cold();
    const auto index = std::size_t { cold.signal_binding_base } + slot.index;
    if (cold.invoked_program == nullptr || index >= cold.signal_bindings.size()) {
        fail(process, "signal slot " + std::to_string(slot.index)
            + " has no binding in the running program");
    }
    return cold.signal_bindings[index];
}

ContainerObjectId Interpreter::Impl::bound_container(
    const ProcessState& process, const ContainerSlot slot) const
{
    const auto& cold = process.cold();
    const auto index
        = std::size_t { cold.container_binding_base } + slot.index;
    if (cold.invoked_program == nullptr
        || index >= cold.container_bindings.size()) {
        fail(process, "container slot " + std::to_string(slot.index)
            + " has no binding in the running program");
    }
    return cold.container_bindings[index];
}

void Interpreter::Impl::return_subprogram(ProcessState& process)
{
    auto& cold = process.cold();
    if (cold.invoked_program == nullptr || cold.subprogram_activations.empty()) {
        fail(process, "subprogram return outside a subprogram program");
    }
    auto activation = std::move(cold.subprogram_activations.back());
    cold.subprogram_activations.pop_back();
    cold.signal_bindings.resize(cold.signal_binding_base);
    cold.signal_binding_base = activation.signal_binding_base;
    cold.container_bindings.resize(cold.container_binding_base);
    cold.container_binding_base = activation.container_binding_base;
    const auto callee = std::move(process.frame);
    process.frame = std::move(activation.frame);
    if (!cold.callable_frames.empty()) {
        fail(process, "subprogram return inside a callable frame of its program");
    }
    cold.callable_frames = std::move(activation.callable_frames);
    cold.callable_frame_storage_bytes = activation.callable_frame_storage_bytes;
    cold.invoked_program = activation.program;
    process.pc = activation.pc;
    const auto& operations = process.program().operations();
    const auto* invoke = activation.pc < operations.size()
        ? operation_get_if<InvokeSubprogram>(
              &std::as_const(operations)[activation.pc])
        : nullptr;
    if (invoke == nullptr || callee == nullptr || process.frame == nullptr) {
        fail(process, "subprogram return without its invocation");
    }
    const auto failure = [&](const char* message) { fail(process, message); };
    // The activation's frame ends here: its results move.
    for (const auto& entry : invoke->copies) {
        if (entry.out) {
            const auto to = resolve_frame_register(
                *process.frame, entry.kind, entry.caller);
            copy_subprogram_register(entry, *callee, *to.frame,
                entry.callee, to.reg, true, failure);
        }
    }
    ++process.pc;
}

std::size_t Interpreter::Impl::callable_storage_bytes_in_use(
    const ProcessState& process,
    const ProcessState::CallableFrameState* additional_context) const
{
    auto bytes = process.cold().callable_frame_storage_bytes;
    const auto account = [&](const std::size_t amount) {
        if (bytes > maximum_container_storage_bytes
            || amount > maximum_container_storage_bytes - bytes) {
            bytes = maximum_container_storage_bytes + 1U;
            return;
        }
        bytes += amount;
    };
    account(process.cold().callable_context_storage_bytes);

    std::set<const ProcessState::CallableFrameState*> seen;
    const auto account_context = [&](
        const ProcessState::CallableFrameState* context) {
        if (context != nullptr && seen.insert(context).second) {
            account(context->storage_bytes);
        }
    };
    for (const auto& context : process.cold().escaping_callable_contexts) {
        account_context(context.get());
    }
    for (const auto& frame : process.cold().callable_frames) {
        account_context(frame.escaping_context.get());
    }
    account_context(additional_context);
    return bytes;
}

void Interpreter::Impl::push_callable_frame(
    ProcessState& process,
    const CallableFramePush& operation)
{
    if (operation.identity == 0) {
        fail(process, "automatic callable frame identity is zero");
    }
    // Writes by the owning activation after the last suspension live only in
    // the live registers. Refresh every escaping context before the callee
    // can shadow those registers, because popping the callee frame restores
    // the contexts (IEEE 1800-2017 6.21, 9.3.2: fork branches and the
    // activation that joined them observe the same automatic variables).
    if (!process.cold().escaping_callable_contexts.empty()) {
        capture_escaping_callable_contexts(process);
    }
    ProcessState::CallableFrameState frame;
    frame.identity = operation.identity;
    frame.call_depth = process.cold().dynamic_call_stack.size();
    frame.packed_ids = operation.packed;
    frame.string_ids = operation.strings;
    frame.container_ids = operation.containers;
    frame.packed.reserve(operation.packed.size());
    frame.strings.reserve(operation.strings.size());
    frame.containers.reserve(operation.containers.size());
    for (const auto register_id : operation.packed) {
        const auto value = process.executor
            ? process.executor->snapshot_register(register_id)
            : get_register(process, register_id);
        frame.storage_bytes += sizeof(PackedLogic4)
            + value.aval_words().size_bytes()
            + value.bval_words().size_bytes()
                * (value.is_logic9() ? 3U : 1U);
        frame.packed.push_back(value);
    }
    for (const auto register_id : operation.strings) {
        auto value = process.executor
            ? process.executor->read_string_register(register_id)
            : get_string_register(process, register_id);
        frame.storage_bytes += sizeof(std::string) + value.size();
        frame.strings.push_back(std::move(value));
    }
    for (const auto register_id : operation.containers) {
        auto value = process.executor
            ? std::make_shared<ContainerValue>(
                process.executor->read_container_register(register_id))
            : container_register_storage(process, register_id);
        frame.storage_bytes += sizeof(ContainerValue)
            + container_value_storage_bytes(*value);
        frame.containers.push_back(std::move(value));
    }
    const auto unavailable = callable_storage_bytes_in_use(process);
    if (unavailable > maximum_container_storage_bytes
        || frame.storage_bytes
            > maximum_container_storage_bytes - unavailable) {
        fail(process, "automatic callable frames exceed their owning-storage budget");
    }
    process.cold().callable_frame_storage_bytes += frame.storage_bytes;
    process.cold().callable_frames.push_back(std::move(frame));
    ++process.pc;
}

void Interpreter::Impl::pop_callable_frame(
    ProcessState& process,
    const CallableFramePop& operation)
{
    if (process.cold().callable_frames.empty()
        || process.cold().callable_frames.back().identity != operation.identity) {
        fail(process, "automatic callable frame stack mismatch");
    }
    const auto owner_context
        = process.cold().callable_frames.back().escaping_context;
    if (owner_context) {
        capture_callable_values(
            process, *owner_context);
    }
    std::vector<PackedLogic4> preserved_packed;
    std::vector<std::string> preserved_strings;
    std::vector<SharedContainerValue> preserved_containers;
    preserved_packed.reserve(operation.preserve_packed.size());
    preserved_strings.reserve(operation.preserve_strings.size());
    preserved_containers.reserve(operation.preserve_containers.size());
    std::size_t preserved_storage_bytes { };
    const auto account_preserved_storage = [&](const std::size_t bytes) {
        const auto unavailable = callable_storage_bytes_in_use(process);
        if (unavailable > maximum_container_storage_bytes
            || bytes > maximum_container_storage_bytes - unavailable
            || preserved_storage_bytes
                > maximum_container_storage_bytes - unavailable - bytes) {
            fail(process,
                "automatic callable results exceed their owning-storage budget");
        }
        preserved_storage_bytes += bytes;
    };
    for (const auto register_id : operation.preserve_packed) {
        auto value = process.executor
            ? process.executor->snapshot_register(register_id)
            : get_register(process, register_id);
        account_preserved_storage(
            sizeof(PackedLogic4)
            + value.aval_words().size_bytes()
            + value.bval_words().size_bytes()
                * (value.is_logic9() ? 3U : 1U));
        preserved_packed.push_back(std::move(value));
    }
    for (const auto register_id : operation.preserve_strings) {
        auto value = process.executor
            ? process.executor->read_string_register(register_id)
            : get_string_register(process, register_id);
        account_preserved_storage(sizeof(std::string) + value.size());
        preserved_strings.push_back(std::move(value));
    }
    for (const auto register_id : operation.preserve_containers) {
        auto value = process.executor
            ? std::make_shared<ContainerValue>(
                process.executor->read_container_register(register_id))
            : container_register_storage(process, register_id);
        account_preserved_storage(
            sizeof(ContainerValue) + container_value_storage_bytes(*value));
        preserved_containers.push_back(std::move(value));
    }
    auto frame = std::move(process.cold().callable_frames.back());
    process.cold().callable_frames.pop_back();
    for (std::size_t index = 0; index < frame.packed.size(); ++index) {
        if (process.executor) {
            process.executor->write_register(
                frame.packed_ids[index], frame.packed[index]);
        } else {
            get_register(process, frame.packed_ids[index])
                = std::move(frame.packed[index]);
        }
    }
    for (std::size_t index = 0; index < frame.strings.size(); ++index) {
        if (process.executor) {
            process.executor->write_string_register(
                frame.string_ids[index], frame.strings[index]);
        } else {
            get_string_register(process, frame.string_ids[index])
                = std::move(frame.strings[index]);
        }
    }
    for (std::size_t index = 0; index < frame.containers.size(); ++index) {
        if (process.executor) {
            process.executor->write_container_register(
                frame.container_ids[index], *frame.containers[index]);
        } else {
            set_container_register_storage(
                process, frame.container_ids[index],
                std::move(frame.containers[index]));
        }
    }
    process.cold().callable_frame_storage_bytes -= frame.storage_bytes;
    if (owner_context) {
        auto& contexts = process.cold().escaping_callable_contexts;
        const auto found = std::ranges::find(contexts, owner_context);
        if (found != contexts.end()) {
            contexts.erase(found);
        }
    }
    restore_escaping_callable_contexts(process);
    for (std::size_t index = 0;
        index < preserved_packed.size(); ++index) {
        if (process.executor) {
            process.executor->write_register(
                operation.preserve_packed[index], preserved_packed[index]);
        } else {
            get_register(process, operation.preserve_packed[index])
                = std::move(preserved_packed[index]);
        }
    }
    for (std::size_t index = 0;
        index < preserved_strings.size(); ++index) {
        if (process.executor) {
            process.executor->write_string_register(
                operation.preserve_strings[index], preserved_strings[index]);
        } else {
            get_string_register(process, operation.preserve_strings[index])
                = std::move(preserved_strings[index]);
        }
    }
    for (std::size_t index = 0;
        index < preserved_containers.size(); ++index) {
        if (process.executor) {
            process.executor->write_container_register(
                operation.preserve_containers[index],
                *preserved_containers[index]);
        } else {
            set_container_register_storage(
                process, operation.preserve_containers[index],
                std::move(preserved_containers[index]));
        }
    }
    capture_escaping_callable_contexts(process);
    ++process.pc;
}

void Interpreter::Impl::capture_escaping_callable_contexts(
    ProcessState& process)
{
    std::set<RegisterId> shadowed_packed;
    std::set<StringRegisterId> shadowed_strings;
    std::set<ContainerRegisterId> shadowed_containers;
    const auto& frames = process.cold().callable_frames;
    for (auto context = process.cold().escaping_callable_contexts.rbegin();
        context != process.cold().escaping_callable_contexts.rend(); ++context) {
        if (!*context) {
            fail(process, "escaping automatic callable context is null");
        }
        auto excluded_packed = shadowed_packed;
        auto excluded_strings = shadowed_strings;
        auto excluded_containers = shadowed_containers;
        std::optional<std::size_t> owner_index;
        for (std::size_t index = frames.size(); index > 0; --index) {
            if (frames[index - 1U].escaping_context == *context) {
                owner_index = index - 1U;
                break;
            }
        }
        const auto first_shadowing_frame = owner_index
            ? *owner_index + 1U
            : 0U;
        for (std::size_t index = first_shadowing_frame;
            index < frames.size(); ++index) {
            const auto& frame = frames[index];
            excluded_packed.insert(
                frame.packed_ids.begin(), frame.packed_ids.end());
            excluded_strings.insert(
                frame.string_ids.begin(), frame.string_ids.end());
            excluded_containers.insert(
                frame.container_ids.begin(), frame.container_ids.end());
        }
        capture_callable_values(
            process, **context,
            excluded_packed, excluded_strings, excluded_containers);
        shadowed_packed.insert(
            (*context)->packed_ids.begin(), (*context)->packed_ids.end());
        shadowed_strings.insert(
            (*context)->string_ids.begin(), (*context)->string_ids.end());
        shadowed_containers.insert(
            (*context)->container_ids.begin(),
            (*context)->container_ids.end());
        shadowed_packed.insert(
            excluded_packed.begin(), excluded_packed.end());
        shadowed_strings.insert(
            excluded_strings.begin(), excluded_strings.end());
        shadowed_containers.insert(
            excluded_containers.begin(), excluded_containers.end());
    }
}

void Interpreter::Impl::restore_escaping_callable_contexts(
    ProcessState& process)
{
    for (const auto& context : process.cold().escaping_callable_contexts) {
        if (!context) {
            fail(process, "escaping automatic callable context is null");
        }
        // Registers of frames above the owning activation belong to those
        // frames (IEEE 1800-2017 6.21): a callee's own locals and arguments
        // must survive the restore that follows an inner call's return.
        std::set<RegisterId> excluded_packed;
        std::set<StringRegisterId> excluded_strings;
        std::set<ContainerRegisterId> excluded_containers;
        const auto& frames = process.cold().callable_frames;
        std::size_t first_shadowing_frame { };
        for (std::size_t index = frames.size(); index > 0; --index) {
            if (frames[index - 1U].escaping_context == context) {
                first_shadowing_frame = index;
                break;
            }
        }
        for (std::size_t index = first_shadowing_frame;
            index < frames.size(); ++index) {
            excluded_packed.insert(
                frames[index].packed_ids.begin(),
                frames[index].packed_ids.end());
            excluded_strings.insert(
                frames[index].string_ids.begin(),
                frames[index].string_ids.end());
            excluded_containers.insert(
                frames[index].container_ids.begin(),
                frames[index].container_ids.end());
        }
        restore_callable_values(
            process, *context,
            excluded_packed, excluded_strings, excluded_containers);
    }
}

void Interpreter::Impl::snapshot_callable_context(ProcessState& process)
{
    if (!process.has_callable_frame_push) {
        return;
    }
    process.cold().callable_registers_suspended = false;
    process.cold().suspended_callable_context.reset();
    process.cold().callable_context_storage_bytes = 0;
    capture_escaping_callable_contexts(process);
    std::set<RegisterId> wake_result_ids;
    std::set<StringRegisterId> wake_string_result_ids;
    std::set<ContainerRegisterId> wake_container_result_ids;
    if (const auto* const dynamic_wait
        = process.cold().dynamic_wait_state_if_present()) {
        if (dynamic_wait->wait_order_result) {
            wake_result_ids.insert(*dynamic_wait->wait_order_result);
        }
        if (dynamic_wait->wait_timeout_result) {
            wake_result_ids.insert(*dynamic_wait->wait_timeout_result);
        }
    }
    if (process.cold().pending_mailbox_result) {
        wake_result_ids.insert(
            *process.cold().pending_mailbox_result);
    }
    if (process.cold().pending_mailbox_string_result) {
        wake_string_result_ids.insert(
            *process.cold().pending_mailbox_string_result);
    }
    if (process.cold().pending_mailbox_container_result) {
        wake_container_result_ids.insert(
            *process.cold().pending_mailbox_container_result);
    }
    if (process.halted) {
        process.cold().callable_registers_suspended
            = !process.cold().escaping_callable_contexts.empty();
        return;
    }
    if (process.cold().callable_frames.empty()) {
        process.cold().callable_registers_suspended
            = !process.cold().escaping_callable_contexts.empty();
        if (!process.cold().callable_registers_suspended
            || (wake_result_ids.empty()
                && wake_string_result_ids.empty()
                && wake_container_result_ids.empty())) {
            return;
        }
    }

    std::set<RegisterId> packed_ids;
    std::set<StringRegisterId> string_ids;
    std::set<ContainerRegisterId> container_ids;
    std::set<RegisterId> seen_packed;
    std::set<StringRegisterId> seen_strings;
    std::set<ContainerRegisterId> seen_containers;
    for (auto frame = process.cold().callable_frames.rbegin();
        frame != process.cold().callable_frames.rend(); ++frame) {
        for (const auto id : frame->packed_ids) {
            if (seen_packed.insert(id).second
                && (!frame->escaping_context
                    || std::ranges::find(
                           frame->escaping_context->packed_ids, id)
                        == frame->escaping_context->packed_ids.end())) {
                packed_ids.insert(id);
            }
        }
        for (const auto id : frame->string_ids) {
            if (seen_strings.insert(id).second
                && (!frame->escaping_context
                    || std::ranges::find(
                           frame->escaping_context->string_ids, id)
                        == frame->escaping_context->string_ids.end())) {
                string_ids.insert(id);
            }
        }
        for (const auto id : frame->container_ids) {
            if (seen_containers.insert(id).second
                && (!frame->escaping_context
                    || std::ranges::find(
                           frame->escaping_context->container_ids, id)
                        == frame->escaping_context->container_ids.end())) {
                container_ids.insert(id);
            }
        }
    }

    packed_ids.insert(wake_result_ids.begin(), wake_result_ids.end());
    string_ids.insert(
        wake_string_result_ids.begin(), wake_string_result_ids.end());
    container_ids.insert(
        wake_container_result_ids.begin(), wake_container_result_ids.end());
    auto snapshot = std::make_unique<ProcessState::CallableFrameState>();
    auto& context = *snapshot;
    context.packed_ids.assign(packed_ids.begin(), packed_ids.end());
    context.string_ids.assign(string_ids.begin(), string_ids.end());
    context.container_ids.assign(container_ids.begin(), container_ids.end());
    context.packed.reserve(context.packed_ids.size());
    context.strings.reserve(context.string_ids.size());
    context.containers.reserve(context.container_ids.size());
    const auto account_context_storage = [&](const std::size_t bytes) {
        const auto unavailable = callable_storage_bytes_in_use(process);
        if (unavailable > maximum_container_storage_bytes
            || bytes > maximum_container_storage_bytes - unavailable
            || context.storage_bytes
                > maximum_container_storage_bytes - unavailable - bytes) {
            fail(process,
                "suspended automatic callable context exceeds its owning-storage budget");
        }
        context.storage_bytes += bytes;
    };
    for (const auto register_id : context.packed_ids) {
        auto value = process.executor
            ? process.executor->snapshot_register(register_id)
            : get_register(process, register_id);
        account_context_storage(
            sizeof(PackedLogic4)
            + value.aval_words().size_bytes()
            + value.bval_words().size_bytes()
                * (value.is_logic9() ? 3U : 1U));
        context.packed.push_back(std::move(value));
    }
    for (const auto register_id : context.string_ids) {
        auto value = process.executor
            ? process.executor->read_string_register(register_id)
            : get_string_register(process, register_id);
        account_context_storage(sizeof(std::string) + value.size());
        context.strings.push_back(std::move(value));
    }
    for (const auto register_id : context.container_ids) {
        auto value = process.executor
            ? std::make_shared<ContainerValue>(
                process.executor->read_container_register(register_id))
            : container_register_storage(process, register_id);
        account_context_storage(
            sizeof(ContainerValue) + container_value_storage_bytes(*value));
        context.containers.push_back(std::move(value));
    }
    process.cold().callable_context_storage_bytes = context.storage_bytes;
    process.cold().suspended_callable_context = std::move(snapshot);
    process.cold().callable_registers_suspended = true;
}

void Interpreter::Impl::restore_callable_context_nonempty(ProcessState& process)
{
    restore_escaping_callable_contexts(process);
    if (!process.cold().suspended_callable_context) {
        process.cold().callable_registers_suspended = false;
        return;
    }
    auto context = std::move(*process.cold().suspended_callable_context);
    process.cold().suspended_callable_context.reset();
    process.cold().callable_context_storage_bytes = 0;
    for (std::size_t index = 0; index < context.packed.size(); ++index) {
        if (process.executor) {
            process.executor->write_register(
                context.packed_ids[index], context.packed[index]);
        } else {
            get_register(process, context.packed_ids[index])
                = std::move(context.packed[index]);
        }
    }
    for (std::size_t index = 0; index < context.strings.size(); ++index) {
        if (process.executor) {
            process.executor->write_string_register(
                context.string_ids[index], context.strings[index]);
        } else {
            get_string_register(process, context.string_ids[index])
                = std::move(context.strings[index]);
        }
    }
    for (std::size_t index = 0; index < context.containers.size(); ++index) {
        if (process.executor) {
            process.executor->write_container_register(
                context.container_ids[index], *context.containers[index]);
        } else {
            set_container_register_storage(
                process, context.container_ids[index],
                std::move(context.containers[index]));
        }
    }
    process.cold().callable_registers_suspended = false;
}

bool Interpreter::clear_process_executor(const ProcessId process)
{
    if (impl_->started) {
        return false;
    }
    auto& state = impl_->get_process(process);
    impl_->advance_process_executor_generation(state);
    state.executor.reset();
    state.cold().deferred_executor.reset();
    return true;
}

void Interpreter::Impl::prepare_deferred_executor_callback(
    ProcessState& process)
{
    const auto& deferred = process.cold().deferred_executor;
    if (!started || !deferred
        || deferred->contract.callbacks_observation_safe) {
        return;
    }
    // Public deferred callbacks can inspect or mutate any signal. Prepare the
    // complete observable state before each callout; a previous ready() call
    // is not a durable guarantee about the next call or the later take().
    prepare_callback_observation();
}

bool Interpreter::Impl::deferred_executor_ready(ProcessState& process)
{
    const auto& deferred = process.cold().deferred_executor;
    if (!deferred) {
        return false;
    }
    prepare_deferred_executor_callback(process);
    return deferred->ready();
}

void Interpreter::Impl::install_deferred_executor(ProcessState& process)
{
    auto& deferred = process.cold().deferred_executor;
    if (!deferred) {
        throw std::logic_error {
            "deferred SimIR process executor registration is missing"
        };
    }
    if (!deferred->prepared_executor) {
        prepare_deferred_executor_callback(process);
        auto executor = deferred->take();
        if (!executor) {
            throw std::logic_error {
                "deferred SimIR process executor produced a null executor"
            };
        }
        deferred->prepared_executor = std::move(executor);
    }
    auto& executor = *deferred->prepared_executor;
    const auto* actual_access = executor.program_access_binding();
    const auto program = process.program();
    const bool access_matches = deferred->contract.expected_access
        && actual_access
        && program.matches_registered_binding(
            process.id, *deferred->contract.expected_access)
        && program.matches_registered_binding(process.id, *actual_access)
        && deferred->contract.expected_access->same_execution_binding(
            *actual_access);
    if (!access_matches) {
        deferred->access_binding_rejected = true;
    }
    if (started && !access_matches) {
        // The graph may have trusted the deferred registration before the
        // actual executor was constructed. Revoke and materialize every
        // hidden dependency before any unverified executor code can run.
        prepare_callback_observation();
    }
    if (process.frame) {
        for (std::size_t register_index = 0;
             register_index < process.frame->registers.size();
             ++register_index) {
            const auto& value = process.frame->registers[register_index];
            if (value.width() != 0) {
                executor.write_register(
                    static_cast<RegisterId>(register_index), value);
            }
        }
        for (std::size_t register_index = 0;
             register_index < process.frame->string_registers.size();
             ++register_index) {
            executor.write_string_register(
                static_cast<StringRegisterId>(register_index),
                process.frame->string_registers[register_index]);
        }
        for (std::size_t register_index = 0;
             register_index < process.frame->container_registers.size();
             ++register_index) {
            executor.write_container_register_storage(
                static_cast<ContainerRegisterId>(register_index),
                process.frame->container_registers[register_index]);
        }
    } else {
        const auto container_register_types
            = process_layout_detail::ProcessLayoutAccess::view(
                process.program().container_register_types());
        for (std::size_t register_index = 0;
             register_index < container_register_types.size();
             ++register_index) {
            executor.write_container_register_storage(
                static_cast<ContainerRegisterId>(register_index),
                default_container_register(
                    container_register_types[register_index]));
        }
    }
    advance_process_executor_generation(process);
    executor.redirect(process.pc);
    process.executor = std::move(deferred->prepared_executor);
    process.cold().deferred_executor.reset();
    process.frame.reset();
}

[[nodiscard]] bool Interpreter::Impl::handle_executor_resume(
    ProcessState& process, const ProcessResumeResult& boundary)
{
    if (boundary.external.kind != ExternalSuspendKind::simir_boundary) {
        handle_external_boundary(
            process,
            boundary.instruction,
            boundary.next_instruction,
            boundary.external);
        snapshot_callable_context(process);
        return false;
    }
    const auto* operation
        = boundary.instruction < process.program().operations().size()
        ? &std::as_const(process.program().operations())[boundary.instruction]
        : nullptr;
    if (native_process_count_profile_enabled && operation) {
        ++native_process_simir_boundary_groups[operation->storage.index()];
        if (const auto* scheduling = std::get_if<SchedulingOperationGroup>(
                &operation->storage)) {
            ++native_process_scheduling_boundaries[
                scheduling->storage.index()];
        }
    }
    const bool debug_boundary
        = operation && operation_holds<DebugPoint>(*operation);
    const bool class_boundary
        = operation && is_class_execution_boundary(*operation);
    const bool immediate_process_boundary
        = operation && is_immediate_process_boundary(*operation);
    const bool synchronization_boundary
        = operation && is_synchronization_boundary(*operation);
    const bool callable_boundary
        = operation && is_dynamic_callable_boundary(*operation);
    handle_boundary(
        process, boundary.instruction, boundary.next_instruction);
    if ((class_boundary || callable_boundary || immediate_process_boundary
            || (synchronization_boundary
                && process.status == ProcessStatus::running
                && !process.queued))
        && !scheduler.stop_requested()) {
        return true;
    }
    if (!debug_boundary || scheduler.stop_requested()) {
        snapshot_callable_context(process);
        return false;
    }
    return true;
}

void Interpreter::Impl::execute_static_cohort(
    const std::span<const ProcessId> process_ids)
{
    struct PendingSuffix {
        Impl& owner;
        std::span<const ProcessId> members;
        std::size_t next { };

        ~PendingSuffix()
        {
            for (std::size_t index = next; index < members.size(); ++index) {
                const auto id = members[index];
                if (id < owner.processes.size()) {
                    owner.processes[id].queued = false;
                }
            }
        }
    } pending { *this, process_ids };

    if (process_ids.size() < 2U || process_profile_enabled) {
        for (std::size_t index = 0; index < process_ids.size(); ++index) {
            if (scheduler.stop_requested()) {
                break;
            }
            const auto id = process_ids[index];
            auto& state = get_process(id);
            state.queued = false;
            pending.next = index + 1U;
            state.waiting_on_static = false;
            remove_dynamic_wait(state);
            execute(id);
        }
        return;
    }

    if (scheduler.stop_requested()) {
        return;
    }
    for (const auto id : process_ids) {
        auto& state = get_process(id);
        restore_callable_context(state);
        if (!state.executor && state.cold().deferred_executor
            && can_install_deferred_executor(state)
            && deferred_executor_ready(state)) {
            install_deferred_executor(state);
        }
    }

    std::vector<ExecutionContext> nested_overflow_contexts;
    std::vector<ProcessCohortResumeEntry> nested_overflow_entries;
    const bool use_shared_overflow_scratch
        = !cohort_overflow_scratch_in_use;
    if (use_shared_overflow_scratch) {
        cohort_overflow_scratch_in_use = true;
    }
    auto& overflow_contexts = use_shared_overflow_scratch
        ? cohort_overflow_contexts : nested_overflow_contexts;
    auto& overflow_entries = use_shared_overflow_scratch
        ? cohort_overflow_entries : nested_overflow_entries;
    struct ClearOverflow {
        std::vector<ExecutionContext>& contexts;
        std::vector<ProcessCohortResumeEntry>& entries;
        bool& in_use;
        bool borrowed;

        ~ClearOverflow()
        {
            entries.clear();
            contexts.clear();
            if (borrowed) {
                in_use = false;
            }
        }
    } clear_overflow {
        overflow_contexts, overflow_entries,
        cohort_overflow_scratch_in_use, use_shared_overflow_scratch
    };
    std::size_t begin = 0U;
    while (begin < process_ids.size() && !scheduler.stop_requested()) {
        auto* const state = &get_process(process_ids[begin]);
        if (state->suspended || state->halted || !state->executor) {
            state->queued = false;
            pending.next = begin + 1U;
            state->waiting_on_static = false;
            remove_dynamic_wait(*state);
            execute(state->id);
            ++begin;
            continue;
        }

        const auto* const cohort_domain
            = state->executor->cohort_domain();
        const bool state_aware_cohort
            = state->executor->cohort_manages_process_state();
        if (cohort_domain == nullptr) {
            state->queued = false;
            pending.next = begin + 1U;
            state->waiting_on_static = false;
            remove_dynamic_wait(*state);
            execute(state->id);
            ++begin;
            continue;
        }
        auto end = begin + 1U;
        while (end < process_ids.size()) {
            const auto& candidate = get_process(process_ids[end]);
            if (candidate.suspended || candidate.halted
                || !candidate.executor
                || candidate.executor->cohort_domain() != cohort_domain
                || candidate.executor->cohort_manages_process_state()
                    != state_aware_cohort) {
                break;
            }
            ++end;
        }
        if (end - begin < 2U) {
            state->queued = false;
            pending.next = end;
            state->waiting_on_static = false;
            remove_dynamic_wait(*state);
            execute(state->id);
            begin = end;
            continue;
        }

        const auto count = end - begin;
        if (!state_aware_cohort) {
            for (auto index = begin; index < end; ++index) {
                auto& member = get_process(process_ids[index]);
                member.queued = false;
                member.waiting_on_static = false;
                remove_dynamic_wait(member);
            }
            pending.next = end;
        }
        overflow_contexts.clear();
        overflow_entries.clear();
        overflow_contexts.reserve(count);
        overflow_entries.reserve(count);
        for (auto index = begin; index < end; ++index) {
            auto& member = get_process(process_ids[index]);
            if (!state_aware_cohort) {
                member.status = ProcessStatus::running;
            }
            overflow_contexts.emplace_back(*this, member.id);
            overflow_entries.push_back({
                member.executor.get(),
                &overflow_contexts.back(),
                member.pc,
                { },
                { },
                &member.queued,
                &member.waiting_on_static,
                &member.status
            });
        }
        std::span<ProcessCohortResumeEntry> entries = overflow_entries;
        const auto executed
            = entries.front().executor->resume_cohort(entries);
        if (native_phase_profile_enabled) {
            ++native_phase_profile_cohort_resumes;
            native_phase_profile_cohort_members += executed;
        }
        if (executed > entries.size()) {
            throw std::logic_error {
                "process cohort executor returned an invalid activation count"
            };
        }
        if (state_aware_cohort) {
            pending.next = begin + executed;
        }
        if (native_process_count_profile_enabled) {
            for (std::size_t offset = 0; offset < executed; ++offset) {
                const auto id = process_ids[begin + offset];
                if (id >= native_process_resume_counts.size()) {
                    const auto size = static_cast<std::size_t>(id) + 1U;
                    native_process_resume_counts.resize(size);
                    native_process_single_resume_counts.resize(size);
                    native_process_single_static_wait_counts.resize(size);
                    native_process_cohort_resume_counts.resize(size);
                    native_process_cohort_static_wait_counts.resize(size);
                    native_process_word_fanout_ready_counts.resize(size);
                }
                ++native_process_resume_counts[id];
                ++native_process_cohort_resume_counts[id];
                ++native_process_cohort_boundary_counts[
                    external_suspension_profile_index(
                        entries[offset].result.external.kind)];
                if (is_static_wait_suspension(
                        entries[offset].result.external.kind)) {
                    ++native_process_cohort_static_wait_counts[id];
                }
            }
        }
        if (executed == 0U) {
            state->queued = false;
            pending.next = begin + 1U;
            state->waiting_on_static = false;
            remove_dynamic_wait(*state);
            execute(state->id);
            ++begin;
            continue;
        }

        std::size_t local = 0U;
        for (; local < executed; ++local) {
            auto* const member
                = &get_process(process_ids[begin + local]);
            if (entries[local].failure) {
                std::rethrow_exception(entries[local].failure);
            }
            if (handle_executor_resume(*member, entries[local].result)) {
                execute(member->id);
            }
            if (scheduler.stop_requested()) {
                return;
            }
        }
        begin += local;
        pending.next = begin;
    }
}

} // namespace fsim::runtime
