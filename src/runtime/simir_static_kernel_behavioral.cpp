// SPDX-License-Identifier: Apache-2.0
//
// Engine v4 behavioral tier (docs/simulation-engine-v4-progress.md §4b):
// testbench processes run inside the static kernel as resumable threads. A
// thread runs until it suspends on a delay, a dynamic or static wait, a fork
// join, a halt or $finish; waits on kernel-owned slots and on host inputs, and
// delays on a kernel timer queue, make it ready again.
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/file_scanning.hpp"
#include "fsim/runtime/foreign_call_process.hpp"
#include "simir_container_ops.hpp"
#include "simir_execution_shared.hpp"
#include "simir_static_kernel_compiled_internal.hpp"
#include "simir_static_kernel_state.hpp"

#include "fsim/runtime/output_format.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/string_methods.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/systemverilog_string.hpp"

#include <boost/container/small_vector.hpp>

#include <algorithm>
#include <cxxabi.h>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <bit>
#include <list>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

using namespace static_kernel_detail;

namespace {

/// A member's register value kind (a register the program lists no kind
/// for is four-valued, as register_operand reads it).
template <typename MemberState>
ValueKind register_kind(const MemberState& member, const RegisterId reg)
{
    return reg < member.register_kinds.size() ? member.register_kinds[reg]
                                              : ValueKind::logic4;
}

/// A signal assignment's operation type (REPLAN R3 step 4d): a signal
/// operation that is no read, attribute, force or release.
template <typename T>
constexpr bool signal_assignment_operation
    = operation_group_contains_v<T, SignalOperationGroup>
    && !std::is_same_v<T, ReadSignal> && !std::is_same_v<T, SignalEvent>
    && !std::is_same_v<T, SignalLastValue> && !std::is_same_v<T, SignalLastEvent>
    && !std::is_same_v<T, SignalActive> && !std::is_same_v<T, SignalLastActive>
    && !std::is_same_v<T, SignalDriving> && !std::is_same_v<T, SignalDrivingValue>
    && !std::is_same_v<T, ReadSimulationTime> && !std::is_same_v<T, VitalDelay>
    && !std::is_same_v<T, EventArrayElement> && !std::is_same_v<T, ForceSignalSlice>
    && !std::is_same_v<T, ReleaseSignalSlice>;

/// Whether a projected assignment makes transactions after the current delta
/// (a delay, a rejection limit, transport delay, or a waveform), so its
/// driver may hold pending transactions (IEEE 1076-2008 10.5.2.2).
template <typename T>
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

/// A halt that ends a program's activation and its invoking thread (a run-time
/// check's, after its failure report); $exit ends threads of its own
/// (behavioral_boundary) and keeps the thread path.
[[nodiscard]] bool halt_ends_activation(const Operation& operation)
{
    const auto* halt = operation_get_if<Halt>(&operation);
    return halt != nullptr && !halt->program_exit;
}

/// A STOP or FINISH (IEEE 1076-2008 16.5; $stop, $finish) a direct
/// activation reaches: it continues on a thread from there
/// (run_program_direct), which pauses or ends with the run (Q-H4-OWNER-3).
[[nodiscard]] bool stop_deoptimizes(const Operation& operation)
{
    return operation_holds<Pause>(operation) || operation_holds<Stop>(operation);
}

/// An operation's type name without its namespaces, for verify messages.
std::string operation_type_name(const Operation& operation)
{
    return visit_operation([](const auto& op) {
        int status = 0;
        char* name = abi::__cxa_demangle(typeid(op).name(), nullptr, nullptr, &status);
        std::string text = name != nullptr ? name : "?";
        std::free(name);
        return text.substr(text.rfind(':') + 1U);
    }, operation);
}

} // namespace

/// A member's string registers (KernelString) lent to a reference routine
/// that reads and writes std::string in place (ContainerRegisterAccess,
/// FileOperationStorage, DpiFrame): each register the routine names is
/// copied once, so the routine reads its own writes, and give_back stores
/// the copies that changed back in the registers. The owner gives back at
/// the end of the operation; its destructor gives back what is still lent
/// when the operation failed (the run then fails with the operation's
/// error).
class Interpreter::Impl::StaticKernel::StringRegisterLoan {
public:
    StringRegisterLoan() = default;
    StringRegisterLoan(const StringRegisterLoan&) = delete;
    StringRegisterLoan& operator=(const StringRegisterLoan&) = delete;
    ~StringRegisterLoan()
    {
        try {
            give_back();
        } catch (...) {
            // Only while the failed operation's exception propagates.
        }
    }
    /// The lent copy of `target`, when the operation has one.
    [[nodiscard]] const std::string* lent(const KernelString& target) const noexcept
    {
        for (const auto& entry : entries_) {
            if (entry.target == &target) {
                return &entry.text;
            }
        }
        return nullptr;
    }
    [[nodiscard]] std::string& lend(KernelString& target)
    {
        for (auto& entry : entries_) {
            if (entry.target == &target) {
                return entry.text;
            }
        }
        entries_.push_back({ &target, target.str() });
        return entries_.back().text;
    }
    void give_back()
    {
        while (!entries_.empty()) {
            auto& entry = entries_.front();
            if (*entry.target != entry.text) {
                *entry.target = entry.text;
            }
            entries_.pop_front();
        }
    }

private:
    struct Entry {
        KernelString* target;
        std::string text;
    };
    /// A list: lent strings keep their addresses, and an operation that
    /// lends nothing allocates nothing (a std::deque allocates when built;
    /// REPLAN C3d: one per generic container operation).
    std::list<Entry> entries_;
};

std::uint32_t Interpreter::Impl::StaticKernel::spawn_thread(
    const std::uint32_t member, const std::uint32_t pc,
    const std::uint32_t parent, const std::uint32_t group,
    const std::uint32_t fork_site, const bool isolated)
{
    std::uint32_t index { };
    if (!free_threads_.empty()) {
        index = free_threads_.back();
        free_threads_.pop_back();
    } else {
        index = static_cast<std::uint32_t>(threads_.size());
        threads_.emplace_back();
    }
    auto& thread = threads_[index];
    const auto epoch = thread.epoch + 1U;
    // Reset in place so the vectors keep the capacity release_thread left.
    thread.call_stack.clear();
    thread.frames.clear();
    thread.frame_bytes = 0U;
    thread.saved_arrays.clear();
    thread.saved_array_marks.clear();
    thread.contexts.clear();
    thread.isolated.reset();
    thread.children = 0U;
    thread.child_records = 0U;
    thread.ended_record = false;
    thread.waiting_children = false;
    thread.detached = false;
    thread.handle = false;
    thread.suspended = false;
    thread.suspended_wake = false;
    thread.suspended_running = false;
    thread.entered = false;
    thread.random_state = 0U;
    thread.queued = false;
    thread.reclaim = false;
    thread.deadline.reset();
    thread.timeout_result.reset();
    thread.delivered.clear();
    thread.stack.clear();
    thread.last_point = no_slot;
    thread.last_point_member = no_slot;
    thread.debug_process = no_slot;
    thread.member = member;
    thread.pc = pc;
    thread.parent = parent;
    thread.group = group;
    thread.fork_site = fork_site;
    thread.fork_depth = parent == no_slot ? 0U : running_call_depth(members_[member]);
    thread.epoch = epoch;
    thread.alive = true;
    thread.order = members_[member].process;
    if (parent == no_slot) {
        members_[member].root_thread = index;
        thread.generation = static_cast<std::uint32_t>(
            impl_.processes.generation(members_[member].process));
    } else {
        if (impl_.next_process_generation == 0U) {
            throw std::overflow_error { "SimIR process generation overflow" };
        }
        thread.generation = impl_.next_process_generation++;
    }
    if (parent != no_slot) {
        ++threads_[parent].child_records;
        // A fork child is a process of its own, numbered after the processes
        // that exist (Interpreter::spawn_fork): its updates and its place in
        // a round follow that number.
        const auto id = static_cast<ProcessId>(
            std::max(impl_.processes.size(), next_child_process_));
        next_child_process_ = static_cast<std::size_t>(id) + 1U;
        thread.order = id;
        // Seeded with the next value of the forking thread's generator (IEEE
        // 1800-2023 18.14.1): the running member's live stream.
        thread.random_state = Impl::next_random(*random_state_table()[member]);
        child_threads_[id] = index;
        if (members_[member].thread_contexts) {
            // The activation the fork runs in escapes: the child shares it,
            // and those its parent shares, holding their current values
            // (Interpreter::spawn_fork).
            store_contexts(parent);
            auto& inherited = threads_[parent].contexts;
            if (!inherited.empty()) {
                inherited.back()->escaping = true;
            }
            for (const auto& context : inherited) {
                if (context->escaping) {
                    threads_[index].contexts.push_back(context);
                }
            }
        }
        if (isolated) {
            // Fork isolate_register_frame: the child starts from a copy of
            // the frame the forking thread runs with (Interpreter::
            // spawn_fork's frame copy).
            threads_[index].isolated = std::make_shared<CallableContext>(
                whole_frame(members_[member]));
        }
        if (debug_points_) {
            thread.debug_process = id;
            debug_children_[id] = member;
        }
    }
    // A program's activation runs on a thread of its own as a part of the
    // invoking thread's step: no thread of its own for the debugger (a fork
    // inside it is one).
    if (debug_points_ && impl_.execution_point_hook
        && (parent != no_slot || members_[member].subprogram == no_slot)) {
        notify_thread(index, ExecutionPointKind::thread_start);
    }
    return index;
}

void Interpreter::Impl::StaticKernel::notify_thread(
    const std::uint32_t index, const ExecutionPointKind kind)
{
    const auto& thread = threads_[index];
    const auto& member = members_[thread.member];
    // A thread is identified as its debugger process is: a member's own by
    // the member's process, a fork child by its number.
    const auto identity = [&](const Thread& value) {
        return value.debug_process != no_slot ? value.debug_process
                                              : members_[value.member].process;
    };
    std::optional<ProcessId> parent;
    if (kind == ExecutionPointKind::thread_start && thread.parent != no_slot) {
        parent = identity(threads_[thread.parent]);
    }
    // A new thread's origin is its first statement; a thread that ended or
    // resumed reports the point it last passed.
    SourceLocation source;
    std::string scope;
    const auto operation_count = member.operations().size();
    const auto pc = thread.pc;
    const auto take = [&](const std::uint32_t at) {
        const auto* point = operation_get_if<DebugPoint>(&member.operations()[at]);
        if (point == nullptr || !debug_point_executable(point->kind)
            || point->kind == DebugPointKind::block_exit
            || point->kind == DebugPointKind::frame_entry
            || point->kind == DebugPointKind::frame_exit
            || point->kind == DebugPointKind::class_constructed
            || point->kind == DebugPointKind::assertion_pass
            || point->kind == DebugPointKind::assertion_fail
            || point->kind == DebugPointKind::call_value) {
            return false;
        }
        source = point->source;
        scope = point->scope.str();
        return true;
    };
    if (kind == ExecutionPointKind::thread_start) {
        for (std::uint32_t at = pc; at < operation_count && at < pc + 8U
             && !take(at); ++at) {
        }
    } else if (thread.last_point_member != no_slot) {
        const auto& last = members_[thread.last_point_member];
        if (thread.last_point < last.operations().size()) {
            if (const auto* point
                = operation_get_if<DebugPoint>(&last.operations()[thread.last_point])) {
                source = point->source;
                scope = point->scope.str();
            }
        }
    } else if (thread.last_point < operation_count) {
        take(thread.last_point);
    }
    const auto frame_program = point_frame_program(thread.member);
    impl_.notify_execution_point(identity(thread), member.process,
        frame_program ? member_program(thread.member) : program_of(member),
        static_cast<InstructionIndex>(
            pc < member.origin.size() ? member.origin[pc] : pc),
        kind, source, scope, { }, parent, nullptr,
        frame_program ? &*frame_program : nullptr);
}

void Interpreter::Impl::StaticKernel::ready_thread(const std::uint32_t index)
{
    auto& thread = threads_[index];
    if (!thread.alive || thread.queued) {
        return;
    }
    if (const auto phase = members_[thread.member].phase;
        phase != SchedulerPhase::active) {
        // A wake schedules the process in its own region (the reference's
        // execution phase; IEEE 1800-2023 4.4.2), at its stable order among
        // that region's processes.
        ready_thread_in(index, phase);
        return;
    }
    // A resumed thread abandons every other registration of its wait.
    ++thread.epoch;
    thread.queued = true;
    if (members_[thread.member].vhdl) {
        // A VHDL thread woken by SystemVerilog work resumes in the drain's
        // Active region, before its nonblocking updates (S16); one woken by
        // a VHDL update resumes in the next delta cycle (IEEE 1076-2019
        // 14.7.5.3), with the VHDL members of the next round.
        (sv_draining_ && !committing_round_ ? sv_woken_threads_
                                            : vhdl_ready_threads_)
            .push_back(index);
        return;
    }
    if (committing_round_) {
        // Woken by a VHDL commit: it runs in the next delta.
        deferred_threads_.push_back(index);
        return;
    }
    ready_threads_.push_back(index);
    if (hosted_running_region_) {
        // Woken from a later region's run (a thread there ended a fork,
        // say): the host runs the kernel's Active work again, as
        // enqueue_hosted does for a hosted process.
        impl_.queue_active_current(host_process_);
    }
}

void Interpreter::Impl::StaticKernel::ready_thread_in(const std::uint32_t index,
    const SchedulerPhase phase)
{
    auto& thread = threads_[index];
    if (!thread.alive || thread.queued) {
        return;
    }
    // A resumed thread abandons every other registration of its wait.
    ++thread.epoch;
    thread.queued = true;
    HostedReady ready;
    ready.order = thread.order;
    ready.process = members_[thread.member].process;
    ready.thread = index;
    ready.phase = phase;
    push_hosted_region(ready);
}

void Interpreter::Impl::StaticKernel::prepare_behavioral()
{
    slot_waitable_.resize(slots_.size(), 0U);
    slot_wait_seen_.assign(slots_.size(), Logic4::x);
    slot_waiters_.resize(slots_.size());
    input_waiters_.resize(inputs_.size());
}

void Interpreter::Impl::StaticKernel::arm_behavioral()
{
    // The edge baseline of every waited slot is the value the declaration
    // initializers left (they ran before this): an initializer is
    // initialization, not an event (IEEE 1800-2023 6.8).
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        if (slot_waitable_[slot] != 0U) {
            slot_wait_seen_[slot] = slot_edge_bit(slot);
        }
    }
    // A process that begins at its static wait is armed before any other
    // time-zero procedure runs, as the host scheduler arms its processes
    // (Interpreter::start): it then sees the changes the once members
    // (initial blocks) make, but not the declaration initializers, which
    // ran before it is armed (IEEE 1800-2023 6.8, 6.21). This is the one
    // fixed order fsim uses for that time-zero race (IEEE 1800-2023 4.7,
    // 9.2; engine-v4-semantics S18). A VHDL process that begins at its wait
    // (a port conversion that is not evaluated at initialization) is armed
    // the same way, so an SV update of time zero reaches it (IEEE 1076-2019
    // 14.7.5.2: initialization runs every process until it suspends).
    // A process that is not initialized (an implicit signal's driver, IEEE
    // 1076-2019 16.2.4) is armed the same way without running: it waits on
    // its static sensitivity and runs from its first operation when that
    // wakes it (Interpreter::add_process, waiting_on_static).
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        auto& member = members_[index];
        if (member.kind != StaticKernelMemberKind::behavioral
            || member.start_late || member.final_block
            || member.package_startup || member.resolver
            || member.wait_sensitivity.empty()
            || member.operations().empty()) {
            continue;
        }
        if (member.start_waiting) {
            if (trace_) {
                std::cerr << "fsim-kernel-trace: arm "
                          << impl_.processes.program_view(member.process).name()
                          << '\n';
            }
            member.prearmed = true;
            wait_on(spawn_thread(index, 0U, no_slot, no_slot),
                member.wait_sensitivity);
            continue;
        }
        if (!operation_holds<WaitSensitivity>(member.operations().front())) {
            continue;
        }
        member.prearmed = true;
        const auto thread = spawn_thread(index, 0U, no_slot, no_slot);
        run_thread(thread);
    }
}

void Interpreter::Impl::StaticKernel::run_behavioral_initializers()
{
    // A declaration initializer that is a thread member (one that allocates
    // through a class constructor, say) sets its static variable before any
    // initial or always procedure starts (IEEE 1800-2023 6.8, 10.5), as
    // run_hosted_initializers does for hosted ones: it runs here, in process
    // order, ahead of the once members and the threads.
    std::vector<std::uint32_t> initializers;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        if (member.kind != StaticKernelMemberKind::behavioral || member.vhdl
            || member.prearmed || member.start_late || member.final_block
            || member.package_startup || member.resolver
            || member.operations().empty()) {
            continue;
        }
        // A member's host process is dormant, its initialize flag cleared
        // (ElaboratedDesign): its startup phase says what it is.
        if (member_program(index).startup_phase()
            == ProcessStartupPhase::declaration_initializer) {
            initializers.push_back(index);
        }
    }
    std::ranges::stable_sort(initializers, std::less { },
        [&](const std::uint32_t member) { return members_[member].process; });
    // Their writes are initialization, no transaction and no event
    // (settle_declaration_initializer_write).
    const InitializationWriteScope initialization { impl_ };
    for (const auto index : initializers) {
        if (trace_) {
            std::cerr << "fsim-kernel-trace: initialize "
                      << member_program(index).name() << '\n';
        }
        // start_behavioral does not start it again.
        members_[index].prearmed = true;
        run_thread(spawn_thread(index, 0U, no_slot, no_slot));
    }
}

void Interpreter::Impl::StaticKernel::release_time_zero_hold()
{
    if (!std::exchange(hold_time_zero_, false)) {
        return;
    }
    // A kernel whose first activation has not run starts every member in
    // that activation.
    if (behavioral_ && initialized_) {
        start_behavioral();
    }
}

void Interpreter::Impl::StaticKernel::start_behavioral()
{
    // Held (Interpreter::start_holding_time_zero): no member starts until
    // release_time_zero_hold(). A generated service process is never a
    // member: the planner hosts a process that does not start with the
    // design (not_initialized), so the hosted tier arms and runs it.
    if (hold_time_zero_) {
        return;
    }
    // Every behavioral process starts at time zero in the Active region,
    // like its reference process; one that the scheduler starts a delta late
    // (systemverilog_late_starters) starts in the next delta. An always_comb
    // or always_latch starts after every other procedure has started (IEEE
    // 1800-2023 9.2.2.2.2), as the scheduler orders it (queue_at).
    for (const bool after_procedures : { false, true }) {
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            const auto& member = members_[index];
            // (A shared subprogram program's member runs only invoked.)
            if (member.kind != StaticKernelMemberKind::behavioral
                || member.prearmed || member.final_block
                || member.package_startup || member.resolver
                || member.subprogram != no_slot
                || (member.after_procedures && !member.vhdl)
                    != after_procedures) {
                continue;
            }
            if (trace_) {
                std::cerr << "fsim-kernel-trace: start "
                          << impl_.processes.program_view(member.process).name()
                          << (member.start_late ? " late" : "") << '\n';
            }
            if (member.start_late) {
                late_members_.push_back(index);
            } else if (member.vhdl && member.phase == SchedulerPhase::postponed) {
                // A postponed process initializes with the others (IEEE
                // 1076-2019 14.7.5.2), in the first round's VHDL work.
                const auto thread = spawn_thread(index, 0U, no_slot, no_slot);
                ++threads_[thread].epoch;
                threads_[thread].queued = true;
                vhdl_ready_threads_.push_back(thread);
            } else {
                ready_thread(spawn_thread(index, 0U, no_slot, no_slot));
            }
        }
    }
    if (!late_members_.empty()) {
        late_start_armed_ = true;
        // A SystemVerilog kernel's late activation is queued by
        // Interpreter::start like the reference's late starters, in the
        // generic pass of the first delta (queue_late_start).
        yield_requested_ = yield_requested_ || mixed_ || vhdl_;
    }
}

void Interpreter::Impl::StaticKernel::start_late_members()
{
    late_start_armed_ = false;
    for (const auto index : std::exchange(late_members_,
             std::vector<std::uint32_t> { })) {
        ready_thread(spawn_thread(index, 0U, no_slot, no_slot));
    }
}

void Interpreter::Impl::StaticKernel::queue_late_start(const ProcessId order)
{
    // The reference queues each late starter for the next delta before the
    // run (Interpreter::start), which is the generic pass of the first delta.
    struct KernelLateStartTask {
        Interpreter::Impl* owner { };
        ProcessId host { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelLateStartTask,
        +[](Scheduler&, const KernelLateStartTask& scheduled) {
            auto& kernel = *scheduled.owner->static_kernel;
            kernel.late_start_due_ = true;
            bool yielded { };
            try {
                yielded = kernel.activate();
            } catch (...) {
                kernel.late_start_due_ = false;
                throw;
            }
            kernel.late_start_due_ = false;
            if (yielded) {
                scheduled.owner->queue_next_delta(scheduled.host);
            }
        }>(KernelLateStartTask { &impl_, host_process_ });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.late_start", task.invoke), true);
    static_cast<void>(registered_kind);
    impl_.scheduler.schedule_internal_next_delta(
        SchedulerPhase::active, StableOrder { order }, task);
}

std::optional<ProcessId>
Interpreter::Impl::StaticKernel::first_late_process() const
{
    if (mixed_ || vhdl_) {
        return std::nullopt;
    }
    std::optional<ProcessId> first;
    for (const auto& member : members_) {
        if (member.kind == StaticKernelMemberKind::behavioral
            && member.start_late && (!first || member.process < *first)) {
            first = member.process;
        }
    }
    return first;
}

bool Interpreter::Impl::StaticKernel::run_ready_threads()
{
    if (ready_threads_.empty()) {
        return false;
    }
    static_kernel_detail::QueueDrain<std::uint32_t> drained(
        ready_threads_, ready_threads_spare_);
    auto& ready = drained.items();
    for (std::size_t position = 0U; position < ready.size(); ++position) {
        const auto index = ready[position];
        if (stopped_) {
            // Threads not yet run stay ready for a resumed run ($stop).
            ready_threads_.insert(ready_threads_.end(),
                ready.begin() + static_cast<std::ptrdiff_t>(position),
                ready.end());
            break;
        }
        if (take_ready(index)) {
            run_thread(index);
        }
    }
    return true;
}

bool Interpreter::Impl::StaticKernel::take_ready(const std::uint32_t index)
{
    auto& thread = threads_[index];
    thread.queued = false;
    if (thread.reclaim) {
        // Killed while queued: this was the last list naming it.
        thread.reclaim = false;
        release_thread(index);
        return false;
    }
    return thread.alive;
}

bool Interpreter::Impl::StaticKernel::run_vhdl_threads()
{
    if (vhdl_ready_threads_.empty()) {
        return false;
    }
    // Threads woken while these run (none today: a VHDL signal changes only
    // in the update phase) belong to the next round.
    static_kernel_detail::QueueDrain<std::uint32_t> drained(
        vhdl_ready_threads_, vhdl_ready_threads_spare_);
    auto& ready = drained.items();
    for (std::size_t position = 0U; position < ready.size(); ++position) {
        const auto index = ready[position];
        if (stopped_) {
            // Threads not yet run stay ready for a resumed run ($stop, the
            // debugger), ahead of what this round woke.
            vhdl_ready_threads_.insert(vhdl_ready_threads_.begin(),
                ready.begin() + static_cast<std::ptrdiff_t>(position),
                ready.end());
            break;
        }
        if (take_ready(index)) {
            run_thread(index);
        }
    }
    return true;
}

void Interpreter::Impl::StaticKernel::wait_on(const std::uint32_t index,
    const std::span<const Sensitivity> entries)
{
    const auto epoch = threads_[index].epoch;
    // A waiter of a dead thread or an earlier epoch is stale for good (the
    // epoch only grows), which wake_waiters would drop at the slot's next
    // change; drop them as the list doubles past 64, survivors in order.
    const auto compact = [this](std::vector<Waiter>& waiters) {
        const auto size = waiters.size();
        if (size <= 64U || (size & (size - 1U)) != 0U) {
            return;
        }
        std::erase_if(waiters, [this](const Waiter& waiter) {
            const auto& thread = threads_[waiter.thread];
            return !thread.alive || thread.epoch != waiter.epoch;
        });
    };
    for (const auto& entry : entries) {
        if (const auto family = family_of_signal_[entry.signal];
            family != no_slot) {
            // An alias proxy's change is a change of a leaf it overlaps
            // (IEEE 1800-2023 9.4.2); each overlapped leaf gets a waiter for
            // its part of the range. The first to wake makes the rest stale.
            const auto begin = entry.offset;
            const auto end = entry.width == 0U ? families_[family].width
                : entry.offset + entry.width;
            for (const auto& leaf : families_[family].leaves) {
                const auto low = std::max(begin, leaf.offset);
                const auto high = std::min(end, leaf.offset + leaf.width);
                if (low < high) {
                    slot_waiters_[leaf.slot].push_back({ index, epoch,
                        EdgeKind::any, low - leaf.offset,
                        low == leaf.offset && high == leaf.offset + leaf.width
                            ? 0U : high - low });
                    compact(slot_waiters_[leaf.slot]);
                }
            }
            continue;
        }
        const Waiter waiter { index, epoch, entry.edge, entry.offset,
            entry.edge == EdgeKind::any ? entry.width : 0U };
        if (const auto slot = slot_of_signal_[entry.signal]; slot != no_slot) {
            slot_waiters_[slot].push_back(waiter);
            compact(slot_waiters_[slot]);
        } else {
            auto& waiters = input_waiters_[input_of_signal_[entry.signal]];
            waiters.push_back(waiter);
            compact(waiters);
        }
    }
}

void Interpreter::Impl::StaticKernel::wake_waiters(std::vector<Waiter>& waiters,
    const WaitChange& change)
{
    std::size_t kept = 0U;
    for (std::size_t index = 0U; index < waiters.size(); ++index) {
        const auto waiter = waiters[index];
        const auto& thread = threads_[waiter.thread];
        if (!thread.alive || thread.queued || thread.epoch != waiter.epoch) {
            continue;
        }
        // A ranged waiter wakes only when its selected bits changed; a
        // change is a transaction too.
        if (waiter.edge == EdgeKind::transaction) {
            ready_thread(waiter.thread);
            continue;
        }
        if (waiter.edge == EdgeKind::any
            ? waiter.width == 0U || waiter_range_changed(waiter, change)
            : edge_matches(waiter.edge, change.before, change.after)) {
            ready_thread(waiter.thread);
            continue;
        }
        waiters[kept++] = waiter;
    }
    waiters.resize(kept);
}

bool Interpreter::Impl::StaticKernel::wake_switch_reader(const ProcessId process)
{
    const auto found = switch_members_.find(process);
    if (found == switch_members_.end()) {
        return false;
    }
    switch_wakes_.push_back(
        { found->second, impl_.scheduler.now(), impl_.scheduler.delta() });
    impl_.queue_next_delta(host_process_);
    return true;
}

void Interpreter::Impl::StaticKernel::resume_switch_readers()
{
    // The host runs a woken reader in the next delta (queue_next_delta),
    // whatever it waits on.
    const auto now = impl_.scheduler.now();
    const auto delta = impl_.scheduler.delta();
    std::size_t kept = 0U;
    for (const auto wake : switch_wakes_) {
        if (wake.time == now && wake.delta == delta) {
            switch_wakes_[kept++] = wake;
            continue;
        }
        const auto thread = members_[wake.member].root_thread;
        if (thread != no_slot && threads_[thread].member == wake.member) {
            ready_thread(thread);
        }
    }
    switch_wakes_.resize(kept);
}

void Interpreter::Impl::StaticKernel::resume_yielded()
{
    // A yielded thread resumes in the active region of the next delta, as
    // the host runs a process it queued there (queue_next_delta).
    const auto now = impl_.scheduler.now();
    const auto delta = impl_.scheduler.delta();
    std::size_t kept = 0U;
    for (const auto wake : yield_wakes_) {
        if (wake.time == now && wake.delta == delta) {
            yield_wakes_[kept++] = wake;
            continue;
        }
        const auto& thread = threads_[wake.thread];
        if (thread.alive && thread.epoch == wake.epoch) {
            ready_thread(wake.thread);
        }
    }
    yield_wakes_.resize(kept);
    if (kept != 0U) {
        // The Yield's request may have been dropped while the host process
        // was queued for a same-delta activation: ask again.
        impl_.queue_next_delta(host_process_);
    }
}

void Interpreter::Impl::StaticKernel::wake_transaction_waiters()
{
    for (const auto input_index : transaction_inputs_) {
        auto& input = inputs_[input_index];
        const auto& stamp = impl_.signal_transactions[input.signal];
        if (stamp == input.transaction_seen) {
            continue;
        }
        input.transaction_seen = stamp;
        // A transaction without a change of value still resumes the
        // threads that wait on the signal's transactions (IEEE 1076-2019
        // 16.2.4: S'TRANSACTION toggles in each cycle S is active).
        auto& waiters = input_waiters_[input_index];
        std::size_t kept = 0U;
        for (std::size_t index = 0U; index < waiters.size(); ++index) {
            const auto waiter = waiters[index];
            const auto& thread = threads_[waiter.thread];
            if (!thread.alive || thread.queued || thread.epoch != waiter.epoch) {
                continue;
            }
            if (waiter.edge == EdgeKind::transaction) {
                ready_thread(waiter.thread);
                continue;
            }
            waiters[kept++] = waiter;
        }
        waiters.resize(kept);
    }
}

void Interpreter::Impl::StaticKernel::release_thread(const std::uint32_t index)
{
    auto& thread = threads_[index];
    if (thread.alive && debug_points_ && impl_.execution_point_hook
        && (thread.parent != no_slot || members_[thread.member].subprogram == no_slot)) {
        notify_thread(index, ExecutionPointKind::thread_end);
    }
    thread.alive = false;
    if (thread.parked_activation != no_slot) {
        parked_activations_[thread.parked_activation].reset();
        free_parked_activations_.push_back(thread.parked_activation);
        thread.parked_activation = no_slot;
    }
    thread.awaited_activation = no_slot;
    thread.call_stack.clear();
    thread.frames.clear();
    thread.saved_arrays.clear();
    thread.saved_array_marks.clear();
    if (thread.stack_resident) {
        thread.stack_resident = false;
        if (members_[thread.member].resident_thread == index) {
            members_[thread.member].resident_thread = no_slot;
        }
    }
    thread.stack.clear();
    thread.contexts.clear();
    thread.isolated.reset();
    if (thread.child_records != 0U) {
        // Its descendants still name it as their ancestor.
        thread.ended_record = true;
        return;
    }
    free_thread_slot(index);
    // Ended ancestors whose last descendant record this was go too.
    for (auto parent = thread.parent; parent != no_slot;) {
        auto& record = threads_[parent];
        --record.child_records;
        if (!record.ended_record || record.child_records != 0U) {
            break;
        }
        record.ended_record = false;
        free_thread_slot(parent);
        parent = record.parent;
    }
}

void Interpreter::Impl::StaticKernel::free_thread_slot(const std::uint32_t index)
{
    if (threads_[index].parent != no_slot) {
        child_threads_.erase(static_cast<ProcessId>(threads_[index].order));
    }
    free_threads_.push_back(index);
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::child_thread(
    const ProcessId process) const
{
    const auto found = child_threads_.find(process);
    if (found == child_threads_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<ProcessId> Interpreter::Impl::StaticKernel::child_design_process(
    const ProcessId process) const
{
    const auto thread = child_thread(process);
    if (!thread) {
        return std::nullopt;
    }
    return members_[threads_[*thread].member].process;
}

std::optional<ProcessId> Interpreter::Impl::StaticKernel::child_dynamic_root(
    const ProcessId process) const
{
    // The fork child of the member's own thread the process descends from
    // (Interpreter::dynamic_process_root).
    auto thread = child_thread(process);
    if (!thread) {
        return std::nullopt;
    }
    while (threads_[*thread].parent != no_slot
        && threads_[threads_[*thread].parent].parent != no_slot) {
        thread = threads_[*thread].parent;
    }
    return static_cast<ProcessId>(threads_[*thread].order);
}

void Interpreter::Impl::StaticKernel::kill_member_children(
    const std::span<const ProcessId> design_processes)
{
    // As Impl::kill_dynamic_processes: the live fork children of those
    // processes whose parent is the member's own thread or has ended, with
    // their descendants.
    std::vector<std::uint32_t> roots;
    for (std::uint32_t index = 0U; index < threads_.size(); ++index) {
        const auto& thread = threads_[index];
        if (!thread.alive || thread.parent == no_slot
            || std::ranges::find(design_processes,
                   members_[thread.member].process)
                == design_processes.end()) {
            continue;
        }
        const auto& parent = threads_[thread.parent];
        if (parent.parent == no_slot || !parent.alive) {
            roots.push_back(index);
        }
    }
    for (const auto root : roots) {
        if (!threads_[root].alive) {
            continue;
        }
        cancel_thread_descendants(root);
        kill_thread(root);
    }
}

void Interpreter::Impl::StaticKernel::store_contexts(const std::uint32_t index)
{
    auto& member = members_[threads_[index].member];
    const auto& contexts = threads_[index].contexts;
    std::vector<std::uint32_t> seen;
    for (auto entry = contexts.rbegin(); entry != contexts.rend(); ++entry) {
        auto& context = **entry;
        if (std::ranges::find(seen, context.identity) != seen.end()) {
            // An outer activation of a recursive callable: its values are
            // in the inner activation's frame.
            continue;
        }
        seen.push_back(context.identity);
        store_context(member, context);
    }
}

void Interpreter::Impl::StaticKernel::store_context(
    const Member& member, CallableContext& context)
{
    context.values.clear();
    for (const auto id : context.ids) {
        context.values.push_back(member.registers.at(id));
    }
    context.strings.clear();
    for (const auto id : context.string_ids) {
        context.strings.push_back(member.strings.at(id));
    }
    context.arrays.resize(context.container_ids.size());
    context.dynamic.assign(context.container_ids.size(), nullptr);
    for (std::size_t at = 0U; at < context.container_ids.size(); ++at) {
        const auto id = context.container_ids[at];
        auto& words = context.arrays[at];
        words.clear();
        if (member.dynamic_container(id)) {
            // Shared: the next write copies (get_container_register).
            context.dynamic[at] = member.dynamic_containers[id];
            continue;
        }
        if (id >= member.container_registers.size()
            || member.container_registers[id] == no_container) {
            continue;
        }
        const auto& storage = containers_[member.container_registers[id]];
        if (storage.object != no_container_object) {
            continue;
        }
        const auto* begin = arena_.data() + storage.element_offset;
        words.assign(begin, begin + std::size_t { storage.element_stride() } * storage.count);
    }
    context.stored = true;
}

void Interpreter::Impl::StaticKernel::load_context(
    Member& member, const CallableContext& context)
{
    for (std::size_t at = 0U; at < context.ids.size(); ++at) {
        member.registers.at(context.ids[at]) = context.values[at];
    }
    for (std::size_t at = 0U; at < context.string_ids.size(); ++at) {
        member.strings.at(context.string_ids[at]) = context.strings[at];
    }
    for (std::size_t at = 0U; at < context.container_ids.size(); ++at) {
        const auto id = context.container_ids[at];
        if (at < context.dynamic.size() && context.dynamic[at]
            && member.dynamic_container(id)) {
            member.dynamic_containers[id] = context.dynamic[at];
            continue;
        }
        const auto& words = context.arrays[at];
        if (words.empty() || id >= member.container_registers.size()
            || member.container_registers[id] == no_container) {
            continue;
        }
        const auto& storage = containers_[member.container_registers[id]];
        if (storage.object != no_container_object
            || words.size() != std::size_t { storage.element_stride() } * storage.count) {
            continue;
        }
        std::ranges::copy(words, arena_.begin() + storage.element_offset);
    }
}

void Interpreter::Impl::StaticKernel::load_contexts(
    const std::uint32_t index, const bool escaping_only)
{
    auto& member = members_[threads_[index].member];
    const auto& contexts = threads_[index].contexts;
    std::vector<std::uint32_t> seen;
    for (auto entry = contexts.rbegin(); entry != contexts.rend(); ++entry) {
        const auto& context = **entry;
        if (std::ranges::find(seen, context.identity) != seen.end()) {
            continue;
        }
        seen.push_back(context.identity);
        if (!context.stored || (escaping_only && !context.escaping)) {
            continue;
        }
        load_context(member, context);
    }
}

Interpreter::Impl::StaticKernel::CallableContext
Interpreter::Impl::StaticKernel::whole_frame(const Member& member)
{
    CallableContext context;
    context.ids.resize(member.registers.size());
    std::iota(context.ids.begin(), context.ids.end(), RegisterId { 0U });
    context.string_ids.resize(member.strings.size());
    std::iota(context.string_ids.begin(), context.string_ids.end(),
        StringRegisterId { 0U });
    context.container_ids.resize(std::max(member.container_registers.size(),
        member.dynamic_containers.size()));
    std::iota(context.container_ids.begin(), context.container_ids.end(),
        ContainerRegisterId { 0U });
    store_context(member, context);
    return context;
}

std::vector<std::uint32_t> Interpreter::Impl::StaticKernel::live_children(
    const std::uint32_t parent) const
{
    std::vector<std::uint32_t> children;
    for (std::uint32_t index = 0U; index < threads_.size(); ++index) {
        if (threads_[index].alive && threads_[index].parent == parent) {
            children.push_back(index);
        }
    }
    std::ranges::sort(children, std::less { },
        [&](const std::uint32_t index) { return threads_[index].order; });
    return children;
}

std::uint32_t Interpreter::Impl::StaticKernel::next_member_random(
    const std::uint32_t member)
{
    return Impl::next_random(*random_state_table()[member]);
}

std::uint64_t* const* Interpreter::Impl::StaticKernel::build_random_state_table()
{
    random_states_.resize(members_.size());
    random_live_.assign(members_.size(), 0U);
    random_live_thread_.assign(members_.size(), no_slot);
    for (std::size_t member = 0U; member < members_.size(); ++member) {
        random_states_[member]
            = &impl_.processes.random_state(members_[member].process);
    }
    return random_states_.data();
}

std::uint64_t& Interpreter::Impl::StaticKernel::thread_random_state(const std::uint32_t thread)
{
    static_cast<void>(random_state_table());
    const auto member = threads_[thread].member;
    return member < random_live_thread_.size() && random_live_thread_[member] == thread
        ? random_live_[member]
        : threads_[thread].random_state;
}

std::uint64_t Interpreter::Impl::StaticKernel::take_handle(
    const std::uint32_t index)
{
    // The reference's process_handle: generation, then the process id + 1.
    auto& thread = threads_[index];
    const auto encoded = static_cast<std::uint64_t>(thread.order) + 1U;
    if (encoded > std::numeric_limits<std::uint32_t>::max()
        || thread.generation == 0U) {
        throw std::overflow_error { "SimIR process handle identity overflow" };
    }
    if (!thread.handle) {
        thread.handle = true;
        auto& record = process_records_[thread.order];
        record = ProcessRecord { };
        record.generation = thread.generation;
        record.thread = index;
    }
    return (static_cast<std::uint64_t>(thread.generation) << 32U) | encoded;
}

std::pair<ProcessId, Interpreter::Impl::StaticKernel::ProcessRecord*>
Interpreter::Impl::StaticKernel::handle_record(const std::uint32_t member,
    const std::uint32_t pc, const PackedLogic4& handle)
{
    // Only a member takes a handle (the planner's process_handle group), so
    // every live handle names a kernel thread.
    if (handle.width() != 64U) {
        fail(member, pc, "process handle register must be 64 bits");
    }
    const auto word = handle.low_word();
    if (word.bval != 0U || word.aval == 0U) {
        fail(member, pc, "process handle is null or unknown");
    }
    const auto encoded = static_cast<std::uint32_t>(word.aval);
    const auto generation = static_cast<std::uint32_t>(word.aval >> 32U);
    const auto found = encoded == 0U ? process_records_.end()
                                     : process_records_.find(encoded - 1U);
    if (found == process_records_.end()) {
        fail(member, pc, "process handle is stale");
    }
    if (generation == 0U || found->second.generation != generation) {
        fail(member, pc, "process handle generation is stale");
    }
    return { found->first, &found->second };
}

ProcessStatus Interpreter::Impl::StaticKernel::record_status(
    const ProcessRecord& record) const
{
    // The reference's status: running while it runs or is queued to,
    // waiting while it waits.
    if (record.ended) {
        return record.status;
    }
    const auto& thread = threads_[record.thread];
    if (thread.suspended) {
        return ProcessStatus::suspended;
    }
    return record.thread == running_thread_ || thread.queued
        ? ProcessStatus::running
        : ProcessStatus::waiting;
}

std::uint64_t& Interpreter::Impl::StaticKernel::record_random_state(
    const ProcessId id, ProcessRecord& record)
{
    if (record.ended) {
        return record.random_state;
    }
    const auto& thread = threads_[record.thread];
    // A root thread draws from its process's stream (next_member_random).
    return thread.parent == no_slot
        ? impl_.processes.random_state(id)
        : thread_random_state(record.thread);
}

void Interpreter::Impl::StaticKernel::end_record(const std::uint32_t index,
    const ProcessStatus status)
{
    auto& thread = threads_[index];
    if (!thread.handle) {
        return;
    }
    thread.handle = false;
    const auto found = process_records_.find(thread.order);
    if (found == process_records_.end()) {
        return;
    }
    auto& record = found->second;
    record.random_state = record_random_state(found->first, record);
    record.ended = true;
    record.status = status;
    // The reference's complete_process: each awaiting process resumes.
    for (const auto& [waiter, epoch] : std::exchange(record.awaiting, { })) {
        if (threads_[waiter].alive && threads_[waiter].epoch == epoch) {
            ready_thread(waiter);
        }
    }
}

bool Interpreter::Impl::StaticKernel::synchronization_thread(
    const ProcessId process) const
{
    return synchronization_waits_.contains(process);
}

bool Interpreter::Impl::StaticKernel::synchronization_live(
    const ProcessId process) const
{
    // The reference's `halted`: the thread ended, or was killed, while it
    // waited.
    const auto found = synchronization_waits_.find(process);
    if (found == synchronization_waits_.end()) {
        return false;
    }
    const auto& wait = found->second;
    const auto& thread = threads_[wait.thread];
    return thread.alive && !thread.queued && thread.epoch == wait.epoch
        && thread.order == process;
}

void Interpreter::Impl::StaticKernel::synchronization_deliver(
    const ProcessId process, const RegisterId destination,
    const PackedLogic4& value)
{
    if (synchronization_live(process)) {
        Thread::DeliveredResult result;
        result.destination = destination;
        result.value = value;
        threads_[synchronization_waits_.at(process).thread].delivered.push_back(
            std::move(result));
    }
}

void Interpreter::Impl::StaticKernel::synchronization_deliver(
    const ProcessId process, const StringRegisterId destination,
    const std::string& value)
{
    if (synchronization_live(process)) {
        Thread::DeliveredResult result;
        result.string_destination = destination;
        result.text = value;
        threads_[synchronization_waits_.at(process).thread].delivered.push_back(
            std::move(result));
    }
}

void Interpreter::Impl::StaticKernel::synchronization_deliver(
    const ProcessId process, const ContainerRegisterId destination,
    const ContainerValue& value)
{
    if (synchronization_live(process)) {
        Thread::DeliveredResult result;
        result.container_destination = destination;
        result.container = value;
        threads_[synchronization_waits_.at(process).thread].delivered.push_back(
            std::move(result));
    }
}

bool Interpreter::Impl::StaticKernel::synchronization_wake(const ProcessId process)
{
    const auto found = synchronization_waits_.find(process);
    if (found == synchronization_waits_.end()) {
        return false;
    }
    const bool live = synchronization_live(process);
    const auto thread = found->second.thread;
    synchronization_waits_.erase(found);
    if (!live) {
        return false;
    }
    ready_thread(thread);
    if (running_thread_ == no_slot) {
        // Woken by host code (a hosted process, a class body): the host runs
        // the kernel's Active work, as enqueue_hosted does.
        impl_.queue_active_current(host_process_);
    }
    return true;
}

void Interpreter::Impl::StaticKernel::synchronization_event_wake(
    const ProcessId process, const std::uint64_t handle)
{
    const auto found = synchronization_waits_.find(process);
    if (found == synchronization_waits_.end()
        || found->second.dynamic_event != handle) {
        return;
    }
    (void)synchronization_wake(process);
}

PackedLogic4 Interpreter::Impl::StaticKernel::thread_register(
    const std::uint32_t member_index, const std::uint32_t pc,
    const RegisterId reg) const
{
    const auto& member = members_[member_index];
    if (member.compiled && !member.generic_mode) {
        const auto& body = *member.compiled;
        if (reg >= body.register_widths.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        const auto width = body.register_widths[reg];
        if (width > 64U && reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
            return wide_value(body, body.registers.data(), reg, ValueKind::logic4);
        }
        if (width > 64U) {
            return body.wide_registers.at(reg);
        }
        return uword_value(body.registers[reg], 0U, width, ValueKind::logic4);
    }
    if (reg >= member.registers.size()) {
        fail(member_index, pc, "invalid register ID");
    }
    return member.registers[reg];
}

void Interpreter::Impl::StaticKernel::set_thread_register(
    const std::uint32_t member_index, const std::uint32_t pc,
    const RegisterId reg, const PackedLogic4& value)
{
    auto& member = members_[member_index];
    if (member.compiled && !member.generic_mode) {
        auto& body = *member.compiled;
        if (reg >= body.register_widths.size()
            || body.register_widths[reg] != value.width()) {
            fail(member_index, pc, "register write has the wrong width");
        }
        const auto converted = Impl::coerce_value_kind(value, ValueKind::logic4);
        if (value.width() > 64U && reg < body.wide_base.size()
            && body.wide_base[reg] != 0U) {
            (void)set_wide_value(body, body.registers.data(), reg, converted);
        } else if (value.width() > 64U) {
            body.wide_registers.at(reg) = converted;
        } else {
            const auto aval = converted.aval_words();
            const auto bval = converted.bval_words();
            body.registers[reg] = { aval.empty() ? 0U : aval[0],
                bval.empty() ? 0U : bval[0] };
        }
        // Two-state code assumes known registers; recheck before using it.
        member.registers_known = false;
        return;
    }
    if (reg >= member.registers.size()) {
        fail(member_index, pc, "invalid register ID");
    }
    member.registers[reg] = Impl::coerce_value_kind(value,
        reg < member.register_kinds.size() ? member.register_kinds[reg]
                                           : ValueKind::logic4);
}

/// A kernel thread's side of a mailbox, semaphore or dynamic-event
/// operation (IEEE 1800-2023 15.3-15.5).
struct Interpreter::Impl::StaticKernel::MemberSynchronizationClient final
    : Impl::SynchronizationClient {
    MemberSynchronizationClient(StaticKernel& kernel_value,
        const std::uint32_t thread_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }
        , thread { thread_value }
        , member { kernel_value.threads_[thread_value].member }
        , pc { pc_value }
    {
    }
    [[nodiscard]] ProcessId self() const override
    {
        return kernel.threads_[thread].order;
    }
    [[nodiscard]] PackedLogic4 read(const RegisterId id, std::uint32_t) override
    {
        return kernel.thread_register(member, pc, id);
    }
    [[nodiscard]] KernelString& string(const StringRegisterId id)
    {
        auto& strings = kernel.members_[member].strings;
        if (id >= strings.size()) {
            kernel.fail(member, pc, "invalid string register ID");
        }
        return strings[id];
    }
    [[nodiscard]] std::string read_string(const StringRegisterId id) override
    {
        return string(id).str();
    }
    void write(const RegisterId id, PackedLogic4 value) override
    {
        kernel.set_thread_register(member, pc, id, value);
    }
    void write_string(const StringRegisterId id, std::string value) override
    {
        string(id) = value;
    }
    [[nodiscard]] ContainerValue read_container(
        const ContainerRegisterId id) override
    {
        const auto& state = kernel.members_[member];
        if (!state.dynamic_container(id)) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        return *state.dynamic_containers[id];
    }
    void write_container(const ContainerRegisterId id,
        ContainerValue value) override
    {
        auto& state = kernel.members_[member];
        // (A register with no value yet, a program's bound one, takes it:
        // its default is none, subprogram_container_defaults_.)
        if (id >= state.container_registers.size()) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        if (state.dynamic_containers.size() <= id) {
            state.dynamic_containers.resize(state.container_registers.size());
        }
        state.dynamic_containers[id]
            = std::make_shared<ContainerValue>(std::move(value));
    }
    [[noreturn]] void fail(const std::string_view message) override
    {
        kernel.fail(member, pc, std::string { message });
    }
    [[nodiscard]] SimulationTick now() const override
    {
        return kernel.kernel_now();
    }
    void wait(const Wait& wait) override
    {
        const auto& running = kernel.threads_[thread];
        kernel.synchronization_waits_[running.order]
            = { thread, running.epoch, wait.dynamic_event };
    }
    [[nodiscard]] bool defer_trigger(Scheduler::Task trigger) override
    {
        // `->>` triggers the event in the NBA region (IEEE 1800-2023 15.5.1,
        // 4.4), in execution order with the thread's nonblocking updates
        // (4.6 b)): the kernel's queue holds it with them.
        kernel.queue_host_task(member, self(), std::move(trigger));
        return true;
    }
    StaticKernel& kernel;
    std::uint32_t thread;
    std::uint32_t member;
    std::uint32_t pc;
};

void Interpreter::Impl::StaticKernel::push_container_element(
    const std::uint32_t target, const std::uint32_t ordinal, PackedLogic4 value,
    const std::uint32_t member, const InstructionIndex instruction)
{
    Pending pending;
    pending.kind = PendingKind::element;
    pending.member = member;
    pending.instruction = instruction;
    pending.target = target;
    pending.value = std::move(value);
    pending.index = PackedLogic4::from_aval_bval(32U, ordinal, 0U);
    pending.linear_index = true;
    push_generic_pending(std::move(pending));
}

ProcessId Interpreter::Impl::StaticKernel::running_process(
    const std::uint32_t member) const
{
    const auto thread = running_thread_;
    return thread != no_slot && threads_[thread].member == member
        ? static_cast<ProcessId>(threads_[thread].order)
        : members_[member].process;
}

bool Interpreter::Impl::StaticKernel::only_detached_children(
    const std::uint32_t parent) const
{
    return std::ranges::all_of(threads_, [&](const Thread& thread) {
        return !thread.alive || thread.parent != parent || thread.detached;
    });
}

std::vector<std::uint32_t> Interpreter::Impl::StaticKernel::child_records(
    const std::uint32_t parent) const
{
    std::vector<std::uint32_t> children;
    for (std::uint32_t index = 0U; index < threads_.size(); ++index) {
        const auto& thread = threads_[index];
        if ((thread.alive || thread.ended_record) && thread.parent == parent) {
            children.push_back(index);
        }
    }
    std::ranges::sort(children, std::less { },
        [&](const std::uint32_t index) { return threads_[index].order; });
    return children;
}

void Interpreter::Impl::StaticKernel::cancel_thread_descendants(
    const std::uint32_t parent)
{
    // Like the reference's cancel_fork_descendants: the descendants of an
    // ended child end too.
    for (const auto child : child_records(parent)) {
        cancel_thread_descendants(child);
        kill_thread(child);
    }
}

void Interpreter::Impl::StaticKernel::disable_fork_site(
    const std::uint32_t index, const std::uint32_t site)
{
    // The reference's DisableFork of a named fork (simir_fork.cpp): the
    // nearest thread, this one or an ancestor, with live children of the
    // site owns it.
    const auto has_site = [&](const std::uint32_t owner) {
        return std::ranges::any_of(live_children(owner),
            [&](const std::uint32_t child) {
                return threads_[child].fork_site == site;
            });
    };
    auto owner = index;
    while (!has_site(owner) && threads_[owner].parent != no_slot) {
        owner = threads_[owner].parent;
    }
    const auto cancel_site = [&](const std::uint32_t site_owner) {
        for (const auto child : live_children(site_owner)) {
            if (threads_[child].fork_site != site) {
                continue;
            }
            cancel_thread_descendants(child);
            kill_thread(child);
        }
    };
    cancel_site(owner);
    // Threads an ended branch of the fork left running (its own join_none
    // children) belong to the disabled fork too.
    std::vector<std::uint32_t> descendants;
    for (std::uint32_t thread = 0U; thread < threads_.size(); ++thread) {
        if (!threads_[thread].alive) {
            continue;
        }
        for (auto link = thread; threads_[link].parent != no_slot;
             link = threads_[link].parent) {
            if (threads_[link].parent == owner
                && threads_[link].fork_site == site) {
                descendants.push_back(thread);
                break;
            }
        }
    }
    std::ranges::sort(descendants, std::less { },
        [&](const std::uint32_t thread) { return threads_[thread].order; });
    for (const auto thread : descendants) {
        if (threads_[thread].alive) {
            cancel_thread_descendants(thread);
            kill_thread(thread);
        }
    }
    // The fork ends in every concurrent activation of the code that holds
    // it (9.6.2), such as each call of an automatic task in another branch.
    const auto member = threads_[index].member;
    std::vector<std::uint32_t> activations;
    for (std::uint32_t thread = 0U; thread < threads_.size(); ++thread) {
        if (thread != owner && threads_[thread].alive
            && threads_[thread].member == member && has_site(thread)) {
            activations.push_back(thread);
        }
    }
    std::ranges::sort(activations, std::less { },
        [&](const std::uint32_t thread) { return threads_[thread].order; });
    for (const auto thread : activations) {
        cancel_site(thread);
    }
}

void Interpreter::Impl::StaticKernel::kill_thread(const std::uint32_t index)
{
    auto& thread = threads_[index];
    if (!thread.alive) {
        return;
    }
    // A process inside a DPI import call chain gives its C code the disable
    // first (IEEE 1800-2023 35.9).
    DpiCallProcess::disabled(thread.order);
    if (thread.parent == no_slot && members_[thread.member].program_owner) {
        // A killed program process no longer keeps its program running.
        members_[thread.member].program_ended = true;
    }
    end_record(index, ProcessStatus::killed);
    // Its waiter and timer entries lapse.
    ++thread.epoch;
    const auto parent = thread.parent;
    const auto group = thread.group;
    if (index == running_thread_) {
        // run_thread parks and releases it (Boundary::killed).
        thread.alive = false;
    } else if (thread.queued) {
        thread.alive = false;
        thread.reclaim = true;
    } else {
        std::erase(inactive_threads_, index);
        release_thread(index);
    }
    fork_child_done(parent, group);
}

Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::disable_block(const std::uint32_t index,
    const std::uint32_t pc, const DisableBlock& op)
{
    // A named block of the running thread's own code (one named by
    // hierarchical name is disable_named_scope's). The running thread's
    // position is past the disable, as the reference's process counter is.
    const auto member_index = threads_[index].member;
    const auto& operations = members_[member_index].operations();
    if (!op.scopes.empty() || op.begin >= op.end || op.end > operations.size()) {
        fail(member_index, pc, "DisableBlock has an invalid lexical interval");
    }
    const auto begin = op.begin;
    const auto end = op.end;
    const auto running_pc = pc + 1U;
    const auto pc_of = [&](const std::uint32_t thread) {
        return thread == index ? running_pc : threads_[thread].pc;
    };
    const auto forked_inside = [&](const std::uint32_t thread) {
        const auto& state = threads_[thread];
        return state.parent != no_slot && state.fork_site != no_slot
            && state.fork_site >= begin && state.fork_site < end;
    };
    // The thread that runs the block: a fork child spawned inside it belongs
    // to its forking ancestor.
    auto owner = index;
    while (forked_inside(owner)) {
        owner = threads_[owner].parent;
    }
    std::optional<std::uint32_t> redirect;
    disable_thread_interval(index, running_pc, owner, begin, end, redirect);
    // The block may run in a sibling fork branch (IEEE 1800-2023 9.6.2): an
    // ancestor owns that branch.
    for (auto ancestor = owner;
         threads_[index].alive && threads_[ancestor].parent != no_slot;) {
        ancestor = threads_[ancestor].parent;
        disable_thread_interval(index, running_pc, ancestor, begin, end, redirect);
        for (const auto sibling : live_children(ancestor)) {
            if (sibling == index || !threads_[sibling].alive
                || pc_of(sibling) < begin || pc_of(sibling) >= end) {
                continue;
            }
            // A block that is the branch's whole body ends the branch.
            auto next = static_cast<std::size_t>(end);
            while (next < operations.size()
                && operation_holds<DebugPoint>(operations[next])) {
                ++next;
            }
            if (next < operations.size()
                && operation_holds<ForkEnd>(operations[next])) {
                cancel_thread_descendants(sibling);
                kill_thread(sibling);
            } else {
                disable_thread_interval(index, running_pc, sibling, begin, end,
                    redirect);
            }
        }
    }
    // The block ends in every concurrent activation of the code that
    // declares it, such as each call of an automatic task running in
    // another fork branch.
    std::vector<std::uint32_t> candidates;
    for (std::uint32_t thread = 0U; thread < threads_.size(); ++thread) {
        if (thread != index && threads_[thread].alive
            && threads_[thread].member == member_index
            && pc_of(thread) >= begin && pc_of(thread) < end) {
            candidates.push_back(thread);
        }
    }
    std::ranges::sort(candidates, std::less { },
        [&](const std::uint32_t thread) { return threads_[thread].order; });
    std::vector<std::uint32_t> other_owners;
    for (const auto thread : candidates) {
        auto other = thread;
        while (forked_inside(other)) {
            other = threads_[other].parent;
        }
        bool related = other == owner;
        for (auto ancestor = owner; !related && threads_[ancestor].parent != no_slot;) {
            ancestor = threads_[ancestor].parent;
            related = ancestor == other;
        }
        if (!related && std::ranges::find(other_owners, other) == other_owners.end()) {
            other_owners.push_back(other);
        }
    }
    for (const auto other : other_owners) {
        if (threads_[other].alive) {
            disable_thread_interval(index, running_pc, other, begin, end, redirect);
        }
    }
    if (!threads_[index].alive) {
        return Boundary::killed;
    }
    if (redirect) {
        redirect_pc_ = *redirect;
        return Boundary::redirect;
    }
    return Boundary::advance;
}

Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::disable_named_scope(const std::uint32_t index,
    const std::uint32_t pc, const std::vector<std::string>& scopes)
{
    if (!named_scopes_) {
        // The named intervals of the members' programs, in process order,
        // as the reference indexes its processes' programs.
        auto& named = named_scopes_.emplace();
        std::vector<std::uint32_t> order;
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            if (members_[member].kind == StaticKernelMemberKind::behavioral
                && !members_[member].vhdl) {
                order.push_back(member);
            }
        }
        std::ranges::sort(order, std::less { },
            [&](const std::uint32_t member) { return members_[member].process; });
        for (const auto member : order) {
            const auto process = members_[member].process;
            const auto* original = startup_program(process);
            const auto program = original != nullptr
                ? ProcessProgramView { *original }
                : impl_.processes.program_view(process);
            const auto& operations = program.operations();
            // A member without the debug plan leaves the probe points out
            // of its operations; its threads run at those positions.
            const auto& kept = members_[member].stripped_origin;
            const auto position = [&](const std::size_t instruction) {
                return kept.empty()
                    ? static_cast<InstructionIndex>(instruction)
                    : static_cast<InstructionIndex>(
                          std::ranges::lower_bound(kept,
                              static_cast<InstructionIndex>(instruction))
                          - kept.begin());
            };
            std::vector<std::pair<std::string, InstructionIndex>> open;
            for (std::size_t instruction = 0U; instruction < operations.size();
                 ++instruction) {
                const auto* point = operation_get_if<DebugPoint>(
                    &std::as_const(operations)[instruction]);
                if (point == nullptr
                    || (point->kind != DebugPointKind::block_entry
                        && point->kind != DebugPointKind::block_exit)) {
                    continue;
                }
                const auto& actual = operations.debug_point(
                    static_cast<InstructionIndex>(instruction), *point);
                const auto& scope = operations.debug_scope(actual.scope).str();
                if (point->kind == DebugPointKind::block_entry) {
                    open.emplace_back(scope, position(instruction));
                    continue;
                }
                for (auto entry = open.rbegin(); entry != open.rend(); ++entry) {
                    if (entry->first == scope) {
                        named[scope].push_back({ member, entry->second,
                            static_cast<std::uint32_t>(position(instruction)) });
                        open.erase(std::next(entry).base());
                        break;
                    }
                }
            }
        }
    }
    const auto running_pc = pc + 1U;
    std::optional<std::uint32_t> redirect;
    for (const auto& scope : scopes) {
        const auto found = named_scopes_->find(scope);
        if (found == named_scopes_->end()) {
            continue;
        }
        const auto intervals = found->second;
        // The threads alive when the disable runs, in process order.
        std::vector<std::uint32_t> live;
        for (std::uint32_t thread = 0U; thread < threads_.size(); ++thread) {
            if (threads_[thread].alive) {
                live.push_back(thread);
            }
        }
        std::ranges::sort(live, std::less { },
            [&](const std::uint32_t thread) { return threads_[thread].order; });
        for (const auto& interval : intervals) {
            for (const auto thread : live) {
                if (!threads_[thread].alive
                    || threads_[thread].member != interval.member) {
                    continue;
                }
                disable_thread_interval(index, running_pc, thread,
                    interval.begin, interval.end, redirect, thread != index);
            }
        }
        break;
    }
    if (!threads_[index].alive) {
        return Boundary::killed;
    }
    if (redirect) {
        redirect_pc_ = *redirect;
        return Boundary::redirect;
    }
    return Boundary::advance;
}

void Interpreter::Impl::StaticKernel::disable_thread_interval(
    const std::uint32_t running, const std::uint32_t running_pc,
    const std::uint32_t owner, const std::uint32_t begin, const std::uint32_t end,
    std::optional<std::uint32_t>& running_redirect, const bool include_end)
{
    // A task the block called is inside it too (IEEE 1800-2023 9.6.2): the
    // outermost call the block made ends with every activation it started.
    const auto depth = threads_[owner].alive ? call_inside(owner, begin, end)
                                             : std::nullopt;
    // Fork children spawned inside the block, or inside a task it called,
    // end with their descendants.
    std::vector<std::uint32_t> scoped;
    for (const auto child : live_children(owner)) {
        const auto site = threads_[child].fork_site;
        if ((site != no_slot && site >= begin && site < end)
            || (depth && threads_[child].fork_depth > *depth)) {
            scoped.push_back(child);
        }
    }
    for (const auto child : scoped) {
        cancel_thread_descendants(child);
        kill_thread(child);
    }
    auto& thread = threads_[owner];
    const auto at = owner == running ? running_pc : thread.pc;
    if (!thread.alive
        || (!depth && (at < begin || at > end || (at == end && !include_end)))) {
        return;
    }
    if (depth) {
        unwind_thread_calls(owner, *depth);
    }
    if (owner == running) {
        running_redirect = end;
        return;
    }
    // A suspended owner resumes at the block's end now, not when its wait
    // ends; one already ready (or resuming in the Inactive region) resumes
    // there when it runs. A DPI import it is inside ends with it, however
    // deep in the calls.
    if (depth) {
        DpiCallProcess::disabled(thread.order);
    } else {
        DpiCallProcess::disabled(thread.order, begin, end);
    }
    thread.pc = end;
    if (!thread.queued
        && std::ranges::find(inactive_threads_, owner) == inactive_threads_.end()) {
        ready_thread(owner);
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::running_call_depth(
    const Member& member) const
{
    // Compiled code keeps the running thread's return targets in its
    // register file (flushed at every helper call); the reference keeps
    // them in the member's call stack, a verify replay's included.
    if (!replaying_ && member.compiled && !member.generic_mode
        && member.compiled->call_stack_base != 0U) {
        return static_cast<std::uint32_t>(
            member.compiled->registers[member.compiled->call_stack_base].a);
    }
    return static_cast<std::uint32_t>(member.call_stack.size());
}

void Interpreter::Impl::StaticKernel::save_private_arrays(Member& member,
    const CallableFramePush& op)
{
    member.saved_array_marks.push_back(
        { member.saved_arrays.size(), running_call_depth(member) });
    for (const auto id : op.containers) {
        if (id >= member.container_registers.size()
            || member.container_registers[id] == no_container) {
            continue;
        }
        const auto container = member.container_registers[id];
        const auto& storage = containers_[container];
        if (storage.object != no_container_object) {
            continue;
        }
        const auto* begin = arena_.data() + storage.element_offset;
        member.saved_arrays.push_back({ id, container,
            std::vector<std::uint64_t>(begin,
                begin + std::size_t { storage.element_stride() } * storage.count) });
    }
}

void Interpreter::Impl::StaticKernel::restore_private_arrays(
    const std::uint32_t member_index, const std::uint32_t pc,
    const CallableFramePop& op)
{
    auto& member = members_[member_index];
    if (member.saved_array_marks.empty()) {
        fail(member_index, pc, "automatic callable frame stack mismatch");
    }
    const auto mark = member.saved_array_marks.back().mark;
    member.saved_array_marks.pop_back();
    for (auto entry = mark; entry < member.saved_arrays.size(); ++entry) {
        const auto& saved = member.saved_arrays[entry];
        if (std::ranges::find(op.preserve_containers, saved.id)
            != op.preserve_containers.end()) {
            continue;
        }
        std::ranges::copy(saved.words, arena_.begin()
            + containers_[saved.container].element_offset);
    }
    member.saved_arrays.resize(mark);
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::call_inside(
    const std::uint32_t thread, const std::uint32_t begin, const std::uint32_t end) const
{
    // A call made inside [begin, end) returns to a target in (begin, end].
    const auto inside = [&](const std::uint64_t target) {
        return target > begin && target <= end;
    };
    const auto& state = threads_[thread];
    const auto& member = members_[state.member];
    if (member.compiled && !member.generic_mode && state.stack_resident
        && member.compiled->call_stack_base != 0U) {
        // Still in the body the thread ran last.
        const auto& body = *member.compiled;
        const auto depth = body.registers[body.call_stack_base].a;
        for (std::uint64_t entry = 0U; entry < depth; ++entry) {
            if (inside(body.call_entries.entries[entry])) {
                return static_cast<std::uint32_t>(entry);
            }
        }
        return std::nullopt;
    }
    if (member.compiled && !member.generic_mode) {
        // Compiled return targets, saved at every boundary.
        const auto depth = state.stack.empty() ? 0U : state.stack.front().a;
        for (std::uint64_t entry = 0U; entry < depth && 1U + entry < state.stack.size();
             ++entry) {
            if (inside(state.stack[1U + entry].a)) {
                return static_cast<std::uint32_t>(entry);
            }
        }
        return std::nullopt;
    }
    const auto& stack = thread == running_thread_ ? member.call_stack.storage() : state.call_stack;
    for (std::size_t entry = 0U; entry < stack.size(); ++entry) {
        if (inside(stack[entry])) {
            return static_cast<std::uint32_t>(entry);
        }
    }
    return std::nullopt;
}

void Interpreter::Impl::StaticKernel::unwind_thread_calls(
    const std::uint32_t thread, const std::uint32_t depth)
{
    // The calls from `depth` on end as their returns would end them: the
    // automatic frames and private arrays they saved are restored, innermost
    // first, and the return targets go.
    if (threads_[thread].stack_resident) {
        spill_resident_stack(threads_[thread].member);
    }
    auto& state = threads_[thread];
    auto& member = members_[state.member];
    const bool running = thread == running_thread_;
    const auto swap_state = [&] {
        member.call_stack.swap(state.call_stack);
        member.frames.swap(state.frames);
        std::swap(member.frame_bytes, state.frame_bytes);
        member.saved_arrays.swap(state.saved_arrays);
        member.saved_array_marks.swap(state.saved_array_marks);
    };
    if (!running) {
        swap_state();
    }
    while (!member.saved_array_marks.empty()
        && member.saved_array_marks.back().depth >= depth) {
        const auto mark = member.saved_array_marks.back().mark;
        member.saved_array_marks.pop_back();
        for (auto entry = member.saved_arrays.size(); entry > mark; --entry) {
            const auto& saved = member.saved_arrays[entry - 1U];
            std::ranges::copy(saved.words, arena_.begin()
                + containers_[saved.container].element_offset);
        }
        member.saved_arrays.resize(mark);
    }
    while (!member.frames.empty() && member.frames.back().depth >= depth) {
        auto frame = std::move(member.frames.back());
        member.frames.pop_back();
        for (std::size_t entry = 0U; entry < frame.ids.size(); ++entry) {
            member.registers[frame.ids[entry]] = std::move(frame.values[entry]);
        }
        for (std::size_t entry = 0U; entry < frame.string_ids.size(); ++entry) {
            member.strings[frame.string_ids[entry]] = std::move(frame.strings[entry]);
        }
        for (std::size_t entry = 0U; entry < frame.container_ids.size(); ++entry) {
            member.container_registers[frame.container_ids[entry]]
                = frame.containers[entry];
            if (entry < frame.dynamic.size() && frame.dynamic[entry]) {
                member.dynamic_containers[frame.container_ids[entry]]
                    = std::move(frame.dynamic[entry]);
            }
        }
        member.frame_bytes -= frame.bytes;
        if (member.thread_contexts && !state.contexts.empty()
            && state.contexts.back()->identity == frame.identity) {
            state.contexts.pop_back();
        }
    }
    if (member.call_stack.size() > depth) {
        member.call_stack.resize(depth);
    }
    if (member.compiled && !member.generic_mode && !state.stack.empty()
        && state.stack.front().a > depth) {
        state.stack.resize(1U + depth);
        state.stack.front().a = depth;
    }
    if (!running) {
        swap_state();
    }
}

void Interpreter::Impl::StaticKernel::finish_thread(const std::uint32_t index)
{
    end_record(index, ProcessStatus::finished);
    const auto parent = threads_[index].parent;
    const auto group = threads_[index].group;
    const auto member = threads_[index].member;
    release_thread(index);
    fork_child_done(parent, group);
    if (parent == no_slot && members_[member].program_owner) {
        complete_program_member(member);
    }
}

void Interpreter::Impl::StaticKernel::add_subprogram_members(const bool keep_names)
{
    // A shared subprogram program (gate BF P1) is a member of its own: an
    // invoking thread copies the actuals into it and runs it to its
    // ReturnSubprogram on a thread of its own (invoke_subprogram). Nothing
    // schedules it: its signal reads (the only signal operations the
    // planner admits) take the values where they are.
    const auto count = impl_.subprograms.size();
    if (count == 0U) {
        return;
    }
    subprogram_members_.assign(count, no_slot);
    subprogram_interface_widths_.assign(count, { });
    program_out_registers_.assign(count, { });
    subprogram_shared_containers_.assign(count, { });
    // The programs that drive signals (REPLAN R3 step 4d): a signal
    // assignment, or an invocation of such a program, to a fixed point.
    // Each runs as one member per invoking process, whose drivers its
    // assignments are (IEEE 1076-2008 10.5.2.1, 14.7.2).
    subprogram_drives_.assign(count, 0U);
    driving_members_.clear();
    {
        std::vector<std::vector<SubprogramId>> invokers(count);
        std::vector<SubprogramId> pending;
        for (SubprogramId id = 0U; id < count; ++id) {
            if (!impl_.subprograms[id]) {
                continue;
            }
            const auto& listed = impl_.subprograms[id]->operations;
            Operation expanded;
            for (std::size_t at = 0U; at < listed.size(); ++at) {
                const bool drives = visit_operation([&](const auto& op) -> bool {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                        if (op.callee < count) {
                            invokers[op.callee].push_back(id);
                        }
                        return false;
                    } else if constexpr (signal_assignment_operation<T>
                        && requires { op.signal.is_slot(); }) {
                        // A slot's: the invoking process's driver of the
                        // actual. (A design signal's is a VHDL shared
                        // variable's blocking write, no driver.)
                        return op.signal.is_slot();
                    } else {
                        return false;
                    }
                }, listed.expanded_ref(at, expanded));
                if (drives && subprogram_drives_[id] == 0U) {
                    subprogram_drives_[id] = 1U;
                    pending.push_back(id);
                }
            }
        }
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            for (const auto invoker : invokers[id]) {
                if (subprogram_drives_[invoker] == 0U) {
                    subprogram_drives_[invoker] = 1U;
                    pending.push_back(invoker);
                }
            }
        }
    }
    // The slots each program's assignments make later transactions on (step
    // 4d-2: a delay, a rejection limit, transport delay, a waveform),
    // directly or through an invocation passing the slot on, to a fixed
    // point: the invoking process's driver of such an actual may hold
    // pending transactions (member_projects).
    subprogram_projected_slots_.assign(count, { });
    {
        // Per (callee << 32 | callee slot), the (invoker, invoker slot)
        // pairs passing an invoker's slot to it.
        std::unordered_map<std::uint64_t,
            std::vector<std::pair<SubprogramId, std::uint32_t>>> passed;
        std::unordered_set<std::uint64_t> marked;
        std::vector<std::pair<SubprogramId, std::uint32_t>> pending;
        const auto mark = [&](const SubprogramId id, const std::uint32_t slot) {
            if (marked.insert((std::uint64_t { id } << 32U) | slot).second) {
                subprogram_projected_slots_[id].push_back(slot);
                pending.emplace_back(id, slot);
            }
        };
        for (SubprogramId id = 0U; id < count; ++id) {
            if (!impl_.subprograms[id]) {
                continue;
            }
            const auto& listed = impl_.subprograms[id]->operations;
            Operation expanded;
            for (std::size_t at = 0U; at < listed.size(); ++at) {
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                        for (std::size_t entry = 0U; entry < op.signals.size(); ++entry) {
                            if (op.callee < count && op.signals[entry].is_slot()) {
                                passed[(std::uint64_t { op.callee } << 32U) | entry]
                                    .emplace_back(id, op.signals[entry].slot_index().index);
                            }
                        }
                    } else if constexpr (requires { op.signal.is_slot(); }) {
                        if (op.signal.is_slot() && projects_transactions(op)) {
                            mark(id, op.signal.slot_index().index);
                        }
                    }
                }, listed.expanded_ref(at, expanded));
            }
        }
        while (!pending.empty()) {
            const auto [id, slot] = pending.back();
            pending.pop_back();
            if (const auto found = passed.find((std::uint64_t { id } << 32U) | slot);
                found != passed.end()) {
                for (const auto& [invoker, invoker_slot] : found->second) {
                    mark(invoker, invoker_slot);
                }
            }
        }
    }
    std::vector<std::uint8_t> queued(count, 0U);
    // (program, the first member invoking it), in the order found; a
    // driving program's once per invoking process.
    std::vector<std::pair<SubprogramId, std::uint32_t>> work;
    // H4(b) (owner 12-15, member-level copies): a protected method's
    // program has a member per tuple of objects its invocations bind to its
    // container slots (InvokeSubprogram::containers, resolved through the
    // invoking member's own fixed tuple), whose slots are those objects for
    // the kernel's plans and compiles (Member::fixed_containers, member_object).
    // All share the program's operations. At most `per_program_tuples`
    // per program: other invocations bind the base member per activation.
    // work_tuple: per work entry, its tuple (no_slot: the base member).
    constexpr std::size_t per_program_tuples = 64U;
    struct TupleMember {
        SubprogramId program { };
        std::vector<ContainerObjectId> objects;
        std::uint32_t member { no_slot };
        // Invocation sites (caller << 32 | origin) seen before the member.
        std::vector<std::uint64_t> sites;
    };
    std::vector<TupleMember> tuples;
    std::map<std::pair<SubprogramId, std::vector<ContainerObjectId>>, std::uint32_t> tuple_of;
    std::vector<std::uint32_t> tuples_per_program(count, 0U);
    std::vector<std::uint32_t> work_tuple;
    // A contextual program's invocations found so far: (member, position).
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> sites(count);
    // A program's window registers (REPLAN R4 static link) pass as copies
    // in the kernel (R7 S3): an invocation copies each register of the
    // enclosing activation its windows name in, and back out after the
    // activation returns, before its other results (an out or inout actual
    // naming the same object takes the formal's value last). While the
    // program runs, nothing but the program and the programs it invokes
    // reads or writes that activation: the enclosing subprogram waits at
    // the invocation, and VHDL has no closures, so a nested program a
    // program invokes takes its windows from the invoking program's copies
    // (IEEE 1076-2008 4.2.1, 12.1). The program's registers are then its
    // own on every tier, and across a wait (a parked activation).
    const auto copy_windows = [](InvokeSubprogram& invoke,
                                  const std::vector<SubprogramWindow>& windows) {
        if (invoke.windows.size() != windows.size()) {
            throw std::invalid_argument(
                "static kernel invocation binds another number of windows");
        }
        std::vector<SubprogramCopy> copies;
        std::vector<SubprogramCopy> outs_first;
        std::vector<SubprogramCopy> pairs;
        std::vector<SubprogramCopy> ins_last;
        for (std::size_t window = 0U; window < windows.size(); ++window) {
            const auto kind = windows[window].kind;
            const SubprogramCopy in { kind, false, invoke.windows[window],
                windows[window].reg,
                kind == SubprogramRegisterKind::packed ? windows[window].width : 0U };
            auto out = in;
            out.out = true;
            // A register another copy names too: its other in copy reads it
            // first and its other out copy writes it last. Otherwise the in
            // copy precedes its out copy (a container moves:
            // subprogram_copy_moves).
            if (std::ranges::any_of(invoke.copies, [&](const SubprogramCopy& copy) {
                    return copy.kind == kind && copy.caller == in.caller;
                })) {
                outs_first.push_back(out);
                ins_last.push_back(in);
            } else {
                pairs.push_back(in);
                pairs.push_back(out);
            }
        }
        copies.reserve(outs_first.size() + pairs.size() + invoke.copies.size()
            + ins_last.size());
        copies.insert(copies.end(), outs_first.begin(), outs_first.end());
        copies.insert(copies.end(), pairs.begin(), pairs.end());
        copies.insert(copies.end(), invoke.copies.begin(), invoke.copies.end());
        copies.insert(copies.end(), ins_last.begin(), ins_last.end());
        invoke.copies = RareVector<SubprogramCopy> { std::move(copies) };
        invoke.windows = RareVector<std::uint32_t> { };
    };
    const auto note = [&](const std::uint32_t index) {
        // Read through the const accessor (a shared program's member keeps
        // sharing); an invocation with windows is edited (copy_windows).
        const auto& read = std::as_const(members_[index]).operations();
        for (std::uint32_t at = 0U; at < read.size(); ++at) {
            const auto* found = operation_get_if<InvokeSubprogram>(&read[at]);
            if (found == nullptr) {
                continue;
            }
            const InvokeSubprogram* invoke = found;
            InvokeSubprogram* edited = nullptr;
            if (!found->windows.empty()) {
                edited = operation_get_if<InvokeSubprogram>(
                    &members_[index].edit_operations()[at]);
                invoke = edited;
            }
            if (!invoke->signals.empty() && invoke->callee < count) {
                sites[invoke->callee].emplace_back(index, at);
            }
            if (invoke->callee >= count || !impl_.subprograms[invoke->callee]) {
                throw std::invalid_argument(
                    "static kernel invocation names no subprogram program");
            }
            if (edited != nullptr) {
                members_[index].binds_windows = true;
                copy_windows(*edited, impl_.subprograms[edited->callee]->windows);
            }
            auto& widths = subprogram_interface_widths_[invoke->callee];
            for (const auto& copy : invoke->copies) {
                if (copy.kind == SubprogramRegisterKind::packed && !copy.out) {
                    widths.emplace_back(copy.callee, copy.width);
                }
                if (copy.out) {
                    // (What the invoker reads after the program returns:
                    // elide_container_round_trips keeps them.)
                    program_out_registers_[invoke->callee].push_back(copy.callee);
                }
            }
            if (subprogram_drives_[invoke->callee] != 0U) {
                const auto key = (std::uint64_t { invoke->callee } << 32U)
                    | members_[index].process;
                if (driving_members_.emplace(key, no_slot).second) {
                    work.emplace_back(invoke->callee, index);
                    work_tuple.push_back(no_slot);
                }
                continue;
            }
            if (queued[invoke->callee] == 0U) {
                queued[invoke->callee] = 1U;
                work.emplace_back(invoke->callee, index);
                work_tuple.push_back(no_slot);
            }
            // The tuple member of this invocation's objects (a program with
            // signal slots binds per activation: contextual_member).
            if (invoke->containers.empty()) {
                continue;
            }
            if (!invoke->signals.empty()) {
                ++tuple_refused_["signal_slots"];
                continue;
            }
            std::vector<ContainerObjectId> objects;
            objects.reserve(invoke->containers.size());
            bool resolved = true;
            for (const auto ref : invoke->containers) {
                const auto object = member_object(members_[index], ref);
                resolved = resolved && object != std::numeric_limits<ContainerObjectId>::max();
                objects.push_back(object);
            }
            if (!resolved) {
                ++tuple_refused_[members_[index].subprogram == no_slot ? "process_slot"
                        : members_[index].fixed_containers   ? "fixed_member_slot"
                                                             : "base_member_slot"];
                continue;
            }
            const auto& caller = members_[index];
            const auto site = (std::uint64_t { index } << 32U)
                | (at < caller.origin.size() ? caller.origin[at] : at);
            auto key = std::pair { invoke->callee, std::move(objects) };
            auto known = tuple_of.find(key);
            if (known == tuple_of.end()) {
                if (tuples_per_program[invoke->callee] >= per_program_tuples) {
                    ++tuple_refused_["capped"];
                    continue;
                }
                ++tuples_per_program[invoke->callee];
                known = tuple_of.emplace(key, static_cast<std::uint32_t>(tuples.size())).first;
                tuples.push_back({ invoke->callee, key.second, no_slot, { } });
                work.emplace_back(invoke->callee, index);
                work_tuple.push_back(known->second);
            }
            auto& tuple = tuples[known->second];
            if (tuple.member != no_slot) {
                specialized_callees_[site] = tuple.member;
            } else {
                tuple.sites.push_back(site);
            }
        }
    };
    const auto scheduled = static_cast<std::uint32_t>(members_.size());
    for (std::uint32_t index = 0U; index < scheduled; ++index) {
        note(index);
    }
    Operation scratch;
    for (std::size_t position = 0U; position < work.size(); ++position) {
        const auto [id, invoker] = work[position];
        const auto& overlay = *impl_.subprograms[id];
        const auto& calling = members_[invoker];
        const ProcessProgramView program {
            impl_.processes.program_view(calling.process), overlay
        };
        Member member;
        member.process = calling.process;
        member.subprogram = id;
        if (subprogram_drives_[id] != 0U) {
            // The invoking process's scheduled member, whose drivers the
            // program's assignments edit.
            member.driver = invoker < scheduled ? invoker : calling.driver;
        }
        member.kind = StaticKernelMemberKind::behavioral;
        member.vhdl = calling.vhdl;
        member.vhdl_2019 = calling.vhdl_2019;
        member.partition_key = no_slot;
        const auto& operations = program.operations();
        // The program's stored operations, shared until an edit copies them
        // (REPLAN C2: the copies were a second copy of every program).
        if (auto plain = operations.plain_storage();
            plain && (debug_points_ || !has_probe_points(operations))) {
            member.operations_shared = std::move(plain);
        } else {
            static_cast<void>(copy_member_operations(operations, debug_points_,
                member.edit_operations(), scratch, member.stripped_origin));
        }
        member.body_begin = 0U;
        member.prologue_end = 0U;
        member.body_end = static_cast<std::uint32_t>(std::as_const(member).operations().size());
        member.body_identity = operations.body_identity();
        if (!sites[id].empty()) {
            contextual_member(member, sites[id]);
        }
        if (const auto& kinds = program.register_value_kinds();
            member.vhdl
            || std::ranges::any_of(kinds, [](const ValueKind kind) {
                   return kind != ValueKind::logic4;
               })) {
            member.register_kinds.assign(kinds.begin(), kinds.end());
            member.register_kinds.resize(program.register_count(),
                ValueKind::logic4);
        }
        member.registers.assign(program.register_count(), PackedLogic4 { });
        member.container_registers.assign(
            program.container_register_count(), no_container);
        // Every container register stays reference-format (its operations
        // run the reference's, plan_reference_containers), fresh at each
        // activation (invoke_subprogram).
        if (program.container_register_count() != 0U) {
            if (subprogram_container_defaults_.size() < impl_.subprograms.size()) {
                subprogram_container_defaults_.resize(impl_.subprograms.size());
            }
            // Once per program: a driving program has a member per
            // invoking process (step 4d), all with the program's registers.
            auto& defaults = subprogram_container_defaults_[id];
            if (defaults.empty()) {
                const auto types = process_layout_detail::ProcessLayoutAccess::view(
                    program.container_register_types());
                // A register that only binds a design object and is read
                // holds no value of its own, as a process's (a bound register
                // never written has no container, build): its reads take the
                // object's storage (a packed memory's slot, mem_read) instead
                // of a copy of the whole object at each binding. REPLAN R7 S5
                // (12-09): rs_thru_tb's shared gmul copied gexp/glog, 1000
                // elements, for each product.
                std::vector<std::uint8_t> binds(types.size(), 0U);
                std::vector<std::uint8_t> other(types.size(), 0U);
                const auto note_other = [&](const ContainerRegisterId reg) {
                    if (reg < other.size()) {
                        other[reg] = 1U;
                    }
                };
                const auto elements_in_place = [&](const auto& object) {
                    const auto at = planned_object(object);
                    if (at >= container_of_object_.size()
                        || container_of_object_[at] == no_container) {
                        return false;
                    }
                    const auto storage = containers_[container_of_object_[at]].storage;
                    return storage != StaticKernelContainerStorage::dynamic
                        && storage != StaticKernelContainerStorage::strings;
                };
                for (const auto& operation : std::as_const(member).operations()) {
                    if (const auto* bind = operation_get_if<ReadContainerObject>(&operation)) {
                        if (bind->destination >= binds.size()) {
                            continue;
                        }
                        // (A contextual program's object is known at each
                        // activation only. A queue, dynamic, associative or
                        // sparse array, and an object the host holds, has no
                        // elements in place to read: the register holds its
                        // value.)
                        if (bind->object.is_slot() || !elements_in_place(bind->object)) {
                            other[bind->destination] = 1U;
                        } else {
                            binds[bind->destination] = 1U;
                        }
                        continue;
                    }
                    if (const auto* read = operation_get_if<ContainerRead>(&operation);
                        read != nullptr && !read->allocating) {
                        continue;
                    }
                    static_kernel_for_each_container_register(operation, note_other);
                }
                defaults.reserve(types.size());
                for (std::size_t reg = 0U; reg < types.size(); ++reg) {
                    defaults.push_back(binds[reg] != 0U && other[reg] == 0U
                            ? nullptr
                            : impl_.default_container_register(types[reg]));
                }
            }
            member.dynamic_containers = defaults;
        }
        member.strings.assign(program.string_register_count(), KernelString { });
        if (keep_names) {
            profile_names_.push_back(std::string { program.name() } + " subprogram "
                + std::to_string(id));
        }
        const auto index = static_cast<std::uint32_t>(members_.size());
        if (const auto tuple = work_tuple[position]; tuple != no_slot) {
            // A tuple member: its slots are the tuple's objects; its sites
            // run it (invocation_callee).
            member.bound_containers.assign(
                tuples[tuple].objects.begin(), tuples[tuple].objects.end());
            member.fixed_containers = true;
            tuples[tuple].member = index;
            for (const auto site : tuples[tuple].sites) {
                specialized_callees_[site] = index;
            }
            tuples[tuple].sites.clear();
            ++tuple_members_;
        } else if (subprogram_members_[id] == no_slot) {
            subprogram_members_[id] = index;
        }
        if (subprogram_drives_[id] != 0U) {
            driving_members_[(std::uint64_t { id } << 32U) | member.process] = index;
        }
        members_.push_back(std::move(member));
        note(index);
    }
    // A container copy between registers of one type converts between
    // their formats (REPLAN R7 S3b): each side's planning chooses its own
    // (plan_reference_containers). A copy with a register of another type,
    // or of no known one, keeps both reference-format, sharing the value
    // (the reference's copy keeps the actual's type: IEEE 1076-2008
    // 4.2.2.1 lets array parameters pass by copy or by reference).
    // Also the registers every invocation of a program copies in.
    std::vector<std::uint32_t> invocations(count, 0U);
    std::vector<std::vector<std::uint32_t>> copied_in(count);
    std::vector<std::vector<std::uint32_t>> copied_by(count);
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& caller = members_[index];
        for (const auto& operation : caller.operations()) {
            const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
            if (invoke == nullptr || invoke->callee >= count) {
                continue;
            }
            const auto serial = ++invocations[invoke->callee];
            for (const auto& copy : invoke->copies) {
                if (copy.kind != SubprogramRegisterKind::container || copy.out) {
                    continue;
                }
                auto& counts = copied_in[invoke->callee];
                auto& last = copied_by[invoke->callee];
                if (counts.size() <= copy.callee) {
                    counts.resize(copy.callee + 1U, 0U);
                    last.resize(copy.callee + 1U, 0U);
                }
                if (last[copy.callee] != serial) {
                    last[copy.callee] = serial;
                    ++counts[copy.callee];
                }
            }
            const auto& defaults = invoke->callee < subprogram_container_defaults_.size()
                ? subprogram_container_defaults_[invoke->callee]
                : std::vector<Impl::SharedContainerValue> { };
            auto& shared = subprogram_shared_containers_[invoke->callee];
            for (const auto& copy : invoke->copies) {
                if (copy.kind != SubprogramRegisterKind::container) {
                    continue;
                }
                const auto from = static_cast<ContainerRegisterId>(copy.caller);
                const bool same = caller.dynamic_container(from)
                    && copy.callee < defaults.size() && defaults[copy.callee]
                    && caller.dynamic_containers[from]->type
                        == defaults[copy.callee]->type;
                if (!same) {
                    if (shared.size() <= copy.callee) {
                        shared.resize(copy.callee + 1U, 0U);
                    }
                    shared[copy.callee] = 1U;
                }
            }
        }
    }
    subprogram_copied_in_.assign(count, { });
    for (SubprogramId id = 0U; id < count; ++id) {
        auto& flags = subprogram_copied_in_[id];
        flags.assign(copied_in[id].size(), 0U);
        for (std::size_t reg = 0U; reg < flags.size(); ++reg) {
            flags[reg] = copied_in[id][reg] == invocations[id] ? 1U : 0U;
        }
    }
    // Every actual each contextual program's slots may bind (a contextual
    // caller passes on its own slots' actuals), to a fixed point.
    for (bool changed = true; changed;) {
        changed = false;
        for (auto instance = scheduled; instance < members_.size(); ++instance) {
            auto& callee = members_[instance];
            const auto id = callee.subprogram;
            if (sites[id].empty()) {
                continue;
            }
            const auto slots = callee.contextual_representatives.size();
            callee.slot_actuals.resize(slots);
            for (const auto& [index, at] : sites[id]) {
                const auto& caller = members_[index];
                const auto& invoke = operation_get<InvokeSubprogram>(
                    caller.operations()[at]);
                const auto through = caller.invoke_slots.find(at);
                for (std::size_t slot = 0U; slot < slots && slot < invoke.signals.size();
                     ++slot) {
                    auto& actuals = callee.slot_actuals[slot];
                    const auto add = [&](const SignalId signal) {
                        if (std::ranges::find(actuals, signal) == actuals.end()) {
                            actuals.push_back(signal);
                            changed = true;
                        }
                    };
                    if (through != caller.invoke_slots.end()
                        && through->second[slot] != no_slot) {
                        if (through->second[slot] < caller.slot_actuals.size()) {
                            for (const auto signal :
                                caller.slot_actuals[through->second[slot]]) {
                                add(signal);
                            }
                        }
                    } else {
                        add(invoke.signals[slot].id());
                    }
                }
            }
        }
    }
    // The programs that may suspend the invoking thread: those with a wait
    // or STOP/FINISH, and those invoking one.
    subprogram_suspends_.assign(count, 0U);
    std::vector<std::vector<SubprogramId>> invokers(count);
    std::vector<SubprogramId> pending;
    for (SubprogramId id = 0U; id < count; ++id) {
        if (subprogram_members_[id] == no_slot) {
            continue;
        }
        for (const auto& operation : std::as_const(members_[subprogram_members_[id]]).operations()) {
            const bool suspends = visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    if (op.callee < count) {
                        invokers[op.callee].push_back(id);
                    }
                    return false;
                } else {
                    // (A STOP or FINISH, which only a run that reaches it
                    // suspends, does not: a direct activation reaching one
                    // deoptimizes there to a thread, run_program_direct;
                    // owner Q-H4-OWNER-3.)
                    return std::is_same_v<T, WaitFor> || std::is_same_v<T, WaitForever>
                        || std::is_same_v<T, WaitOn>;
                }
            }, operation);
            if (suspends && subprogram_suspends_[id] == 0U) {
                subprogram_suspends_[id] = 1U;
                pending.push_back(id);
            }
        }
    }
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        for (const auto invoker : invokers[id]) {
            if (subprogram_suspends_[invoker] == 0U) {
                subprogram_suspends_[invoker] = 1U;
                pending.push_back(invoker);
            }
        }
    }
    // The programs that may reach a STOP or FINISH (themselves or through
    // those they invoke): run directly, they park at one there
    // (park_stopped_activation); a thread running reference operations
    // invokes them at a boundary (invoke_boundary), whose activation parks.
    subprogram_stops_.assign(count, 0U);
    for (SubprogramId id = 0U; id < count; ++id) {
        if (subprogram_members_[id] == no_slot) {
            continue;
        }
        for (const auto& operation : std::as_const(members_[subprogram_members_[id]]).operations()) {
            if (stop_deoptimizes(operation) && subprogram_stops_[id] == 0U) {
                subprogram_stops_[id] = 1U;
                pending.push_back(id);
            }
        }
    }
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        for (const auto invoker : invokers[id]) {
            if (subprogram_stops_[invoker] == 0U) {
                subprogram_stops_[invoker] = 1U;
                pending.push_back(invoker);
            }
        }
    }
    // The programs whose activations are never set aside hold their
    // containers natively: none that may suspend, and none on a cycle of
    // invocations (a recursive one, IEEE 1800-2023 13.4.2), found as the
    // strongly connected components of the invocation graph (Kosaraju:
    // finishing order over the invoked edges, then components over the
    // invoking ones).
    std::vector<std::vector<SubprogramId>> invoked(count);
    std::vector<std::uint8_t> self_invoking(count, 0U);
    for (SubprogramId id = 0U; id < count; ++id) {
        for (const auto invoker : invokers[id]) {
            invoked[invoker].push_back(id);
            if (invoker == id) {
                self_invoking[id] = 1U;
            }
        }
    }
    std::vector<SubprogramId> finished;
    finished.reserve(count);
    {
        std::vector<std::uint8_t> seen(count, 0U);
        std::vector<std::pair<SubprogramId, std::size_t>> stack;
        for (SubprogramId root = 0U; root < count; ++root) {
            if (seen[root] != 0U) {
                continue;
            }
            seen[root] = 1U;
            stack.emplace_back(root, 0U);
            while (!stack.empty()) {
                auto& [id, next] = stack.back();
                if (next < invoked[id].size()) {
                    const auto to = invoked[id][next++];
                    if (seen[to] == 0U) {
                        seen[to] = 1U;
                        stack.emplace_back(to, 0U);
                    }
                    continue;
                }
                finished.push_back(id);
                stack.pop_back();
            }
        }
    }
    std::vector<std::uint32_t> component(count, no_slot);
    std::vector<std::uint32_t> component_size;
    for (auto order = finished.size(); order-- > 0U;) {
        const auto root = finished[order];
        if (component[root] != no_slot) {
            continue;
        }
        const auto label = static_cast<std::uint32_t>(component_size.size());
        component_size.push_back(0U);
        std::vector<SubprogramId> walk { root };
        component[root] = label;
        while (!walk.empty()) {
            const auto id = walk.back();
            walk.pop_back();
            ++component_size[label];
            for (const auto invoker : invokers[id]) {
                if (component[invoker] == no_slot) {
                    component[invoker] = label;
                    walk.push_back(invoker);
                }
            }
        }
    }
    subprogram_native_containers_.assign(count, 0U);
    for (SubprogramId id = 0U; id < count; ++id) {
        subprogram_native_containers_[id] = subprogram_suspends_[id] == 0U
                && self_invoking[id] == 0U
                && component_size[component[id]] == 1U
            ? 1U : 0U;
    }
    // An interface register whose invocations copy different widths (or
    // one the lowering left unknown) is a reference value.
    for (auto& registers : program_out_registers_) {
        std::ranges::sort(registers);
        registers.erase(std::unique(registers.begin(), registers.end()), registers.end());
    }
    for (auto& widths : subprogram_interface_widths_) {
        std::ranges::sort(widths);
        std::size_t kept = 0U;
        for (std::size_t entry = 0U; entry < widths.size(); ++entry) {
            if (kept != 0U && widths[kept - 1U].first == widths[entry].first) {
                if (widths[kept - 1U].second != widths[entry].second) {
                    widths[kept - 1U].second = 0U;
                }
                continue;
            }
            widths[kept++] = widths[entry];
        }
        widths.resize(kept);
    }
    apply_program_arena_aliases();
    add_program_specializations(keep_names);
}

void Interpreter::Impl::StaticKernel::apply_program_arena_aliases()
{
    // A protected method's program copy names its object's private
    // variables directly (H4(b)); a register it binds from one of them and
    // writes back only to it is that variable (IEEE 1076-2008 4.2.2.1,
    // 5.6.2), so it takes the object's kernel arena storage instead of a
    // reference-format copy read in and written back whole at each call.
    // Only programs whose registers the kernel holds (no suspension or
    // recursion: subprogram_native_containers_), as for a process.
    // FSIM_PROFILE_KERNEL: each register bound to an arena object that
    // stays a copy, and why.
    const bool profile = std::getenv("FSIM_PROFILE_KERNEL") != nullptr;
    for (auto& member : members_) {
        if (!member.vhdl || member.subprogram == no_slot) {
            continue;
        }
        const char* skipped = member.subprogram >= subprogram_native_containers_.size()
                || subprogram_native_containers_[member.subprogram] == 0U
            ? "program"
            : member.dynamic_containers.empty() ? "no_copies" : nullptr;
        if (skipped != nullptr) {
            if (profile) {
                std::cerr << "fsim-kernel: program-arena-alias skipped=" << skipped
                          << " program=" << member.subprogram << '\n';
            }
            continue;
        }
        const auto alias = dynamic_object_aliases(member, true);
        // Each register's first binding of a known object, in one pass (a
        // pass per register made the kernel's set-up quadratic in a
        // program's operations).
        constexpr std::uint32_t unbound = std::numeric_limits<std::uint32_t>::max() - 1U;
        static_assert(unbound != no_container);
        std::vector<std::uint32_t> first_bound(member.dynamic_containers.size(), unbound);
        for (const auto& operation : std::as_const(member).operations()) {
            const auto* bind = operation_get_if<ReadContainerObject>(&operation);
            if (bind != nullptr && bind->destination < first_bound.size()
                && first_bound[bind->destination] == unbound
                && member_object(member, bind->object) < container_of_object_.size()) {
                first_bound[bind->destination]
                    = container_of_object_[member_object(member, bind->object)];
            }
        }
        for (std::size_t id = 0U; id < alias.size() && id < member.dynamic_containers.size();
             ++id) {
            if (!member.dynamic_containers[id]) {
                continue;
            }
            // The arena object its binding names (dynamic_object_aliases
            // found one, the same at every binding).
            const std::uint32_t object
                = first_bound[id] == unbound ? no_container : first_bound[id];
            const char* declined = object == no_container ? nullptr
                : containers_[object].storage != StaticKernelContainerStorage::elements
                ? "storage"
                : alias[id] == 0U ? "uses"
                : !(containers_[object].type == member.dynamic_containers[id]->type)
                ? "type"
                : nullptr;
            if (declined != nullptr && profile) {
                const auto& register_type = member.dynamic_containers[id]->type;
                std::cerr << "fsim-kernel: program-arena-alias declined=" << declined
                          << " program=" << member.subprogram << " c" << id
                          << " register_width=" << register_type.element_width
                          << " object_width=" << containers_[object].type.element_width
                          << " object=" << containers_[object].object << '\n';
            }
            if (object == no_container || declined != nullptr) {
                continue;
            }
            member.container_registers[id] = object;
            member.dynamic_containers[id].reset();
            if (member.object_aliases.size() < member.container_registers.size()) {
                member.object_aliases.resize(member.container_registers.size(), 0U);
            }
            member.object_aliases[id] = 1U;
            // (Each activation keeps it, reset_program_containers: the
            // object's value is its own. The program's defaults stay: its
            // other members share them.)
        }
        if (std::ranges::none_of(member.dynamic_containers,
                [](const auto& value) { return static_cast<bool>(value); })) {
            member.dynamic_containers.clear();
        }
    }
}

void Interpreter::Impl::StaticKernel::add_program_specializations(const bool keep_names)
{
    // REPLAN R7 S7: a shared VHDL function program runs one generic body,
    // so a loop bounded by a constant argument (rs_thru_tb's gf_mult_school
    // of M = 8, POLY = 16#11D#, from 540 instances) neither unrolls nor
    // folds as an instance's own process body does (specialize_member).
    // The invocations whose packed in copies are constants in the invoking
    // body are grouped by those constants; each group activates a copy of
    // the program's member that specialize_member specializes on them (the
    // program itself stays one generic body: Q-BF-05/06). The others, and
    // every reference-evaluated invocation, run the program's own member.
    constexpr bool enabled = true;
    const auto count = subprogram_members_.size();
    // A run with execution points (the debugger, --foreign-probes) keeps
    // every statement, call and frame: specialize_member drops DebugPoint
    // and CallableFramePush/Pop operations (as a process member, every one
    // a thread there, is never specialized).
    if (!enabled || count == 0U || debug_points_) {
        return;
    }
    // A program that loops (a backward edge: something to unroll), never
    // suspends, invokes nothing, drives nothing and binds no signals per
    // activation; its first operation calls its body, which returns to its
    // ReturnSubprogram (the activation's end).
    std::vector<std::uint32_t> stop_of(count, no_slot);
    for (SubprogramId id = 0U; id < count; ++id) {
        const auto base = subprogram_members_[id];
        if (base == no_slot || subprogram_drives_[id] != 0U
            || subprogram_suspends_[id] != 0U) {
            continue;
        }
        const auto& member = members_[base];
        const auto& operations = member.operations();
        if (!member.vhdl || !member.contextual_representatives.empty()
            || member.binds_windows || operations.empty()) {
            continue;
        }
        const auto* call = operation_get_if<Call>(&operations[0]);
        if (call == nullptr || call->return_target >= operations.size()
            || !operation_holds<ReturnSubprogram>(operations[call->return_target])) {
            continue;
        }
        bool loops = false;
        bool leaf = true;
        for (std::uint32_t at = 0U; at < operations.size() && leaf; ++at) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Jump>) {
                    loops = loops || op.target <= at;
                } else if constexpr (std::is_same_v<T, Branch>) {
                    loops = loops || op.when_true <= at || op.when_false <= at;
                } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    leaf = false;
                }
            }, operations[at]);
        }
        if (loops && leaf) {
            stop_of[id] = call->return_target;
        }
    }
    const auto kind_of = [](const Member& member, const RegisterId reg) {
        return reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                  : ValueKind::logic4;
    };
    // What the searches below ask of the invoking body: where each register
    // and container is written or named, and how far back the straight-line
    // operations before a position reach. Made once for a body, so a long
    // block with many invocations is not walked again for every actual
    // (UVVM's rand_multi_method_tb: minutes).
    std::vector<std::uint8_t> leader;
    struct BodyIndex {
        struct Write {
            RegisterId reg { };
            std::uint32_t at { };
            std::uint32_t width { };
        };
        struct Touch {
            ContainerRegisterId container { };
            std::uint32_t at { };
        };
        // By register (container), then position.
        std::vector<Write> writes;
        std::vector<Touch> touches;
        // The first operation the ones before `at` run on from in order: the
        // start of its block, or the end of the last operation that runs
        // other code, which may write any register.
        std::vector<std::uint32_t> floor;
        // The width all writers of a register give it, by register.
        std::unordered_map<RegisterId, std::uint32_t> widths;

        [[nodiscard]] std::span<const Write> writes_of(const RegisterId reg) const
        {
            const auto found = std::ranges::equal_range(writes, reg, { }, &Write::reg);
            return { found.begin(), found.end() };
        }
        // The last write of `reg` in [floor[at], at).
        [[nodiscard]] std::optional<std::uint32_t> last_write(
            const RegisterId reg, const std::uint32_t at) const
        {
            const auto of = writes_of(reg);
            const auto next = std::ranges::lower_bound(of, at, { }, &Write::at);
            return next != of.begin() && std::prev(next)->at >= floor[at]
                ? std::optional { std::prev(next)->at }
                : std::nullopt;
        }
        // The last operation naming `container` in [floor[at], at).
        [[nodiscard]] std::optional<std::uint32_t> last_touch(
            const ContainerRegisterId container, const std::uint32_t at) const
        {
            const auto of = std::ranges::equal_range(
                touches, container, { }, &Touch::container);
            const auto next = std::ranges::lower_bound(of, at, { }, &Touch::at);
            return next != of.begin() && std::prev(next)->at >= floor[at]
                ? std::optional { std::prev(next)->at }
                : std::nullopt;
        }
    } body;
    const auto index_body = [&](const Member& member) {
        body = { };
        const auto& operations = member.operations();
        const auto size = static_cast<std::uint32_t>(operations.size());
        body.floor.resize(std::size_t { size } + 1U);
        std::vector<WrittenRegister> written;
        std::uint32_t floor = 0U;
        for (std::uint32_t at = 0U; at <= size; ++at) {
            floor = leader[at] != 0U ? at : floor;
            body.floor[at] = floor;
            if (at == size) {
                break;
            }
            const auto& operation = operations[at];
            const bool runs_other = visit_operation([](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                return std::is_same_v<T, Call> || std::is_same_v<T, Return>
                    || std::is_same_v<T, InvokeSubprogram>
                    || std::is_same_v<T, ReturnSubprogram> || std::is_same_v<T, Fork>
                    || std::is_same_v<T, ForkEnd>;
            }, operation);
            if (runs_other) {
                floor = at + 1U;
            }
            static_kernel_compiled_detail::operation_written_registers(operation, written);
            for (const auto& entry : written) {
                body.writes.push_back({ entry.reg, at, entry.width });
            }
            static_kernel_for_each_container_register(operation,
                [&](const ContainerRegisterId id) { body.touches.push_back({ id, at }); });
        }
        std::ranges::stable_sort(body.writes, { }, &BodyIndex::Write::reg);
        std::ranges::stable_sort(body.touches, { }, &BodyIndex::Touch::container);
    };
    // The value register `reg` holds at operation `at` of the indexed
    // `member`, when the straight-line operations before it in its block
    // load a constant into it (through copies).
    const auto constant_at = [&](const Member& member, std::uint32_t at,
                                 RegisterId reg) -> std::optional<PackedLogic4> {
        const auto& operations = member.operations();
        while (const auto write = body.last_write(reg, at)) {
            at = *write;
            const auto& operation = operations[at];
            if (const auto* load = operation_get_if<LoadConstant>(&operation);
                load != nullptr && load->destination == reg) {
                return load->value;
            }
            const auto* copy = operation_get_if<CopyRegister>(&operation);
            if (copy == nullptr || copy->destination != reg
                || kind_of(member, copy->source) != kind_of(member, reg)) {
                return std::nullopt;
            }
            reg = copy->source;
        }
        return std::nullopt;
    };
    // REPLAN R7 S5: the container actual `actual` of the invocation at `at`
    // when the block builds it from a packed register: a one-dimensional
    // create of constant bounds, a from_packed of the register (unchanged
    // up to the invocation), then copies of the container, with no other
    // operation of the block in between touching those containers.
    const auto signal_width_of = [&](const SignalId signal) -> std::uint32_t {
        if (signal < slot_of_signal_.size() && slot_of_signal_[signal] != no_slot) {
            return slots_[slot_of_signal_[signal]].width;
        }
        if (signal < family_of_signal_.size() && family_of_signal_[signal] != no_slot) {
            return families_[family_of_signal_[signal]].width;
        }
        return static_cast<std::uint32_t>(impl_.get_signal(signal).initial_value.width());
    };
    const auto integer_of = [](const PackedLogic4& value) -> std::optional<std::int64_t> {
        const auto bits = value.to_msb_string();
        if (bits.empty() || bits.size() > 64U
            || bits.find_first_not_of("01") != std::string::npos) {
            return std::nullopt;
        }
        std::uint64_t word = 0U;
        for (const char bit : bits) {
            word = (word << 1U) | (bit == '1' ? 1U : 0U);
        }
        if (bits.size() < 64U && bits.front() == '1') {
            word |= ~std::uint64_t { 0 } << bits.size();
        }
        return static_cast<std::int64_t>(word);
    };
    std::map<std::string, std::size_t> packed_refusals;
    const auto packed_actual = [&](const Member& member, const std::uint32_t at,
                                   const ContainerRegisterId actual)
        -> std::optional<ProgramSpecialization::PackedActual> {
        const char* why = "block_start";
        struct Note {
            std::map<std::string, std::size_t>& refusals;
            const char*& why;
            bool profile;
            bool found { };
            ~Note()
            {
                if (profile && !found) {
                    ++refusals[why];
                }
            }
        } note { packed_refusals, why, profile_ };
        const auto& operations = member.operations();
        ProgramSpecialization::PackedActual found;
        found.caller = static_cast<std::uint32_t>(&member - members_.data());
        found.at = at;
        found.actual = actual;
        found.containers.push_back(actual);
        auto current = actual;
        bool have_value = false;
        if (leader[body.floor[at]] == 0U) {
            why = "runs_other";
        }
        std::uint32_t pos = at;
        for (;;) {
            // The operations between name none of the containers.
            std::optional<std::uint32_t> touch;
            for (const auto container : found.containers) {
                if (const auto last = body.last_touch(container, pos);
                    last && (!touch || *last > *touch)) {
                    touch = last;
                }
            }
            if (!touch) {
                return std::nullopt;
            }
            pos = *touch;
            const auto& operation = operations[pos];
            if (const auto* copy = operation_get_if<CopyContainerRegister>(&operation);
                copy != nullptr && copy->destination == current && !have_value) {
                found.builds.push_back(pos);
                current = copy->source;
                found.containers.push_back(current);
                continue;
            }
            if (const auto* shaped = operation_get_if<VhdlShaped>(&operation);
                shaped != nullptr && shaped->target == current) {
                if (!have_value && shaped->operation == VhdlShapedOperation::from_packed) {
                    if (const auto later = body.last_write(shaped->value, at);
                        later && *later > pos) {
                        why = "value_rewritten";
                        return std::nullopt;
                    }
                    found.value = shaped->value;
                    have_value = true;
                    found.builds.push_back(pos);
                    continue;
                }
                if (have_value && shaped->operation == VhdlShapedOperation::create
                    && shaped->operands.size() == 2U && shaped->directions.size() == 1U
                    && shaped->inner.empty()) {
                    const auto left = constant_at(member, pos, shaped->operands[0]);
                    const auto right = constant_at(member, pos, shaped->operands[1]);
                    const auto low = left ? integer_of(*left) : std::nullopt;
                    const auto high = right ? integer_of(*right) : std::nullopt;
                    if (!low || !high) {
                        why = "bounds_not_constant";
                        return std::nullopt;
                    }
                    const bool down = shaped->directions[0] != 0U;
                    const auto span = down ? *low - *high : *high - *low;
                    // (Any count of elements a packed register holds: a wide
                    // formal is passed by reference, closure audit item
                    // 1(b); the bound keeps the register's width in 32 bits.)
                    if (span < 0
                        || static_cast<std::uint64_t>(span + 1)
                                * std::max<std::uint64_t>(shaped->type.element_width, 1U)
                            > (std::uint64_t { 1 } << 30U)) {
                        why = "span";
                        if (profile_) {
                            ++packed_refusals["span detail left=" + left->to_msb_string()
                                + " right=" + right->to_msb_string() + " direction="
                                + std::to_string(shaped->directions[0])];
                        }
                        return std::nullopt;
                    }
                    // IEEE 1076-2008 9.3.3: the actual has exactly the bits of
                    // the register it was built from (from_packed checks
                    // the length); every writer of the register writes
                    // that width.
                    const auto element = shaped->type.element_width;
                    if (element == 0U || shaped->type.element_kind != ContainerElementKind::Packed) {
                        why = "element";
                        return std::nullopt;
                    }
                    found.width = static_cast<std::uint32_t>(span + 1) * element;
                    found.left = *low;
                    found.right = *high;
                    found.descending = down;
                    found.element_width = element;
                    // The width the writers of `reg` give it when they agree
                    // (0: unknown, or they differ). A register being resolved
                    // further up (an element insert into itself) gives
                    // `pending`, which agrees with any width.
                    constexpr std::uint32_t pending = std::numeric_limits<std::uint32_t>::max();
                    std::vector<RegisterId> visiting;
                    const auto register_width_of = [&](const auto&,
                                                       const auto& self_stated,
                                                       const RegisterId reg,
                                                       const std::uint32_t depth)
                        -> std::uint32_t {
                        if (std::ranges::find(visiting, reg) != visiting.end()) {
                            return pending;
                        }
                        if (depth > 8U) {
                            return 0U;
                        }
                        visiting.push_back(reg);
                        std::uint32_t agreed = 0U;
                        bool any = false;
                        bool known = true;
                        for (const auto& entry : body.writes_of(reg)) {
                            const auto width = entry.width != 0U
                                ? entry.width
                                : self_stated(self_stated, operations[entry.at], depth + 1U);
                            if (width == pending) {
                                continue;
                            }
                            known = known && width != 0U && (!any || width == agreed);
                            agreed = width;
                            any = true;
                        }
                        visiting.pop_back();
                        if (!known) {
                            return 0U;
                        }
                        if (any) {
                            return agreed;
                        }
                        // No writer states a width (none, or only inserts
                        // into itself): the register's elaborated width
                        // (audit r25 F5: `pending` agreed with any width).
                        return reg < member.registers.size() && member.registers[reg].width() != 0U
                            ? static_cast<std::uint32_t>(member.registers[reg].width())
                            : pending;
                    };
                    const auto stated_width = [&](const auto& self, const Operation& writer,
                                                  const std::uint32_t depth) -> std::uint32_t {
                        // (A search that starts here, not within another
                        // one's, gives the same width each time.)
                        const auto width_of = [&](const RegisterId reg) {
                            if (depth != 0U) {
                                return register_width_of(register_width_of, self, reg, depth);
                            }
                            if (const auto known = body.widths.find(reg);
                                known != body.widths.end()) {
                                return known->second;
                            }
                            const auto width
                                = register_width_of(register_width_of, self, reg, depth);
                            body.widths.emplace(reg, width);
                            return width;
                        };
                        if (const auto* copy = operation_get_if<CopyRegister>(&writer)) {
                            return width_of(copy->source);
                        }
                        if (const auto* load = operation_get_if<LoadConstant>(&writer)) {
                            return static_cast<std::uint32_t>(load->value.width());
                        }
                        if (const auto* insert = operation_get_if<Insert>(&writer)) {
                            return width_of(insert->target);
                        }
                        if (const auto* insert = operation_get_if<DynamicInsert>(&writer)) {
                            return width_of(insert->target);
                        }
                        if (const auto* insert = operation_get_if<DynamicPartInsert>(&writer)) {
                            return width_of(insert->target);
                        }
                        return 0U;
                    };
                    for (const auto& entry : body.writes_of(found.value)) {
                        const auto& other = operations[entry.at];
                        auto width = entry.width;
                        // A signal read writes the signal's width, as
                        // compile_once defines it.
                        if (const auto* read = operation_get_if<ReadSignal>(&other);
                            read != nullptr && width == 0U && !read->signal.is_slot()
                            && entry.reg == read->destination) {
                            width = static_kernel_compiled_detail::sampled_read_width(
                                *read, signal_width_of(read->signal.id()));
                        }
                        // (An operation that states no width, 0, writes
                        // the width the kernel compile gives it: a copy
                        // its source's, a constant its value's, an
                        // insert its target's; stated_width.)
                        const auto resolved = width != 0U
                            ? width
                            : stated_width(stated_width, other, 0U);
                        if (resolved != found.width && resolved != pending) {
                            why = "value_width";
                            if (profile_) {
                                ++packed_refusals["value_width detail written="
                                    + std::to_string(width) + " resolved="
                                    + std::to_string(resolved) + " actual="
                                    + std::to_string(found.width) + " element="
                                    + std::to_string(element) + " writer="
                                    + operation_type_name(other)];
                            }
                            return std::nullopt;
                        }
                    }
                    found.builds.push_back(pos);
                    note.found = true;
                    return found;
                }
                why = shaped->operation == VhdlShapedOperation::create ? "create_shape"
                    : shaped->operation == VhdlShapedOperation::from_packed ? "second_from_packed"
                    : "other_shaped_write";
                return std::nullopt;
            }
            why = "touched";
            return std::nullopt;
        }
    };
    // Kernel-plan trace: why invocations of an eligible program were not
    // grouped.
    std::size_t eligible_sites = 0U;
    std::size_t no_constant = 0U;
    std::size_t kind_differs = 0U;
    std::size_t contextual = 0U;
    struct Group {
        SubprogramId id { };
        ProgramSpecialization specialization;
        std::vector<std::uint64_t> sites;
    };
    std::map<std::string, Group> groups;
    const auto members = static_cast<std::uint32_t>(members_.size());
    for (std::uint32_t index = 0U; index < members; ++index) {
        const auto& caller = members_[index];
        if (caller.subprogram != no_slot) {
            continue;
        }
        const auto& operations = caller.operations();
        bool invokes = false;
        for (const auto& operation : operations) {
            if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                invoke != nullptr && invoke->callee < count
                && stop_of[invoke->callee] != no_slot) {
                invokes = true;
                break;
            }
        }
        if (!invokes) {
            continue;
        }
        // Block leaders: jump, branch and call targets, the activation's
        // entries.
        leader.assign(operations.size() + 1U, 0U);
        leader[0] = 1U;
        for (const auto entry : { caller.body_begin, caller.prologue_end }) {
            if (entry < leader.size()) {
                leader[entry] = 1U;
            }
        }
        for (std::uint32_t at = 0U; at < operations.size(); ++at) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                const auto mark = [&](const std::uint32_t target) {
                    if (target < leader.size()) {
                        leader[target] = 1U;
                    }
                };
                if constexpr (std::is_same_v<T, Jump>) {
                    mark(op.target);
                } else if constexpr (std::is_same_v<T, Branch>) {
                    mark(op.when_true);
                    mark(op.when_false);
                } else if constexpr (std::is_same_v<T, Call>) {
                    mark(op.target);
                    mark(op.return_target);
                }
            }, operations[at]);
        }
        index_body(caller);
        for (std::uint32_t at = 0U; at < operations.size(); ++at) {
            const auto* invoke = operation_get_if<InvokeSubprogram>(&operations[at]);
            if (invoke == nullptr || invoke->callee >= count
                || stop_of[invoke->callee] == no_slot) {
                continue;
            }
            ++eligible_sites;
            if (!invoke->signals.empty()) {
                ++contextual;
                continue;
            }
            // A site that runs a tuple member (H4(b), add_subprogram_members)
            // keeps it.
            if (const auto origin = at < members_[index].origin.size()
                        ? members_[index].origin[at] : at;
                specialized_callees_.contains((std::uint64_t { index } << 32U) | origin)) {
                continue;
            }
            const auto& callee = members_[subprogram_members_[invoke->callee]];
            std::vector<std::pair<RegisterId, PackedLogic4>> constants;
            std::vector<RegisterId> outs;
            std::vector<RegisterId> ins;
            bool clean = true;
            for (const auto& copy : invoke->copies) {
                if (copy.kind != SubprogramRegisterKind::packed) {
                    continue;
                }
                if (copy.out) {
                    outs.push_back(copy.callee);
                    continue;
                }
                ins.push_back(copy.callee);
                if (std::ranges::any_of(constants, [&](const auto& known) {
                        return known.first == copy.callee;
                    })) {
                    // (Two copies into one register: not specialized.)
                    clean = false;
                    break;
                }
                if (copy.callee >= callee.registers.size()
                    || kind_of(caller, copy.caller) != kind_of(callee, copy.callee)) {
                    ++kind_differs;
                    continue;
                }
                auto value = constant_at(caller, at, copy.caller);
                if (value && (copy.width == 0U || value->width() == copy.width)) {
                    constants.emplace_back(copy.callee, std::move(*value));
                }
            }
            if (!clean) {
                continue;
            }
            // Container actuals built from packed registers of constant
            // shape: the copy holds each formal as a packed register of
            // that shape (apply_packed_actuals), so the shapes are among
            // the constants the group shares.
            std::vector<ProgramSpecialization::PackedActual> actuals;
            for (const auto& copy : invoke->copies) {
                if (copy.kind != SubprogramRegisterKind::container || copy.out) {
                    continue;
                }
                if (auto actual = packed_actual(caller, at, copy.caller)) {
                    actual->formal = copy.callee;
                    actuals.push_back(std::move(*actual));
                }
            }
            if (constants.empty() && actuals.empty()) {
                ++no_constant;
                continue;
            }
            std::ranges::sort(constants, { },
                &std::pair<RegisterId, PackedLogic4>::first);
            std::string key = std::to_string(invoke->callee);
            for (const auto& [reg, value] : constants) {
                key += ' ' + std::to_string(reg) + '=' + value.to_msb_string();
            }
            for (const auto& actual : actuals) {
                key += " f" + std::to_string(actual.formal) + '=' + std::to_string(actual.left)
                    + (actual.descending ? "d" : "t") + std::to_string(actual.right) + 'e'
                    + std::to_string(actual.element_width);
            }
            auto& group = groups[key];
            if (group.sites.empty()) {
                group.id = invoke->callee;
                group.specialization.stop = stop_of[invoke->callee];
                group.specialization.constants = std::move(constants);
                group.specialization.live_at_stop.assign(
                    (callee.registers.size() + 63U) / 64U, 0U);
            }
            for (const auto reg : outs) {
                if (reg < callee.registers.size()) {
                    group.specialization.live_at_stop[reg / 64U]
                        |= std::uint64_t { 1 } << (reg % 64U);
                }
            }
            for (const auto reg : ins) {
                if (reg < callee.registers.size()
                    && std::ranges::find(group.specialization.copied_in, reg)
                        == group.specialization.copied_in.end()) {
                    group.specialization.copied_in.push_back(reg);
                }
            }
            for (auto& actual : actuals) {
                group.specialization.packed_actuals.push_back(std::move(actual));
            }
            group.sites.push_back((std::uint64_t { index } << 32U) | at);
        }
    }
    // At most this many specialized members per program, the groups with
    // the most invocations first.
    constexpr std::size_t per_program = 4U;
    std::vector<Group*> ordered;
    for (auto& [key, group] : groups) {
        ordered.push_back(&group);
    }
    std::ranges::stable_sort(ordered, [](const Group* left, const Group* right) {
        return left->id != right->id ? left->id < right->id
                                     : left->sites.size() > right->sites.size();
    });
    if (support::trace_enabled(support::TraceChannel::kernel_plan)) {
        std::size_t programs = 0U;
        for (const auto stop : stop_of) {
            programs += stop != no_slot ? 1U : 0U;
        }
        std::ostringstream record;
        record << "program-specialize: eligible_programs=" << programs
               << " sites=" << eligible_sites << " groups=" << groups.size()
               << " no_constant=" << no_constant << " kind_differs=" << kind_differs
               << " contextual=" << contextual;
        for (const auto* group : ordered) {
            record << " [" << group->id << ": sites=" << group->sites.size()
                   << " constants=" << group->specialization.constants.size() << ']';
        }
        support::trace(support::TraceChannel::kernel_plan, record.str());
    }
    std::size_t made = 0U;
    for (std::size_t at = 0U; at < ordered.size(); ++at) {
        made = at > 0U && ordered[at - 1U]->id == ordered[at]->id ? made + 1U : 0U;
        if (made >= per_program) {
            continue;
        }
        auto& group = *ordered[at];
        const auto base = subprogram_members_[group.id];
        Member clone = members_[base];
        clone.program_specialization
            = static_cast<std::uint32_t>(program_specializations_.size());
        group.specialization.sites = group.sites.size();
        program_specializations_.push_back(std::move(group.specialization));
        const auto index = static_cast<std::uint32_t>(members_.size());
        if (keep_names) {
            profile_names_.push_back(base < profile_names_.size()
                    ? profile_names_[base] + " specialized"
                    : std::string { "specialized program" });
        }
        members_.push_back(std::move(clone));
        for (const auto site : group.sites) {
            specialized_callees_[site] = index;
        }
    }
    for (const auto& [reason, refused] : packed_refusals) {
        profile_counts_["packed actual refused " + reason] += refused;
    }
    if (profile_) {
        std::size_t recorded = 0U;
        for (const auto& specialization : program_specializations_) {
            recorded += specialization.packed_actuals.size();
        }
        profile_counts_["packed actual recorded"] += recorded;
    }
}

void Interpreter::Impl::StaticKernel::pack_constant_locals(const std::uint32_t member_index)
{
    constexpr bool enabled = true;
    auto& copy = members_[member_index];
    if (!enabled || !copy.vhdl || copy.program_specialization >= program_specializations_.size()) {
        return;
    }
    auto& operations = copy.edit_operations();
    const auto size = static_cast<std::uint32_t>(operations.size());
    const auto kind_of = [&](const RegisterId reg) {
        return reg < copy.register_kinds.size() ? copy.register_kinds[reg] : ValueKind::logic4;
    };
    // Block leaders: a constant is found only in the operations of its
    // block before the use.
    std::vector<std::uint8_t> leader(size + 1U, 0U);
    leader[0] = 1U;
    for (std::uint32_t at = 0U; at < size; ++at) {
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            const auto mark = [&](const InstructionIndex target) {
                if (target <= size) {
                    leader[target] = 1U;
                }
            };
            if constexpr (std::is_same_v<T, Jump>) {
                mark(op.target);
                mark(at + 1U);
            } else if constexpr (std::is_same_v<T, Branch>) {
                mark(op.when_true);
                mark(op.when_false);
                mark(at + 1U);
            } else if constexpr (std::is_same_v<T, Call>) {
                mark(op.target);
                mark(op.return_target);
                mark(at + 1U);
            } else if constexpr (std::is_same_v<T, Return> || std::is_same_v<T, ReturnSubprogram>
                || std::is_same_v<T, InvokeSubprogram>) {
                mark(at + 1U);
            }
        }, operations[at]);
    }
    std::vector<WrittenRegister> written;
    const auto constant_before = [&](std::uint32_t at,
                                     RegisterId reg) -> std::optional<PackedLogic4> {
        while (at > 0U && leader[at] == 0U) {
            --at;
            static_kernel_compiled_detail::operation_written_registers(operations[at], written);
            if (std::ranges::none_of(written,
                    [&](const WrittenRegister& entry) { return entry.reg == reg; })) {
                continue;
            }
            if (const auto* load = operation_get_if<LoadConstant>(&operations[at]);
                load != nullptr && load->destination == reg) {
                return load->value;
            }
            const auto* move = operation_get_if<CopyRegister>(&operations[at]);
            if (move == nullptr || move->destination != reg
                || kind_of(move->source) != kind_of(reg)) {
                return std::nullopt;
            }
            reg = move->source;
        }
        return std::nullopt;
    };
    const auto integer_of = [](const PackedLogic4& value) -> std::optional<std::int64_t> {
        if (value.width() != 32U && value.width() != 64U) {
            return std::nullopt;
        }
        std::uint64_t bits = 0U;
        for (std::size_t bit = 0U; bit < value.width(); ++bit) {
            const auto logic = value.get(bit);
            if (logic != Logic4::zero && logic != Logic4::one) {
                return std::nullopt;
            }
            bits |= logic == Logic4::one ? std::uint64_t { 1 } << bit : 0U;
        }
        return value.width() == 32U
            ? static_cast<std::int64_t>(static_cast<std::int32_t>(bits))
            : static_cast<std::int64_t>(bits);
    };
    // The containers any invocation of the program copies in or out stay
    // containers.
    if (!program_bound_containers_ready_) {
        program_bound_containers_ready_ = true;
        program_bound_containers_.assign(impl_.subprograms.size(), { });
        for (const auto& member : members_) {
            for (const auto& operation : member.operations()) {
                const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                if (invoke == nullptr || invoke->callee >= program_bound_containers_.size()) {
                    continue;
                }
                auto& bound = program_bound_containers_[invoke->callee];
                for (const auto& entry : invoke->copies) {
                    if (entry.kind == SubprogramRegisterKind::container
                        && std::ranges::find(bound, entry.callee) == bound.end()) {
                        bound.push_back(entry.callee);
                    }
                }
            }
        }
    }
    if (copy.subprogram >= program_bound_containers_.size()) {
        return;
    }
    const auto& bound = program_bound_containers_[copy.subprogram];
    std::size_t packed = 0U;
    for (ContainerRegisterId local = 0U; local < copy.container_registers.size(); ++local) {
        if (std::ranges::find(bound, local) != bound.end()) {
            continue;
        }
        std::vector<std::uint32_t> uses;
        bool other = false;
        for (std::uint32_t at = 0U; at < size && !other; ++at) {
            bool names = false;
            static_kernel_for_each_container_register(operations[at],
                [&](const ContainerRegisterId id) { names = names || id == local; });
            if (names) {
                uses.push_back(at);
            }
        }
        if (uses.empty()) {
            continue;
        }
        // One create of constant bounds and element, before every other use.
        const auto* create = operation_get_if<VhdlShaped>(&operations[uses.front()]);
        if (create == nullptr || create->operation != VhdlShapedOperation::create
            || create->target != local || create->operands.size() != 2U
            || create->directions.size() != 1U || !create->inner.empty()
            || create->type.element_kind != ContainerElementKind::Packed
            || create->type.element_width != 1U) {
            continue;
        }
        const auto left_value = constant_before(uses.front(), create->operands[0]);
        const auto right_value = constant_before(uses.front(), create->operands[1]);
        const auto element = constant_before(uses.front(), create->value);
        const auto left = left_value ? integer_of(*left_value) : std::nullopt;
        const auto right = right_value ? integer_of(*right_value) : std::nullopt;
        const bool descending = create->directions[0] != 0U;
        if (!left || !right || !element || element->width() != 1U
            || (descending ? *left < *right : *left > *right)
            || (descending ? *left - *right : *right - *left) >= 4096) {
            continue;
        }
        const auto low = std::min(*left, *right);
        const auto high = std::max(*left, *right);
        const auto width = static_cast<std::uint32_t>(high - low + 1);
        // The element's offset (the right bound's is zero), when in range.
        const auto offset_of = [&](const std::uint32_t at,
                                   const RegisterId reg) -> std::optional<std::uint32_t> {
            const auto value = constant_before(at, reg);
            const auto index = value ? integer_of(*value) : std::nullopt;
            if (!index || *index < low || *index > high) {
                return std::nullopt;
            }
            return static_cast<std::uint32_t>(descending ? *index - *right : *right - *index);
        };
        for (std::size_t use = 1U; use < uses.size() && !other; ++use) {
            const auto at = uses[use];
            const auto* op = operation_get_if<VhdlShaped>(&operations[at]);
            other = op == nullptr
                || !(op->operation == VhdlShapedOperation::query
                        ? op->source == local && op->dimension == 0U && op->width != 0U
                            && op->width <= 64U
                        : op->operation == VhdlShapedOperation::element_write
                        ? op->target == local && op->operands.size() == 1U && op->inner.empty()
                            && offset_of(at, op->operands[0]).has_value()
                        : op->operation == VhdlShapedOperation::element_read
                        ? op->target == local && op->source == local
                            && op->operands.size() == 1U && op->inner.empty() && op->width == 1U
                            && offset_of(at, op->operands[0]).has_value()
                        : op->operation == VhdlShapedOperation::to_packed
                            || op->operation == VhdlShapedOperation::to_result
                        ? op->source == local && op->inner.empty() && op->width == width
                        : false);
        }
        if (other) {
            continue;
        }
        const auto kind = kind_of(create->value);
        const auto reg = static_cast<RegisterId>(copy.registers.size());
        PackedLogic4 initial(width, Logic4::x);
        if (element->is_logic9()) {
            initial = initial.promoted_to_logic9();
            for (std::uint32_t bit = 0U; bit < width; ++bit) {
                initial.set_logic9(bit, element->get_logic9(0U));
            }
        } else {
            for (std::uint32_t bit = 0U; bit < width; ++bit) {
                initial.set(bit, element->get(0U));
            }
        }
        // Element writes and reads: offsets before the rewrite (it changes
        // the operations constant_before reads).
        std::vector<std::uint32_t> offsets(uses.size(), 0U);
        for (std::size_t use = 1U; use < uses.size(); ++use) {
            const auto& op = operation_get<VhdlShaped>(operations[uses[use]]);
            if (op.operation == VhdlShapedOperation::element_write
                || op.operation == VhdlShapedOperation::element_read) {
                offsets[use] = *offset_of(uses[use], op.operands[0]);
            }
        }
        copy.registers.push_back(initial);
        if (kind != ValueKind::logic4 && copy.register_kinds.empty()) {
            copy.register_kinds.assign(copy.registers.size() - 1U, ValueKind::logic4);
        }
        if (!copy.register_kinds.empty()) {
            copy.register_kinds.resize(copy.registers.size() - 1U, ValueKind::logic4);
            copy.register_kinds.push_back(kind);
        }
        operations[uses.front()] = LoadConstant { reg, initial };
        for (std::size_t use = 1U; use < uses.size(); ++use) {
            const auto at = uses[use];
            const auto op = operation_get<VhdlShaped>(operations[at]);
            switch (op.operation) {
            case VhdlShapedOperation::query: {
                std::int64_t number = 0;
                switch (op.attribute) {
                case VhdlShapedAttribute::left: number = *left; break;
                case VhdlShapedAttribute::right: number = *right; break;
                case VhdlShapedAttribute::low: number = low; break;
                case VhdlShapedAttribute::high: number = high; break;
                case VhdlShapedAttribute::length: number = width; break;
                case VhdlShapedAttribute::ascending: number = descending ? 0 : 1; break;
                }
                auto bits = static_cast<std::uint64_t>(number);
                if (op.width < 64U) {
                    bits &= (std::uint64_t { 1 } << op.width) - 1U;
                }
                operations[at] = LoadConstant { op.value,
                    PackedLogic4::from_aval_bval(op.width, bits, 0U) };
                break;
            }
            case VhdlShapedOperation::element_write:
                operations[at] = Insert { reg, reg, op.value, offsets[use] };
                break;
            case VhdlShapedOperation::element_read:
                operations[at] = Extract { op.value, reg, offsets[use], 1U };
                break;
            default:
                operations[at] = CopyRegister { op.value, reg };
                break;
            }
        }
        ++packed;
    }
    if (profile_ && packed != 0U) {
        profile_counts_["packed locals"] += packed;
    }
}

void Interpreter::Impl::StaticKernel::apply_packed_actuals(
    std::vector<std::uint8_t>& done, std::vector<std::uint32_t>& original_size)
{
    constexpr bool enabled = true;
    done.assign(members_.size(), 0U);
    original_size.assign(members_.size(), 0U);
    if (profile_) {
        ++profile_counts_["packed formal pass specializations="
            + std::to_string(program_specializations_.size())];
    }
    if (!enabled) {
        return;
    }
    constexpr bool shapes = true;
    const auto kind_of = [](const Member& member, const RegisterId reg) {
        return reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                  : ValueKind::logic4;
    };
    std::vector<WrittenRegister> written;
    std::size_t passed = 0U;
    std::size_t shaped = 0U;
    // Each site copies packed register `value` of the copy in from the one
    // its actual was built from; the building operations go when nothing
    // else names their containers.
    const auto edit_sites = [&](ProgramSpecialization& spec, const ContainerRegisterId formal,
                                const RegisterId value, const std::uint32_t width,
                                const std::vector<const ProgramSpecialization::PackedActual*>&
                                    actuals) {
        spec.copied_in.push_back(value);
        for (const auto* actual : actuals) {
            auto& caller_operations = members_[actual->caller].edit_operations();
            auto* invoke = operation_get_if<InvokeSubprogram>(
                &caller_operations[actual->at]);
            if (invoke == nullptr) {
                fail(actual->caller, actual->at, "a packed actual's invocation moved");
            }
            for (auto& entry : invoke->copies) {
                if (entry.kind == SubprogramRegisterKind::container && !entry.out
                    && entry.caller == actual->actual && entry.callee == formal) {
                    entry = SubprogramCopy { SubprogramRegisterKind::packed, false,
                        actual->value, value, width };
                    break;
                }
            }
            bool named = false;
            for (std::uint32_t at = 0U; at < caller_operations.size() && !named; ++at) {
                if (std::ranges::find(actual->builds, at) != actual->builds.end()) {
                    continue;
                }
                static_kernel_for_each_container_register(caller_operations[at],
                    [&](const ContainerRegisterId id) {
                        named = named
                            || std::ranges::find(actual->containers, id)
                                != actual->containers.end();
                    });
            }
            if (!named) {
                for (const auto at : actual->builds) {
                    caller_operations[at] = Jump { at + 1U };
                }
            }
        }
    };
    // The program's interface widths name a copied-in register (one
    // program's copies may not give one register two widths).
    const auto note_interface = [&](const Member& copy, const RegisterId value,
                                    const std::uint32_t width) {
        if (copy.subprogram >= subprogram_interface_widths_.size()) {
            return false;
        }
        auto& interface = subprogram_interface_widths_[copy.subprogram];
        const auto slot = std::ranges::lower_bound(interface,
            std::pair<RegisterId, std::uint32_t> { value, 0U });
        if (slot != interface.end() && slot->first == value) {
            return slot->second == width;
        }
        interface.insert(slot, { value, width });
        return true;
    };
    // A formal of one constant shape at every site that the copy only
    // queries, reads by element or reads whole (owner 12-10, gate BF C1):
    // the copy holds it as a packed register of the actuals' width, its
    // attributes are constants (IEEE 1076-2008 16.2.3) and an element read
    // is the checked select the lowering makes of a constrained object
    // (8.4: DynamicExtract with a strict index). Made before the copy's
    // specialization, which folds the constants. Returns a refusal.
    // The width of a program copy's register, from the operations writing
    // it (its registers hold no values before an activation): a constant,
    // an attribute query, a copy, an integer operation's left operand, or
    // the width its sites copy it in with. A cycle (a loop step) adds
    // nothing; writers of other or unknown widths give none.
    const auto width_of = [&](const Member& copy,
                              const std::vector<const ProgramSpecialization::PackedActual*>&
                                  actuals,
                              const RegisterId start) -> std::optional<std::uint32_t> {
        const auto& operations = copy.operations();
        std::vector<std::uint8_t> state(copy.registers.size(), 0U);
        std::vector<WrittenRegister> writes;
        const auto visit = [&](const auto& self, const RegisterId reg,
                               const unsigned depth) -> std::optional<std::uint32_t> {
            if (reg >= state.size() || depth > 32U) {
                return std::nullopt;
            }
            if (state[reg] != 0U) {
                return 0U;
            }
            state[reg] = 1U;
            std::uint32_t width = 0U;
            const auto meet = [&](const std::optional<std::uint32_t> other) {
                if (!other) {
                    return false;
                }
                if (*other != 0U) {
                    if (width != 0U && width != *other) {
                        return false;
                    }
                    width = *other;
                }
                return true;
            };
            for (const auto* actual : actuals) {
                const auto* invoke = operation_get_if<InvokeSubprogram>(
                    &members_[actual->caller].operations()[actual->at]);
                if (invoke == nullptr) {
                    return std::nullopt;
                }
                for (const auto& entry : invoke->copies) {
                    if (entry.kind == SubprogramRegisterKind::packed && !entry.out
                        && entry.callee == reg
                        && !meet(entry.width != 0U ? std::optional { entry.width }
                                                   : std::nullopt)) {
                        return std::nullopt;
                    }
                }
            }
            for (const auto& operation : operations) {
                static_kernel_compiled_detail::operation_written_registers(operation, writes);
                if (std::ranges::none_of(writes,
                        [&](const WrittenRegister& entry) { return entry.reg == reg; })) {
                    continue;
                }
                const auto found = visit_operation([&](const auto& op)
                    -> std::optional<std::uint32_t> {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, LoadConstant>) {
                        return static_cast<std::uint32_t>(op.value.width());
                    } else if constexpr (std::is_same_v<T, CopyRegister>) {
                        return self(self, op.source, depth + 1U);
                    } else if constexpr (std::is_same_v<T, IntegerBinary>) {
                        return self(self, op.lhs, depth + 1U);
                    } else if constexpr (std::is_same_v<T, Binary>) {
                        // Arithmetic and bitwise results take their
                        // operands' width; a relation's is one bit.
                        if (op.operation > BinaryOperator::modulo_signed) {
                            return 1U;
                        }
                        return self(self, op.lhs, depth + 1U);
                    } else if constexpr (std::is_same_v<T, VhdlShaped>) {
                        if (op.operation == VhdlShapedOperation::query) {
                            return op.width;
                        }
                        return std::nullopt;
                    } else {
                        return std::nullopt;
                    }
                }, operation);
                if (!meet(found)) {
                    return std::nullopt;
                }
            }
            return width;
        };
        const auto found = visit(visit, start, 0U);
        return found && *found != 0U ? found : std::nullopt;
    };
    const auto shape_formal = [&](Member& copy, ProgramSpecialization& spec,
                                  const ContainerRegisterId formal,
                                  const std::vector<const ProgramSpecialization::PackedActual*>&
                                      actuals) -> const char* {
        if (actuals.size() != spec.sites) {
            return "sites";
        }
        const auto& first = *actuals.front();
        const auto kind = kind_of(members_[first.caller], first.value);
        for (const auto* actual : actuals) {
            const auto& caller = members_[actual->caller];
            if (actual->width != first.width || actual->left != first.left
                || actual->right != first.right || actual->descending != first.descending
                || actual->element_width != first.element_width
                || actual->value >= caller.registers.size()
                || kind_of(caller, actual->value) != kind) {
                return "shapes";
            }
        }
        // (Elements of any width: one bit reads by DynamicExtract, a wider
        // element by a part select at its bit offset; closure audit item
        // 1(b).)
        if (first.element_width == 0U || first.width == 0U
            || first.width % first.element_width != 0U) {
            return "element_width";
        }
        auto& operations = copy.edit_operations();
        std::vector<std::uint32_t> uses;
        bool other = false;
        bool index_width = false;
        for (std::uint32_t at = 0U; at < operations.size() && !other; ++at) {
            bool names = false;
            static_kernel_for_each_container_register(operations[at],
                [&](const ContainerRegisterId id) { names = names || id == formal; });
            if (!names) {
                continue;
            }
            const auto* op = operation_get_if<VhdlShaped>(&operations[at]);
            const auto index_ok = [&](const RegisterId reg) {
                const auto found = width_of(copy, actuals, reg);
                index_width = !found || *found != 32U;
                return !index_width;
            };
            other = op == nullptr || op->source != formal
                || !(op->operation == VhdlShapedOperation::query
                        ? op->dimension == 0U && op->width != 0U && op->width <= 64U
                        : op->operation == VhdlShapedOperation::element_read
                        ? op->operands.size() == 1U && op->inner.empty()
                            && op->target == formal && op->width == first.element_width
                            && index_ok(op->operands[0])
                        : op->operation == VhdlShapedOperation::to_packed
                        ? op->inner.empty() && op->width == first.width
                        : false);
            uses.push_back(at);
        }
        if (other) {
            return index_width ? "index_width" : "shape_use";
        }
        const auto value = static_cast<RegisterId>(copy.registers.size());
        if (!note_interface(copy, value, first.width)) {
            return "interface_width";
        }
        copy.registers.push_back(members_[first.caller].registers[first.value]);
        if (kind != ValueKind::logic4 && copy.register_kinds.empty()) {
            copy.register_kinds.assign(copy.registers.size() - 1U, ValueKind::logic4);
        }
        if (!copy.register_kinds.empty()) {
            copy.register_kinds.resize(copy.registers.size() - 1U, ValueKind::logic4);
            copy.register_kinds.push_back(kind);
        }
        const auto low = std::min(first.left, first.right);
        const auto high = std::max(first.left, first.right);
        // The copy's operations are no longer its program's: code built for
        // the program's body (the operation tier shares it by identity,
        // operation_tier_slot) must not run them (audit r25 F1).
        copy.body_identity = nullptr;
        // Appended operations stand for the read they replace, so a check
        // among them reports at its statement (statement_source by origin;
        // audit r25 F3: the last statement's position before).
        const auto append = [&](const InstructionIndex at, Operation operation) {
            if (copy.origin.empty()) {
                copy.origin.resize(operations.size());
                for (std::size_t index = 0U; index < operations.size(); ++index) {
                    copy.origin[index] = static_cast<InstructionIndex>(index);
                }
            }
            const auto from = copy.origin[at];
            operations.push_back(std::move(operation));
            copy.origin.push_back(from);
        };
        for (const auto at : uses) {
            const auto op = operation_get<VhdlShaped>(operations[at]);
            if (op.operation == VhdlShapedOperation::query) {
                std::int64_t number = 0;
                switch (op.attribute) {
                case VhdlShapedAttribute::left: number = first.left; break;
                case VhdlShapedAttribute::right: number = first.right; break;
                case VhdlShapedAttribute::low: number = low; break;
                case VhdlShapedAttribute::high: number = high; break;
                case VhdlShapedAttribute::length: number = high - low + 1; break;
                case VhdlShapedAttribute::ascending: number = first.descending ? 0 : 1; break;
                }
                auto bits = static_cast<std::uint64_t>(number);
                if (op.width < 64U) {
                    bits &= (std::uint64_t { 1 } << op.width) - 1U;
                }
                operations[at] = LoadConstant { op.value,
                    PackedLogic4::from_aval_bval(op.width, bits, 0U) };
            } else if (op.operation == VhdlShapedOperation::element_read
                && first.element_width == 1U) {
                // The index checked against the range as the element read
                // did (IEEE 1076-2008 8.4; audit r25 F4: the extract's own
                // failure is an internal error with no position).
                const auto entry = static_cast<InstructionIndex>(operations.size());
                append(at, IntegerCheck { op.operands[0], low, high,
                    RunTimeCheck::index_range });
                append(at, DynamicExtract { op.value, value,
                    DynamicIndex { op.operands[0], first.left, first.right, 0U, true } });
                append(at, Jump { static_cast<InstructionIndex>(at + 1U) });
                operations[at] = Jump { entry };
            } else if (op.operation == VhdlShapedOperation::element_read) {
                // A wider element: the index checked against the range
                // (IEEE 1076-2008 8.4), its element's bit offset (the right
                // bound's element is at offset 0, as DynamicIndex places
                // it) times the element width, then a part select of the
                // element. Appended, entered by a jump in place of the read
                // and back, so no operation moves.
                const auto index = op.operands[0];
                const auto scratch = [&]() {
                    const auto reg = static_cast<RegisterId>(copy.registers.size());
                    copy.registers.push_back(PackedLogic4(32U, Logic4::zero));
                    if (!copy.register_kinds.empty()) {
                        copy.register_kinds.push_back(ValueKind::logic4);
                    }
                    return reg;
                };
                const auto right = scratch();
                const auto distance = scratch();
                const auto element = scratch();
                const auto offset = scratch();
                const auto descending = first.left > first.right;
                const auto entry = static_cast<InstructionIndex>(operations.size());
                append(at, IntegerCheck { index, low, high, RunTimeCheck::index_range });
                append(at, LoadConstant { right,
                    PackedLogic4::from_aval_bval(32U,
                        static_cast<std::uint64_t>(first.right) & 0xffffffffU, 0U) });
                append(at, descending
                        ? IntegerBinary { IntegerBinaryOperator::subtract, distance, index, right }
                        : IntegerBinary { IntegerBinaryOperator::subtract, distance, right, index });
                append(at, LoadConstant { element,
                    PackedLogic4::from_aval_bval(32U, first.element_width, 0U) });
                append(at, IntegerBinary { IntegerBinaryOperator::multiply, offset,
                    distance, element });
                DynamicPartSelect select;
                select.destination = op.value;
                select.source = value;
                select.base = offset;
                select.left = static_cast<std::int64_t>(first.width) - 1;
                select.right = 0;
                select.width = first.element_width;
                select.increasing = true;
                select.source_descending = true;
                append(at, select);
                append(at, Jump { static_cast<InstructionIndex>(at + 1U) });
                operations[at] = Jump { entry };
            } else {
                operations[at] = CopyRegister { op.value, value };
            }
        }
        edit_sites(spec, formal, value, first.width, actuals);
        return nullptr;
    };
    std::vector<ContainerRegisterId> shaped_formals;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        auto& copy = members_[index];
        if (copy.program_specialization >= program_specializations_.size()
            || !copy.vhdl) {
            continue;
        }
        auto& spec = program_specializations_[copy.program_specialization];
        if (profile_) {
            ++profile_counts_[spec.packed_actuals.empty() ? "packed formal copy without actuals"
                                                          : "packed formal copy with actuals"];
        }
        if (spec.packed_actuals.empty()) {
            continue;
        }
        shaped_formals.clear();
        if (shapes) {
            std::vector<ContainerRegisterId> candidates;
            for (const auto& actual : spec.packed_actuals) {
                if (std::ranges::find(candidates, actual.formal) == candidates.end()) {
                    candidates.push_back(actual.formal);
                }
            }
            for (const auto formal : candidates) {
                // (A formal the copy reads once, whole, takes the path below.)
                std::uint32_t names = 0U;
                bool whole = false;
                for (const auto& operation : copy.operations()) {
                    bool here = false;
                    static_kernel_for_each_container_register(operation,
                        [&](const ContainerRegisterId id) { here = here || id == formal; });
                    if (here) {
                        ++names;
                        const auto* op = operation_get_if<VhdlShaped>(&operation);
                        whole = op != nullptr
                            && op->operation == VhdlShapedOperation::to_packed;
                    }
                }
                if (names == 1U && whole) {
                    continue;
                }
                std::vector<const ProgramSpecialization::PackedActual*> actuals;
                for (const auto& actual : spec.packed_actuals) {
                    if (actual.formal == formal) {
                        actuals.push_back(&actual);
                    }
                }
                if (const auto* refusal = shape_formal(copy, spec, formal, actuals)) {
                    if (profile_) {
                        ++profile_counts_[std::string { "shaped formal refused " } + refusal];
                    }
                    continue;
                }
                shaped_formals.push_back(formal);
                ++shaped;
            }
        }
        // The body a pin specializes again (pin_member truncates to it):
        // the copy's operations with the shapes' appended blocks (audit r25
        // F2: recorded before them, a pin dropped the blocks its jumps reach).
        original_size[index] = static_cast<std::uint32_t>(copy.operations().size());
        const bool specialized = specialize_member(index);
        done[index] = specialized ? 2U : 1U;
        if (!specialized) {
            if (profile_) {
                ++profile_counts_["packed formal refused not_specialized"];
            }
            continue;
        }
        auto& operations = copy.edit_operations();
        std::vector<ContainerRegisterId> formals;
        for (const auto& actual : spec.packed_actuals) {
            if (std::ranges::find(formals, actual.formal) == formals.end()) {
                formals.push_back(actual.formal);
            }
        }
        for (const auto formal : formals) {
            if (std::ranges::find(shaped_formals, formal) != shaped_formals.end()) {
                continue;
            }
            // Every site builds its actual from a packed register of one
            // width.
            std::vector<const ProgramSpecialization::PackedActual*> actuals;
            for (const auto& actual : spec.packed_actuals) {
                if (actual.formal == formal) {
                    actuals.push_back(&actual);
                }
            }
            const auto refuse = [&](const char* why) {
                if (profile_) {
                    ++profile_counts_[std::string { "packed formal refused " } + why];
                }
            };
            if (actuals.size() != spec.sites
                || std::ranges::any_of(actuals, [&](const auto* actual) {
                       return actual->width != actuals.front()->width;
                   })) {
                refuse(actuals.size() != spec.sites ? "sites" : "widths");
                continue;
            }
            const auto width = actuals.front()->width;
            // The copy reads the formal once, whole, into a register nothing
            // else writes (IEEE 1076-2008 4.2.2.2: an in formal is never
            // written; its value is the actual's).
            std::uint32_t uses = 0U;
            std::uint32_t use_at = 0U;
            for (std::uint32_t at = 0U; at < operations.size(); ++at) {
                static_kernel_for_each_container_register(operations[at],
                    [&](const ContainerRegisterId id) {
                        if (id == formal) {
                            ++uses;
                            use_at = at;
                        }
                    });
            }
            const auto* read = uses == 1U
                ? operation_get_if<VhdlShaped>(&operations[use_at]) : nullptr;
            if (read == nullptr || read->operation != VhdlShapedOperation::to_packed
                || read->source != formal || read->width != width || !read->inner.empty()
                || read->value >= copy.registers.size()
                || std::ranges::find(spec.copied_in, read->value) != spec.copied_in.end()) {
                refuse(uses != 1U ? (uses == 0U ? "unused" : "uses")
                        : read == nullptr ? "not_shaped"
                        : read->operation != VhdlShapedOperation::to_packed ? "not_to_packed"
                        : read->width != width ? "width"
                        : read->source != formal ? "source"
                        : !read->inner.empty() ? "inner"
                        : read->value >= copy.registers.size() ? "register_range"
                        : "copied_in");
                continue;
            }
            const auto value = read->value;
            bool written_elsewhere = false;
            for (std::uint32_t at = 0U; at < operations.size() && !written_elsewhere; ++at) {
                if (at == use_at) {
                    continue;
                }
                static_kernel_compiled_detail::operation_written_registers(
                    operations[at], written);
                written_elsewhere = std::ranges::any_of(written,
                    [&](const WrittenRegister& entry) { return entry.reg == value; });
            }
            if (written_elsewhere) {
                refuse("written_elsewhere");
                continue;
            }
            if (std::ranges::any_of(actuals, [&](const auto* actual) {
                       const auto& caller = members_[actual->caller];
                       return actual->value >= caller.registers.size()
                           || kind_of(caller, actual->value) != kind_of(copy, value);
                   })) {
                refuse("caller_register");
                continue;
            }
            // (Written by the same-width to_packed in the program's other
            // members.)
            if (!note_interface(copy, value, width)) {
                refuse("interface_width");
                continue;
            }
            // The copy's read goes; each site copies the packed register in.
            operations[use_at] = Jump { use_at + 1U };
            edit_sites(spec, formal, value, width, actuals);
            ++passed;
        }
    }
    if (profile_ && passed != 0U) {
        profile_counts_["packed actual formals"] += passed;
    }
    if (profile_ && shaped != 0U) {
        profile_counts_["shaped formals"] += shaped;
    }
}

void Interpreter::Impl::StaticKernel::capture_activation(const Member& member,
    SubprogramActivationState& state) const
{
    if (member.compiled) {
        const auto& body = *member.compiled;
        state.registers.assign(body.registers.begin(), body.registers.end());
        state.wide = body.wide_registers;
        state.call_entries.clear();
        state.frame_entries.clear();
        if (body.call_stack_base != 0U) {
            const auto depth = body.registers[body.call_stack_base].a;
            state.call_entries.assign(body.call_entries.entries,
                body.call_entries.entries + depth);
            if (body.frame_stack_base != 0U) {
                const auto pairs = body.registers[body.frame_stack_base].a;
                state.frame_entries.assign(body.frame_entries.entries,
                    body.frame_entries.entries + 2U * pairs);
            }
        }
    }
    state.reference = member.registers.values();
    state.strings = member.strings;
    state.containers = member.dynamic_containers;
    state.generic_mode = member.generic_mode;
    state.bound_signals = member.bound_signals;
    state.bound_slots = member.bound_slots;
    state.bound_containers = member.bound_containers;
}

void Interpreter::Impl::StaticKernel::load_activation(Member& member,
    SubprogramActivationState& state)
{
    // The body's call stack becomes the loaded activation's.
    spill_resident_stack(static_cast<std::uint32_t>(&member - members_.data()));
    // Element by element into the member's own storage: code of an
    // activation the load interrupts (native or threaded code on the host
    // stack that called into the kernel, resume_parked_activation) holds
    // the addresses of these buffers, and the outer activation's state
    // comes back into them when the loaded one parks or returns.
    const auto load = [](auto& into, auto& from) {
        if (into.size() == from.size()) {
            std::ranges::move(from, into.begin());
        } else {
            into = std::move(from);
        }
    };
    if (member.compiled && !state.reference_only) {
        auto& body = *member.compiled;
        std::ranges::copy(state.registers, body.registers.begin());
        load(body.wide_registers, state.wide);
        std::ranges::copy(state.call_entries, body.call_entries.entries);
        std::ranges::copy(state.frame_entries, body.frame_entries.entries);
    }
    load(member.registers, state.reference);
    load(member.strings, state.strings);
    load(member.dynamic_containers, state.containers);
    member.generic_mode = state.generic_mode;
    load(member.bound_containers, state.bound_containers);
    if (!member.contextual_representatives.empty()) {
        load(member.bound_signals, state.bound_signals);
        load(member.bound_slots, state.bound_slots);
        install_native_binding(member);
    }
    // A restored parked activation (run state) holds exact reference values
    // only: the compiled register file is built from them, every register
    // live (the activation resumes mid-body), or the activation runs on the
    // reference evaluator. Its compiled call stack and frames are its
    // thread's (Thread::stack, saved with the thread): the thread is not
    // resident, so its run puts them back into the body
    // (run_behavioral_compiled).
    if (std::exchange(state.reference_only, false) && member.compiled) {
        if (!member.generic_mode) {
            sync_compiled_registers(
                static_cast<std::uint32_t>(&member - members_.data()), true);
        }
    }
}

void Interpreter::Impl::StaticKernel::contextual_member(Member& member,
    const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sites)
{
    // The program's operands name its slots (SignalRef slots, REPLAN R3):
    // each invocation binds them to its actuals. The kernel compiles one
    // body for every binding: the operations name a representative actual
    // per slot instead, and compiled code takes each slot's location from
    // the running activation (bind_contextual_fields, bind_activation).
    auto& operations = member.edit_operations();
    const auto signal_count = static_cast<SignalId>(slot_of_signal_.size());
    // A driving program's member stands in its own process's actuals (step
    // 4d), also when none of them fits.
    const auto own = member.driver == no_slot ? sites.end()
        : std::ranges::find_if(sites, [&](const auto& site) {
              return members_[site.first].process == member.process;
          });
    const auto& representative = own == sites.end() ? sites.front() : *own;
    const auto& first = operation_get<InvokeSubprogram>(
        std::as_const(members_[representative.first]).operations()[representative.second]);
    const auto slots = first.signals.size();
    // The slots the program assigns.
    std::unordered_set<std::size_t> assigned;
    // The design signals the program names itself.
    std::unordered_set<SignalId> direct;
    const auto note_ref = [&](const SignalRef ref) {
        if (!ref.is_slot()) {
            direct.insert(ref.id());
        }
    };
    for (const auto& operation : operations) {
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (requires { op.signal; }) {
                using Field = std::decay_t<decltype(op.signal)>;
                if constexpr (std::is_same_v<Field, SignalRef>) {
                    note_ref(op.signal);
                    if constexpr (signal_assignment_operation<T>) {
                        if (op.signal.is_slot()) {
                            assigned.insert(op.signal.slot_index().index);
                        }
                    }
                } else if constexpr (std::is_same_v<Field, SignalId>) {
                    direct.insert(op.signal);
                }
            }
            if constexpr (std::is_same_v<T, InvokeSubprogram>
                || std::is_same_v<T, WaitOn>) {
                for (const auto ref : op.signals) {
                    note_ref(ref);
                }
            }
        }, operation);
    }
    // Representatives: one invocation's actuals, each a kernel slot of its
    // own (no family proxy) the program does not name, so a compiled field
    // naming one is that slot's operand.
    std::vector<SignalId> chosen;
    for (const auto& [index, at] : sites) {
        const auto& invoke = operation_get<InvokeSubprogram>(
            std::as_const(members_[index]).operations()[at]);
        if (invoke.signals.size() != slots) {
            continue;
        }
        // A driving program's member stands in its own process's actuals
        // (step 4d): a resolved one's source is that process's.
        if (member.driver != no_slot && members_[index].process != member.process) {
            continue;
        }
        std::vector<SignalId> candidate;
        std::unordered_set<std::uint32_t> used;
        bool fits = true;
        for (const auto ref : invoke.signals) {
            const auto signal = ref.is_slot() ? signal_count : ref.id();
            if (signal >= signal_count || slot_of_signal_[signal] == no_slot
                || family_of_signal_[signal] != no_slot || direct.contains(signal)
                || !used.insert(slot_of_signal_[signal]).second) {
                fits = false;
                break;
            }
            // A resolved slot the program assigns takes the process's own
            // source of it: the process must be one of them. (A nested
            // invocation's actual is a stand-in of its own program's, which
            // may be another process's signal.)
            const auto& shape = slots_[slot_of_signal_[signal]];
            if (assigned.contains(candidate.size()) && shape.resolved
                && std::ranges::find(shape.net_processes, member.process)
                    == shape.net_processes.end()) {
                fits = false;
                break;
            }
            candidate.push_back(signal);
        }
        if (fits) {
            chosen = std::move(candidate);
            break;
        }
    }
    member.contextual_compilable = !chosen.empty();
    if (chosen.empty()) {
        // Every activation runs generically (compile refuses the member):
        // the first invocation's actuals stand in for plan passes.
        for (const auto ref : first.signals) {
            if (ref.is_slot() || ref.id() >= signal_count) {
                throw std::invalid_argument(
                    "static kernel contextual invocation names no design signal");
            }
            chosen.push_back(ref.id());
        }
    }
    member.contextual_representatives = chosen;
    member.read_slots.assign(operations.size(), no_slot);
    const auto stand_in = [&](SignalRef& ref) {
        const auto slot = ref.slot_index().index;
        if (slot >= chosen.size()) {
            throw std::invalid_argument(
                "static kernel contextual operand names no slot of its program");
        }
        ref = SignalRef::direct(chosen[slot]);
        return slot;
    };
    for (std::uint32_t at = 0U; at < operations.size(); ++at) {
        auto& operation = operations[at];
        if (auto* read = operation_get_if<ReadSignal>(&operation);
            read != nullptr && read->signal.is_slot()) {
            member.read_slots[at] = stand_in(read->signal);
            continue;
        }
        // An attribute query of a slot (step 4b): its history is the
        // actual's (attribute_derived, bind_activation).
        if (const auto slot = visit_operation([&](auto& op) -> std::uint32_t {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, SignalEvent>
                    || std::is_same_v<T, SignalActive>
                    || std::is_same_v<T, SignalLastValue>
                    || std::is_same_v<T, SignalLastEvent>
                    || std::is_same_v<T, SignalLastActive>) {
                    if (op.signal.is_slot()) {
                        return stand_in(op.signal);
                    }
                }
                return no_slot;
            }, operation);
            slot != no_slot) {
            member.attribute_slots.emplace(at, slot);
            continue;
        }
        if (auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
            std::vector<std::uint32_t> through(invoke->signals.size(), no_slot);
            bool any = false;
            for (std::size_t entry = 0U; entry < invoke->signals.size(); ++entry) {
                auto& ref = invoke->signals[entry];
                if (ref.is_slot()) {
                    through[entry] = stand_in(ref);
                    any = true;
                }
            }
            if (any) {
                member.invoke_slots.emplace(at, std::move(through));
            }
            continue;
        }
        // A signal assignment to a slot drives the activation's actual
        // (step 4d): the invoking process's driver (Member::driver).
        if (const auto slot = visit_operation([&](auto& op) -> std::uint32_t {
                using T = std::decay_t<decltype(op)>;
                if constexpr (signal_assignment_operation<T>
                    && requires { op.signal.is_slot(); }) {
                    if (op.signal.is_slot()) {
                        return stand_in(op.signal);
                    }
                }
                return no_slot;
            }, operation);
            slot != no_slot) {
            member.write_slots.emplace(at, slot);
            if (std::ranges::find(member.written_slots, slot) == member.written_slots.end()) {
                member.written_slots.push_back(slot);
            }
            continue;
        }
        if (auto* wait = operation_get_if<WaitOn>(&operation)) {
            // A wait on slots waits on the activation's actuals (step 4c).
            std::vector<std::uint32_t> through(wait->signals.size(), no_slot);
            bool any = false;
            for (std::size_t entry = 0U; entry < wait->signals.size(); ++entry) {
                auto& ref = wait->signals[entry];
                if (ref.is_slot()) {
                    through[entry] = stand_in(ref);
                    any = true;
                }
            }
            if (any) {
                member.wait_slots.emplace(at, std::move(through));
            }
            continue;
        }
        // The elaboration hands the kernel no other slot operation
        // (static_kernel_subprogram_check: current-value reads, 4a,
        // attributes, 4b, waits, 4c, assignments, 4d).
        visit_operation([&](const auto& op) {
            if constexpr (requires { op.signal; }) {
                if constexpr (std::is_same_v<std::decay_t<decltype(op.signal)>,
                                  SignalRef>) {
                    if (op.signal.is_slot()) {
                        throw std::invalid_argument("static kernel contextual "
                                                    "program operation is not admitted");
                    }
                }
            }
        }, operation);
    }
    std::ranges::sort(member.written_slots);
    // A resolved slot the program assigns: its driver is the activation's
    // (owner 12-10): a derived entry carries the invoking process's source
    // of the actual and the actual's source count (bind_activation).
    for (const auto slot : member.written_slots) {
        if (slot >= chosen.size()) {
            continue;
        }
        const auto kernel_slot = slot_of_signal_[chosen[slot]];
        // (A slot of nine values that is not resolved: an actual may be,
        // bind_net_store.)
        if (kernel_slot == no_slot
            || (!slots_[kernel_slot].resolved && slots_[kernel_slot].planes != 4U)
            || std::ranges::any_of(member.contextual_derived,
                [&](const Member::ContextualDerived& entry) {
                    return entry.net && entry.slot == slot;
                })) {
            continue;
        }
        member.contextual_derived.push_back({ slot, std::nullopt, false, true });
    }
    member.bound_signals = chosen;
    member.bound_slots.assign(2U * chosen.size(), no_slot);
    for (std::size_t slot = 0U; slot < chosen.size(); ++slot) {
        if (const auto kernel_slot = slot_of_signal_[chosen[slot]]; kernel_slot != no_slot) {
            member.bound_slots[2U * slot] = slots_[kernel_slot].offset;
            member.bound_slots[2U * slot + 1U] = kernel_slot;
        }
    }
}

bool Interpreter::Impl::StaticKernel::bind_net_store(Member& member, KInst& inst) const
{
    // A store to a resolved slot carries the slot's shape (net_store,
    // detail::net_shape): sources and the member's source. A bound slot's
    // are the activation's (owner 12-10): the source field names the
    // slot's net entry instead (detail::net_bound_bit). A deferred
    // store_vhdl of sub 0 or 1 stays plain at run time when the actual is
    // not resolved (its entry's source count 0), so its slot's actual may
    // be resolved or not; any other store to the slot keeps the
    // representative's kind (the entry is not flexible).
    const auto found = std::ranges::find_if(member.contextual_derived,
        [&](const Member::ContextualDerived& entry) {
            return entry.net && entry.slot == inst.d;
        });
    const bool shaped = net_shape(inst).has_value();
    if (found == member.contextual_derived.end()) {
        // (A slot that is not resolved and has no nine values.)
        return !shaped;
    }
    const auto entry = static_cast<std::uint64_t>(member.contextual_representatives.size())
        + static_cast<std::uint64_t>(found - member.contextual_derived.begin());
    const bool deferred = (inst.flags & flag_blocking) == 0U;
    const std::uint64_t kept = net_nine_bit | net_user_bit;
    switch (inst.op) {
    case KOp::store_vhdl:
        if (!deferred) {
            // (A shared variable's store: no signal.)
            return true;
        }
        if (!shaped) {
            if (inst.sub != 0U || inst.aux != 0U) {
                found->flexible = false;
                return true;
            }
            // A plain store to a slot of nine values (the representative
            // is not resolved): the slot's width and nine values, the
            // activation's sources.
            const auto kernel_slot = slot_of_signal_[member.contextual_representatives[inst.d]];
            inst.aux = slots_[kernel_slot].width;
            inst.imm_b = std::uint64_t { net_nine_bit | net_bound_bit } | entry << 32U;
            return true;
        }
        if (inst.sub == 3U) {
            // Sub 3: the count above the constants' index in imm_b, the
            // member's source above the width in imm_a.
            inst.imm_b = (inst.imm_b & 0xffffffffU)
                | (((inst.imm_b >> 32U) & kept) | net_bound_bit) << 32U;
            inst.imm_a = (inst.imm_a & 0xffffffffU) | entry << 32U;
        } else {
            inst.imm_b = ((inst.imm_b & kept) | net_bound_bit) | entry << 32U;
        }
        if (inst.sub >= 2U || (inst.imm_b & net_user_bit) != 0U) {
            found->flexible = false;
        }
        return true;
    case KOp::wide_store:
        found->flexible = false;
        if (!shaped) {
            return true;
        }
        // (Sub 0: a SystemVerilog store to a net, immediate.)
        if (inst.sub == 0U) {
            return false;
        }
        inst.imm_b = ((inst.imm_b & kept) | net_bound_bit) | entry << 32U;
        return true;
    case KOp::store_slot_part:
    case KOp::store_slot_dynamic:
        found->flexible = false;
        if (inst.sub != 2U) {
            return true;
        }
        if ((inst.flags & flag_nba) == 0U) {
            return false;
        }
        inst.imm_b = ((inst.imm_b & kept) | net_bound_bit) | entry << 32U;
        return true;
    case KOp::store_slot:
        found->flexible = false;
        return inst.sub != 2U && inst.sub != 3U;
    default:
        // (Any other operation naming the slot as its destination.)
        found->flexible = false;
        return true;
    }
}

bool Interpreter::Impl::StaticKernel::bind_contextual_fields(Member& member,
    CompiledBody& body) const
{
    std::unordered_map<std::uint32_t, std::uint32_t> slot_of_kernel_slot;
    std::unordered_map<std::uint32_t, std::uint32_t> slot_of_offset;
    for (std::uint32_t slot = 0U; slot < member.contextual_representatives.size(); ++slot) {
        const auto kernel_slot = slot_of_signal_[member.contextual_representatives[slot]];
        slot_of_kernel_slot.emplace(kernel_slot, slot);
        slot_of_offset.emplace(slots_[kernel_slot].offset, slot);
    }
    // A derived entry's representative form: the representative's hidden
    // last-value slot (a slot field) or its history record word.
    const auto slot_count
        = static_cast<std::uint32_t>(member.contextual_representatives.size());
    std::unordered_map<std::uint32_t, std::uint32_t> entry_of_word;
    for (std::uint32_t derived = 0U; derived < member.contextual_derived.size(); ++derived) {
        const auto& entry = member.contextual_derived[derived];
        if (entry.net) {
            continue;
        }
        const auto history = history_index(
            member.contextual_representatives[entry.slot], entry.selection);
        if (history == no_slot) {
            continue;
        }
        if (entry.last_value) {
            const auto hidden = histories_[history].last_value_slot;
            slot_of_kernel_slot.emplace(hidden, slot_count + derived);
            slot_of_offset.emplace(slots_[hidden].offset, slot_count + derived);
        } else {
            entry_of_word.emplace(2U + 8U * history, slot_count + derived);
        }
    }
    for (auto& entry : member.contextual_derived) {
        entry.flexible = true;
    }
    body.bound_fields.assign(body.code.size(), 0U);
    bool any = false;
    for (std::size_t at = 0U; at < body.code.size(); ++at) {
        auto& inst = body.code[at];
        if (inst.op == KOp::sva_sampled_load && inst.aux == 16U) {
            if (const auto found = entry_of_word.find(inst.x);
                found != entry_of_word.end()) {
                inst.x = found->second;
                inst.aux = sva_history_bound;
                body.bound_fields[at] |= bound_field_history;
                any = true;
            }
            continue;
        }
        static_kernel_compiled_detail::visit_slot_operands(inst, [&](std::uint32_t& field, const bool offset) {
            const auto& slots = offset ? slot_of_offset : slot_of_kernel_slot;
            if (const auto found = slots.find(field); found != slots.end()) {
                body.bound_fields[at] |= &field == &inst.d ? bound_field_d : bound_field_x;
                field = found->second;
                any = true;
            }
        });
        if ((body.bound_fields[at] & bound_field_d) != 0U && !bind_net_store(member, inst)) {
            return false;
        }
    }
    if (!any) {
        // (Its slots only reach generic operations and invocations.)
        body.bound_fields.clear();
    }
    body.bound_slot_count = any
        ? slot_count + static_cast<std::uint32_t>(member.contextual_derived.size()) : 0U;
    return true;
}

void Interpreter::Impl::StaticKernel::install_native_binding(Member& member)
{
    auto& bindings = member.native.bindings;
    const auto slots = member.contextual_representatives.size();
    const auto entries = slots + member.contextual_derived.size();
    // (No bindings of its own: the unit has no native code, or the body
    // binds no field.)
    if (!member.compiled || member.compiled->bound_slot_count != entries
        || bindings.size() < 2U * entries || member.bound_slots.size() < 2U * entries) {
        return;
    }
    for (std::size_t entry = 0U; entry < entries; ++entry) {
        if (entry >= slots && member.contextual_derived[entry - slots].net) {
            // The activation's source of a resolved actual and its source
            // count (detail::net_bound_bit).
            bindings[2U * entry] = member.bound_slots[2U * entry];
            bindings[2U * entry + 1U] = member.bound_slots[2U * entry + 1U];
            continue;
        }
        if (entry >= slots && !member.contextual_derived[entry - slots].last_value) {
            // A history record word (KOp::sva_sampled_load, sva_history_bound).
            bindings[2U * entry] = member.bound_slots[2U * entry];
            bindings[2U * entry + 1U] = 0U;
            continue;
        }
        const auto kernel_slot = member.bound_slots[2U * entry + 1U];
        if (kernel_slot == no_slot) {
            continue;
        }
        bindings[2U * entry] = member.bound_slots[2U * entry];
        bindings[2U * entry + 1U]
            = kernel_slot | (slots_[kernel_slot].silent ? partition_tag : 0U);
    }
}

bool Interpreter::Impl::StaticKernel::bind_activation(const Member& caller,
    const std::uint32_t caller_pc, const InvokeSubprogram& operation,
    const std::uint32_t callee_index)
{
    auto& callee = members_[callee_index];
    const auto slots = callee.contextual_representatives.size();
    if (operation.signals.size() != slots) {
        throw std::invalid_argument(
            "static kernel invocation binds another number of signal slots");
    }
    // A slot of a contextual caller passed on: the caller's actual.
    const std::vector<std::uint32_t>* through = nullptr;
    if (const auto found = caller.invoke_slots.find(caller_pc);
        found != caller.invoke_slots.end()) {
        through = &found->second;
    }
    const auto signal_count = static_cast<SignalId>(slot_of_signal_.size());
    bool compiled = callee.contextual_compilable;
    // (Profiled runs: why an activation runs generically.)
    const auto refuse = [&](const char* why) {
        if (compiled && profile_) {
            ++profile_counts_[std::string { "contextual generic " } + why];
        }
        compiled = false;
    };
    if (!compiled && profile_) {
        ++profile_counts_["contextual generic program not compilable"];
    }
    // The actuals first: a recursive invocation's caller is the callee's
    // member, whose bindings are reassigned below.
    auto& actuals = bind_actuals_;
    actuals.clear();
    for (std::size_t slot = 0U; slot < slots; ++slot) {
        actuals.push_back(through != nullptr && (*through)[slot] != no_slot
                && (*through)[slot] < caller.bound_signals.size()
            ? caller.bound_signals[(*through)[slot]]
            : operation.signals[slot].id());
    }
    callee.bound_signals.assign(slots, no_signal_binding);
    callee.bound_slots.assign(2U * slots, no_slot);
    for (std::size_t slot = 0U; slot < slots; ++slot) {
        const auto actual = actuals[slot];
        callee.bound_signals[slot] = actual;
        // Compiled code reads the actual's kernel slot as it reads the
        // representative's: the same storage shape.
        const auto kernel_slot = actual < signal_count ? slot_of_signal_[actual] : no_slot;
        const auto representative = slot_of_signal_[callee.contextual_representatives[slot]];
        if (kernel_slot == no_slot || family_of_signal_[actual] != no_slot
            || representative == no_slot) {
            refuse("actual not a kernel slot");
            continue;
        }
        const auto& bound = slots_[kernel_slot];
        const auto& shape = slots_[representative];
        // A slot of nine values whose actual is resolved where the
        // representative is not, or the other way: the same value planes;
        // the program's stores to it, if any, are plain or resolved by the
        // activation's net entry (bind_net_store).
        const bool either_kind = bound.planes == 4U && shape.planes == 4U
            && !bound.user && !shape.user
            && (std::ranges::find(callee.written_slots, slot) == callee.written_slots.end()
                || std::ranges::any_of(callee.contextual_derived,
                    [&](const Member::ContextualDerived& entry) {
                        return entry.net && entry.slot == slot && entry.flexible;
                    }));
        if (bound.width != shape.width || bound.words != shape.words
            || bound.planes != shape.planes
            || ((bound.nine() != shape.nine() || bound.resolved != shape.resolved)
                && !either_kind)
            || bound.user != shape.user || bound.silent != shape.silent) {
            refuse(bound.width != shape.width || bound.words != shape.words
                    ? "actual shape: width"
                    : bound.planes != shape.planes || bound.nine() != shape.nine()
                    ? "actual shape: planes"
                    : bound.resolved != shape.resolved ? "actual shape: resolved"
                    : bound.user != shape.user         ? "actual shape: user resolution"
                                                       : "actual shape: silent");
            continue;
        }
        callee.bound_slots[2U * slot] = bound.offset;
        callee.bound_slots[2U * slot + 1U] = kernel_slot;
    }
    // A slot an assignment drives (step 4d): compiled code stores to the
    // actual's slot as a plain update, so the invoking process's driver of
    // it must have no projected transactions (member_projects), unless the
    // body assigns the slot through the driver's waveform (the program
    // member projects the representative: its own assignments, or its
    // driver's, step 4d-2). A resolved actual takes the invoking process's
    // source of it, from the slot's net entry (owner 12-10: the driver is
    // bound per activation), so the process must be one of its sources.
    const auto process = member_process_[callee_index];
    for (const auto slot : callee.written_slots) {
        if (!compiled || slot >= slots) {
            break;
        }
        const auto actual = callee.bound_signals[slot];
        const auto kernel_slot = slot_of_signal_[actual];
        if (slots_[kernel_slot].resolved
            && std::ranges::find(slots_[kernel_slot].net_processes, process)
                == slots_[kernel_slot].net_processes.end()) {
            refuse("process not a source of the actual");
        } else if (callee.driver != no_slot && member_projects(callee.driver, actual)
            && !member_projects(callee_index, callee.contextual_representatives[slot])) {
            refuse("driver projects the actual");
        }
    }
    // The derived entries (step 4b): the actual's history for each query.
    const auto derived_count = callee.contextual_derived.size();
    callee.bound_signals.resize(slots + derived_count, no_signal_binding);
    callee.bound_slots.resize(2U * (slots + derived_count), no_slot);
    for (std::size_t derived = 0U; derived < derived_count; ++derived) {
        const auto& entry = callee.contextual_derived[derived];
        const auto at = slots + derived;
        if (entry.net) {
            // The invoking process's source of the actual and its source
            // count (checked above when the activation compiles).
            const auto actual = callee.bound_signals[entry.slot];
            callee.bound_signals[at] = actual;
            const auto kernel_slot = actual < signal_count ? slot_of_signal_[actual] : no_slot;
            if (!compiled || kernel_slot == no_slot) {
                continue;
            }
            if (!slots_[kernel_slot].resolved) {
                // (Plain stores: bind_net_store.)
                callee.bound_slots[2U * at] = 0U;
                callee.bound_slots[2U * at + 1U] = 0U;
                continue;
            }
            const auto& sources = slots_[kernel_slot].net_processes;
            callee.bound_slots[2U * at] = static_cast<std::uint32_t>(
                std::ranges::find(sources, process) - sources.begin());
            callee.bound_slots[2U * at + 1U] = static_cast<std::uint32_t>(sources.size());
            continue;
        }
        const auto history = history_index(callee.bound_signals[entry.slot], entry.selection);
        if (history == no_slot) {
            // (A host signal's attribute: the generic query asks the host.)
            refuse("actual has no history");
            callee.bound_signals[at] = no_signal_binding;
            continue;
        }
        if (entry.last_value) {
            const auto hidden = histories_[history].last_value_slot;
            callee.bound_signals[at] = slots_[hidden].signal;
            callee.bound_slots[2U * at] = slots_[hidden].offset;
            callee.bound_slots[2U * at + 1U] = hidden;
        } else {
            callee.bound_signals[at] = callee.bound_signals[entry.slot];
            callee.bound_slots[2U * at] = 2U + 8U * history;
            callee.bound_slots[2U * at + 1U] = no_slot;
        }
    }
    return compiled;
}

void Interpreter::Impl::StaticKernel::invoke_subprogram(
    const std::uint32_t caller_index, const std::uint32_t pc,
    const InvokeSubprogram& operation)
{
    // (This depth's vectors: collect_activation_results clears them.)
    auto& results = depth_vectors(activation_results_);
    // (A program that may suspend is invoked at a thread boundary,
    // invoke_boundary; this one returns.)
    static_cast<void>(run_activation(caller_index, no_slot, pc, operation, results));
    store_activation_results(caller_index, operation, results);
    results.containers.clear();
}

Interpreter::Impl::StaticKernel::CompiledWord
Interpreter::Impl::StaticKernel::direct_word(const CompiledBody& from,
    const Word* const from_registers, const RegisterId from_reg,
    const ValueKind from_kind, const CompiledBody& to, const RegisterId to_reg,
    const ValueKind to_kind)
{
    if (from_kind != to_kind || from_reg >= from.register_widths.size()
        || to_reg >= to.register_widths.size()) {
        return { };
    }
    const auto width = from.register_widths[from_reg];
    if (width == 0U || width > 64U || to.register_widths[to_reg] != width) {
        return { };
    }
    // As register_operand reads it and generic_store_result stores it.
    const bool from_tracked = from.shadow_base != 0U
        && from_reg < from.tracked.size() && from.tracked[from_reg] != 0U;
    const auto unknown = from_tracked
        ? from_registers[from.shadow_base + from_reg].a : 0U;
    const auto weak = from_tracked && from.weak != 0U
        ? from_registers[from.shadow_base + from_reg].b : 0U;
    const bool to_tracked = to.shadow_base != 0U
        && to_reg < to.tracked.size() && to.tracked[to_reg] != 0U;
    if (((unknown | weak) != 0U && !to_tracked) || (weak != 0U && to.weak == 0U)) {
        return { };
    }
    return { from_registers[from_reg], { unknown, weak }, true };
}

void Interpreter::Impl::StaticKernel::store_direct_word(const CompiledBody& to,
    Word* const to_registers, const RegisterId reg, const CompiledWord& word)
{
    to_registers[reg] = word.value;
    if (to.shadow_base != 0U && reg < to.tracked.size() && to.tracked[reg] != 0U) {
        to_registers[to.shadow_base + reg] = { word.shadow.a,
            to.weak != 0U ? word.shadow.b : 0U };
    }
}

bool Interpreter::Impl::StaticKernel::invoke_compiled(CompiledBody& body,
    Word* const registers, const static_kernel_detail::KInst& inst,
    const std::uint32_t member_index, const InvokeSubprogram& operation,
    const bool two_state_code)
{
    if (const auto& site = lean_invocation(member_index, inst.x, operation); site.lean) {
        bool stop = false;
        if (invoke_lean(body, registers, inst, member_index, operation, site, two_state_code,
                stop)) {
            return stop;
        }
    } else if (profile_) {
        ++profile_counts_[std::string { "invoke_general " } + site.refused];
    }
    // (This depth's vectors: collect_activation_results clears them.)
    auto& results = depth_vectors(activation_results_);
    // (A program that may suspend is invoked at a thread boundary,
    // invoke_boundary; this one returns.)
    static_cast<void>(run_activation(member_index, no_slot, inst.x, operation,
        results, &body, registers));
    // Stored after the activation's state is restored (a recursive
    // caller's registers are the restored ones).
    return store_compiled_results(body, registers, inst, member_index, operation, results,
        two_state_code);
}

bool Interpreter::Impl::StaticKernel::store_compiled_results(CompiledBody& body,
    Word* const registers, const static_kernel_detail::KInst& inst,
    const std::uint32_t member_index, const InvokeSubprogram& operation,
    SubprogramResults& results, const bool two_state_code)
{
    auto& member = members_[member_index];
    bool stop = false;
    std::size_t next_packed = 0U;
    std::size_t next_string = 0U;
    std::size_t next_container = 0U;
    for (const auto& copy : operation.copies) {
        if (!copy.out) {
            continue;
        }
        if (copy.kind == SubprogramRegisterKind::packed) {
            const auto& word = results.words[next_packed];
            if (word.direct) {
                store_direct_word(body, registers, copy.caller, word);
                stop = stop
                    || (two_state_code
                        && (word.value.b != 0U || word.shadow.a != 0U));
            } else {
                member.registers[copy.caller] = std::move(results.packed[next_packed]);
                stop = generic_store_result(body, registers, inst, member_index,
                           std::optional<RegisterId> { copy.caller }, two_state_code)
                    || stop;
            }
            ++next_packed;
        } else if (copy.kind == SubprogramRegisterKind::string) {
            std::swap(member.strings[copy.caller], results.strings[next_string++]);
        } else {
            store_container_result(member, static_cast<ContainerRegisterId>(copy.caller),
                std::move(results.containers[next_container]),
                results.container_headers[next_container],
                next_container < results.container_moves.size()
                    && results.container_moves[next_container] != 0U);
            ++next_container;
        }
    }
    // (No container value stays shared with the pool.)
    results.containers.clear();
    return stop;
}

std::uint32_t Interpreter::Impl::StaticKernel::invocation_callee(const std::uint32_t caller,
    const std::uint32_t pc, const InvokeSubprogram& operation) const
{
    auto callee = operation.callee < subprogram_members_.size()
        ? subprogram_members_[operation.callee] : no_slot;
    if (!specialized_callees_.empty()) {
        const auto& member = members_[caller];
        const auto origin = pc < member.origin.size() ? member.origin[pc] : pc;
        if (const auto found = specialized_callees_.find(
                (std::uint64_t { caller } << 32U) | origin);
            found != specialized_callees_.end()) {
            callee = found->second;
        }
    }
    return callee;
}

const Interpreter::Impl::StaticKernel::LeanInvocation&
Interpreter::Impl::StaticKernel::lean_invocation(const std::uint32_t member_index,
    const std::uint32_t pc, const InvokeSubprogram& operation)
{
    auto& at = members_[member_index].lean_site_at;
    if (pc < at.size() && at[pc] != 0U) {
        return lean_sites_[at[pc] - 1U];
    }
    LeanInvocation site;
    constexpr bool enabled = true;
    // The program member run_activation_body would activate.
    const auto callee_index = invocation_callee(member_index, pc, operation);
    const auto& caller = members_[member_index];
    // A site runs lean when its program member runs no driving or contextual
    // activation and takes no container slots, and every copy is
    // a narrow packed register pair of one width and kind (direct_word), a
    // container both members hold natively or a string register (copied by
    // value); the rest of run_activation_body is then the activation's
    // bookkeeping.
    const char* refused = !enabled ? "disabled"
        : callee_index == no_slot || callee_index >= members_.size() ? "no_member"
        : callee_index == member_index ? "recursive"
        // (Container slots bind as run_activation_body binds them.)
        : !operation.signals.empty() ? "slots"
        : operation.callee < subprogram_drives_.size()
                && subprogram_drives_[operation.callee] != 0U
            ? "driving"
        // A windowed program's windows are copies of the invocation
        // (copy_windows), planned below as every other copy.
        : !impl_.subprograms[operation.callee] ? "no_program"
        : nullptr;
    bool lean = refused == nullptr;
    if (lean) {
        const auto& callee = members_[callee_index];
        lean = callee.compiled.has_value() && callee.contextual_representatives.empty()
            && caller.compiled.has_value();
        refused = lean ? nullptr : "compiled_or_contextual";
        // As direct_word and store_direct_word read the two bodies.
        const auto word_of = [&](const Member& from_member, const RegisterId from,
                                 const Member& to_member, const RegisterId to)
            -> std::optional<LeanWord> {
            const auto& a = *from_member.compiled;
            const auto& b = *to_member.compiled;
            if (from >= a.register_widths.size() || to >= b.register_widths.size()
                || a.register_widths[from] == 0U || a.register_widths[from] > 64U
                || a.register_widths[from] != b.register_widths[to]
                || register_kind(from_member, from) != register_kind(to_member, to)) {
                return std::nullopt;
            }
            const auto shadow = [](const CompiledBody& body, const RegisterId reg) {
                return body.shadow_base != 0U && reg < body.tracked.size()
                        && body.tracked[reg] != 0U
                    ? static_cast<std::uint32_t>(body.shadow_base + reg) : 0U;
            };
            return LeanWord { from, to, shadow(a, from), shadow(b, to), a.weak != 0U,
                b.weak != 0U };
        };
        // A wide register both bodies keep chunked (wide_base), of one width
        // and kind, whose receiving register holds every mask the source
        // may have: its chunk words (and mask chunks) copy as words.
        const auto wide_of = [&](const Member& from_member, const RegisterId from,
                                 const Member& to_member, const RegisterId to)
            -> std::optional<LeanWide> {
            const auto& a = *from_member.compiled;
            const auto& b = *to_member.compiled;
            if (from >= a.register_widths.size() || to >= b.register_widths.size()
                || a.register_widths[from] <= 64U
                || a.register_widths[from] != b.register_widths[to]
                || register_kind(from_member, from) != register_kind(to_member, to)
                || from >= a.wide_base.size() || to >= b.wide_base.size()
                || a.wide_base[from] == 0U || b.wide_base[to] == 0U) {
                return std::nullopt;
            }
            const bool from_masks = (a.wide_base[from] & wide_unknown_flag) != 0U;
            const bool to_masks = (b.wide_base[to] & wide_unknown_flag) != 0U;
            if (from_masks && !to_masks) {
                return std::nullopt;
            }
            return LeanWide { a.wide_base[from] & ~wide_unknown_flag,
                b.wide_base[to] & ~wide_unknown_flag,
                static_cast<std::uint32_t>(wide_chunks(a.register_widths[from])), from_masks,
                to_masks };
        };
        for (const auto& copy : operation.copies) {
            if (!lean) {
                break;
            }
            if (copy.kind == SubprogramRegisterKind::packed) {
                const auto word = copy.out ? word_of(callee, copy.callee, caller, copy.caller)
                                           : word_of(caller, copy.caller, callee, copy.callee);
                if (word) {
                    (copy.out ? site.packed_out : site.packed_in).push_back(*word);
                    continue;
                }
                const auto wide = copy.out ? wide_of(callee, copy.callee, caller, copy.caller)
                                           : wide_of(caller, copy.caller, callee, copy.callee);
                lean = wide.has_value();
                refused = lean ? nullptr : "packed_copy";
                if (wide) {
                    (copy.out ? site.wide_out : site.wide_in).push_back(*wide);
                }
            } else if (copy.kind == SubprogramRegisterKind::container) {
                // Either format on either side (a reference value shared or
                // moved, a native one through its header: store_container_result
                // as run_activation_body; invoke_lean checks the formats at
                // each call).
                const auto from = static_cast<ContainerRegisterId>(copy.caller);
                const auto to = static_cast<ContainerRegisterId>(copy.callee);
                const auto held = [&](const Member& side, const ContainerRegisterId id) {
                    return side.dynamic_container(id)
                        || native_held_container(side, id) != no_container;
                };
                lean = from < caller.container_registers.size()
                    && to < callee.container_registers.size()
                    && held(caller, from) && held(callee, to);
                refused = lean ? nullptr : "container_copy";
                (copy.out ? site.containers_out : site.containers_in).emplace_back(from, to);
                if (copy.out) {
                    site.containers_out_moves.push_back(out_copy_moves(callee, operation,
                        static_cast<std::size_t>(&copy - operation.copies.data())) ? 1U : 0U);
                } else {
                    site.containers_in_moves.push_back(subprogram_copy_moves(operation.copies,
                        static_cast<std::size_t>(&copy - operation.copies.data())) ? 1U : 0U);
                }
            } else {
                // (KernelString registers, both members' own.)
                lean = copy.caller < caller.strings.size()
                    && copy.callee < callee.strings.size();
                refused = lean ? nullptr : "string_copy";
                if (copy.out) {
                    site.strings_out.emplace_back(copy.callee, copy.caller);
                } else {
                    site.strings_in.emplace_back(copy.caller, copy.callee);
                }
            }
        }
        if (lean && site.packed_in.size() > 16U) {
            lean = false;
            refused = "many_actuals";
        }
        site.defaults = operation.callee < subprogram_container_defaults_.size()
            && !subprogram_container_defaults_[operation.callee].empty();
        site.strings = !callee.strings.empty();
        // A container passed in and taken back out by the same registers (a
        // process's LINE heap, IEEE 1076-2008 5.4.1; an inout container
        // formal): the invoking code does not run meanwhile, so the headers
        // swap instead of copying both ways. Each register pairs once.
        site.containers_back.assign(site.containers_in.size(), no_slot);
        for (std::size_t in = 0U; in < site.containers_in.size(); ++in) {
            const auto [from, to] = site.containers_in[in];
            const auto named = [&](const auto& pair) {
                return pair.first == from || pair.second == to;
            };
            if (std::ranges::count_if(site.containers_in, named) != 1) {
                continue;
            }
            for (std::size_t out = 0U; out < site.containers_out.size(); ++out) {
                const auto [to_reg, out_from] = site.containers_out[out];
                if (to_reg == from && out_from == to
                    && std::ranges::count_if(site.containers_out, [&](const auto& pair) {
                           return pair.first == to_reg || pair.second == out_from;
                       }) == 1) {
                    site.containers_back[in] = static_cast<std::uint32_t>(out);
                }
            }
        }
    }
    site.callee = callee_index;
    site.lean = lean;
    site.refused = refused;
    if (profile_) {
        std::cerr << "fsim-kernel: lean site caller=" << member_index << " ("
                  << (member_index < profile_names_.size() ? profile_names_[member_index]
                                                           : std::string { })
                  << ") pc=" << pc << " callee=" << callee_index << " lean=" << lean
                  << " packed_in=" << site.packed_in.size()
                  << " packed_out=" << site.packed_out.size()
                  << " containers_in=" << site.containers_in.size()
                  << " containers_out=" << site.containers_out.size() << '\n';
    }
    const auto index = static_cast<std::uint32_t>(lean_sites_.size());
    lean_sites_.push_back(std::move(site));
    auto& sites = members_[member_index].lean_site_at;
    if (sites.size() <= pc) {
        const auto count = std::as_const(members_[member_index]).operations().size();
        sites.resize(count > pc ? count : pc + 1U, 0U);
    }
    sites[pc] = index + 1U;
    return lean_sites_[index];
}

namespace {

/// A generic instruction's operation whose helper reads only the running
/// member's registers and scope (output and string and bit-count library
/// operations): no thread, random stream, process record or frame.
[[nodiscard]] bool library_generic(const Operation& operation)
{
    return operation_holds<Display>(operation) || operation_holds<FormatDisplay>(operation)
        || operation_holds<StringDisplay>(operation) || operation_holds<TimeDisplay>(operation)
        || operation_holds<CountOnes>(operation) || operation_holds<CountBits>(operation)
        || operation_holds<ConcatenateStrings>(operation)
        || operation_holds<LoadStringConstant>(operation)
        || operation_holds<CopyStringRegister>(operation)
        || operation_holds<SystemVerilogMath>(operation)
        || operation_holds<SystemVerilogScalarBinary>(operation);
}

} // namespace

void Interpreter::Impl::StaticKernel::reset_program_sites()
{
    invalidate_program_sites();
    program_site_storage_.assign(members_.size(), { });
    program_site_rows_.assign(members_.size(), nullptr);
    program_site_copies_.clear();
    program_site_string_pairs_.clear();
    object_swap_sites_.clear();
    program_site_table_.rows = program_site_rows_.data();
    program_site_table_.members = static_cast<std::uint32_t>(program_site_rows_.size());
}

void Interpreter::Impl::StaticKernel::plan_program_sites()
{
    if (program_site_table_.rows == nullptr) {
        return;
    }
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        if (!member.compiled) {
            continue;
        }
        const auto& operations = member.operations();
        for (const auto& inst : member.compiled->code) {
            if (inst.op == KOp::generic && inst.aux == generic_program_call
                && inst.x < operations.size()) {
                if (const auto* op = operation_get_if<InvokeSubprogram>(&operations[inst.x])) {
                    plan_program_site(index, inst, *op, &*member.compiled);
                }
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::plan_program_site(const std::uint32_t caller_index,
    const KInst& inst, const InvokeSubprogram& operation, const CompiledBody* const instance)
{
    const auto refuse = [&](const char* why) {
        if (profile_) {
            ++profile_counts_[std::string { "native program call refused " } + why];
            // (The site's own, for the "program call not direct" lines.)
            ++profile_counts_["site refused " + std::to_string(caller_index) + ' '
                + std::to_string(inst.z) + ' ' + why];
        }
    };
    if (caller_index >= program_site_rows_.size() || instance == nullptr) {
        refuse("table");
        return;
    }
    auto& row = program_site_storage_[caller_index];
    if (row.empty()) {
        std::uint32_t count = 0U;
        for (const auto& code : instance->code) {
            if (code.op == KOp::generic && code.aux == generic_program_call) {
                count = std::max(count, code.z + 1U);
            }
        }
        if (count == 0U) {
            refuse("no_calls");
            return;
        }
        row.assign(count, StaticKernelProgramSite { });
        program_site_rows_[caller_index] = row.data();
    }
    if (inst.z >= row.size()) {
        return;
    }
    auto& site = row[inst.z];
    if (site.state != 0U
        && (site.generation != program_site_table_.generation
            || (site.state == 1U && site.entry != nullptr && *site.entry != site.planned))) {
        // The callee's unit was rebound or compiled again.
        site = StaticKernelProgramSite { };
        site.generation = program_site_table_.generation;
    }
    if (site.state != 0U
        || (site.reserved == 1U && members_[site.member].native.entry == nullptr)) {
        return;
    }
    const auto& lean = lean_invocation(caller_index, inst.x, operation);
    if (!lean.lean || lean.callee >= members_.size()) {
        site.state = 2U;
        refuse(lean.refused != nullptr ? lean.refused : "not_lean");
        return;
    }
    auto& callee = members_[lean.callee];
    site.state = 2U;
    const auto& caller = members_[caller_index];
    // Container actuals generated code passes itself: each one copied in
    // and taken back (containers_back), both kernel-held dynamic containers
    // of one type that alias no design object, whose headers trade places
    // for the call (as invoke_lean's). A direct call runs only while the
    // callee's code reads its own headers (not generic_mode, checked at the
    // call), as the caller's does while it runs.
    // FSIM_STATIC_KERNEL_KEEP_CALL_HELPERS: container and string actuals
    // take the helpers as before (A/B measurements).
    static const bool keep_call_helpers
        = std::getenv("FSIM_STATIC_KERNEL_KEEP_CALL_HELPERS") != nullptr;
    std::vector<std::uint32_t> swaps;
    // The caller's register may alias a kernel dynamic object no observer
    // follows (a protected method passing its object's heap to a program
    // that allocates in it, SubprogramRecord::caller_heaps): the object's
    // header trades places with the callee's for the call and comes back
    // with its changes, as the helper's copy in and out would (audit r19
    // F2: that copy made each call cost the heap's size).
    bool object_swap = false;
    const auto swappable = [&](const Member& side, const ContainerRegisterId id,
                               const bool object_allowed) {
        if (id >= side.container_registers.size() || side.generic_container(id)) {
            return no_container;
        }
        const auto held = side.container_registers[id];
        if (held >= containers_.size()
            || containers_[held].storage != StaticKernelContainerStorage::dynamic) {
            return no_container;
        }
        if (containers_[held].object == no_container_object) {
            return held;
        }
        if (!object_allowed || verify_objects_ != nullptr
            || (held < observed_containers_.size() && observed_containers_[held] != 0U)) {
            return no_container;
        }
        object_swap = true;
        return held;
    };
    const bool containers_swap = [&] {
        if (lean.containers_in.empty() && lean.containers_out.empty()) {
            return true;
        }
        if (keep_call_helpers || !callee.compiled || lean.containers_back.size() != lean.containers_in.size()
            || lean.containers_out.size() != lean.containers_in.size()) {
            return false;
        }
        std::vector<std::uint8_t> taken(lean.containers_out.size(), 0U);
        for (std::size_t index = 0U; index < lean.containers_in.size(); ++index) {
            const auto back = lean.containers_back[index];
            if (back == no_slot || back >= taken.size() || taken[back] != 0U) {
                return false;
            }
            taken[back] = 1U;
            const auto [from, to] = lean.containers_in[index];
            const auto mine = swappable(caller, from, true);
            const auto theirs = swappable(callee, to, false);
            if (mine == no_container || theirs == no_container || mine == theirs
                || containers_[mine].type != containers_[theirs].type) {
                return false;
            }
            swaps.insert(swaps.end(), { mine, theirs });
        }
        return true;
    }();
    // The caller's own body (not a partition's or fused group's), and
    // swappable containers. (Wide registers copy as their chunk words,
    // below.)
    // (Generated code copies string actuals in and string results out
    // itself, from the site's string tables, below.)
    if (!caller.compiled || instance != &*caller.compiled || !callee.compiled
        || !containers_swap
        || callee.subprogram == no_slot) {
        if (profile_ && caller.compiled && instance == &*caller.compiled && callee.compiled
            && callee.subprogram != no_slot) {
            // FSIM_PROFILE_KERNEL: the callee and its container copies'
            // shapes (in/out: element kind, storage, count, element width).
            std::string text = "container_actuals callee="
                + (lean.callee < profile_names_.size() ? profile_names_[lean.callee]
                                                       : std::to_string(lean.callee));
            const auto shape = [&](const ContainerRegisterId id) {
                if (id >= callee.container_registers.size()
                    || callee.container_registers[id] >= containers_.size()) {
                    return std::string { "?" };
                }
                const auto& held = containers_[callee.container_registers[id]];
                return std::to_string(static_cast<int>(held.type.element_kind)) + "/"
                    + std::to_string(static_cast<int>(held.storage)) + "/"
                    + std::to_string(held.count) + "x" + std::to_string(held.type.element_width)
                    + (held.type.associative ? "a" : "") + (held.type.fixed ? "f" : "");
            };
            // The caller's side: g a generic (reference-format) register,
            // else its storage, o an object it aliases, w that object
            // followed by an observer.
            const auto mine = [&](const ContainerRegisterId id) {
                if (id >= caller.container_registers.size()) {
                    return std::string { "?" };
                }
                if (caller.generic_container(id)) {
                    return std::string { "g" };
                }
                const auto held = caller.container_registers[id];
                if (held >= containers_.size()) {
                    return std::string { "?" };
                }
                return std::to_string(static_cast<int>(containers_[held].storage))
                    + (containers_[held].object != no_container_object ? "o" : "")
                    + (held < observed_containers_.size() && observed_containers_[held] != 0U
                            ? "w" : "");
            };
            for (const auto& [from, to] : lean.containers_in) {
                text += " in=" + shape(to) + "<" + mine(from);
            }
            if (lean.containers_back.size() != lean.containers_in.size()
                || lean.containers_out.size() != lean.containers_in.size()) {
                text += " unpaired";
            }
            for (const auto& [from, to] : lean.containers_out) {
                text += " out=" + shape(from);
            }
            refuse(text.c_str());
            return;
        }
        refuse(!caller.compiled || instance != &*caller.compiled ? "caller_body"
                : !callee.compiled ? "callee_body"
                : callee.subprogram == no_slot ? "callee_kind"
                : "container_actuals");
        return;
    }
    (void)direct_activation(lean.callee);
    if (callee.direct_activation != 1U) {
        refuse("not_direct");
        return;
    }
    // The callee's code runs with none of the activation's other state: no
    // operation helper (which may read the running thread), no random
    // stream (the invoking process's), no call stack of its own; it ends at
    // one return.
    const auto& code = callee.compiled->code;
    const auto& operations = callee.operations();
    std::optional<std::uint32_t> return_at;
    for (const auto& entry : code) {
        // (Library helpers read only the callee's registers and scope; a
        // nested program call plans its own site.)
        if (entry.op == KOp::random
            || (entry.op == KOp::generic && entry.aux != generic_program_call
                && (entry.x >= operations.size() || !library_generic(operations[entry.x])))) {
            refuse(entry.op == KOp::generic ? "callee_generic" : "callee_random");
            return;
        }
        if (entry.op == KOp::suspend && entry.x < operations.size()
            && operation_holds<ReturnSubprogram>(operations[entry.x])) {
            if (return_at && *return_at != entry.x) {
                refuse("returns");
                return;
            }
            return_at = entry.x;
        }
    }
    if (!return_at) {
        refuse("no_return");
        return;
    }
    // A register pair copies as two words, its shadow pair too where both
    // bodies keep one. As read_word and write_word: marks the target cannot
    // hold must be clear when the call runs (check lists: shadow register,
    // words), and those the source does not give are cleared (zero lists).
    std::vector<std::uint32_t> copies;
    std::array<std::vector<std::uint32_t>, 4> marks; // in check/zero, out check/zero
    const auto add = [&](const LeanWord& word, const std::size_t side) {
        if (word.from_shadow == 0U && word.to_shadow == 0U) {
            copies.insert(copies.end(), { word.from, word.to });
            return;
        }
        // (Second words: 1 the unknown word, 2 the weak word.)
        if (word.from_shadow != 0U && word.to_shadow != 0U) {
            copies.insert(copies.end(), { word.from, word.to, word.from_shadow, word.to_shadow });
            if (!word.from_weak) {
                // read_word drops its weak word: none reaches the target.
                marks[side + 1U].insert(marks[side + 1U].end(), { word.to_shadow, 2U });
            } else if (!word.to_weak) {
                // The target cannot hold weak values.
                marks[side].insert(marks[side].end(), { word.from_shadow, 2U });
            }
            return;
        }
        copies.insert(copies.end(), { word.from, word.to });
        if (word.from_shadow != 0U) {
            marks[side].insert(marks[side].end(),
                { word.from_shadow, word.from_weak ? 3U : 1U });
        } else if (word.to_shadow != 0U) {
            marks[side + 1U].insert(marks[side + 1U].end(), { word.to_shadow, 3U });
        }
    };
    // A wide register copies as one run of its chunk pairs, with its mask
    // chunks where both bodies keep them; a target's mask chunks the source
    // does not give are cleared (copy_lean_wide; a source with masks always
    // has a target with them, wide_of). Closure audit item 1: a record
    // actual or result no longer keeps the call on the helper.
    // (Five words a run: from, to, pairs, kind, alias slot;
    // StaticKernelProgramSite::runs.)
    std::vector<std::uint32_t> runs;
    const auto add_wide = [&](const LeanWide& wide) {
        if (wide.from_masks && wide.to_masks) {
            runs.insert(runs.end(), { wide.from, wide.to, 2U * wide.chunks, 0U, 0U });
            return;
        }
        runs.insert(runs.end(), { wide.from, wide.to, wide.chunks, 0U, 0U });
        if (wide.to_masks) {
            runs.insert(runs.end(), { 0U, wide.to + wide.chunks, wide.chunks, 1U, 0U });
        }
    };
    // A callee formal with an alias slot (CompiledBody::alias_slots) whose
    // actual has its exact layout reads (and an inout writes) the caller's
    // words: the slot takes their address instead of a copy (closure audit
    // item 1(a)).
    const auto alias_for = [&](const LeanWide& wide)
        -> const static_kernel_detail::CompiledBody::AliasSlot* {
        if (wide.from_masks != wide.to_masks || !callee.compiled) {
            return nullptr;
        }
        const auto pairs = wide.to_masks ? 2U * wide.chunks : wide.chunks;
        for (const auto& alias : callee.compiled->alias_slots) {
            if (alias.first == wide.to && alias.pairs == pairs) {
                return &alias;
            }
        }
        return nullptr;
    };
    std::vector<const static_kernel_detail::CompiledBody::AliasSlot*> aliased;
    for (const auto& word : lean.packed_in) {
        add(word, 0U);
    }
    for (const auto& wide : lean.wide_in) {
        if (const auto* alias = alias_for(wide)) {
            runs.insert(runs.end(), { wide.from, alias->first, alias->pairs, 2U, alias->slot });
            aliased.push_back(alias);
            continue;
        }
        add_wide(wide);
    }
    const auto in = static_cast<std::uint32_t>(copies.size() / 2U);
    const auto runs_in = static_cast<std::uint32_t>(runs.size() / 5U);
    for (const auto& word : lean.packed_out) {
        add(word, 2U);
    }
    for (const auto& wide : lean.wide_out) {
        const auto found = std::ranges::find_if(aliased,
            [&](const auto* alias) { return alias->first == wide.from; });
        if (found != aliased.end()) {
            // Copied back only when the callee left native code (its slot
            // cleared, the formal in own storage); the slot cleared after.
            runs.insert(runs.end(),
                { wide.from, wide.to, (*found)->pairs, 3U, (*found)->slot });
            aliased.erase(found);
            continue;
        }
        add_wide(wide);
    }
    if (profile_) {
        // FSIM_PROFILE_KERNEL: the callee's alias slots and the formals this
        // site passes by reference.
        std::cerr << "fsim-kernel: alias site callee=" << lean.callee
                  << " slots=" << (callee.compiled ? callee.compiled->alias_slots.size() : 0U)
                  << " wide_in=" << lean.wide_in.size() << " aliased="
                  // (Every formal passed by reference: its run of kind 2,
                  // in and inout alike; audit r24 G1.)
                  << [&] {
                         std::size_t count = 0U;
                         for (std::size_t run = 0U; run < runs_in; ++run) {
                             count += runs[5U * run + 3U] == 2U ? 1U : 0U;
                         }
                         return count;
                     }();
        for (const auto& wide : lean.wide_in) {
            std::cerr << " in=" << wide.from << ">" << wide.to << "x" << wide.chunks
                      << (wide.from_masks ? "m" : "") << (wide.to_masks ? "m" : "");
        }
        if (callee.compiled) {
            for (const auto& alias : callee.compiled->alias_slots) {
                std::cerr << " slot=" << alias.first << "+" << alias.pairs << "@" << alias.slot;
            }
        }
        std::cerr << '\n';
    }
    for (const auto* alias : aliased) {
        // An in formal: its slot cleared after the call.
        runs.insert(runs.end(), { alias->first, 0U, 0U, 3U, alias->slot });
    }
    const auto out = static_cast<std::uint32_t>(copies.size() / 2U) - in;
    const auto runs_out = static_cast<std::uint32_t>(runs.size() / 5U) - runs_in;
    // (Planned once the callee has code, which is compiled with its
    // callers' code: build_native's callees_of. `reserved` marks the site
    // eligible meanwhile.)
    if (callee.native.entry == nullptr) {
        site.state = 0U;
        site.reserved = 1U;
        site.member = lean.callee;
        site.generation = program_site_table_.generation;
        refuse("callee_not_compiled_yet");
        return;
    }
    // A two-state callee: the registers run_behavioral_code checks and
    // clears before its two-state code runs (generated code takes the
    // helper when one is not known).
    std::vector<std::uint32_t> checks;
    std::uint32_t live = 0U;
    if (callee.native.two_state) {
        const auto& body = *callee.compiled;
        const auto shadow_of = [&](const std::uint32_t reg) {
            return body.shadow_base != 0U && reg < body.tracked.size() && body.tracked[reg] != 0U
                ? static_cast<std::uint32_t>(body.shadow_base + reg) : 0U;
        };
        for (std::size_t word = 0U; word < body.live_at_entry.size(); ++word) {
            for (auto bits = body.live_at_entry[word]; bits != 0U; bits &= bits - 1U) {
                const auto reg = static_cast<std::uint32_t>(
                    word * 64U + static_cast<std::size_t>(std::countr_zero(bits)));
                if (reg >= body.registers.size()) {
                    // (inputs_known: never known.)
                    refuse("callee_live_register");
                    return;
                }
                checks.insert(checks.end(), { reg, shadow_of(reg) });
            }
        }
        // A callee that is no program copy: every register the in copies
        // write (program_in_copies_; run_behavioral_code's inputs_known).
        if (callee.subprogram != no_slot
            && callee.program_specialization >= program_specializations_.size()) {
            if (!program_in_copies_ready_) {
                refuse("callee_inputs_unplanned");
                return;
            }
            each_program_entry_input(callee, body, [&](const RegisterId reg) {
                const auto in_live = reg / 64U < body.live_at_entry.size()
                    && (body.live_at_entry[reg / 64U] >> (reg % 64U) & 1U) != 0U;
                if (!in_live) {
                    checks.insert(checks.end(), { static_cast<std::uint32_t>(reg),
                        shadow_of(static_cast<std::uint32_t>(reg)) });
                }
            });
        }
        live = static_cast<std::uint32_t>(checks.size() / 2U);
        if (callee.program_specialization < program_specializations_.size()) {
            for (const auto reg : program_specializations_[callee.program_specialization].unread) {
                checks.insert(checks.end(), { static_cast<std::uint32_t>(reg), shadow_of(reg) });
            }
        }
    }
    const auto unread = static_cast<std::uint32_t>(checks.size() / 2U) - live;
    for (const auto& list : marks) {
        checks.insert(checks.end(), list.begin(), list.end());
    }
    site.in_check = static_cast<std::uint32_t>(marks[0].size() / 2U);
    site.in_zero = static_cast<std::uint32_t>(marks[1].size() / 2U);
    site.out_check = static_cast<std::uint32_t>(marks[2].size() / 2U);
    site.out_zero = static_cast<std::uint32_t>(marks[3].size() / 2U);
    program_site_copies_.push_back(std::move(copies));
    site.copies = program_site_copies_.back().data();
    program_site_copies_.push_back(std::move(checks));
    site.checks = program_site_copies_.back().data();
    site.swap_count = static_cast<std::uint32_t>(swaps.size() / 2U);
    if (object_swap && site.swap_count != 0U) {
        object_swap_sites_.push_back(&site);
    }
    program_site_copies_.push_back(std::move(swaps));
    site.swaps = program_site_copies_.back().data();
    site.runs_in = runs_in;
    site.runs_out = runs_out;
    program_site_copies_.push_back(std::move(runs));
    site.runs = program_site_copies_.back().data();
    // String actuals and results, copied by generated code (as
    // invoke_lean's strings_in and strings_out), and the callee's strings it
    // empties first (site.strings).
    if (!keep_call_helpers) {
        std::vector<std::uint64_t> pairs;
        const auto header = [](KernelString& value) {
            return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(value.header()));
        };
        auto& caller_strings = members_[caller_index].strings;
        for (const auto [from, to] : lean.strings_in) {
            pairs.insert(pairs.end(), { header(caller_strings[from]),
                                          header(callee.strings[to]) });
        }
        for (const auto [from, to] : lean.strings_out) {
            pairs.insert(pairs.end(), { header(callee.strings[from]),
                                          header(caller_strings[to]) });
        }
        site.strings_in = static_cast<std::uint32_t>(lean.strings_in.size());
        site.strings_out = static_cast<std::uint32_t>(lean.strings_out.size());
        program_site_string_pairs_.push_back(std::move(pairs));
        site.strings = program_site_string_pairs_.back().data();
        site.clear = lean.strings && !callee.strings.empty()
            ? callee.strings.front().header() : nullptr;
        site.clear_count = site.clear != nullptr
            ? static_cast<std::uint32_t>(callee.strings.size()) : 0U;
    }
    if (profile_ && site.swap_count != 0U) {
        ++profile_counts_["native program call sites swapping containers"];
        if (!lean.strings_out.empty()) {
            ++profile_counts_["native program call sites swapping containers with string results"];
        }
    }
    site.live = live;
    site.unread = unread;
    site.registers_known = callee.native.two_state
        ? reinterpret_cast<std::uint8_t*>(&callee.registers_known) : nullptr;
    site.two_state_off = reinterpret_cast<const std::uint8_t*>(&callee.two_state_off);
    site.two_state_runs = &fast_runs_[lean.callee].two_state_runs;
    site.two_state_running = reinterpret_cast<std::uint8_t*>(&scratch_.two_state_running);
    site.member = lean.callee;
    // (String results are copied back by generated code, site.strings;
    // REPLAN C3d took fsim_sk_program_finish after every such call.)
    site.return_at = keep_call_helpers && !lean.strings_out.empty() ? no_slot : *return_at;
    site.caller_process = caller.process;
    site.entry = reinterpret_cast<const void* const*>(&callee.native.entry);
    site.planned = reinterpret_cast<const void*>(callee.native.entry);
    site.registers = callee.compiled->registers.data();
    site.bindings = callee.native.bindings.data();
    site.program = callee.native.program;
    site.instance = &*callee.compiled;
    site.call_stack = &callee.compiled->call_entries;
    site.frame_stack = &callee.compiled->frame_entries;
    site.active = reinterpret_cast<std::uint8_t*>(&callee.subprogram_active);
    site.generic_mode = reinterpret_cast<const std::uint8_t*>(&callee.generic_mode);
    site.process = &callee.process;
    site.in = in;
    site.out = out;
    site.generation = program_site_table_.generation;
    site.caller_instance = instance;
    // (As invoke_lean: bound containers cleared, defaults and strings reset;
    // as run_program_direct: the activation's calls on an empty stack.)
    // (A callee's container registers need the helper only for those
    // resets or a protected method's object slots.)
    site.prepare = lean.defaults || (keep_call_helpers && lean.strings)
            || (!operation.containers.empty() && !callee.fixed_containers)
        ? 1U : 0U;
    // (Generated code empties the callee's call stack itself unless a
    // thread's stack is resident in its body: fsim_sk_program_prepare.)
    site.call_stack_base = callee.compiled->call_stack_base;
    site.resident_thread = &callee.resident_thread;
    site.state = 1U;
    if (profile_) {
        ++profile_counts_["native program call sites"];
    }
}

void Interpreter::Impl::StaticKernel::capture_lent_activation(Member& member,
    SubprogramActivationState& state)
{
    // A register that is a design object (an alias) stays that object.
    std::vector<ContainerRegisterId> lent;
    if (member.compiled && !member.container_registers.empty()) {
        if (member.dynamic_containers.size() < member.container_registers.size()) {
            member.dynamic_containers.resize(member.container_registers.size());
        }
        for (auto& [id, value] : native_container_values(member)) {
            if (id < member.dynamic_containers.size() && !member.dynamic_containers[id]
                && !member.object_alias(id)) {
                member.dynamic_containers[id] = std::make_shared<ContainerValue>(std::move(value));
                lent.push_back(id);
            }
        }
    }
    capture_activation(member, state);
    // (The member keeps its headers: nothing stays lent.)
    for (const auto id : lent) {
        member.dynamic_containers[id].reset();
    }
}

bool Interpreter::Impl::StaticKernel::stop_parked(const std::uint32_t thread) const
{
    // (A thread parks only at a wait or a STOP; a program that waits is a
    // thread boundary for its invokers, subprogram_suspends_.)
    const auto member = threads_[thread].member;
    return member < members_.size() && members_[member].subprogram != no_slot
        && members_[member].subprogram < subprogram_suspends_.size()
        && subprogram_suspends_[members_[member].subprogram] == 0U;
}

void Interpreter::Impl::StaticKernel::park_stopped_activation(const std::uint32_t callee_index,
    const std::uint32_t caller_index, const std::uint32_t pc, const std::uint32_t thread,
    const std::uint32_t caller_thread)
{
    auto& callee = members_[callee_index];
    if (caller_thread == no_slot && scratch().pending_await != no_slot) {
        throw std::logic_error { "static kernel: two STOP-parked activations await one thread" };
    }
    std::uint32_t id = 0U;
    if (!free_parked_activations_.empty()) {
        id = free_parked_activations_.back();
        free_parked_activations_.pop_back();
        parked_activations_[id] = std::make_unique<ParkedActivation>();
    } else {
        id = static_cast<std::uint32_t>(parked_activations_.size());
        parked_activations_.push_back(std::make_unique<ParkedActivation>());
    }
    auto& record = *parked_activations_[id];
    if (profile_) {
        ++profile_counts_["activations parked at a STOP in a direct activation"];
    }
    // Its containers the kernel holds become the parked state's values (an
    // activation running meanwhile reuses the member's headers); they go
    // back into the headers when it resumes (resume_parked_activation).
    capture_lent_activation(callee, record.state);
    record.lent = true;
    record.process = callee.process;
    record.callee_member = callee_index;
    record.caller_member = caller_index;
    record.caller_pc = pc;
    record.caller_thread = caller_thread;
    threads_[thread].parked_activation = id;
    if (caller_thread != no_slot) {
        threads_[caller_thread].awaited_activation = id;
    } else {
        scratch().pending_await = id;
    }
}

void Interpreter::Impl::StaticKernel::copy_lean_wide(const LeanWide& wide,
    const Word* const from_registers, Word* const to_registers) noexcept
{
    std::copy_n(from_registers + wide.from, wide.chunks, to_registers + wide.to);
    if (wide.to_masks) {
        // (A source without masks holds no 'U' or weak element.)
        if (wide.from_masks) {
            std::copy_n(from_registers + wide.from + wide.chunks, wide.chunks,
                to_registers + wide.to + wide.chunks);
        } else {
            std::fill_n(to_registers + wide.to + wide.chunks, wide.chunks, Word { });
        }
    }
}

bool Interpreter::Impl::StaticKernel::invoke_lean(CompiledBody& body,
    Word* const registers, const static_kernel_detail::KInst& inst,
    const std::uint32_t member_index, const InvokeSubprogram& operation,
    const LeanInvocation& site, const bool two_state_code, bool& stop,
    const NativeResume* const resume)
{
    auto& callee = members_[site.callee];
    constexpr std::uint32_t maximum_depth { 2000U };
    if (resume == nullptr
        && (callee.subprogram_active || subprogram_depth_ >= maximum_depth
            || !direct_activation(site.callee))) {
        if (profile_) {
            ++profile_counts_[callee.subprogram_active ? "invoke_general active"
                    : subprogram_depth_ >= maximum_depth ? "invoke_general depth"
                    : callee.generic_mode ? "invoke_general generic_mode"
                    : callee.direct_activation != 1U ? "invoke_general not_direct"
                    : "invoke_general mode"];
        }
        return false;
    }
    auto& caller = members_[member_index];
    auto& to = *callee.compiled;
    // A register's word as `word.to` holds it (direct_word): its shadow word
    // when tracked, weak masks only where the body keeps them; false when
    // the receiving register cannot hold its unknown or weak elements.
    const auto read_word = [](const LeanWord& word, const Word* from_registers,
                               Word& value, Word& shadow) {
        value = from_registers[word.from];
        shadow = word.from_shadow != 0U ? from_registers[word.from_shadow] : Word { };
        if (!word.from_weak) {
            shadow.b = 0U;
        }
        return !(((shadow.a | shadow.b) != 0U && word.to_shadow == 0U)
            || (shadow.b != 0U && !word.to_weak));
    };
    const auto write_word = [](const LeanWord& word, Word* to_registers, const Word value,
                                const Word shadow) {
        to_registers[word.to] = value;
        if (word.to_shadow != 0U) {
            to_registers[word.to_shadow] = { shadow.a, word.to_weak ? shadow.b : 0U };
        }
    };
    // The actuals, read before anything changes: each a direct word, or the
    // general path runs the activation.
    std::array<Word, 16> values;
    std::array<Word, 16> shadows;
    for (std::size_t index = 0U; resume == nullptr && index < site.packed_in.size(); ++index) {
        if (!read_word(site.packed_in[index], registers, values[index], shadows[index])) {
            if (profile_) {
                ++profile_counts_["invoke_general actual_not_direct"];
            }
            return false;
        }
    }
    // Every container copied holds a value in one of the formats now (a
    // register lent or held otherwise takes the general path).
    const auto has_value = [&](const Member& side, const ContainerRegisterId id) {
        return side.dynamic_container(id) || native_held_container(side, id) != no_container;
    };
    if (resume == nullptr
        && (!std::ranges::all_of(site.containers_in,
                [&](const auto& pair) {
                    return has_value(caller, pair.first) && has_value(callee, pair.second);
                })
            || !std::ranges::all_of(site.containers_out, [&](const auto& pair) {
                   return has_value(callee, pair.second) && has_value(caller, pair.first);
               }))) {
        if (profile_) {
            ++profile_counts_["invoke_general container_format"];
        }
        return false;
    }
    // A windowed program's activation (window_activations counts them on
    // every kernel path: here, the general path and generated code's
    // direct calls).
    if (profile_ && resume == nullptr && callee.subprogram != no_slot
        && callee.subprogram < impl_.subprograms.size()
        && impl_.subprograms[callee.subprogram]
        && !impl_.subprograms[callee.subprogram]->windows.empty()) {
        ++profile_window_activations_;
    }
    // The out-copies whose headers swapped in (containers_back).
    std::array<std::uint8_t, 16> swapped_back { };
    const bool may_swap = site.containers_out.size() <= swapped_back.size();
    // (Only a deoptimized activation's results come through these.)
    auto& results = depth_vectors(activation_results_);
    try {
        // As run_activation_body's Activation: the program's member names the
        // invoking process while it runs, and is restored however the
        // activation ends.
        struct Scope {
            StaticKernel& kernel;
            Member& callee;
            ProcessId process;
            bool returned;
            std::uint32_t member;
            std::uint64_t* random;
            ~Scope()
            {
                kernel.random_states_[member] = random;
                kernel.live_activations_.pop_back();
                --kernel.subprogram_depth_;
                kernel.subprogram_returned_ = returned;
                callee.process = process;
                callee.subprogram_active = false;
            }
        } scope { *this, callee, callee.process, subprogram_returned_, site.callee,
            random_state_table()[site.callee] };
        live_activations_.push_back({ site.callee, nullptr, nullptr });
        ++subprogram_depth_;
        callee.process = caller.process;
        random_states_[site.callee] = random_states_[member_index];
        callee.subprogram_active = true;
        auto* const callee_registers = to.registers.data();
        // (Resumed: generated code set up and ran the activation.)
        if (resume == nullptr) {
            callee.generic_mode = false;
            // A protected method program's container slots: this
            // invocation's objects, as run_activation_body binds them.
            // (A tuple member's slots are fixed: Member::fixed_containers.)
            if (!callee.fixed_containers) {
                callee.bound_containers.resize(operation.containers.size());
                for (std::size_t slot = 0U; slot < operation.containers.size(); ++slot) {
                    callee.bound_containers[slot]
                        = container_object_of(caller, operation.containers[slot]);
                }
                if (profile_ && !operation.containers.empty()) {
                    ++profile_container_slot_activations_;
                }
            }
            if (site.defaults) {
                reset_program_containers(callee, operation.callee);
            }
            if (site.strings) {
                // (Each keeps its buffer, run_activation_body.)
                for (auto& value : callee.strings) {
                    value.clear();
                }
            }
            for (const auto [from, to_reg] : site.strings_in) {
                callee.strings[to_reg].assign(caller.strings[from].view());
            }
            for (std::size_t index = 0U; index < site.containers_in.size(); ++index) {
                const auto [from, to_reg] = site.containers_in[index];
                if (const auto back = site.containers_back[index]; back != no_slot && may_swap) {
                    const auto mine = native_held_container(caller, from);
                    const auto theirs = native_held_container(callee, to_reg);
                    if (mine != no_container && theirs != no_container
                        && containers_[mine].type == containers_[theirs].type) {
                        // The actual's header becomes the formal's and comes
                        // back at the return (an activation ending otherwise
                        // copies the formal out as any other).
                        std::swap(dynamic_headers_[containers_[mine].dynamic_header],
                            dynamic_headers_[containers_[theirs].dynamic_header]);
                        swapped_back[back] = 1U;
                        continue;
                    }
                }
                if (caller.dynamic_container(from)) {
                    auto& value = caller.dynamic_containers[from];
                    store_container_result(callee, to_reg,
                        site.containers_in_moves[index] != 0U
                            ? std::move(value)
                            : Impl::SharedContainerValue { value },
                        no_container);
                } else {
                    store_container_result(callee, to_reg, { },
                        native_held_container(caller, from));
                }
            }
            for (std::size_t index = 0U; index < site.packed_in.size(); ++index) {
                write_word(site.packed_in[index], callee_registers, values[index],
                    shadows[index]);
            }
            for (const auto& wide : site.wide_in) {
                copy_lean_wide(wide, registers, callee_registers);
            }
        }
        subprogram_returned_ = false;
        const auto thread = run_program_direct(site.callee, resume);
        if (thread != no_slot) {
            // A deoptimization ran the rest on a thread (run_program_direct).
            const auto invoking_thread = running_thread_ != no_slot
                    && threads_[running_thread_].member == member_index
                ? running_thread_ : no_slot;
            if (invoking_thread != no_slot && threads_[thread].last_point != no_slot) {
                threads_[invoking_thread].last_point = threads_[thread].last_point;
                threads_[invoking_thread].last_point_member
                    = threads_[thread].last_point_member != no_slot
                    ? threads_[thread].last_point_member : site.callee;
            }
            if (threads_[thread].alive && threads_[thread].member == site.callee) {
                // It parked at a STOP (Q-H4-OWNER-3): the activation waits on
                // its thread as run_activation_body parks one, and the
                // invoking code deoptimizes at the invocation (not run),
                // whose reference run waits for it (invoke_boundary). An
                // invoking direct activation hands the wait to the thread
                // its own deoptimization starts (run_program_direct).
                park_stopped_activation(site.callee, member_index, inst.x, thread,
                    invoking_thread);
                throw KernelDeopt { inst.x, false };
            }
        }
        if (!subprogram_returned_) {
            throw SubprogramHalted { };
        }
        if (callee.generic_mode) {
            // Its results are in the reference registers.
            collect_activation_results(site.callee, member_index, inst.x, operation, results,
                &body);
        } else {
            for (const auto& word : site.packed_out) {
                Word value;
                Word shadow;
                if (read_word(word, callee_registers, value, shadow)) {
                    write_word(word, registers, value, shadow);
                    stop = stop || (two_state_code && (value.b != 0U || shadow.a != 0U));
                } else {
                    caller.registers[word.to] = register_operand(to, callee_registers,
                        site.callee, 0U, word.from);
                    stop = generic_store_result(body, registers, inst, member_index,
                               std::optional<RegisterId> { word.to }, two_state_code)
                        || stop;
                }
            }
            for (const auto& wide : site.wide_out) {
                copy_lean_wide(wide, callee_registers, registers);
                if (two_state_code && !stop) {
                    // Two-state code cannot go on with X or 'U' bits (as a
                    // narrow result's, above).
                    for (std::uint32_t chunk = 0U; chunk < wide.chunks && !stop; ++chunk) {
                        stop = registers[wide.to + chunk].b != 0U
                            || (wide.to_masks && registers[wide.to + wide.chunks + chunk].a != 0U);
                    }
                }
            }
            for (std::size_t index = 0U; index < site.containers_out.size(); ++index) {
                const auto [to_reg, from] = site.containers_out[index];
                if (index < swapped_back.size() && swapped_back[index] != 0U) {
                    std::swap(dynamic_headers_[containers_[native_held_container(caller, to_reg)]
                                                   .dynamic_header],
                        dynamic_headers_[containers_[native_held_container(callee, from)]
                                             .dynamic_header]);
                    continue;
                }
                if (callee.dynamic_container(from)) {
                    auto& value = callee.dynamic_containers[from];
                    store_container_result(caller, to_reg,
                        site.containers_out_moves[index] != 0U
                            ? std::move(value)
                            : Impl::SharedContainerValue { value },
                        no_container);
                } else {
                    store_container_result(caller, to_reg, { },
                        native_held_container(callee, from));
                }
            }
            for (const auto [from, to_reg] : site.strings_out) {
                caller.strings[to_reg].assign(callee.strings[from].view());
            }
            return true;
        }
    } catch (InterpreterError& error) {
        note_invocation_error(error, member_index, inst.x, operation);
        throw;
    }
    stop = store_compiled_results(body, registers, inst, member_index, operation, results,
        two_state_code);
    return true;
}

std::uint32_t Interpreter::Impl::StaticKernel::run_activation(
    const std::uint32_t caller_index, const std::uint32_t caller_thread,
    const std::uint32_t pc, const InvokeSubprogram& operation,
    SubprogramResults& results, const CompiledBody* const caller_body,
    const Word* const caller_registers)
{
    try {
        return run_activation_body(caller_index, caller_thread, pc, operation,
            results, caller_body, caller_registers);
    } catch (InterpreterError& error) {
        note_invocation_error(error, caller_index, pc, operation);
        throw;
    }
}

void Interpreter::Impl::StaticKernel::note_invocation_error(InterpreterError& error,
    const std::uint32_t caller_index, const std::uint32_t pc,
    const InvokeSubprogram& operation)
{
    // Raised in this activation or one it made: the invoking program
    // (none: the caller's process program) and the invocation's
    // position in it, innermost first (gate BF P1, F-K-V178).
    // The calls of the raising program's frame are not known here
    // (none); the process's own are its member's.
    const auto caller_program = caller_index < members_.size()
        ? members_[caller_index].subprogram : no_slot;
    if (error.invocations().empty()) {
        error.set_call_sites({ });
    }
    std::vector<InstructionIndex> caller_sites;
    if (caller_program == no_slot && caller_index < members_.size()) {
        caller_sites = call_sites(members_[caller_index].process)
                           .value_or(std::vector<InstructionIndex> { });
    }
    error.add_invocation(operation.callee,
        { caller_program != no_slot
                ? std::optional<SubprogramId> { caller_program }
                : std::nullopt,
            pc, std::move(caller_sites) });
}

std::uint32_t Interpreter::Impl::StaticKernel::run_activation_body(
    const std::uint32_t caller_index, const std::uint32_t caller_thread,
    const std::uint32_t pc, const InvokeSubprogram& operation,
    SubprogramResults& results, const CompiledBody* const caller_body,
    const Word* const caller_registers)
{
    if (operation.callee >= subprogram_members_.size()
        || subprogram_members_[operation.callee] == no_slot) {
        fail(caller_index, pc, "invoked subprogram program is not in the kernel");
    }
    // Each activation runs inside this function's frame on the host stack,
    // as the reference's invoke_subprogram.
    constexpr std::uint32_t maximum_depth { 2000U };
    if (subprogram_depth_ >= maximum_depth) {
        fail(caller_index, pc, "subprogram calls nest deeper than "
            + std::to_string(maximum_depth) + " activations");
    }
    auto& caller = members_[caller_index];
    auto callee_index = subprogram_members_[operation.callee];
    if (subprogram_drives_[operation.callee] != 0U) {
        // A driving program's member for the invoking process (step 4d).
        const auto found = driving_members_.find(
            (std::uint64_t { operation.callee } << 32U) | caller.process);
        if (found == driving_members_.end() || found->second == no_slot) {
            fail(caller_index, pc,
                "invoked subprogram program has no member for the invoking process");
        }
        callee_index = found->second;
    }
    if (!specialized_callees_.empty()) {
        // An invocation with constant arguments activates the program's
        // member specialized on them (add_program_specializations), by its
        // operation before the caller's own specialization.
        const auto site = pc < caller.origin.size() ? caller.origin[pc] : pc;
        if (const auto found = specialized_callees_.find(
                (std::uint64_t { caller_index } << 32U) | site);
            found != specialized_callees_.end()) {
            callee_index = found->second;
        }
    }
    auto& callee = members_[callee_index];
    const auto copy_failure = [&](const SubprogramCopy& copy) {
        fail(caller_index, pc, copy.kind == SubprogramRegisterKind::string
                ? "subprogram copy names an invalid string register"
            : copy.kind == SubprogramRegisterKind::packed
                ? "subprogram copy names an invalid register"
                : "static kernel subprogram copy of a container register");
    };
    // The actuals, read before anything changes (a recursive invocation's
    // caller is the program's own member), in this depth's vectors
    // (activation_actuals_: the activation's own invocations are one
    // deeper).
    auto& actuals = depth_vectors(activation_actuals_);
    auto& packed = actuals.packed;
    packed.clear();
    // By packed in copy: the compiled word stored directly (caller_body).
    auto& words = actuals.words;
    words.clear();
    // String actuals go into the kept entries (their buffers reused: an
    // activation of a UVVM call copies a message string in each time).
    auto& strings = actuals.strings;
    std::size_t string_count = 0U;
    // Container values are shared, copy-on-write (as the reference's frame
    // copy), or (a register the kernel holds natively) the kernel
    // container whose header holds the actual (container_headers).
    auto& containers = actuals.containers;
    containers.clear();
    auto& container_headers = actuals.container_headers;
    container_headers.clear();
    auto& container_moves = actuals.container_moves;
    container_moves.clear();
    const auto container_copy = [&](const SubprogramCopy& copy) {
        return copy.kind == SubprogramRegisterKind::container
            && copy.caller < caller.container_registers.size()
            && copy.callee < callee.container_registers.size();
    };
    const auto& copies = operation.copies;
    for (std::size_t index { }; index < copies.size(); ++index) {
        const auto& copy = copies[index];
        if (copy.out) {
            continue;
        }
        if (copy.kind == SubprogramRegisterKind::packed
            && copy.caller < caller.registers.size()
            && copy.callee < callee.registers.size()) {
            if (caller_body == nullptr) {
                words.emplace_back();
                packed.push_back(caller.registers[copy.caller]);
            } else {
                words.push_back(callee.compiled
                        ? direct_word(*caller_body, caller_registers, copy.caller,
                              register_kind(caller, copy.caller), *callee.compiled,
                              copy.callee, register_kind(callee, copy.callee))
                        : CompiledWord { });
                if (words.back().direct) {
                    packed.emplace_back();
                } else {
                    packed.push_back(register_operand(*caller_body, caller_registers,
                        caller_index, 0U, copy.caller));
                }
            }
        } else if (copy.kind == SubprogramRegisterKind::string
            && copy.caller < caller.strings.size()
            && copy.callee < callee.strings.size()) {
            if (string_count < strings.size()) {
                strings[string_count].assign(caller.strings[copy.caller].view());
            } else {
                strings.push_back(caller.strings[copy.caller]);
            }
            ++string_count;
        } else if (container_copy(copy) && caller.dynamic_container(copy.caller)) {
            // A container copied in and back moves (subprogram_copy_moves),
            // except out of a register lent by HeldContainerLoan: it stays
            // in the reference's format meanwhile (shared, copied on write),
            // so its result goes back into it (store_container_result) and
            // the loan's commit gives it to the kernel; reference operations
            // after the invocation under the same loan read it there.
            containers.push_back(subprogram_copy_moves(copies, index)
                        && !caller.kernel_dynamic_lent
                    ? std::move(caller.dynamic_containers[copy.caller])
                    : caller.dynamic_containers[copy.caller]);
            container_headers.push_back(no_container);
            container_moves.push_back(0U);
        } else if (const auto held = container_copy(copy)
                ? native_held_container(caller, copy.caller) : no_container;
            held != no_container) {
            containers.emplace_back();
            container_headers.push_back(held);
            // (Not out of a lent register, nor in a recursive invocation,
            // whose state is set aside and restored around it.)
            container_moves.push_back(subprogram_copy_moves(copies, index)
                    && !caller.kernel_dynamic_lent && caller_index != callee_index
                ? 1U : 0U);
        } else {
            copy_failure(copy);
        }
    }
    // A recursive invocation keeps the running activation's state aside.
    std::optional<SubprogramActivationState> saved;
    if (callee.subprogram_active) {
        saved.emplace();
        capture_activation(callee, *saved);
    }
    // The program's member names the invoking process while it runs;
    // whatever ends the activation restores the state before it (restore,
    // or the destructor when it ends by an exception).
    struct Activation {
        StaticKernel& kernel;
        Member& callee;
        std::optional<SubprogramActivationState>& saved;
        ProcessId process;
        bool active;
        bool returned;
        std::uint32_t member;
        std::uint64_t* random { };
        bool restored { };
        void restore()
        {
            if (std::exchange(restored, true)) {
                return;
            }
            kernel.random_states_[member] = random;
            kernel.live_activations_.pop_back();
            --kernel.subprogram_depth_;
            kernel.subprogram_returned_ = returned;
            callee.process = process;
            callee.subprogram_active = active;
            if (saved) {
                kernel.load_activation(callee, *saved);
            }
        }
        ~Activation() { restore(); }
    } activation { *this, callee, saved, callee.process, callee.subprogram_active,
        subprogram_returned_, callee_index,
        random_state_table()[callee_index] };
    live_activations_.push_back(
        { callee_index, nullptr, saved ? &*saved : nullptr });
    ++subprogram_depth_;
    callee.process = caller.process;
    // Its random draws ($urandom, an object's seed) advance the invoking
    // thread's stream (IEEE 1800-2023 18.13, 18.14): the caller's live one
    // (a process's, or a running fork child's), as the program runs in the
    // invoking thread.
    random_states_[callee_index] = random_states_[caller_index];
    callee.subprogram_active = true;
    // Each activation starts on the compiled body: its registers are the
    // copies (a deoptimization in an earlier one moved nothing it keeps),
    // its container registers their types' defaults.
    callee.generic_mode = false;
    // A protected method program's container slots: this invocation's
    // objects (REPLAN R4), a slot of the invoking program passed on through
    // its own binding. Its container operations name them through the
    // generic value path (its registers are reference-format), whichever
    // object each is.
    // (A tuple member's slots are fixed: Member::fixed_containers.)
    if (!callee.fixed_containers) {
        callee.bound_containers.resize(operation.containers.size());
        for (std::size_t slot = 0U; slot < operation.containers.size(); ++slot) {
            callee.bound_containers[slot]
                = container_object_of(caller, operation.containers[slot]);
        }
        if (profile_ && !operation.containers.empty()) {
            ++profile_container_slot_activations_;
        }
    }
    if (profile_ && impl_.subprograms[operation.callee]
        && !impl_.subprograms[operation.callee]->windows.empty()) {
        ++profile_window_activations_;
    }
    // A contextual program's slots: this invocation's actuals (an actual
    // the compiled body cannot take runs the activation generically).
    if (!callee.contextual_representatives.empty()) {
        const bool bound = bind_activation(caller, pc, operation, callee_index);
        const bool compiled = bound && callee.compiled.has_value();
        if (bound && !compiled && profile_) {
            ++profile_counts_["contextual generic program has no compiled body"];
        }
        if (!compiled) {
            callee.generic_mode = true;
        } else {
            install_native_binding(callee);
        }
        if (profile_) {
            ++profile_contextual_activations_;
            profile_contextual_generic_ += compiled ? 0U : 1U;
        }
    }
    reset_program_containers(callee, operation.callee);
    // Its string registers start empty (the reference's fresh frame): a
    // string an earlier activation built is not this one's.
    for (auto& value : callee.strings) {
        value.clear();
    }
    {
        std::size_t next_packed = 0U;
        std::size_t next_string = 0U;
        std::size_t next_container = 0U;
        for (const auto& copy : operation.copies) {
            if (copy.out) {
                continue;
            }
            if (copy.kind == SubprogramRegisterKind::packed) {
                // A direct word goes to the compiled register file below.
                if (!words[next_packed].direct) {
                    callee.registers[copy.callee] = std::move(packed[next_packed]);
                }
                ++next_packed;
            } else if (copy.kind == SubprogramRegisterKind::string) {
                // (The entry keeps the register's buffer for the next.)
                std::swap(callee.strings[copy.callee], strings[next_string++]);
            } else {
                const auto id = static_cast<ContainerRegisterId>(copy.callee);
                const auto source = container_headers[next_container];
                store_container_result(callee, id, std::move(containers[next_container]),
                    source, container_moves[next_container] != 0U);
                ++next_container;
            }
        }
        // (No container value stays shared with the pool.)
        containers.clear();
    }
    if (callee.compiled && !callee.generic_mode) {
        // The actuals in the compiled register file; one it cannot hold
        // exactly (an untracked 'U') runs the activation on the reference
        // registers.
        auto& body = *callee.compiled;
        std::size_t next_packed = 0U;
        for (const auto& copy : operation.copies) {
            if (copy.out || copy.kind != SubprogramRegisterKind::packed) {
                continue;
            }
            const auto reg = copy.callee;
            if (const auto& word = words[next_packed++]; word.direct) {
                store_direct_word(body, body.registers.data(), reg, word);
                continue;
            }
            const auto& value = callee.registers[reg];
            const auto width = body.register_widths[reg];
            if (width > 64U) {
                if (reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
                    set_wide_value(body, body.registers.data(), reg, value);
                } else {
                    body.wide_registers[reg] = value;
                }
                continue;
            }
            const auto word = width != 0U && value.width() == width
                ? exact_uword(value) : std::nullopt;
            const bool tracked = body.shadow_base != 0U
                && reg < body.tracked.size() && body.tracked[reg] != 0U;
            if (!word || ((word->unknown | word->weak) != 0U && !tracked)) {
                callee.generic_mode = true;
                break;
            }
            body.registers[reg] = word->value;
            if (tracked) {
                body.registers[body.shadow_base + reg] = { word->unknown,
                    body.weak != 0U ? word->weak : 0U };
            }
        }
    }
    if (callee.generic_mode) {
        // The activation runs on the reference registers: the direct words
        // as values too.
        std::size_t next_packed = 0U;
        for (const auto& copy : operation.copies) {
            if (copy.out || copy.kind != SubprogramRegisterKind::packed) {
                continue;
            }
            if (const auto& word = words[next_packed++]; word.direct) {
                const auto& body = *callee.compiled;
                callee.registers[copy.callee] = uword_value(word.value,
                    word.shadow.a, body.register_widths[copy.callee],
                    register_kind(callee, copy.callee), word.shadow.b);
            }
        }
    }
    subprogram_returned_ = false;
    // The invoking thread: the one passed, or (a compiled invocation) the
    // thread running the caller's step.
    const auto invoking_thread = caller_thread != no_slot ? caller_thread
        : running_thread_ != no_slot && threads_[running_thread_].member == caller_index
        ? running_thread_ : no_slot;
    // A program that ends only at its return runs in this frame (REPLAN R7
    // S5b); another on a thread of its own.
    auto thread = no_slot;
    if (callee.compiled && direct_activation(callee_index)) {
        thread = run_program_direct(callee_index);
    } else {
        thread = spawn_thread(callee_index, 0U, no_slot, no_slot);
        // The activation is part of the invoking thread's step: no thread
        // events of its own for the debugger.
        threads_[thread].entered = true;
        run_thread(thread);
    }
    // The invoking thread's last statement is the program's last (the
    // reference runs it in the invoking process's state).
    if (thread != no_slot && invoking_thread != no_slot
        && threads_[thread].last_point != no_slot) {
        threads_[invoking_thread].last_point = threads_[thread].last_point;
        threads_[invoking_thread].last_point_member
            = threads_[thread].last_point_member != no_slot
            ? threads_[thread].last_point_member : callee_index;
    }
    if (thread != no_slot && threads_[thread].alive
        && threads_[thread].member == callee_index) {
        // The program suspended the invoking process (a wait, STOP: IEEE
        // 1076-2008 10.2, 16.5): its activation is parked on its thread
        // until the thread resumes (resume_parked_activation), and the
        // invoking thread waits at the invocation (invoke_boundary).
        if (caller_thread == no_slot) {
            if (!stop_parked(thread)) {
                fail(caller_index, pc, "an invoked subprogram program suspended");
            }
            // A direct activation invoked it (a program that only a STOP
            // suspends runs directly, Q-H4-OWNER-3): parked as invoke_lean
            // parks one, the invoking code deoptimizes at the invocation.
            park_stopped_activation(callee_index, caller_index, pc, thread,
                invoking_thread);
            activation.restore();
            throw KernelDeopt { pc, false };
        }
        std::uint32_t id = 0U;
        if (!free_parked_activations_.empty()) {
            id = free_parked_activations_.back();
            free_parked_activations_.pop_back();
            parked_activations_[id] = std::make_unique<ParkedActivation>();
        } else {
            id = static_cast<std::uint32_t>(parked_activations_.size());
            parked_activations_.push_back(std::make_unique<ParkedActivation>());
        }
        auto& record = *parked_activations_[id];
        if (profile_) {
            ++profile_counts_["activations parked"];
        }
        capture_activation(callee, record.state);
        record.process = callee.process;
        record.callee_member = callee_index;
        record.caller_member = caller_index;
        record.caller_pc = pc;
        record.caller_thread = caller_thread;
        threads_[thread].parked_activation = id;
        threads_[caller_thread].awaited_activation = id;
        activation.restore();
        return id;
    }
    if (!subprogram_returned_) {
        // A halt ended it (after a failed run-time check, IEEE 1076-2008
        // 14.7.5.1): nothing comes back, and the invoking thread ends.
        throw SubprogramHalted { };
    }
    collect_activation_results(callee_index, caller_index, pc, operation, results,
        caller_body);
    activation.restore();
    return no_slot;
}

bool Interpreter::Impl::StaticKernel::out_copy_moves(const Member& callee,
    const InvokeSubprogram& operation, const std::size_t index) const
{
    // A returned activation's container register is dead (REPLAN C3e): its
    // value moves to the caller instead of staying shared with it (the
    // caller's next element write would copy it whole) when no later out
    // copy reads it and the next activation sets it again
    // (reset_program_containers: a default or an in copy).
    const auto& copy = operation.copies[index];
    for (auto later = index + 1U; later < operation.copies.size(); ++later) {
        const auto& other = operation.copies[later];
        if (other.out && other.kind == SubprogramRegisterKind::container
            && other.callee == copy.callee) {
            return false;
        }
    }
    const auto program = operation.callee;
    if (program >= subprogram_container_defaults_.size()) {
        return false;
    }
    const auto& defaults = subprogram_container_defaults_[program];
    const auto id = static_cast<std::size_t>(copy.callee);
    if (defaults.empty() || id >= defaults.size()) {
        return false;
    }
    if (!callee.holds_kernel_dynamic) {
        return true;
    }
    if (program < subprogram_copied_in_.size() && id < subprogram_copied_in_[program].size()
        && subprogram_copied_in_[program][id] != 0U) {
        return true;
    }
    if (!defaults[id]) {
        return false;
    }
    const auto reg = static_cast<ContainerRegisterId>(id);
    if (callee.generic_container(reg) || id >= callee.container_registers.size()
        || callee.container_registers[id] == no_container) {
        return true;
    }
    const auto& container = containers_[callee.container_registers[id]];
    if (container.object < container_of_object_.size()
        && container_of_object_[container.object] == callee.container_registers[id]) {
        return false;
    }
    return container.storage != StaticKernelContainerStorage::dynamic;
}

void Interpreter::Impl::StaticKernel::reset_program_containers(Member& callee,
    const SubprogramId program)
{
    if (program < subprogram_container_defaults_.size()
        && !subprogram_container_defaults_[program].empty()) {
        const auto& defaults = subprogram_container_defaults_[program];
        if (!callee.holds_kernel_dynamic) {
            callee.dynamic_containers = defaults;
            // A register aliasing its object (apply_program_arena_aliases)
            // holds no value of its own.
            for (std::size_t id = 0U; id < callee.object_aliases.size()
                 && id < callee.dynamic_containers.size(); ++id) {
                if (callee.object_aliases[id] != 0U) {
                    callee.dynamic_containers[id].reset();
                }
            }
        } else {
            // A register the kernel holds takes its default in place
            // (plan_reference_containers); the others are reference values.
            if (callee.dynamic_containers.size() < defaults.size()) {
                callee.dynamic_containers.resize(defaults.size());
            }
            const auto& copied_in = subprogram_copied_in_[program];
            for (std::size_t id = 0U; id < defaults.size(); ++id) {
                const auto reg = static_cast<ContainerRegisterId>(id);
                // (An in copy below gives it its value whole.)
                if (id < copied_in.size() && copied_in[id] != 0U) {
                    continue;
                }
                // (A register that only binds a design object has no
                // default: its binding gives it its value.)
                if (!defaults[id]) {
                    continue;
                }
                if (callee.generic_container(reg)
                    || id >= callee.container_registers.size()
                    || callee.container_registers[id] == no_container) {
                    callee.dynamic_containers[id] = defaults[id];
                    continue;
                }
                const auto held = callee.container_registers[id];
                const auto& container = containers_[held];
                // A register aliasing a design object's storage (an object
                // it binds, dynamic_object_aliases) takes its value from that
                // binding: the object keeps its own.
                if (container.object < container_of_object_.size()
                    && container_of_object_[container.object] == held) {
                    continue;
                }
                if (container.storage != StaticKernelContainerStorage::dynamic) {
                    callee.dynamic_containers[id] = defaults[id];
                    continue;
                }
                auto& header = dynamic_headers_[container.dynamic_header];
                if ((header.flags & dynamic_shaped_flag) != 0U) {
                    static_kernel_detail::copy_shaped(header,
                        default_header(held, *defaults[id]));
                    continue;
                }
                // (Other layouts hold part of their type in the header:
                // an aggregate's leaf count, a sparse array's planes.)
                if (static_kernel_detail::element_layout(header)) {
                    static_kernel_detail::copy_elements(header,
                        default_header(held, *defaults[id]));
                    continue;
                }
                static_kernel_detail::assign_dynamic_value(header, *defaults[id]);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::collect_activation_results(
    const std::uint32_t callee_index, const std::uint32_t caller_index,
    const std::uint32_t pc, const InvokeSubprogram& operation,
    SubprogramResults& results, const CompiledBody* const caller_body)
{
    auto& callee = members_[callee_index];
    auto& caller = members_[caller_index];
    auto& packed = results.packed;
    auto& strings = results.strings;
    auto& containers = results.containers;
    packed.clear();
    results.words.clear();
    // (Kept entries, their buffers reused, as the actuals'.)
    std::size_t string_count = 0U;
    containers.clear();
    results.container_headers.clear();
    results.container_moves.clear();
    const auto copy_failure = [&](const SubprogramCopy& copy) {
        fail(caller_index, pc, copy.kind == SubprogramRegisterKind::string
                ? "subprogram copy names an invalid string register"
            : copy.kind == SubprogramRegisterKind::packed
                ? "subprogram copy names an invalid register"
                : "static kernel subprogram copy of a container register");
    };
    const auto container_copy = [&](const SubprogramCopy& copy) {
        return copy.kind == SubprogramRegisterKind::container
            && copy.caller < caller.container_registers.size()
            && copy.callee < callee.container_registers.size();
    };
    const bool compiled = callee.compiled && !callee.generic_mode;
    for (const auto& copy : operation.copies) {
        if (!copy.out) {
            continue;
        }
        if (copy.kind == SubprogramRegisterKind::packed
            && copy.caller < caller.registers.size()
            && copy.callee < callee.registers.size()) {
            results.words.push_back(compiled && caller_body != nullptr
                    ? direct_word(*callee.compiled, callee.compiled->registers.data(),
                          copy.callee, register_kind(callee, copy.callee),
                          *caller_body, copy.caller, register_kind(caller, copy.caller))
                    : CompiledWord { });
            if (results.words.back().direct) {
                packed.emplace_back();
                continue;
            }
            packed.push_back(compiled
                    ? register_operand(*callee.compiled,
                          callee.compiled->registers.data(), callee_index, 0U,
                          copy.callee)
                    : callee.registers[copy.callee]);
        } else if (copy.kind == SubprogramRegisterKind::string
            && copy.caller < caller.strings.size()
            && copy.callee < callee.strings.size()) {
            if (string_count < strings.size()) {
                strings[string_count].assign(callee.strings[copy.callee].view());
            } else {
                strings.push_back(callee.strings[copy.callee]);
            }
            ++string_count;
        } else if (container_copy(copy) && callee.dynamic_container(copy.callee)) {
            // (A dead register's value moves: out_copy_moves.)
            auto& value = callee.dynamic_containers[copy.callee];
            if (out_copy_moves(callee, operation,
                    static_cast<std::size_t>(&copy - operation.copies.data()))) {
                containers.push_back(std::move(value));
            } else {
                containers.push_back(value);
            }
            results.container_headers.push_back(no_container);
            results.container_moves.push_back(0U);
        } else if (const auto held = container_copy(copy)
                ? native_held_container(callee, copy.callee) : no_container;
            held != no_container) {
            containers.emplace_back();
            results.container_headers.push_back(held);
            results.container_moves.push_back(callee_index != caller_index
                    && out_copy_moves(callee, operation,
                        static_cast<std::size_t>(&copy - operation.copies.data()))
                ? 1U : 0U);
        } else {
            copy_failure(copy);
        }
    }
}

void Interpreter::Impl::StaticKernel::store_activation_results(
    const std::uint32_t caller_index, const InvokeSubprogram& operation,
    SubprogramResults& results)
{
    // Stored after the activation's state is restored (a recursive
    // caller's registers are the restored ones).
    auto& caller = members_[caller_index];
    std::size_t next_packed = 0U;
    std::size_t next_string = 0U;
    std::size_t next_container = 0U;
    for (const auto& copy : operation.copies) {
        if (!copy.out) {
            continue;
        }
        if (copy.kind == SubprogramRegisterKind::packed) {
            caller.registers[copy.caller] = std::move(results.packed[next_packed++]);
        } else if (copy.kind == SubprogramRegisterKind::string) {
            std::swap(caller.strings[copy.caller], results.strings[next_string++]);
        } else {
            store_container_result(caller, static_cast<ContainerRegisterId>(copy.caller),
                std::move(results.containers[next_container]),
                results.container_headers[next_container],
                next_container < results.container_moves.size()
                    && results.container_moves[next_container] != 0U);
            ++next_container;
        }
    }
}

void Interpreter::Impl::StaticKernel::verify_container_copy(const Member& member,
    const ContainerRegisterId id, const std::uint32_t target,
    const ContainerValue& expected)
{
    // Shape and elements: the value may carry the actual's type, the
    // register its formal's (store_container_result).
    const auto held = static_kernel_detail::dynamic_value(
        dynamic_headers_[containers_[target].dynamic_header], containers_[target].type);
    ++verified_container_copies_;
    if (held.shape == expected.shape && held.elements == expected.elements
        && held.string_elements == expected.string_elements && held.keys == expected.keys) {
        return;
    }
    std::string difference = std::to_string(held.elements.size()) + " elements held, "
        + std::to_string(expected.elements.size()) + " expected";
    for (std::size_t element = 0U;
         element < held.elements.size() && element < expected.elements.size(); ++element) {
        if (!(held.elements[element] == expected.elements[element])) {
            difference += "; element " + std::to_string(element) + " held "
                + held.elements[element].to_msb_string() + " expected "
                + expected.elements[element].to_msb_string();
            break;
        }
    }
    throw std::runtime_error("FSIM_KERNEL_VERIFY: the kernel's copy into container register "
        + std::to_string(id) + " of member " + std::to_string(&member - members_.data())
        + " differs from the reference's (" + difference + ")");
}

const StaticKernelDynamicContainer& Interpreter::Impl::StaticKernel::default_header(
    const std::uint32_t container, const ContainerValue& value)
{
    // (A program register's default never changes: built once, from a
    // copy of the container's header without its storage; a shaped or
    // element-layout header, whose size is content.)
    if (container_default_header_.size() <= container) {
        container_default_header_.resize(containers_.size() > container
                ? containers_.size() : container + 1U, no_container);
    }
    auto& index = container_default_header_[container];
    if (index == no_container) {
        auto header = dynamic_headers_[containers_[container].dynamic_header];
        header.data = nullptr;
        header.keys = nullptr;
        header.capacity = 0U;
        header.size = 0U;
        header.head = 0U;
        index = default_headers_.add(header);
        static_kernel_detail::assign_dynamic_value(default_headers_[index], value);
    }
    return default_headers_[index];
}

std::uint32_t Interpreter::Impl::StaticKernel::native_held_container(
    const Member& member, const ContainerRegisterId id) const
{
    if (!member.holds_kernel_dynamic || member.dynamic_container(id)
        || member.generic_container(id) || id >= member.container_registers.size()) {
        return no_container;
    }
    const auto held = member.container_registers[id];
    return held != no_container
            && containers_[held].storage == StaticKernelContainerStorage::dynamic
        ? held : no_container;
}

void Interpreter::Impl::StaticKernel::store_container_result(Member& member,
    const ContainerRegisterId id, Impl::SharedContainerValue&& value,
    const std::uint32_t header, const bool moves)
{
    // A register the kernel holds natively takes the value in its header;
    // the others a value (one of the source header's type: the reference's
    // copy keeps the actual's). (A lent register keeps its value through
    // the invocation, run_activation_body, so it takes the value here.)
    const auto target = native_held_container(member, id);
    if (header != no_container) {
        const auto& source = dynamic_headers_[containers_[header].dynamic_header];
        // (Registers of one type: subprogram_shared_containers_.)
        if (target != no_container
            && (source.flags & dynamic_shaped_flag) != 0U) {
            // FSIM_KERNEL_VERIFY: the copy holds what the reference's copy
            // of the source's value would (the replay takes the stored
            // results as recorded, so the copy itself is checked here).
            std::optional<ContainerValue> expected;
            if (verify_) {
                expected = static_kernel_detail::dynamic_value(source, containers_[header].type);
            }
            static_kernel_detail::copy_shaped(
                dynamic_headers_[containers_[target].dynamic_header], source);
            profile_container_stores_[0] += profile_ ? 1U : 0U;
            if (expected) {
                verify_container_copy(member, id, target, *expected);
            }
            return;
        }
        // A value that moves (an in copy that comes back out, a dead
        // register's out copy) trades headers with its target: the source's
        // contents are not read again before the next copy sets them, and
        // neither is a design object's (KF-1216-23: a caller's heap copied
        // whole in and out of every call). FSIM_KERNEL_VERIFY copies.
        if (moves && !verify_ && target != no_container && target != header
            && containers_[target].storage == StaticKernelContainerStorage::dynamic
            && containers_[header].storage == StaticKernelContainerStorage::dynamic
            && containers_[target].object == no_container_object
            && containers_[header].object == no_container_object
            && containers_[target].type == containers_[header].type) {
            std::swap(dynamic_headers_[containers_[target].dynamic_header],
                dynamic_headers_[containers_[header].dynamic_header]);
            profile_container_stores_[1] += profile_ ? 1U : 0U;
            return;
        }
        value = std::make_shared<ContainerValue>(
            static_kernel_detail::dynamic_value(source, containers_[header].type));
        profile_container_stores_[1] += profile_ ? 1U : 0U;
    }
    if (target != no_container) {
        static_kernel_detail::assign_dynamic_value(
            dynamic_headers_[containers_[target].dynamic_header], *value);
        profile_container_stores_[2] += profile_ ? 1U : 0U;
        if (verify_) {
            verify_container_copy(member, id, target, *value);
        }
        return;
    }
    profile_container_stores_[3] += profile_ && header == no_container ? 1U : 0U;
    if (member.dynamic_containers.size() <= id) {
        member.dynamic_containers.resize(id + 1U);
    }
    // A lent register that aliases a design object (HeldContainerLoan): the
    // object takes the value now as well, and the loan's commit has nothing
    // of it to put back.
    if (member.kernel_dynamic_lent && id < member.container_registers.size()) {
        const auto held = member.container_registers[id];
        if (held < containers_.size()
            && containers_[held].storage == StaticKernelContainerStorage::dynamic
            && containers_[held].object != no_container_object) {
            static_kernel_detail::assign_dynamic_value(
                dynamic_headers_[containers_[held].dynamic_header], *value);
            note_loan_synced(static_cast<std::uint32_t>(&member - members_.data()), id);
        }
    }
    member.dynamic_containers[id] = std::move(value);
}

void Interpreter::Impl::StaticKernel::resume_parked_activation(
    const std::uint32_t thread)
{
    const auto id = threads_[thread].parked_activation;
    auto& record = *parked_activations_[id];
    auto& callee = members_[record.callee_member];
    // The member's present state (an activation running on the host stack
    // that this thread's run interrupts) is set aside meanwhile.
    std::optional<SubprogramActivationState> outer;
    if (callee.subprogram_active) {
        outer.emplace();
        if (record.lent) {
            // (Its kernel-held containers too: the resumed one's go into
            // the headers.)
            capture_lent_activation(callee, *outer);
        } else {
            capture_activation(callee, *outer);
        }
    }
    const auto outer_process = callee.process;
    const bool outer_active = callee.subprogram_active;
    const bool outer_returned = subprogram_returned_;
    // Its random draws advance the stream of the thread waiting at the
    // outermost invocation (IEEE 1800-2023 18.14): its process's, or a fork
    // child's, kept here while the activation runs (threads_ may grow).
    auto* const outer_random = random_state_table()[record.callee_member];
    auto waiting = record.caller_thread;
    while (waiting != no_slot && threads_[waiting].parked_activation != no_slot) {
        waiting = parked_activations_[threads_[waiting].parked_activation]->caller_thread;
    }
    const bool waiting_child = waiting != no_slot && threads_[waiting].parent != no_slot;
    const auto waiting_generation = waiting != no_slot ? threads_[waiting].generation : 0U;
    std::uint64_t child_stream = waiting_child ? threads_[waiting].random_state : 0U;
    random_states_[record.callee_member] = waiting_child ? &child_stream
        : waiting != no_slot
        ? &impl_.processes.random_state(members_[threads_[waiting].member].process)
        : outer_random;
    load_activation(callee, record.state);
    if (record.lent) {
        // The parked activation's container values back into the headers
        // its code reads (park_stopped_activation).
        commit_dynamic_containers(record.callee_member);
    }
    callee.process = record.process;
    callee.subprogram_active = true;
    ++subprogram_depth_;
    subprogram_returned_ = false;
    threads_[thread].parked_activation = no_slot;
    // The resumed thread's activations (debug frames): its parked ancestors
    // (each invoking thread waits in its own parked activation), outermost
    // first, then this one; the interrupted thread's come back after.
    auto interrupted = std::move(live_activations_);
    live_activations_.clear();
    for (auto caller = record.caller_thread; caller != no_slot
         && threads_[caller].parked_activation != no_slot;) {
        auto& ancestor = *parked_activations_[threads_[caller].parked_activation];
        live_activations_.insert(live_activations_.begin(),
            { ancestor.callee_member, &ancestor.state, nullptr });
        caller = ancestor.caller_thread;
    }
    live_activations_.push_back(
        { record.callee_member, nullptr, outer ? &*outer : nullptr });
    const auto restore = [&] {
        random_states_[record.callee_member] = outer_random;
        if (waiting_child && threads_[waiting].generation == waiting_generation) {
            threads_[waiting].random_state = child_stream;
        }
        live_activations_ = std::move(interrupted);
        if (outer) {
            load_activation(callee, *outer);
            if (record.lent) {
                commit_dynamic_containers(record.callee_member);
            }
        }
        callee.process = outer_process;
        callee.subprogram_active = outer_active;
        --subprogram_depth_;
        subprogram_returned_ = outer_returned;
    };
    try {
        run_thread_body(thread);
    } catch (...) {
        restore();
        throw;
    }
    const bool returned = subprogram_returned_;
    if (threads_[thread].alive && threads_[thread].member == record.callee_member) {
        // Suspended again.
        if (record.lent) {
            capture_lent_activation(callee, record.state);
        } else {
            capture_activation(callee, record.state);
        }
        threads_[thread].parked_activation = id;
        restore();
        return;
    }
    if (returned) {
        const auto& invoke = operation_get<InvokeSubprogram>(
            members_[record.caller_member].operations()[record.caller_pc]);
        collect_activation_results(record.callee_member, record.caller_member,
            record.caller_pc, invoke, record.results);
    }
    record.returned = returned;
    record.ended = !returned;
    restore();
    if (record.caller_thread != no_slot && threads_[thread].last_point != no_slot) {
        threads_[record.caller_thread].last_point = threads_[thread].last_point;
        threads_[record.caller_thread].last_point_member
            = threads_[thread].last_point_member != no_slot
            ? threads_[thread].last_point_member : record.callee_member;
    }
    // The invoking process goes on at once (as after a return on the host
    // stack): its thread takes the results at the invocation, or ends
    // there when a halt ended the activation.
    run_thread(record.caller_thread);
}

Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::invoke_boundary(const std::uint32_t index,
    const std::uint32_t pc, const InvokeSubprogram& operation)
{
    const auto member_index = threads_[index].member;
    // The containers the invocation passes (its container actuals, in and
    // out) are lent in the reference's format meanwhile; the activation
    // reads and writes no other container of the caller.
    std::vector<ContainerRegisterId> actual_containers;
    for (const auto& copy : operation.copies) {
        if (copy.kind == SubprogramRegisterKind::container) {
            actual_containers.push_back(static_cast<ContainerRegisterId>(copy.caller));
        }
    }
    const HeldContainerLoan held_containers { *this, member_index, actual_containers };
    SubprogramResults results;
    if (const auto id = threads_[index].awaited_activation; id != no_slot) {
        auto& record = *parked_activations_[id];
        if (!record.returned && !record.ended) {
            return Boundary::wait_invocation;
        }
        threads_[index].awaited_activation = no_slot;
        const bool ended = record.ended;
        results = std::move(record.results);
        parked_activations_[id].reset();
        free_parked_activations_.push_back(id);
        if (ended) {
            throw SubprogramHalted { };
        }
    } else {
        auto& member = members_[member_index];
        // The actuals, exactly, from the compiled register file.
        if (member.compiled && !member.generic_mode) {
            for (const auto& copy : operation.copies) {
                if (copy.out || copy.kind != SubprogramRegisterKind::packed) {
                    continue;
                }
                auto value = exact_register(*member.compiled, member_index, copy.caller);
                if (!value) {
                    fail(member_index, pc, "static kernel invocation actual is not exact");
                }
                member.registers[copy.caller] = std::move(*value);
            }
        }
        if (profile_) {
            ++profile_counts_["boundary invocations"];
        }
        if (run_activation(member_index, index, pc, operation, results) != no_slot) {
            return Boundary::wait_invocation;
        }
    }
    store_activation_results(member_index, operation, results);
    auto& member = members_[member_index];
    if (member.compiled && !member.generic_mode) {
        // The results into the compiled register file, with their 'U' and
        // weak masks (the out registers are tracking sources).
        auto& body = *member.compiled;
        for (const auto& copy : operation.copies) {
            if (!copy.out || copy.kind != SubprogramRegisterKind::packed) {
                continue;
            }
            const auto reg = copy.caller;
            const auto& value = member.registers[reg];
            const auto width = body.register_widths[reg];
            if (width > 64U) {
                if (reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
                    set_wide_value(body, body.registers.data(), reg, value);
                } else {
                    body.wide_registers[reg] = value;
                }
                continue;
            }
            const auto word = value.width() == width ? exact_uword(value) : std::nullopt;
            const bool tracked = body.shadow_base != 0U && reg < body.tracked.size()
                && body.tracked[reg] != 0U;
            if (!word || ((word->unknown | word->weak) != 0U && !tracked)
                || (word->weak != 0U && body.weak == 0U)) {
                fail(member_index, pc, "static kernel invocation result does not fit its register");
            }
            body.registers[reg] = word->value;
            if (tracked) {
                body.registers[body.shadow_base + reg] = { word->unknown,
                    body.weak != 0U ? word->weak : 0U };
            }
        }
        member.registers_known = false;
    }
    return Boundary::advance;
}

Interpreter::Impl::NonblockingSink
Interpreter::Impl::StaticKernel::host_object_sink(const std::uint32_t member)
{
    if (members_[member].vhdl) {
        // A VHDL member's update phase is the host's (write_object).
        return { };
    }
    // A nonblocking write of a host-kept array (IEEE 1800-2023 10.4.2) is
    // the NBA region's update in execution order with the member's others
    // (4.6 b)): the kernel's queue holds it with them.
    return [this, member](Scheduler::Task task) {
        queue_host_task(member, members_[member].process, std::move(task), true);
    };
}

void Interpreter::Impl::StaticKernel::host_object_written()
{
    if (initialized_) {
        (void)scan_inputs(false);
    }
}

void Interpreter::Impl::StaticKernel::complete_program_member(
    const std::uint32_t member)
{
    // A program ends when the last of its processes ends (the fork children
    // they leave running do not keep it), as the reference's
    // complete_program_process.
    members_[member].program_ended = true;
    const auto owner = *members_[member].program_owner;
    if (std::ranges::none_of(program_members_.at(owner),
            [&](const std::uint32_t other) {
                return !members_[other].program_ended;
            })) {
        exit_program(owner);
    }
}

void Interpreter::Impl::StaticKernel::exit_program(const std::uint32_t owner)
{
    // The reference's exit_program: each live process of the program ends as
    // killed, with its fork descendants; the last program to end stops the
    // simulation (IEEE 1800-2023 24.7).
    if (impl_.exited_programs.contains(owner)) {
        return;
    }
    auto owned = program_members_.at(owner);
    std::ranges::sort(owned, std::less { },
        [&](const std::uint32_t member) { return members_[member].process; });
    for (const auto member : owned) {
        if (members_[member].program_ended) {
            continue;
        }
        members_[member].program_ended = true;
        // A member that has not started yet never does.
        std::erase(late_members_, member);
        for (std::uint32_t thread = 0U; thread < threads_.size(); ++thread) {
            if (threads_[thread].alive && threads_[thread].member == member
                && threads_[thread].parent == no_slot) {
                cancel_thread_descendants(thread);
                kill_thread(thread);
            }
        }
    }
    impl_.exited_programs.insert(owner);
    if (!impl_.program_owners.empty()
        && impl_.exited_programs.size() == impl_.program_owners.size()) {
        impl_.stopped_by_design = true;
        if (warp_time_) {
            schedule_stop_at(*warp_time_);
        } else {
            impl_.scheduler.request_stop();
        }
        stopped_ = true;
    }
}

void Interpreter::Impl::StaticKernel::fork_child_done(const std::uint32_t parent,
    const std::uint32_t group)
{
    if (parent != no_slot && threads_[parent].alive
        && threads_[parent].waiting_children
        && only_detached_children(parent)) {
        // wait fork (IEEE 1800-2023 9.6.1) ends with the last child.
        threads_[parent].waiting_children = false;
        ready_thread(parent);
    }
    if (parent == no_slot || group == no_slot) {
        return;
    }
    auto& state = fork_groups_[group];
    if (state.remaining != 0U) {
        --state.remaining;
    }
    const bool resume = state.join == ForkJoinKind::any
        ? !state.resumed
        : state.join == ForkJoinKind::all && state.remaining == 0U;
    if (resume && !state.resumed) {
        state.resumed = true;
        // Like the reference, the parent resumes in the current Active step.
        ready_thread(parent);
    }
    if (state.remaining == 0U) {
        free_fork_groups_.push_back(group);
    }
}

void Interpreter::Impl::StaticKernel::behavioral_output(
    const std::uint32_t member, const std::string_view text, const bool newline)
{
    if (auto* const lane = worker_lane_; lane != nullptr) {
        // A worker's output waits for the leader's replay, which emits it at
        // the member's place in the serial order.
        if (impl_.output_hook) {
            LaneOutput output;
            output.member = member;
            output.newline = newline;
            output.text = text;
            lane->outputs.push_back(std::move(output));
        }
        return;
    }
    if (impl_.output_hook) {
        // A fork child's output names the child, as the reference's does
        // (child_design_process, child_dynamic_root).
        impl_.output_hook(running_process(member), text, newline,
            kernel_now(), kernel_delta());
    }
}

std::string Interpreter::Impl::StaticKernel::format_display_text(
    const FormatDisplay& op, const PackedLogic4& value) const
{
    // %t follows $timeformat; an integral argument is in its module's time
    // unit (IEEE 1800-2017 21.2.1.3).
    std::optional<SimulationTick> tick;
    if (op.format == OutputFormat::time) {
        if (op.scalar_kind == SystemVerilogScalarKind::None
            || (op.scalar_kind != SystemVerilogScalarKind::Chandle
                && op.time_unit_femtoseconds != 0U)) {
            tick = integral_time_ticks(value, op.signed_decimal,
                op.time_unit_femtoseconds, impl_.time_format, op.scalar_kind);
        } else if (const auto decoded
            = decode_systemverilog_scalar_payload(value, op.scalar_kind)) {
            tick = decoded.value.as_time();
        }
    }
    return tick
        ? make_time_output(op.prefix, op.suffix, *tick, impl_.time_format,
              op.minimum_width == 0 && !op.suppress_leading_zero,
              op.minimum_width, op.left_justify, op.zero_pad)
        : op.format == OutputFormat::time && has_unknown_bits(value)
        ? make_unknown_time_output(op.prefix, op.suffix, value, impl_.time_format,
              op.minimum_width == 0 && !op.suppress_leading_zero,
              op.minimum_width, op.left_justify, op.zero_pad)
        : make_formatted_output(op.prefix, op.suffix,
              op.format == OutputFormat::time
                      && op.scalar_kind == SystemVerilogScalarKind::None
                  ? OutputFormat::decimal
                  : op.format,
              value, op.signed_decimal, op.suppress_leading_zero,
              op.minimum_width, op.left_justify, op.zero_pad, op.scalar_kind,
              op.precision);
}

std::string Interpreter::Impl::StaticKernel::time_display_text(
    const TimeDisplay& op) const
{
    return make_time_output(op.prefix, op.suffix, kernel_now(),
        impl_.time_format, op.use_timeformat_width, op.minimum_width,
        op.left_justify, op.zero_pad);
}

void Interpreter::Impl::StaticKernel::emit_lane_output(const LaneOutput& output)
{
    const auto& member = members_[output.member];
    switch (output.kind) {
    case LaneOutput::Kind::text:
        behavioral_output(output.member, output.text, output.newline);
        break;
    case LaneOutput::Kind::format:
        // Formatted here: a $timeformat earlier in the replay applies.
        behavioral_output(output.member,
            format_display_text(
                operation_get<FormatDisplay>(member.operations()[output.pc]),
                output.value),
            output.newline);
        break;
    case LaneOutput::Kind::time:
        behavioral_output(output.member,
            time_display_text(
                operation_get<TimeDisplay>(member.operations()[output.pc])),
            output.newline);
        break;
    case LaneOutput::Kind::report:
        // E2 K2: emit_report; a lane holds no failure
        // (static_kernel_sequential_operation_supported).
        emit_report(output.member, output.pc,
            operation_get<Report>(member.operations()[output.pc]),
            member.original_instruction(output.pc));
        break;
    case LaneOutput::Kind::net_delay:
        net_delay_write(output.member, output.pc,
            operation_get<WriteNetDelay>(member.operations()[output.pc]),
            output.value);
        break;
    case LaneOutput::Kind::host_request:
        impl_.run_host_request(running_process(output.member),
            operation_get<HostRequest>(member.operations()[output.pc]), { },
            kernel_now(), kernel_delta());
        break;
    }
}

void Interpreter::Impl::StaticKernel::commit_file_target(
    const std::uint32_t member_index, const std::uint32_t pc, const SignalId signal,
    PackedLogic4 value)
{
    if (!owned(signal)) {
        write_host(member_index, signal, std::move(value), std::nullopt, true,
            SignalUpdateDomain::systemverilog_active);
        return;
    }
    if (members_[member_index].vhdl) {
        const auto slot = slot_of_signal_[signal];
        if (slot == no_slot) {
            fail(member_index, pc,
                "static kernel VHDL write targets an aggregate proxy");
        }
        write_slot_immediate(slot, std::move(value), std::nullopt, member_index, pc);
        return;
    }
    write_signal_owned(signal, std::move(value), std::nullopt, member_index, pc);
}

bool Interpreter::Impl::StaticKernel::behavioral_step(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    ++interpreted_operations_;
    if (member_index < member_interpreted_steps_.size()) {
        ++member_interpreted_steps_[member_index];
    }
    if (profile_) {
        profile_pc_step(member_index, pc);
    }
    ++interpreted_by_cause_[static_cast<std::size_t>(interpreting_)];
    const bool handled = visit_operation([&](const auto& op) {
        return behavioral_operation(member_index, pc, op);
    }, members_[member_index].operations()[pc]);
    if (handled && reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, pc);
    }
    return handled;
}

bool Interpreter::Impl::StaticKernel::reference_container_step(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    return visit_operation([&](const auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (static_kernel_reference_container_operation<T>
            || std::is_same_v<T, CopyContainerRegister>) {
            return behavioral_operation(member_index, pc, op);
        } else {
            return false;
        }
    }, members_[member_index].operations()[pc]);
}

template <typename Op>
bool Interpreter::Impl::StaticKernel::behavioral_operation_at(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    // Compiled code hands this operation to the reference library
    // (delegation census, InterpretationCounts::delegated_*): counted when
    // the handler takes it (else the caller's kernel step runs it, counted
    // as stepped).
    const bool handled = behavioral_operation(member_index, pc,
        operation_get<Op>(members_[member_index].operations()[pc]));
    if (handled) {
        note_delegated_operation<Op>();
    }
    if (handled && reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, pc);
    }
    return handled;
}

const std::array<Interpreter::Impl::StaticKernel::BehavioralOperationStep,
    operation_kind_count>&
Interpreter::Impl::StaticKernel::behavioral_operation_steps()
{
    static constexpr auto steps = []<std::size_t... K>(
                                      std::index_sequence<K...>) {
        return std::array<BehavioralOperationStep, operation_kind_count> {
            &StaticKernel::behavioral_operation_at<OperationKindAt<K>>...
        };
    }(std::make_index_sequence<operation_kind_count>());
    return steps;
}

void Interpreter::Impl::StaticKernel::delayed_host_write(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    // Delayed, gate-delay and inertial updates of a host signal (IEEE
    // 1800-2023 10.3.3, 28.16; static_kernel_host_signal): the host
    // schedules and matures them for the member's driver, as for the
    // reference process. The reference evaluator and the generic bridge of
    // generated code both make them here.
    auto& member = members_[member_index];
    const auto packed_register = [&](const RegisterId id) -> PackedLogic4& {
        if (id >= member.registers.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        return member.registers[id];
    };
    visit_operation([&](const auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, WriteAfter>
            || std::is_same_v<T, WriteAfterSlice>) {
            // A delayed update of a host signal (IEEE 1800-2023 10.3.3,
            // static_kernel_host_signal): the host schedules and matures it
            // for the member's driver, as for the reference process.
            std::optional<std::uint32_t> offset;
            if constexpr (std::is_same_v<T, WriteAfterSlice>) {
                offset = op.offset;
            }
            schedule_host_after(member_index, op.signal.id(),
                packed_register(op.source), offset, op.domain, op.delay);
        } else if constexpr (std::is_same_v<T, WriteAfterDynamicSlice>) {
            // A write outside the declared range has no effect (IEEE
            // 1800-2017 11.5.1).
            std::optional<std::uint32_t> offset;
            try {
                offset = dynamic_index_offset(
                    packed_register(op.selection.index), op.selection);
            } catch (const std::invalid_argument& error) {
                if (op.selection.strict) {
                    fail(member_index, pc, error.what());
                }
            }
            if (offset) {
                schedule_host_after(member_index, op.signal.id(),
                    packed_register(op.source), *offset, op.domain, op.delay);
            }
        } else if constexpr (std::is_same_v<T, WriteAfterDynamicPartSlice>) {
            std::optional<DynamicPartWrite> write;
            try {
                write = dynamic_part_write_value(packed_register(op.source),
                    packed_register(op.selection.base), op.selection);
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            if (write) {
                schedule_host_after(member_index, op.signal.id(),
                    std::move(write->value),
                    static_cast<std::uint32_t>(write->offset), op.domain,
                    op.delay);
            }
        } else if constexpr (std::is_same_v<T, WriteDelayed>) {
            // A gate or net delay (28.16): the transition's delay from the
            // operation's rise/fall/turn-off registers.
            const auto delays = Impl::write_delayed_delays(op,
                [&](const RegisterId id) -> const PackedLogic4& {
                    return packed_register(id);
                });
            impl_.schedule_write_delayed(member.process, op,
                packed_register(op.source), delays);
        } else if constexpr (std::is_same_v<T, WriteInertial>
            || std::is_same_v<T, WriteInertialSlice>) {
            std::optional<std::uint32_t> offset;
            if constexpr (std::is_same_v<T, WriteInertialSlice>) {
                offset = op.offset;
            }
            impl_.schedule_inertial(member.process, op.signal.id(),
                packed_register(op.source), offset, op.delays, op.domain);
        } else {
            fail(member_index, pc, "operation is not a delayed write");
        }
    }, member.operations()[pc]);
}

void Interpreter::Impl::StaticKernel::check_assert(const std::uint32_t member_index,
    const std::uint32_t pc, const Assert& op, const PackedLogic4& condition)
{
    if ((condition.width() == 1U && condition.get(0) == Logic4::one)
        || (replaying_ && op.severity != AssertionSeverity::failure)) {
        return;
    }
    const auto& member = members_[member_index];
    const auto message = op.message.empty()
        ? std::string_view { "assertion failed" }
        : std::string_view { op.message };
    if (op.check != RunTimeCheck::none) {
        // A failed language check, not an assertion statement (F-K-V174).
        throw AssertionError(member.process, member.original_instruction(pc),
            std::string { message }, AssertionSeverity::failure, op.source,
            false, op.check);
    }
    if (member.vhdl_2019) {
        report_vhdl(member_index, pc, message, op.severity, op.source, false);
        return;
    }
    if (op.severity != AssertionSeverity::failure && impl_.report_hook) {
        impl_.report_hook(member.process, message, op.severity, op.source,
            kernel_now(), kernel_delta());
    }
    if (op.severity == AssertionSeverity::failure) {
        throw AssertionError(member.process, member.original_instruction(pc),
            std::string { message }, op.severity, op.source);
    }
}

void Interpreter::Impl::StaticKernel::report_vhdl(const std::uint32_t member_index,
    const std::uint32_t pc, const std::string_view message,
    const AssertionSeverity severity, const SourceLocation& source,
    const bool standalone)
{
    const auto& member = members_[member_index];
    impl_.report_vhdl(member.process,
        impl_.processes.program_view(member.process).name(),
        member.original_instruction(pc), message, severity,
        source, standalone, kernel_now(),
        kernel_delta());
}

struct Interpreter::Impl::StaticKernel::MemberFileStorage final
    : FileOperationStorage {
    MemberFileStorage(StaticKernel& kernel_value,
        const std::uint32_t member_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }, member { member_value }, pc { pc_value }
    {
    }
    [[nodiscard]] ProcessId process() const noexcept override
    {
        return kernel.members_[member].process;
    }
    [[nodiscard]] PackedLogic4& packed(const RegisterId id) override
    {
        return kernel.member_packed(member, pc, id);
    }
    [[nodiscard]] std::string& text(const StringRegisterId id) override
    {
        return loan.lend(kernel.member_text(member, pc, id));
    }
    /// The string registers the operation wrote take their values.
    void give_back() { loan.give_back(); }
    [[nodiscard]] PackedLogic4 handle(const RegisterId id) override
    {
        return packed(id);
    }
    // commit_driver's immediate write, as the member's blocking writes make
    // it (step_operation). A verify replay makes the operation's writes
    // again from the compiled run's record.
    void commit(const SignalId signal, PackedLogic4 value) override
    {
        if (kernel.shadow_ != nullptr && !kernel.shadow_->reference) {
            kernel.shadow_->pending_commits.emplace_back(signal, value);
        }
        kernel.commit_file_target(member, pc, signal, std::move(value));
    }
    // A reference-format register is the reference's value; an arena one
    // (private, or bound to a kernel memory) is written back element by
    // element, as element writes would be.
    [[nodiscard]] ContainerValue container(const ContainerRegisterId id) override
    {
        if (const auto* dynamic = kernel.member_dynamic(member, id)) {
            return **dynamic;
        }
        return arena_value(arena_register(id));
    }
    void write_container(const ContainerRegisterId id, ContainerValue value) override
    {
        if (auto* dynamic = kernel.member_dynamic(member, id)) {
            kernel.note_loan_change(member, id);
            *dynamic = std::make_shared<ContainerValue>(std::move(value));
            return;
        }
        write_arena(arena_register(id), value);
    }
    // A kernel memory, or a host object (the host keeps the signals its
    // elements alias; the kernel rescans its inputs after the write).
    [[nodiscard]] ContainerValue object(const ContainerObjectId id) override
    {
        if (const auto index = kernel_object(id); index != static_kernel_detail::no_container) {
            return arena_value(index);
        }
        if (ContainerValue held; kernel.read_owned_container_object(id, held)) {
            return held;
        }
        return kernel.impl_.read_container_object_value(id);
    }
    void write_object(const ContainerObjectId id, const ContainerValue& value) override
    {
        if (const auto index = kernel_object(id); index != static_kernel_detail::no_container) {
            write_arena(index, value);
            return;
        }
        if (kernel.reference_of(id) != static_kernel_detail::no_container) {
            if (!kernel.write_owned_container_object(id, value)) {
                kernel.fail(member, pc, "static kernel shared-value write has another type");
            }
            return;
        }
        kernel.impl_.write_container_object_value(id, value,
            kernel.members_[member].process);
        kernel.host_object_written();
    }
    void store_string_object(const StringObjectId id, const std::string_view value) override
    {
        kernel.store_string_object(member, id, value);
    }
    [[noreturn]] void fail(const std::string& message) override
    {
        kernel.fail(member, pc, message);
    }
    [[nodiscard]] std::uint32_t arena_register(const ContainerRegisterId id)
    {
        const auto& registers = kernel.members_[member].container_registers;
        if (id >= registers.size() || registers[id] == static_kernel_detail::no_container) {
            kernel.fail(member, pc, "static kernel container register is not bound");
        }
        return registers[id];
    }
    [[nodiscard]] std::uint32_t kernel_object(const ContainerObjectId id) const
    {
        return id < kernel.container_of_object_.size()
            ? kernel.container_of_object_[id] : static_kernel_detail::no_container;
    }
    [[nodiscard]] ContainerValue arena_value(const std::uint32_t index) const
    {
        const auto& source = kernel.containers_[index];
        ContainerValue value;
        value.type = source.type;
        value.elements.reserve(source.count);
        for (std::uint32_t ordinal = 0U; ordinal < source.count; ++ordinal) {
            value.elements.push_back(kernel.container_element(source, ordinal));
        }
        return value;
    }
    void write_arena(const std::uint32_t index, const ContainerValue& value)
    {
        auto& target = kernel.containers_[index];
        for (std::uint32_t ordinal = 0U;
             ordinal < target.count && ordinal < value.elements.size(); ++ordinal) {
            if (!(value.elements[ordinal] == kernel.container_element(target, ordinal))) {
                kernel.write_container_element(target, ordinal,
                    value.elements[ordinal], member, pc);
            }
        }
    }
    StaticKernel& kernel;
    std::uint32_t member;
    std::uint32_t pc;
    StringRegisterLoan loan;
};

// E2 K2
template <typename T>
void Interpreter::Impl::StaticKernel::run_member_file(const std::uint32_t member_index,
    const std::uint32_t pc, const T& op)
{
    // File input and output (IEEE 1800-2023 21.3, 1076-2019 5.5.2, 16.4):
    // the reference's run_file on the member's registers, for the
    // behavioral step and for KOp::file's helper alike. The file table, the
    // standard streams and string objects are the host's.
    MemberFileStorage storage { *this, member_index, pc };
    try {
        impl_.run_file(storage, op);
        storage.give_back();
    } catch (const InterpreterError&) {
        throw;
    } catch (const std::exception& error) {
        fail(member_index, pc, error.what());
    }
}

// A member thread's registers for the reference's assertion operations
// (run_sva, run_sampled_read). A directive's monitor belongs to the thread
// as a reference process: its stable order.
struct Interpreter::Impl::StaticKernel::MemberAssertionStorage final
    : AssertionStorage {
    MemberAssertionStorage(StaticKernel& kernel_value,
        const std::uint32_t member_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }, member { member_value }, pc { pc_value }
    {
    }
    [[nodiscard]] ProcessId process() const noexcept override
    {
        const auto thread = kernel.running_thread_;
        return thread != static_kernel_detail::no_slot
                && kernel.threads_[thread].member == member
            ? kernel.threads_[thread].order
            : kernel.members_[member].process;
    }
    [[nodiscard]] ProcessId design_process() const noexcept override
    {
        return kernel.members_[member].process;
    }
    [[nodiscard]] ProcessSchedulingDomain domain() const noexcept override
    {
        return ProcessSchedulingDomain::systemverilog;
    }
    [[nodiscard]] PackedLogic4 read(const RegisterId id,
        const std::size_t) override
    {
        return packed(id);
    }
    void write(const RegisterId id, const PackedLogic4& value) override
    {
        packed(id) = value;
    }
    [[noreturn]] void fail(const std::string& message) override
    {
        kernel.fail(member, pc, message);
    }
    [[nodiscard]] PackedLogic4& packed(const RegisterId id)
    {
        return kernel.member_packed(member, pc, id);
    }
    StaticKernel& kernel;
    std::uint32_t member;
    std::uint32_t pc;
};

void Interpreter::Impl::StaticKernel::execute_sva_tick(const CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index)
{
    // KOp::sva_tick (task #186): the monitor's clock tick with the guards,
    // start and disabled read straight from the register file (IEEE
    // 1800-2023 16.14). The first tick creates the monitor from the plan and
    // the bound registers and binds it to its block table entry.
    if (inst.sub != 0U) {
        execute_sva_memo(body, registers, inst, member_index);
        return;
    }
    const auto& op = operation_get<SvaOperation>(members_[member_index].operations()[inst.x]);
    MemberAssertionStorage storage { *this, member_index, inst.x };
    auto* const found = &sva_tick_monitor(body, registers, inst, member_index, storage);
    const auto known_one = [](const Word word, const std::uint32_t bit) {
        return ((word.a >> bit) & 1U) != 0U && ((word.b >> bit) & 1U) == 0U;
    };
    std::vector<bool> guards(op.guard_count);
    if (op.guard_count != 0U) {
        const auto index = inst.y + op.guards;
        if (body.register_widths[index] <= 64U) {
            for (std::uint32_t guard = 0U; guard < op.guard_count; ++guard) {
                guards[guard] = known_one(registers[index], guard);
            }
        } else {
            // A chunked wide register: chunk j is storage word base + j.
            const auto base = body.wide_base[index] & ~wide_unknown_flag;
            for (std::uint32_t guard = 0U; guard < op.guard_count; ++guard) {
                guards[guard] = known_one(registers[base + guard / 64U], guard % 64U);
            }
        }
    }
    const bool start = known_one(registers[inst.y + op.start], 0U);
    const bool disabled = known_one(registers[inst.y + op.disabled], 0U);
    const auto pending = impl_.sva_tick_core(storage, *found, guards, start, disabled);
    registers[inst.d] = { static_cast<std::uint64_t>(pending), 0U };
    if (shadow_ != nullptr && !shadow_->reference) {
        // FSIM_KERNEL_VERIFY: the tick, for the replay to take.
        VerifySvaTick tick;
        tick.pc = inst.x;
        const auto image = [&](const RegisterId reg) {
            return Impl::coerce_value_kind(
                register_operand(body, registers, member_index, inst.y, reg),
                ValueKind::logic9).to_msb_string();
        };
        if (op.guard_count != 0U) {
            tick.operands.push_back(image(op.guards));
        }
        tick.operands.push_back(image(op.start));
        tick.operands.push_back(image(op.disabled));
        tick.result = PackedLogic4::from_aval_bval(
            32, static_cast<std::uint32_t>(pending), 0U);
        shadow_->sva.push_back(std::move(tick));
    }
}

void Interpreter::Impl::StaticKernel::execute_sva_memo(const CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index)
{
    // The requests of the monitor's last tick of the directive (16.10):
    // the request number from the register file, then the expression it
    // asks for (sub 1), local variable guard_count of its valuation (sub 2)
    // or the answer from register `guards` (sub 3).
    const auto& op = operation_get<SvaOperation>(members_[member_index].operations()[inst.x]);
    MemberAssertionStorage storage { *this, member_index, inst.x };
    auto* const active = impl_.sva_monitor_find(storage.process(), op.site);
    if (inst.sub == 4U) {
        // The next queued subroutine call of the last tick (16.11).
        registers[inst.y + op.result] = { active == nullptr ? 0U : active->take_call(), 0U };
        if (shadow_ != nullptr && !shadow_->reference) {
            VerifySvaTick tick;
            tick.pc = inst.x;
            const auto image = [&](const RegisterId reg) {
                return Impl::coerce_value_kind(
                    register_operand(body, registers, member_index, inst.y, reg),
                    ValueKind::logic9).to_msb_string();
            };
            tick.operands.push_back(image(op.start));
            tick.operands.push_back(image(op.disabled));
            tick.result = register_operand(body, registers, member_index, inst.y, op.result);
            shadow_->sva.push_back(std::move(tick));
        }
        return;
    }
    const auto request = registers[inst.y + op.start];
    const bool call_local = inst.sub == 2U && request.b == 0U
        && request.a == sva::Monitor::call_request;
    if (active == nullptr || request.b != 0U
        || (!call_local && request.a >= active->pending_requests())) {
        throw std::runtime_error {
            "concurrent property local-variable request is malformed"
        };
    }
    const auto index = call_local ? sva::Monitor::call_request
                                  : static_cast<std::size_t>(request.a);
    // The words of register `reg`: chunk j of a wide one is storage word
    // base + j.
    const auto chunk = [&](const RegisterId reg, const std::size_t at) -> Word& {
        const auto slot = inst.y + reg;
        if (body.register_widths[slot] <= 64U) {
            return registers[slot];
        }
        return registers[(body.wide_base[slot] & ~wide_unknown_flag) + at];
    };
    // FSIM_KERNEL_VERIFY: the request as a tick record (the operands the
    // replay compares, the result it takes).
    const auto record = [&] {
        if (shadow_ == nullptr || shadow_->reference) {
            return;
        }
        VerifySvaTick tick;
        tick.pc = inst.x;
        const auto image = [&](const RegisterId reg) {
            return Impl::coerce_value_kind(
                register_operand(body, registers, member_index, inst.y, reg),
                ValueKind::logic9).to_msb_string();
        };
        if (op.guard_count != 0U) {
            tick.operands.push_back(image(op.guards));
        }
        tick.operands.push_back(image(op.start));
        tick.operands.push_back(image(op.disabled));
        tick.result = register_operand(body, registers, member_index, inst.y, op.result);
        shadow_->sva.push_back(std::move(tick));
    };
    switch (inst.sub) {
    case 1U:
        registers[inst.y + op.result] = { active->request_expression(index), 0U };
        record();
        return;
    case 2U: {
        const auto width = active->local_width(op.guard_count);
        const auto words = active->request_local(index, op.guard_count);
        const auto chunks = words.size() / 2U;
        for (std::size_t word = 0; word < chunks; ++word) {
            auto mask = ~std::uint64_t { 0 };
            if (word + 1U == chunks && width % 64U != 0U) {
                mask = (std::uint64_t { 1 } << (width % 64U)) - 1U;
            }
            chunk(op.result, word) = {
                static_cast<std::uint64_t>(words[word]) & mask,
                static_cast<std::uint64_t>(words[chunks + word]) & mask,
            };
        }
        record();
        return;
    }
    default: {
        const auto width = std::max<std::uint32_t>(op.guard_count, 1U);
        const auto chunks = (width + 63U) / 64U;
        std::vector<std::int64_t> words(2U * chunks, 0);
        for (std::size_t word = 0; word < chunks; ++word) {
            const auto& value = chunk(op.guards, word);
            words[word] = static_cast<std::int64_t>(value.a);
            words[chunks + word] = static_cast<std::int64_t>(value.b);
        }
        active->answer(index, words);
        registers[inst.y + op.result] = { 0U, 0U };
        record();
        return;
    }
    }
}

sva::Monitor& Interpreter::Impl::StaticKernel::sva_tick_monitor(
    const CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, MemberAssertionStorage& storage)
{
    auto& member = members_[member_index];
    const auto& op = operation_get<SvaOperation>(member.operations()[inst.x]);
    auto* found = impl_.sva_monitor_find(storage.process(), op.site);
    if (found == nullptr) {
        // The bounds (per-instance constants) are read once, at creation.
        for (const auto bound : op.bounds) {
            member.registers[bound]
                = register_operand(body, registers, member_index, inst.y, bound);
        }
        found = &impl_.sva_monitor_bind(storage, op);
    }
    if (sva_blocks_ && member_index < sva_member_base_.size()
        && !found->slot_bound()) {
        found->bind_slot(
            sva::BlockSlot { sva_blocks_, sva_member_base_[member_index] + inst.aux });
    }
    return *found;
}

std::int64_t* Interpreter::Impl::StaticKernel::sva_block(const KInst& inst,
    const std::uint32_t member_index)
{
    if (!sva_blocks_ || member_index >= sva_member_base_.size()) {
        return nullptr;
    }
    const auto index = sva_member_base_[member_index] + inst.aux;
    if (index >= sva_blocks_->size()) {
        return nullptr;
    }
    if (auto* const base = (*sva_blocks_)[index]; base != nullptr) {
        return base;
    }
    // Unbound: the monitor was restored (or created on the operation tier)
    // after the table was laid out, or does not exist yet.
    const auto& op = operation_get<SvaOperation>(
        members_[member_index].operations()[inst.x]);
    MemberAssertionStorage storage { *this, member_index, inst.x };
    auto* const found = impl_.sva_monitor_find(storage.process(), op.site);
    if (found == nullptr) {
        return nullptr;
    }
    found->bind_slot(sva::BlockSlot { sva_blocks_, index });
    return (*sva_blocks_)[index];
}

void Interpreter::Impl::StaticKernel::native_sva_tick(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[3];
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        kernel.execute_sva_tick(*static_cast<CompiledBody*>(frame->instance),
            registers, program.code[at], frame->member);
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

namespace {

/// The first difference between two attempt blocks of one directive, as text
/// (empty: equal), over the words that are state: the header counters, the
/// attempt rows with their records, and the queued outcomes, start times,
/// step events and step requests in order. Offsets, capacities, heap
/// positions and unused words are not state.
[[nodiscard]] std::string sva_block_difference(const std::vector<std::int64_t>& generated,
    const std::vector<std::int64_t>& host, const bool starts)
{
    using namespace sva::layout;
    struct Counter {
        const char* name;
        Header field;
    };
    static constexpr Counter counters[] {
        { "tick", h_tick },
        { "flags", h_flags },
        { "steps_active", h_steps_active },
        { "next_serial", h_next_serial },
        { "time", h_time },
        { "attempts", h_attempts_count },
        { "outcomes", h_outcomes_count },
        { "events", h_events_count },
        { "requests", h_requests_count },
        { "memo_used", h_memo_used },
        { "memo_pending", h_memo_pending },
        { "calls_used", h_calls_used },
        { "instance watch", h_inst_watched },
        { "instance events", h_inst_events_count },
        { "calls_taken", h_calls_taken },
    };
    const auto text = [](const std::int64_t value) { return std::to_string(value); };
    for (const auto& counter : counters) {
        if (generated[counter.field] != host[counter.field]) {
            return std::string { counter.name } + ": generated "
                + text(generated[counter.field]) + ", host " + text(host[counter.field]);
        }
    }
    if (starts && generated[h_started_count] != host[h_started_count]) {
        return "started: generated " + text(generated[h_started_count]) + ", host "
            + text(host[h_started_count]);
    }
    const auto attempts = static_cast<std::size_t>(generated[h_attempts_count]);
    for (std::size_t index = 0U; index < attempts; ++index) {
        const auto row = [&](const std::vector<std::int64_t>& words, const std::size_t at) {
            return words[static_cast<std::size_t>(words[h_attempts_off]) + index * attempt_stride + at];
        };
        for (const auto at : { a_started, a_length, a_serial, a_flags }) {
            if (row(generated, at) != row(host, at)) {
                return "attempt " + std::to_string(index) + " word " + std::to_string(at)
                    + ": generated " + text(row(generated, at)) + ", host " + text(row(host, at));
            }
        }
        const auto length = static_cast<std::size_t>(row(host, a_length));
        for (std::size_t word = 0U; word < length; ++word) {
            const auto read = [&](const std::vector<std::int64_t>& words) {
                return words[static_cast<std::size_t>(words[h_heap_off])
                    + static_cast<std::size_t>(row(words, a_blob)) + word];
            };
            if (read(generated) != read(host)) {
                return "attempt " + std::to_string(index) + " record word "
                    + std::to_string(word) + ": generated " + text(read(generated))
                    + ", host " + text(read(host));
            }
        }
    }
    const auto ring = [&](const char* name, const Header off, const Header head,
                          const Header count, const Header cap, const std::size_t stride)
        -> std::string {
        for (std::size_t entry = 0U; entry < static_cast<std::size_t>(generated[count]); ++entry) {
            for (std::size_t word = 0U; word < stride; ++word) {
                const auto read = [&](const std::vector<std::int64_t>& words) {
                    const auto slot = (static_cast<std::size_t>(words[head]) + entry)
                        & (static_cast<std::size_t>(words[cap]) - 1U);
                    return words[static_cast<std::size_t>(words[off]) + slot * stride + word];
                };
                if (read(generated) != read(host)) {
                    return std::string { name } + " " + std::to_string(entry) + " word "
                        + std::to_string(word) + ": generated " + text(read(generated))
                        + ", host " + text(read(host));
                }
            }
        }
        return { };
    };
    if (auto difference = ring("outcome", h_outcomes_off, h_outcomes_head, h_outcomes_count,
            h_outcomes_cap, outcome_stride);
        !difference.empty()) {
        return difference;
    }
    if (auto difference = ring("step event", h_events_off, h_events_head, h_events_count,
            h_events_cap, event_stride);
        !difference.empty()) {
        return difference;
    }
    if (auto difference = ring("instance event", h_inst_events_off, h_inst_events_head,
            h_inst_events_count, h_inst_events_cap, instance_event_stride);
        !difference.empty()) {
        return difference;
    }
    if (starts) {
        if (auto difference = ring("start", h_started_off, h_started_head, h_started_count,
                h_started_cap, started_stride);
            !difference.empty()) {
            return difference;
        }
    }
    for (std::size_t request = 0U; request < static_cast<std::size_t>(generated[h_requests_count]);
         ++request) {
        for (std::size_t word = 0U; word < request_stride; ++word) {
            const auto read = [&](const std::vector<std::int64_t>& words) {
                return words[static_cast<std::size_t>(words[h_requests_off])
                    + request * request_stride + word];
            };
            if (read(generated) != read(host)) {
                return "step request " + std::to_string(request) + ": generated "
                    + text(read(generated)) + ", host " + text(read(host));
            }
        }
    }
    // The memo of the local-variable expressions and the queued subroutine
    // calls (16.10, 16.11), word for word over their used words.
    const auto words = [&](const char* name, const Header off, const Header used)
        -> std::string {
        for (std::size_t word = 0U; word < static_cast<std::size_t>(generated[used]); ++word) {
            const auto read = [&](const std::vector<std::int64_t>& block) {
                return block[static_cast<std::size_t>(block[off]) + word];
            };
            if (read(generated) != read(host)) {
                return std::string { name } + " word " + std::to_string(word) + ": generated "
                    + text(read(generated)) + ", host " + text(read(host));
            }
        }
        return { };
    };
    if (auto difference = words("memo", h_memo_off, h_memo_used); !difference.empty()) {
        return difference;
    }
    return words("calls", h_calls_off, h_calls_used);
}

} // namespace

void Interpreter::Impl::StaticKernel::sva_check_run(const CompiledBody& body,
    const CompiledBody& program, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const std::uint32_t phase)
{
    (void)program;
    const auto& op = operation_get<SvaOperation>(members_[member_index].operations()[inst.x]);
    MemberAssertionStorage storage { *this, member_index, inst.x };
    auto* const site_monitor = impl_.sva_monitor_find(storage.process(), op.site);
    if (site_monitor == nullptr) {
        throw std::logic_error { "assertion check without a monitor" };
    }
    if (phase == 0U) {
        auto copy = site_monitor->reference_copy();
        if (!copy) {
            throw std::runtime_error { "assertion check cannot copy the attempt block" };
        }
        sva_check_refs_[site_monitor] = std::move(copy);
        return;
    }
    const auto found = sva_check_refs_.find(site_monitor);
    if (found == sva_check_refs_.end()) {
        return;
    }
    const auto reference = std::move(found->second);
    sva_check_refs_.erase(found);
    const auto known_one = [](const Word word, const std::uint32_t bit) {
        return ((word.a >> bit) & 1U) != 0U && ((word.b >> bit) & 1U) == 0U;
    };
    std::vector<bool> guards(op.guard_count);
    if (op.guard_count != 0U) {
        const auto index = inst.y + op.guards;
        const auto base = body.register_widths[index] <= 64U
            ? index : body.wide_base[index] & ~wide_unknown_flag;
        for (std::uint32_t guard = 0U; guard < op.guard_count; ++guard) {
            guards[guard] = known_one(registers[base + guard / 64U], guard % 64U);
        }
    }
    bool start = known_one(registers[inst.y + op.start], 0U);
    const bool disabled = known_one(registers[inst.y + op.disabled], 0U);
    if (start && impl_.fork_spawn_filter) {
        // The same question the generated tick asked ($assertoff, 20.12).
        start = impl_.sva_attempt_allowed(storage);
    }
    reference->tick(guards, start, disabled, static_cast<std::int64_t>(kernel_now()));
    const auto difference = sva_block_difference(site_monitor->storage().words(),
        reference->storage().words(), impl_.assertion_starts_bound);
    if (!difference.empty()) {
        throw std::runtime_error { "FSIM_KERNEL_SVA_CHECK: the generated attempt automaton of "
            "assertion site " + std::to_string(op.site) + " differs from the host monitor at "
            "time " + std::to_string(kernel_now()) + ": " + difference };
    }
}

std::int64_t* Interpreter::Impl::StaticKernel::native_sva_bind(
    StaticKernelNativeFrame* frame, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        return kernel.sva_block(program.code[at], frame->member);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return nullptr;
    }
}

// The generated attempt automaton's host calls (KOp::sva_tick with a plan;
// task #186). All of them run on the directive's monitor, which owns the
// block the generated code works on.
std::int64_t* Interpreter::Impl::StaticKernel::native_sva_ensure(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        MemberAssertionStorage storage { kernel, frame->member, inst.x };
        auto& monitor = kernel.sva_tick_monitor(
            *static_cast<CompiledBody*>(frame->instance), registers, inst,
            frame->member, storage);
        return monitor.mutable_block_base();
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return nullptr;
    }
}

void Interpreter::Impl::StaticKernel::native_sva_grow(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    const std::uint32_t region, const std::uint64_t needed)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        auto& member = kernel.members_[frame->member];
        const auto& op = operation_get<SvaOperation>(member.operations()[inst.x]);
        MemberAssertionStorage storage { kernel, frame->member, inst.x };
        auto* const found = kernel.impl_.sva_monitor_find(storage.process(), op.site);
        if (found == nullptr) {
            throw std::logic_error { "assertion block growth without a monitor" };
        }
        found->reserve_region(region, static_cast<std::size_t>(needed));
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_sva_post(
    StaticKernelNativeFrame* frame, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        const auto& op = operation_get<SvaOperation>(
            kernel.members_[frame->member].operations()[inst.x]);
        MemberAssertionStorage storage { kernel, frame->member, inst.x };
        auto* const found = kernel.impl_.sva_monitor_find(storage.process(), op.site);
        if (found == nullptr) {
            return;
        }
        kernel.impl_.sva_tick_reports(storage, *found);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_sva_filter(
    StaticKernelNativeFrame* frame, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        MemberAssertionStorage storage { kernel, frame->member, inst.x };
        return kernel.impl_.sva_attempt_allowed(storage) ? 1U : 0U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 0U;
    }
}

void Interpreter::Impl::StaticKernel::native_sva_verify(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        if (kernel.shadow_ == nullptr || kernel.shadow_->reference) {
            return;
        }
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& body = *static_cast<CompiledBody*>(frame->instance);
        const auto& inst = program.code[at];
        const auto member_index = frame->member;
        const auto& op = operation_get<SvaOperation>(
            kernel.members_[member_index].operations()[inst.x]);
        VerifySvaTick tick;
        tick.pc = inst.x;
        const auto image = [&](const RegisterId reg) {
            return Impl::coerce_value_kind(
                kernel.register_operand(body, registers, member_index, inst.y, reg),
                ValueKind::logic9).to_msb_string();
        };
        // A request operation (sub 1 to 4) records what execute_sva_memo
        // records: its operands and its result register.
        if (op.guard_count != 0U && inst.sub != 4U) {
            tick.operands.push_back(image(op.guards));
        }
        tick.operands.push_back(image(op.start));
        tick.operands.push_back(image(op.disabled));
        tick.result = inst.sub != 0U
            ? kernel.register_operand(body, registers, member_index, inst.y, op.result)
            : PackedLogic4::from_aval_bval(
                  32, static_cast<std::uint32_t>(registers[inst.d].a), 0U);
        kernel.shadow_->sva.push_back(std::move(tick));
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

// FSIM_KERNEL_SVA_CHECK: the generated automaton's differential check. A
// reference monitor of the same plan holds a copy of the block before each
// tick (phase 0); after the generated tick (phase 1) it ticks on the same
// inputs and its block must equal the generated code's, word for word where
// the words are state (the rings' unused slots and the heaps' free words are
// not).
void Interpreter::Impl::StaticKernel::native_sva_check(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at,
    const std::uint32_t phase)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.sva_check_run(*static_cast<CompiledBody*>(frame->instance), program,
            registers, program.code[at], frame->member, phase);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_sva_verify_outcome(
    StaticKernelNativeFrame* frame, const std::uint32_t at, const std::uint64_t value)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    if (kernel.shadow_ == nullptr || kernel.shadow_->reference) {
        return;
    }
    const auto& program = *static_cast<const CompiledBody*>(frame->program);
    kernel.shadow_->sva_outcomes.emplace_back(program.code[at].x,
        PackedLogic4::from_aval_bval(32, static_cast<std::uint32_t>(value), 0U));
}

// The member's registers for the reference's container operations
// (simir_container_ops): packed and string registers as the reference's
// frame holds them, and the reference-format container registers
// (Member::dynamic_containers), copied before a write when shared as the
// reference's get_container_register does.
// The member's registers and reports for the reference's std.env
// operations (Impl::run_vhdl_assert_api, run_vhdl_environment_time).
struct Interpreter::Impl::StaticKernel::MemberVhdlApiStorage final
    : VhdlApiStorage {
    MemberVhdlApiStorage(StaticKernel& kernel_value,
        const std::uint32_t member_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }, member { member_value }, pc { pc_value }
    {
    }
    [[nodiscard]] PackedLogic4 packed(const RegisterId id, std::size_t) override
    {
        return kernel.member_packed(member, pc, id);
    }
    void write_packed(const RegisterId id, const PackedLogic4& value) override
    {
        auto& state = kernel.members_[member];
        kernel.member_packed(member, pc, id) = Impl::coerce_value_kind(value,
            id < state.register_kinds.size() ? state.register_kinds[id]
                                             : ValueKind::logic4);
    }
    [[nodiscard]] std::string text(const StringRegisterId id) override
    {
        return string(id).str();
    }
    void write_text(const StringRegisterId id, const std::string_view value) override
    {
        string(id) = value;
    }
    // std.env's values are reference-format registers
    // (static_kernel_vhdl_api_container_operation).
    [[nodiscard]] ContainerValue container(const ContainerRegisterId id) override
    {
        const auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        return **dynamic;
    }
    void write_container(const ContainerRegisterId id, ContainerValue value) override
    {
        auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        kernel.note_loan_change(member, id);
        *dynamic = std::make_shared<ContainerValue>(std::move(value));
    }
    [[nodiscard]] ProcessProgramView program() override
    {
        return kernel.member_program(member);
    }
    // The running thread's (run_thread swaps it into the member).
    [[nodiscard]] std::vector<InstructionIndex> call_stack() override
    {
        return kernel.members_[member].call_stack.storage();
    }
    void report(const std::string_view message, const AssertionSeverity severity,
        const SourceLocation& source, const bool standalone) override
    {
        kernel.report_vhdl(member, pc, message, severity, source, standalone);
    }
    [[noreturn]] void fail(const std::string& message) override
    {
        kernel.fail(member, pc, message);
    }
    [[nodiscard]] KernelString& string(const StringRegisterId id)
    {
        return kernel.member_text(member, pc, id);
    }
    StaticKernel& kernel;
    std::uint32_t member;
    std::uint32_t pc;
};

void Interpreter::Impl::StaticKernel::run_vhdl_assert(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    // The std.env assertion controls and counts (IEEE 1076-2019 16.5.6):
    // the reference's run_vhdl_assert_api on the member's reference-format
    // registers (KOp::vhdl_assert loads and stores them, execute_dedicated).
    // The PSL API (16.5.8) and the PSL sampling (gate BD2 F-K-V123) run on
    // the same registers.
    MemberVhdlApiStorage storage { *this, member_index, pc };
    const auto& operation = members_[member_index].operations()[pc];
    if (const auto* psl = operation_get_if<VhdlPslApi>(&operation)) {
        impl_.run_vhdl_psl_api(storage, *psl);
    } else if (const auto* sample = operation_get_if<VhdlPslSample>(&operation)) {
        impl_.run_vhdl_psl_sample(storage, running_process(member_index), *sample);
    } else {
        impl_.run_vhdl_assert_api(storage, operation_get<VhdlAssertApi>(operation));
    }
}

struct Interpreter::Impl::StaticKernel::MemberRandomizeStorage final
    : RandomizeStorage {
    MemberRandomizeStorage(StaticKernel& kernel_value,
        const std::uint32_t member_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }, member { member_value }, pc { pc_value }
    {
    }
    [[nodiscard]] PackedLogic4& slot(const RegisterId id)
    {
        return kernel.member_packed(member, pc, id);
    }
    [[nodiscard]] PackedLogic4 packed(const RegisterId id, std::size_t) override
    {
        return slot(id);
    }
    void write_packed(const RegisterId id, PackedLogic4 value) override
    {
        slot(id) = std::move(value);
    }
    [[nodiscard]] ContainerValue container(const ContainerRegisterId id) override
    {
        const auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        return **dynamic;
    }
    void write_container(const ContainerRegisterId id, ContainerValue value) override
    {
        auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        kernel.note_loan_change(member, id);
        *dynamic = std::make_shared<ContainerValue>(std::move(value));
    }
    [[nodiscard]] std::uint32_t next_random() override
    {
        return kernel.next_member_random(member);
    }
    [[nodiscard]] std::string scope() override
    {
        return std::string { kernel.member_program(member).name() };
    }
    StaticKernel& kernel;
    std::uint32_t member;
    std::uint32_t pc;
};

struct Interpreter::Impl::StaticKernel::MemberContainerAccess final
    : ContainerRegisterAccess {
    MemberContainerAccess(StaticKernel& kernel_value,
        const std::uint32_t member_value, const std::uint32_t pc_value) noexcept
        : kernel { kernel_value }, member { member_value }, pc { pc_value }
    {
    }
    [[nodiscard]] PackedLogic4& packed(const RegisterId id)
    {
        return kernel.member_packed(member, pc, id);
    }
    [[nodiscard]] const PackedLogic4& read(const RegisterId id) override
    {
        return packed(id);
    }
    void write(const RegisterId id, PackedLogic4 value) override
    {
        packed(id) = std::move(value);
    }
    [[nodiscard]] std::string& string(const StringRegisterId id) override
    {
        return loan.lend(kernel.member_text(member, pc, id));
    }
    [[nodiscard]] std::string_view read_string(const StringRegisterId id) override
    {
        // A register the operation has not written is read in place; one
        // it has written reads the lent copy (its own write).
        auto& text = kernel.member_text(member, pc, id);
        if (const auto* copy = loan.lent(text)) {
            return *copy;
        }
        return text.view();
    }
    /// The string registers the operation wrote take their values.
    void give_back() { loan.give_back(); }
    [[nodiscard]] ContainerValue& container(const ContainerRegisterId id) override
    {
        auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        kernel.note_loan_change(member, id);
        auto& storage = *dynamic;
        // (A protected object's variable its one view edits in place:
        // writes_object_in_place.)
        if (storage.use_count() != 1
            && !kernel.writes_object_in_place(member, id, storage)) {
            storage = std::make_shared<ContainerValue>(*storage);
        }
        return *storage;
    }
    [[nodiscard]] const ContainerValue& read_container(
        const ContainerRegisterId id) override
    {
        const auto* dynamic = kernel.member_dynamic(member, id);
        if (dynamic == nullptr) {
            kernel.fail(member, pc, "invalid container register ID");
        }
        return **dynamic;
    }
    [[nodiscard]] std::uint32_t next_random() override
    {
        return kernel.next_member_random(member);
    }
    void warn(const std::string_view message) override
    {
        kernel.warn(member, message);
    }
    // The running thread's stack (run_thread swaps it into the member), or
    // the compiled body's while the member runs compiled code (its live
    // entries are exported to the member's only at a deopt).
    StaticKernel& kernel;
    std::uint32_t member;
    std::uint32_t pc;
    StringRegisterLoan loan;
};

namespace {

/// A planned DPI call's registers (DpiFrame) are the member's.
class DpiAccessFrame final : public DpiFrame {
public:
    explicit DpiAccessFrame(ContainerRegisterAccess& access) noexcept
        : access_ { access }
    {
    }
    [[nodiscard]] const PackedLogic4& read(const RegisterId id) override
    {
        return access_.read(id);
    }
    void write(const RegisterId id, PackedLogic4 value) override
    {
        access_.write(id, std::move(value));
    }
    [[nodiscard]] const std::string& read_text(const StringRegisterId id) override
    {
        // DpiFrame reads a std::string: the register's lent copy.
        return access_.string(id);
    }
    void write_text(const StringRegisterId id, std::string value) override
    {
        access_.string(id) = std::move(value);
    }

private:
    ContainerRegisterAccess& access_;
};

} // namespace

const char* Interpreter::Impl::StaticKernel::run_dpi_site(
    ContainerRegisterAccess& access, const ClassStaticMethodCall& operation,
    const std::uint32_t site, const ProcessId process)
{
    const auto& binding = dpi_binding(site);
    if (!binding.planned) {
        // A site the service serves through the actual vectors (generic
        // formals, a context import that serves exports) or by identity.
        const DpiBoundSite bound { binding.site };
        return impl_.run_class_operation(
            access, operation, process, binding.resolved ? &bound : nullptr);
    }
    // The service keys an import call chain by its process (IEEE 1800-2023
    // 35.9).
    DpiCallProcess::set_current(process);
    DpiAccessFrame frame { access };
    auto result = impl_.dpi_site_hooks.call_plan(
        binding.site, dpi_sites_[site], frame);
    access.write(operation.destination, std::move(result));
    return nullptr;
}

template <typename Op>
bool Interpreter::Impl::StaticKernel::behavioral_operation(
    const std::uint32_t member_index, const std::uint32_t pc, const Op& op)
{
    auto& member = members_[member_index];
    const auto string_register = [&](const StringRegisterId id) -> KernelString& {
        if (id >= member.strings.size()) {
            fail(member_index, pc, "invalid string register ID");
        }
        return member.strings[id];
    };
    const auto packed_register = [&](const RegisterId id) -> PackedLogic4& {
        if (id >= member.registers.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        return member.registers[id];
    };
    // A real, time or integral payload operand (systemverilog_scalar.hpp)
    // holds no 'U' or weak elements: a register a VHDL member tracks reads
    // in its four-state form, as the reference holds it.
    const auto numeric_register = [&](const RegisterId id) {
        return Impl::coerce_value_kind(packed_register(id), ValueKind::logic4);
    };
    const auto container_register = [&](const ContainerRegisterId id)
        -> std::uint32_t& {
        if (id >= member.container_registers.size()) {
            fail(member_index, pc, "invalid container register ID");
        }
        return member.container_registers[id];
    };
    bool handled = true;
    [&] {
        using T = Op;
        if constexpr (std::is_same_v<T, InvokeSubprogram>) {
            // A shared subprogram program's activation (gate BF P1).
            invoke_subprogram(member_index, pc, op);
            return;
        }
        // Reference-format registers (Member::dynamic_containers) run the
        // reference's container operations.
        if constexpr (static_kernel_reference_container_operation<T>
            || std::is_same_v<T, ContainerRead>
            || std::is_same_v<T, ContainerWrite>
            || std::is_same_v<T, CopyContainerRegister>) {
            bool dynamic = static_kernel_reference_container_operation<T>;
            if constexpr (std::is_same_v<T, ContainerRead>) {
                dynamic = member.dynamic_container(op.source);
            } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                dynamic = member.dynamic_container(op.target);
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                dynamic = member.dynamic_container(op.destination);
            }
            if (dynamic) {
                MemberContainerAccess access { *this, member_index, pc };
                execute_container_operation(op, access, member.process,
                    pc < member.origin.size() ? member.origin[pc] : pc);
                access.give_back();
                return;
            }
        } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
            if (member.dynamic_container(op.destination)) {
                // The object's value (IEEE 1800-2023 7.6): a kernel array's
                // elements in ordinal order, else the host's.
                auto& storage = *member_dynamic(member_index, op.destination);
                note_loan_synced(member_index, op.destination);
                if (const auto shared = reference_of(container_object_of(member, op.object));
                    shared != no_container) {
                    // An object the kernel holds as a shared value: the
                    // register shares it (an edit of the register copies it,
                    // MemberContainerAccess::container); a replay reads its
                    // own (verify_objects_).
                    if (verify_objects_ != nullptr) {
                        for (const auto& [entry, value] : *verify_objects_) {
                            if (entry == (shared | reference_entry_bit)) {
                                if (!(value.type == storage->type)) {
                                    fail(member_index, pc, "container register type mismatch");
                                }
                                storage = std::make_shared<ContainerValue>(value);
                                return;
                            }
                        }
                    }
                    const auto& held = references_[shared];
                    if (storage != held) {
                        if (!(held->type == storage->type)) {
                            fail(member_index, pc, "container register type mismatch");
                        }
                        storage = held;
                    }
                    note_object_view(shared, member_index, op.destination);
                    return;
                }
                ContainerValue value;
                if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container
                    && containers_[container_of_object_[container_object_of(member, op.object)]].storage
                        == StaticKernelContainerStorage::dynamic) {
                    // A queue, dynamic, associative or sparse array the
                    // kernel holds (storage dynamic).
                    value = dynamic_object_value(container_of_object_[container_object_of(member, op.object)]);
                } else if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container
                    && containers_[container_of_object_[container_object_of(member, op.object)]].storage
                        == StaticKernelContainerStorage::packed_signal
                    && containers_[container_of_object_[container_object_of(member, op.object)]].type.element_kind
                        == ContainerElementKind::Aggregate) {
                    // A flat aggregate the host bridges to a kernel slot.
                    value = bridged_aggregate_value(container_of_object_[container_object_of(member, op.object)]);
                } else if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container) {
                    const auto& container = containers_[container_of_object_[container_object_of(member, op.object)]];
                    value.type = container.type;
                    value.elements.reserve(container.count);
                    for (std::uint32_t ordinal = 0U; ordinal < container.count;
                         ++ordinal) {
                        value.elements.push_back(container_element(container, ordinal));
                    }
                } else {
                    // The host's object: copied straight into the register
                    // (its own storage reused when not shared).
                    const auto& host = impl_.read_container_object_value(
                        container_object_of(member, op.object));
                    if (!(host.type == storage->type)) {
                        fail(member_index, pc, "container register type mismatch");
                    }
                    if (storage.use_count() == 1) {
                        *storage = host;
                    } else {
                        storage = std::make_shared<ContainerValue>(host);
                    }
                    return;
                }
                if (!(value.type == storage->type)) {
                    fail(member_index, pc, "container register type mismatch");
                }
                if (storage.use_count() == 1) {
                    *storage = std::move(value);
                } else {
                    storage = std::make_shared<ContainerValue>(std::move(value));
                }
                return;
            }
        } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
            if (container_object_of(member, op.object) < container_of_object_.size()
                && container_of_object_[container_object_of(member, op.object)] != no_container
                && containers_[container_of_object_[container_object_of(member, op.object)]].storage
                    == StaticKernelContainerStorage::dynamic) {
                // A blocking element write of a kernel dynamic object (the
                // planner leaves the others on the host): the reference's
                // element write (ContainerWrite) of the object's value.
                const auto target = container_of_object_[container_object_of(member, op.object)];
                if (op.nonblocking || op.transaction_signal || op.dynamic_part
                    || !op.members.empty() || !op.levels.empty()) {
                    fail(member_index, pc,
                        "static kernel dynamic container element write is not "
                        "a blocking element write");
                }
                auto value = dynamic_object_value(target);
                // The reference's handler on `value` as a register no other
                // operation names.
                constexpr auto scratch = std::numeric_limits<ContainerRegisterId>::max();
                struct ObjectAccess final : ContainerRegisterAccess {
                    ContainerRegisterAccess& base;
                    ContainerValue& object;
                    ObjectAccess(ContainerRegisterAccess& base_value,
                        ContainerValue& object_value) noexcept
                        : base { base_value }, object { object_value }
                    {
                    }
                    const PackedLogic4& read(const RegisterId id) override { return base.read(id); }
                    void write(const RegisterId id, PackedLogic4 packed) override
                    {
                        base.write(id, std::move(packed));
                    }
                    std::string_view read_string(const StringRegisterId id) override
                    {
                        return base.read_string(id);
                    }
                    std::string& string(const StringRegisterId id) override
                    {
                        return base.string(id);
                    }
                    ContainerValue& container(const ContainerRegisterId id) override
                    {
                        return id == scratch ? object : base.container(id);
                    }
                    const ContainerValue& read_container(const ContainerRegisterId id) override
                    {
                        return id == scratch ? object : base.read_container(id);
                    }
                    std::uint32_t next_random() override { return base.next_random(); }
                    void warn(const std::string_view message) override { base.warn(message); }
                };
                MemberContainerAccess member_access { *this, member_index, pc };
                ObjectAccess access { member_access, value };
                ContainerWrite write;
                write.target = scratch;
                write.index = op.index;
                write.source = op.source;
                write.signed_index = op.signed_index;
                write.linear_index = op.linear_index;
                execute_container_operation(write, access, member.process,
                    pc < member.origin.size() ? member.origin[pc] : pc);
                member_access.give_back();
                set_dynamic_object_value(target, value);
                return;
            }
            if (container_object_of(member, op.object) >= container_of_object_.size()
                || container_of_object_[container_object_of(member, op.object)] == no_container) {
                // An element write of a host object (the planner admits
                // those without a transaction signal), as the reference
                // makes it: blocking now, nonblocking from the NBA region.
                std::vector<PackedLogic4> level_indices;
                level_indices.reserve(op.levels.size());
                for (const auto& level : op.levels) {
                    level_indices.push_back(packed_register(level.index));
                }
                impl_.write_object_element(op, member.vhdl
                        ? ProcessSchedulingDomain::generic
                        : ProcessSchedulingDomain::systemverilog,
                    member.process,
                    pc < member.origin.size() ? member.origin[pc] : pc,
                    packed_register(op.index), packed_register(op.source),
                    op.dynamic_part
                        ? std::optional { packed_register(op.dynamic_part->base) }
                        : std::nullopt,
                    std::move(level_indices), host_object_sink(member_index));
                if (!op.nonblocking) {
                    host_object_written();
                }
                return;
            }
        } else if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
            // A string element write of a host object, as the reference
            // makes it: blocking now, nonblocking from the NBA region (IEEE
            // 1800-2023 7.4, 10.4.2). A string container is never kernel
            // storage.
            if (container_object_of(member, op.object) < container_of_object_.size()
                && container_of_object_[container_object_of(member, op.object)] != no_container) {
                fail(member_index, pc,
                    "static kernel string container is kernel-owned");
            }
            Impl::StringElementCapture capture;
            const auto capture_index = [&](const RegisterId index,
                                           const bool text) {
                if (text) {
                    capture.texts.push_back(string_register(index).str());
                    capture.indices.emplace_back();
                } else {
                    capture.indices.push_back(packed_register(index));
                    capture.texts.emplace_back();
                }
            };
            for (const auto& level : op.levels) {
                capture_index(level.index, level.string_index);
            }
            capture_index(op.index, op.string_index);
            switch (op.source_kind) {
            case ContainerElementSourceKind::text:
                capture.value = string_register(op.source).str();
                break;
            case ContainerElementSourceKind::packed:
                capture.packed = packed_register(op.packed_source);
                break;
            case ContainerElementSourceKind::container:
                if (!member.dynamic_container(op.container_source)) {
                    fail(member_index, pc,
                        "static kernel container element source is not "
                        "a reference-format register");
                }
                capture.container
                    = **member_dynamic(member_index, op.container_source);
                break;
            }
            impl_.write_object_string_element(op, member.vhdl
                    ? ProcessSchedulingDomain::generic
                    : ProcessSchedulingDomain::systemverilog,
                member.process,
                pc < member.origin.size() ? member.origin[pc] : pc,
                capture, host_object_sink(member_index));
            if (!op.nonblocking) {
                host_object_written();
            }
            return;
        } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
            if (member.dynamic_container(op.source)) {
                const auto& source = *member_dynamic(member_index, op.source);
                const auto& value = *source;
                if (op.source < member.container_registers.size()
                    && container_object_of(member, op.object) < container_of_object_.size()
                    && member.container_registers[op.source]
                        == container_of_object_[container_object_of(member, op.object)]) {
                    note_loan_synced(member_index, op.source);
                }
                if (const auto shared = reference_of(container_object_of(member, op.object));
                    shared != no_container) {
                    // An object the kernel holds as a shared value (a VHDL
                    // variable: a blocking write, IEEE 1076-2008 10.6.2): it
                    // takes the register's value, shared. A register that
                    // still shares the object's value (read, not edited: a
                    // protected method writes back every variable it read)
                    // changes nothing.
                    if (references_[shared] == source && !op.nonblocking
                        && !op.transaction_signal && verify_objects_ == nullptr) {
                        return;
                    }
                    if (op.nonblocking || op.transaction_signal
                        || !(references_[shared]->type == value.type)) {
                        fail(member_index, pc,
                            "static kernel shared-value write is not a blocking "
                            "write of its type");
                    }
                    if (verify_objects_ != nullptr) {
                        for (auto& [entry, replay] : *verify_objects_) {
                            if (entry == (shared | reference_entry_bit)) {
                                replay = value;
                                return;
                            }
                        }
                    }
                    references_[shared] = source;
                    note_object_view(shared, member_index, op.source);
                    return;
                }
                if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container
                    && containers_[container_of_object_[container_object_of(member, op.object)]].storage
                        == StaticKernelContainerStorage::dynamic) {
                    // A blocking write of a queue, dynamic, associative or
                    // sparse array the kernel holds (the planner leaves
                    // nonblocking and transaction writes on the host).
                    const auto target = container_of_object_[container_object_of(member, op.object)];
                    if (op.nonblocking || op.transaction_signal
                        || !(containers_[target].type == value.type)) {
                        fail(member_index, pc,
                            "static kernel dynamic container write is not a "
                            "blocking write of its type");
                    }
                    set_dynamic_object_value(target, value);
                    return;
                }
                if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container
                    && containers_[container_of_object_[container_object_of(member, op.object)]].storage
                        == StaticKernelContainerStorage::packed_signal
                    && containers_[container_of_object_[container_object_of(member, op.object)]].type.element_kind
                        == ContainerElementKind::Aggregate) {
                    // A flat aggregate the host bridges to a kernel slot: its
                    // leaves are the slot's fields (the planner leaves
                    // nonblocking and transaction writes on the host).
                    const auto target = container_of_object_[container_object_of(member, op.object)];
                    if (op.nonblocking || op.transaction_signal
                        || !(containers_[target].type == value.type)) {
                        fail(member_index, pc,
                            "static kernel aggregate write is not a blocking write of "
                            "its type");
                    }
                    set_bridged_aggregate_value(target, value, member_index,
                        pc < member.origin.size() ? member.origin[pc] : pc);
                    return;
                }
                if (container_object_of(member, op.object) < container_of_object_.size()
                    && container_of_object_[container_object_of(member, op.object)] != no_container) {
                    // A kernel array (a fixed array of the arena's shape):
                    // changed elements are written as element writes, which
                    // notify its readers (copy_container).
                    const auto target = container_of_object_[container_object_of(member, op.object)];
                    auto& to = containers_[target];
                    if (!(to.type == value.type)
                        || to.count != value.elements.size()) {
                        fail(member_index, pc,
                            "static kernel container copy needs arrays of one type");
                    }
                    if (op.nonblocking) {
                        // `a <= b` (IEEE 1800-2023 10.4.2): the value now,
                        // the array's update in the NBA region.
                        for (std::uint32_t ordinal = 0U; ordinal < to.count; ++ordinal) {
                            push_container_element(target, ordinal,
                                value.elements[ordinal], member_index, pc);
                        }
                        return;
                    }
                    for (std::uint32_t ordinal = 0U; ordinal < to.count; ++ordinal) {
                        const auto& element = value.elements[ordinal];
                        if (!container_element_unchanged(to, ordinal, element)) {
                            write_container_element(to, ordinal, element,
                                member_index, pc);
                        }
                    }
                    return;
                }
                // A write of a host object (the planner keeps the object on
                // the host), as the reference makes it: blocking now,
                // nonblocking from the NBA region.
                impl_.write_object(op, container_object_of(member, op.object), member.vhdl
                        ? ProcessSchedulingDomain::generic
                        : ProcessSchedulingDomain::systemverilog,
                    member.process,
                    pc < member.origin.size() ? member.origin[pc] : pc, value,
                    host_object_sink(member_index));
                if (!op.nonblocking) {
                    host_object_written();
                }
                return;
            }
        }
        if constexpr (std::is_same_v<T, Display>) {
            // An attempt-start report (Display::inert) runs once a library
            // has bound cbAssertionStart (Impl::assertion_starts_bound).
            if (!op.inert || impl_.assertion_starts_bound) {
                behavioral_output(member_index, op.text, op.newline);
            }
        } else if constexpr (std::is_same_v<T, HostRequest>) {
            if (auto* const lane = worker_lane_; lane != nullptr) {
                // A worker's request waits for the leader's replay, at the
                // member's place in the serial order; a request with
                // arguments keeps its member serial (parallel planning).
                LaneOutput output;
                output.kind = LaneOutput::Kind::host_request;
                output.member = member_index;
                output.pc = pc;
                lane->outputs.push_back(std::move(output));
                return;
            }
            std::array<std::optional<std::int64_t>,
                host_request_argument_limit>
                arguments { };
            for (const auto& argument : op.arguments) {
                arguments.at(argument.position)
                    = packed_register(argument.source).known_signed_value();
            }
            impl_.run_host_request(running_process(member_index), op,
                arguments, kernel_now(), kernel_delta());
        } else if constexpr (std::is_same_v<T, FormatDisplay>) {
            if (auto* const lane = worker_lane_;
                lane != nullptr && op.format == OutputFormat::time) {
                // $timeformat may change before the replay reaches it.
                if (impl_.output_hook) {
                    LaneOutput output;
                    output.kind = LaneOutput::Kind::format;
                    output.member = member_index;
                    output.pc = pc;
                    output.newline = op.newline;
                    output.value = packed_register(op.source);
                    lane->outputs.push_back(std::move(output));
                }
                return;
            }
            const auto text = format_display_text(op, packed_register(op.source));
            behavioral_output(member_index, text, op.newline);
        } else if constexpr (std::is_same_v<T, StringDisplay>) {
            const auto text = op.prefix + string_register(op.source).str() + op.suffix;
            behavioral_output(member_index, text, op.newline);
        } else if constexpr (std::is_same_v<T, SystemVerilogScalarBinary>) {
            // Real, shortreal and time arithmetic, comparisons and
            // conversions (IEEE 1800-2023 6.12, 11.3.1), as the reference
            // evaluates them.
            const auto result = systemverilog_scalar_binary_payload(op.operation,
                numeric_register(op.lhs), op.lhs_kind, numeric_register(op.rhs),
                op.rhs_kind, op.result_kind);
            if (!result) {
                fail(member_index, pc,
                    "SystemVerilog scalar binary operation failed (error "
                        + std::to_string(static_cast<unsigned>(result.error))
                        + ", lhs kind "
                        + std::to_string(static_cast<unsigned>(op.lhs_kind))
                        + ", rhs kind "
                        + std::to_string(static_cast<unsigned>(op.rhs_kind)) + ")");
            }
            packed_register(op.destination) = result.value;
        } else if constexpr (std::is_same_v<T, SystemVerilogMath>) {
            if (op.function < SystemVerilogMathFunction::Time) {
                // The math and conversion functions (IEEE 1800-2023 20.5,
                // 20.8), as the reference evaluates them.
                std::optional<PackedLogic4> second;
                if (op.second_width != 0U) {
                    second = numeric_register(op.second);
                }
                const auto result = systemverilog_math_payload(op.function,
                    numeric_register(op.first), op.first_kind, op.first_signed,
                    second ? &*second : nullptr, op.second_kind, op.second_signed);
                if (!result) {
                    fail(member_index, pc,
                        "SystemVerilog math function failed (error "
                            + std::to_string(static_cast<unsigned>(result.error))
                            + ")");
                }
                packed_register(op.destination) = result.value;
                return;
            }
            // $time, $stime and $realtime (IEEE 1800-2017 20.3).
            const auto function = op.function == SystemVerilogMathFunction::Time
                ? SystemVerilogTimeFunction::Time
                : op.function == SystemVerilogMathFunction::Stime
                ? SystemVerilogTimeFunction::Stime
                : SystemVerilogTimeFunction::Realtime;
            const auto value = systemverilog_time_function(function,
                kernel_now(),
                { op.time_unit_femtoseconds, op.time_precision_femtoseconds,
                    impl_.time_format.resolution_femtoseconds });
            if (!value) {
                fail(member_index, pc, "SystemVerilog time query failed");
            }
            const auto encoded
                = op.function == SystemVerilogMathFunction::Realtime
                ? encode_systemverilog_scalar_payload(value.value)
                : systemverilog_scalar_to_packed(value.value,
                      op.function == SystemVerilogMathFunction::Stime ? 32U
                                                                      : 64U,
                      false);
            if (!encoded) {
                fail(member_index, pc, "SystemVerilog time query failed");
            }
            packed_register(op.destination) = member.vhdl
                ? Impl::coerce_value_kind(encoded.value,
                      op.destination < member.register_kinds.size()
                          ? member.register_kinds[op.destination]
                          : ValueKind::logic4)
                : encoded.value;
        } else if constexpr (std::is_same_v<T, TimeDisplay>) {
            if (auto* const lane = worker_lane_; lane != nullptr) {
                if (impl_.output_hook) {
                    LaneOutput output;
                    output.kind = LaneOutput::Kind::time;
                    output.member = member_index;
                    output.pc = pc;
                    output.newline = op.newline;
                    lane->outputs.push_back(std::move(output));
                }
                return;
            }
            behavioral_output(member_index, time_display_text(op), op.newline);
        } else if constexpr (std::is_same_v<T, Assert>) {
            check_assert(member_index, pc, op, packed_register(op.condition));
        } else if constexpr (std::is_same_v<T, RuntimeStringFormat>) {
            // $sformatf with a run-time format string (IEEE 1800-2023
            // 21.3.3), formatted as the reference formats it.
            try {
                string_register(op.destination) = format_runtime_string(op,
                    string_register(op.format).view(),
                    [&](const RuntimeFormatArgument& argument) {
                        return packed_register(argument.value);
                    },
                    [&](const RuntimeFormatArgument& argument) {
                        return string_register(argument.value).str();
                    },
                    kernel_now(), impl_.time_format);
            } catch (const std::exception& error) {
                fail(member_index, pc, error.what());
            }
        } else if constexpr (std::is_same_v<T, Report>) {
            // A VHDL report statement (IEEE 1076-2019 10.9, 10.8), as the
            // reference evaluator emits it.
            // E2 K2: one implementation with KOp::string_report (run_report).
            run_report(member_index, pc, op);
        } else if constexpr (std::is_same_v<T, FileOpen>
            || std::is_same_v<T, FileClose>
            || std::is_same_v<T, FileWriteLiteral>
            || std::is_same_v<T, FileWriteFormatted>
            || std::is_same_v<T, FileWriteString>
            || std::is_same_v<T, FileReadLine>
            || std::is_same_v<T, FileEndOfFile>
            || std::is_same_v<T, FileErrorStatus>
            || std::is_same_v<T, FileScan>
            || std::is_same_v<T, FilePosition>
            || std::is_same_v<T, FileFlush>
            || std::is_same_v<T, FileBinaryRead>) {
            // File input and output (IEEE 1800-2023 21.3, 1076-2019 16.4):
            // the reference's operations on the thread's registers. The file
            // table, the standard streams and string objects are the host's;
            // a member that uses them runs on the leader, in its serial
            // place (the parallel plan treats the step as opaque).
            // E2 K2: one implementation with KOp::file (run_member_file).
            run_member_file(member_index, pc, op);
        } else if constexpr (std::is_same_v<T, MonitorInstall>) {
            // $monitor, $strobe and their file forms (IEEE 1800-2023 21.2.2,
            // 21.2.3, 21.3.2): the host's monitor watches and prints its
            // signals, which the planner keeps host signals.
            std::optional<FileHandle> file_handle;
            if (op.file_handle) {
                MemberFileStorage storage { *this, member_index, pc };
                file_handle = impl_.known_file_handle(storage, *op.file_handle);
                storage.give_back();
            }
            impl_.install_monitor(member.process, op, file_handle);
        } else if constexpr (std::is_same_v<T, MonitorControl>) {
            // $monitoron and $monitoroff (21.2.3).
            impl_.set_monitor_enabled(op.enabled);
        } else if constexpr (std::is_same_v<T, RandomDistribution>) {
            // $dist_* (IEEE 1800-2023 20.14.2): the reference's step on the
            // member's registers; the seed is the caller's inout variable.
            RandomDistributionStep step;
            try {
                step = random_distribution_step(op, packed_register(op.seed),
                    packed_register(op.first),
                    op.second ? &packed_register(*op.second) : nullptr);
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            if (step.warning && impl_.report_hook) {
                impl_.report_hook(member.process, *step.warning,
                    AssertionSeverity::warning, op.source, kernel_now(),
                    kernel_delta());
            }
            const auto store = [&](const RegisterId id, const std::uint32_t value) {
                packed_register(id) = Impl::coerce_value_kind(
                    PackedLogic4::from_aval_bval(32U, value, 0U),
                    id < member.register_kinds.size() ? member.register_kinds[id]
                                                      : ValueKind::logic4);
            };
            store(op.destination, step.value);
            if (step.seed) {
                store(op.seed, *step.seed);
            }
        } else if constexpr (std::is_same_v<T, TimeFormatControl>) {
            // $timeformat (IEEE 1800-2023 20.4.2) sets the host's format in
            // the member's serial place (the parallel plan treats the step
            // as opaque).
            try {
                impl_.apply_time_format(packed_register(op.units),
                    packed_register(op.precision),
                    packed_register(op.minimum_width),
                    string_register(op.suffix).str());
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
        } else if constexpr (std::is_same_v<T, WriteAfter>
            || std::is_same_v<T, WriteAfterSlice>
            || std::is_same_v<T, WriteAfterDynamicSlice>
            || std::is_same_v<T, WriteAfterDynamicPartSlice>
            || std::is_same_v<T, WriteDelayed>
            || std::is_same_v<T, WriteInertial>
            || std::is_same_v<T, WriteInertialSlice>) {
            delayed_host_write(member_index, pc);
        } else if constexpr (std::is_same_v<T, WriteNetDelay>) {
            // An interconnect delay (IEEE 1364-2005 16.2.4): the kernel
            // holds the pending changes per bit and matures them with its
            // timers (net_delay_write), by the algorithm of the reference
            // process (Impl::schedule_net_delay).
            net_delay_write(member_index, pc, op, packed_register(op.source));
        } else if constexpr (std::is_same_v<T, CoverageSample>) {
            // A covergroup sample (IEEE 1800-2023 19.8) into the host's
            // coverage database, as the reference samples it, at the instant
            // of its sampling event (19.3): the kernel's time, which is ahead
            // of the scheduler's in a warped step (docs/engine-v4-semantics.md
            // S10).
            if (!impl_.coverage_sample_hook) {
                fail(member_index, pc, "coverage sampling service is unavailable");
            }
            std::vector<PackedLogic4> actuals;
            actuals.reserve(op.actuals.size());
            for (const auto actual : op.actuals) {
                actuals.push_back(packed_register(actual));
            }
            impl_.coverage_sample_hook(op.instance_identity, actuals,
                op.signed_actuals, op.scalar_kinds, op.enum_values, op.trigger, kernel_now(),
                kernel_delta());
        } else if constexpr (std::is_same_v<T, CoverageQuery>) {
            if (op.kind > CoverageQueryKind::covergroup_instance
                || (op.kind >= CoverageQueryKind::covergroup_type
                    && op.identity.empty())) {
                fail(member_index, pc, "coverage query kind is invalid");
            }
            if (!impl_.coverage_query_hook) {
                fail(member_index, pc, "coverage query service is unavailable");
            }
            auto value = impl_.coverage_query_hook(op);
            if (value.width() != 64U || value.is_logic9()) {
                fail(member_index, pc,
                    "coverage query service returned an invalid real payload");
            }
            packed_register(op.destination) = std::move(value);
        } else if constexpr (std::is_same_v<T, CoverageOption>) {
            if (!impl_.coverage_option_hook) {
                fail(member_index, pc, "coverage option service is unavailable");
            }
            const bool text = support::coverage_option_string(op.option);
            PackedLogic4 value;
            std::string string;
            if (op.write && text) {
                string = string_register(op.text).str();
            } else if (op.write) {
                value = packed_register(op.value);
            }
            if (op.write && op.nonblocking) {
                // `v.option.m <= e` (IEEE 1800-2023 10.4.2): the value
                // evaluated now, set in the time slot's NBA region (4.4.2.6).
                host_object_sink(member_index)(
                    [this, deferred = op, deferred_value = std::move(value),
                        deferred_text = std::move(string)](Scheduler&) mutable {
                        impl_.coverage_option_hook(
                            deferred, deferred_value, deferred_text);
                    });
            } else {
                impl_.coverage_option_hook(op, value, string);
            }
            if (!op.write && text) {
                string_register(op.text) = string;
            } else if (!op.write) {
                if (value.width() != 32U || value.is_logic9()) {
                    fail(member_index, pc,
                        "coverage option service returned an invalid value");
                }
                packed_register(op.value) = std::move(value);
            }
        } else if constexpr (std::is_same_v<T, CoverageControl>
            || std::is_same_v<T, CoverageAccess>) {
            // The coverage system tasks (IEEE 1800-2023 20.14), the host's.
            const auto read = [&](const RegisterId id) -> const PackedLogic4& {
                return packed_register(id);
            };
            // The reference reads std::string operands: copies that live
            // until the operation ends.
            std::deque<std::string> read_texts;
            const auto read_string
                = [&](const StringRegisterId id) -> const std::string& {
                return read_texts.emplace_back(string_register(id).str());
            };
            if constexpr (std::is_same_v<T, CoverageControl>) {
                packed_register(op.destination)
                    = impl_.run_coverage_control(op, read, read_string);
            } else {
                packed_register(op.destination)
                    = impl_.run_coverage_access(op, read, read_string);
            }
        } else if constexpr (std::is_same_v<T, CoverageDatabaseControl>) {
            // $set_coverage_db_name and $load_coverage_db (IEEE 1800-2023
            // 20.14.2, 20.14.3), the host's.
            if (!impl_.coverage_database_control_hook) {
                fail(member_index, pc, "coverage database service is unavailable");
            }
            impl_.coverage_database_control_hook(
                { op.kind, string_register(op.filename).str() });
        } else if constexpr (std::is_same_v<T, SystemCommand>) {
            // $system (IEEE 1800-2023 20.18.1).
            if (!impl_.system_command_hook) {
                fail(member_index, pc, "$system service is unavailable");
            }
            const auto command = op.command
                ? std::optional<std::string_view> { string_register(*op.command).view() }
                : std::nullopt;
            const auto status = impl_.system_command_hook(command);
            if (op.destination) {
                packed_register(*op.destination) = PackedLogic4::from_aval_bval(
                    32U, static_cast<std::uint32_t>(status), 0U);
            }
        } else if constexpr (std::is_same_v<T, EventAlias>) {
            // Event assignment (IEEE 1800-2023 15.5.5.1) of host events
            // (static_kernel_host_signal): the host keeps their identities
            // and trigger history.
            if (owned(op.target.id()) || (op.has_source && owned(op.source.id()))) {
                fail(member_index, pc, "static kernel event alias of a kernel signal");
            }
            if (!impl_.alias_event(op)) {
                fail(member_index, pc, "EventAlias requires named-event variables");
            }
            if (const auto input = input_of_signal_[op.target.id()]; input != no_slot) {
                (void)refresh_input(inputs_[input]);
            }
        } else if constexpr (std::is_same_v<T, EventTriggered>) {
            // .triggered (IEEE 1800-2023 15.5.3) of an event, a host signal:
            // the host stamps each trigger, the kernel's own included.
            packed_register(op.destination) = PackedLogic4(1,
                impl_.event_triggered_now(op.event.id()) ? Logic4::one : Logic4::zero);
        } else if constexpr (std::is_same_v<T, SignalStrengthText>) {
            // %v (IEEE 1800-2023 21.2.1.5) of a host signal: the host holds
            // its drivers and their strengths.
            string_register(op.destination) = impl_.signal_strength_text(
                op.signal.id(), op.offset, op.width);
        } else if constexpr (std::is_same_v<T, ReadStringObject>) {
            // A string variable (IEEE 1800-2023 6.16) is host storage with
            // no events: the member reads and writes it in its serial place.
            string_register(op.destination) = impl_.string_object_storage(op.object);
        } else if constexpr (std::is_same_v<T, WriteStringObject>) {
            if (impl_.package_static_initialization_active) {
                impl_.initialize_package_static_string_object(
                    op.object, string_register(op.source).view(), member.process);
            } else if (op.nonblocking) {
                // `s <= v` updates the string in the NBA region (IEEE
                // 1800-2023 10.4.2, 4.9.4), in execution order with the
                // thread's other nonblocking updates (4.6 b)): the kernel's
                // queue holds it with them.
                queue_string_update(member_index, op.object,
                    string_register(op.source).str());
            } else {
                store_string_object(member_index, op.object,
                    string_register(op.source).view());
            }
        } else if constexpr (std::is_same_v<T, LoadStringConstant>) {
            if (op.value.size() > maximum_string_bytes) {
                fail(member_index, pc, "string literal exceeds the string length limit");
            }
            try {
                (void)systemverilog_string_length(op.value);
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            string_register(op.destination) = op.value;
        } else if constexpr (std::is_same_v<T, CopyStringRegister>) {
            string_register(op.destination) = string_register(op.source);
        } else if constexpr (std::is_same_v<T, CompareStrings>) {
            // The reference evaluator's string equality (IEEE 1800-2023
            // 6.16; VHDL string `=` and `/=` as lowered, 1076-2019 9.2.3).
            bool equal { };
            try {
                equal = systemverilog_string_compare(string_register(op.lhs).view(),
                            string_register(op.rhs).view())
                    == 0;
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            packed_register(op.destination) = PackedLogic4 { 1,
                equal != op.not_equal ? Logic4::one : Logic4::zero };
        } else if constexpr (std::is_same_v<T, StringLength>) {
            std::size_t size { };
            try {
                size = systemverilog_string_length(string_register(op.source).view());
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            packed_register(op.destination) = PackedLogic4::from_aval_bval(
                32, static_cast<std::uint32_t>(size), 0);
        } else if constexpr (std::is_same_v<T, StringIndex>
            || std::is_same_v<T, StringReplaceByte>) {
            constexpr bool read = std::is_same_v<T, StringIndex>;
            auto& text = [&]() -> KernelString& {
                if constexpr (read) {
                    return string_register(op.source);
                } else {
                    return string_register(op.target);
                }
            }();
            std::size_t size { };
            try {
                size = systemverilog_string_length(text.view());
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
            // An unknown, negative or out-of-range index selects no
            // character: a read gives 0, a write changes nothing (6.16).
            const auto& index_value = packed_register(op.index);
            if (index_value.width() == 0U || index_value.width() > 64U) {
                fail(member_index, pc,
                    "string index must be a nonempty value of at most 64 bits");
            }
            const auto word = index_value.low_word();
            std::optional<std::size_t> index;
            if (word.bval == 0U
                && !(op.signed_index && word.width != 0U
                    && ((word.aval >> (word.width - 1U)) & 1U) != 0U)
                && word.aval < size) {
                index = static_cast<std::size_t>(word.aval);
            }
            if constexpr (read) {
                std::uint32_t byte { };
                try {
                    byte = index ? systemverilog_string_at(text.view(), *index) : 0U;
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
                packed_register(op.destination)
                    = PackedLogic4::from_aval_bval(32, byte, 0);
            } else if (index) {
                const auto byte = packed_register(op.source).low_word();
                if (byte.bval != 0U) {
                    fail(member_index, pc, "string replacement byte contains X or Z");
                }
                try {
                    // The reference routine works on a std::string.
                    auto replaced = text.str();
                    systemverilog_string_replace(replaced, *index,
                        static_cast<std::uint32_t>(byte.aval), maximum_string_bytes);
                    text = replaced;
                } catch (const std::exception& error) {
                    fail(member_index, pc, error.what());
                }
            }
        } else if constexpr (std::is_same_v<T, VcdControl>) {
            // $dumpfile, $dumpvars and the other dump controls (IEEE
            // 1800-2023 21.7): the host's VCD observer, which records every
            // signal (the planner keeps them host signals, observe_all).
            if (!impl_.vcd_control_hook) {
                fail(member_index, pc, "VCD control service is unavailable");
            }
            VcdControlEvent event;
            event.kind = op.kind;
            if (op.filename) {
                event.filename = string_register(*op.filename).str();
            }
            if (op.value) {
                const auto converted = packed_register(*op.value).known_unsigned_value();
                if (!converted) {
                    fail(member_index, pc,
                        "VCD control value must be a known unsigned 64-bit integer");
                }
                event.value = *converted;
            }
            impl_.control_vcd(member.process, op, std::move(event));
        } else if constexpr (std::is_same_v<T, ClassStaticMethodCall>) {
            // A static method or DPI function call (IEEE 1800-2023 8.10,
            // 35.5) for the running process, or a VHDL foreign subprogram
            // (IEEE 1076-2019 20.2.1.2, VHPI). An imported DPI call has its
            // site, numbered when the image was built.
            const auto site = pc < member.dpi_site_at.size()
                ? member.dpi_site_at[pc] : no_slot;
            MemberContainerAccess access { *this, member_index, pc };
            // A DPI call names its position for the disable protocol (IEEE
            // 1800-2023 35.9).
            DpiCallProcess::set_position(pc);
            if (const auto* error = site == no_slot
                    ? impl_.run_class_operation(access, op,
                          running_process(member_index))
                    : run_dpi_site(access, op, site,
                          running_process(member_index))) {
                fail(member_index, pc, error);
            }
            access.give_back();
        } else if constexpr (std::is_same_v<T, ClassAllocate>) {
            // The application's class services (IEEE 1800-2023 8.7) on the
            // member's registers, for the running process: a fork child's
            // own (18.14), else the member's.
            MemberContainerAccess access { *this, member_index, pc };
            if (const auto* error = impl_.run_class_operation(access, op,
                    running_process(member_index),
                    impl_.get_process(member.process).cold().design_process,
                    member_program(member_index).name())) {
                fail(member_index, pc, error);
            }
            access.give_back();
        } else if constexpr (std::is_same_v<T, ProcessSelf>) {
            // process::self (IEEE 1800-2023 9.7) of the running thread.
            MemberContainerAccess access { *this, member_index, pc };
            if (running_thread_ == no_slot) {
                fail(member_index, pc, "process::self outside a thread");
            }
            access.write(op.destination, PackedLogic4::from_aval_bval(
                64U, take_handle(running_thread_), 0U));
        } else if constexpr (std::is_same_v<T, ProcessStatusQuery>) {
            MemberContainerAccess access { *this, member_index, pc };
            const auto status = record_status(
                *handle_record(member_index, pc, access.read(op.source)).second);
            if constexpr (std::is_same_v<T, ProcessStatusQuery>) {
                access.write(op.destination, PackedLogic4::from_aval_bval(
                    32U, static_cast<std::uint32_t>(status), 0U));
            } else {
                access.write(op.destination, PackedLogic4::from_aval_bval(1U,
                    status == ProcessStatus::finished
                            || status == ProcessStatus::killed
                        ? 1U : 0U,
                    0U));
            }
        } else if constexpr (std::is_same_v<T, ProcessGetRandState>) {
            // get_randstate, set_randstate and srandom (18.13.3-18.13.5).
            MemberContainerAccess access { *this, member_index, pc };
            auto [id, record]
                = handle_record(member_index, pc, access.read(op.source));
            access.string(op.destination)
                = Impl::encode_random_state(record_random_state(id, *record));
            access.give_back();
        } else if constexpr (std::is_same_v<T, ProcessSetRandState>) {
            MemberContainerAccess access { *this, member_index, pc };
            auto [id, record]
                = handle_record(member_index, pc, access.read(op.source));
            const auto state = Impl::decode_random_state(access.read_string(op.state));
            if (!state) {
                fail(member_index, pc, "process random-state token is malformed");
            }
            record_random_state(id, *record) = *state;
        } else if constexpr (std::is_same_v<T, ProcessSrandom>) {
            MemberContainerAccess access { *this, member_index, pc };
            auto [id, record]
                = handle_record(member_index, pc, access.read(op.source));
            const auto& payload = access.read(op.seed);
            const auto word = payload.low_word();
            if (payload.width() != 32U || word.bval != 0U) {
                fail(member_index, pc,
                    "process srandom seed must be a known 32-bit value");
            }
            record_random_state(id, *record) = static_cast<std::uint32_t>(word.aval);
        } else if constexpr (std::is_same_v<T, StochasticQueueOperation>) {
            // The stochastic analysis queues (20.16) at the kernel's time.
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_stochastic_queue(storage, op, kernel_now());
        } else if constexpr (std::is_same_v<T, ScopeRandomize>) {
            // std::randomize (18.12) on the member's registers.
            MemberRandomizeStorage storage { *this, member_index, pc };
            impl_.run_scope_randomize(storage, pc, op);
        } else if constexpr (std::is_same_v<T, ClassMethodCall>) {
            // A method call (8.6) for the running process.
            MemberContainerAccess access { *this, member_index, pc };
            if (const auto* error = impl_.run_class_operation(access, op,
                    running_process(member_index))) {
                fail(member_index, pc, error);
            }
            access.give_back();
        } else if constexpr (std::is_same_v<T, ClassPropertyRead>
            || std::is_same_v<T, ClassPropertyWrite>
            || std::is_same_v<T, ClassStaticPropertyRead>
            || std::is_same_v<T, ClassStaticPropertyWrite>
            || std::is_same_v<T, ClassPropertyContainerRead>
            || std::is_same_v<T, ClassPropertyContainerWrite>) {
            // Class property reads and writes (8.5, 8.9).
            MemberContainerAccess access { *this, member_index, pc };
            if (const auto* error = impl_.run_class_operation(access, op)) {
                fail(member_index, pc, error);
            }
            access.give_back();
        } else if constexpr (std::is_same_v<T, VhdlAssertApi>
            || std::is_same_v<T, VhdlPslApi>
            || std::is_same_v<T, VhdlPslSample>) {
            // The std.env assertion controls and counts (IEEE 1076-2019
            // 16.5.6), its PSL API (16.5.8) and the PSL sampling (gate BD2
            // F-K-V123), as the compiled body's KOp::vhdl_assert runs them
            // (in the verify replay, the compiled run's recorded results).
            static_cast<void>(op);
            run_dedicated_reference(member_index, pc);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentTime>) {
            // The std.env date and time functions (16.5.5).
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_time(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentTimeToString>) {
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_time_string(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentGetenv>) {
            // GETENV (16.5.6).
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_getenv(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentDirectory>) {
            // The directory functions (16.5.6).
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_directory(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentGetCallPath>) {
            // GET_CALL_PATH and TO_STRING of a call path (16.5.6).
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_get_call_path(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlEnvironmentCallPath>) {
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_environment_call_path(storage, op);
        } else if constexpr (std::is_same_v<T, VhdlReflectionApi>) {
            // The reflection API's mirrors (16.6), the host's table.
            MemberVhdlApiStorage storage { *this, member_index, pc };
            impl_.run_vhdl_reflection_api(storage, op);
        } else if constexpr (std::is_same_v<T, StringReport>) {
            // A VHDL report or assertion with a computed message (IEEE
            // 1076-2019 10.8, 10.9), as the reference emits it.
            // E2 K2: one implementation with KOp::string_report
            // (run_string_report).
            run_string_report(member_index, pc, op, packed_register(op.severity),
                string_register(op.message).str());
        } else if constexpr (std::is_same_v<T, ConcatenateStrings>) {
            std::string result;
            for (const auto operand : op.operands) {
                const auto value = string_register(operand).view();
                if (value.size() > maximum_string_bytes - result.size()) {
                    fail(member_index, pc,
                        "string concatenation exceeds the string length limit");
                }
                result += value;
            }
            string_register(op.destination) = result;
        } else if constexpr (std::is_same_v<T, StringMethod>) {
            // The reference evaluator's execute_string, on the thread's
            // registers. Its routines work on a std::string: the source
            // register takes the copy's value when the routine changed it.
            try {
                auto& source_register = string_register(op.source);
                // The copy a routine that changes its source works on (the
                // formats and putc/itoa); read-only methods use the view.
                std::string source;
                const auto give_back = [&] {
                    if (source_register != source) {
                        source_register = source;
                    }
                };
                const bool dynamic_string_field = op.operation
                    == StringMethodOperator::format_string_dynamic_field;
                const bool dynamic_packed_field = op.operation
                    == StringMethodOperator::format_packed_dynamic_field;
                const bool string_format
                    = op.operation == StringMethodOperator::format_string
                    || dynamic_string_field;
                const bool packed_format
                    = op.operation == StringMethodOperator::format_packed
                    || dynamic_packed_field;
                const bool format = packed_format || string_format
                    || op.operation == StringMethodOperator::format_time
                    || op.operation == StringMethodOperator::format_vhdl_time;
                if (format) {
                    source = source_register.str();
                    auto normalized = op;
                    if (dynamic_string_field || dynamic_packed_field) {
                        const auto width_register = dynamic_string_field
                            ? op.first : op.second;
                        normalized.minimum_width
                            = checked_vhdl_textio_field_width(
                                packed_register(width_register));
                        normalized.operation = dynamic_string_field
                            ? StringMethodOperator::format_string
                            : StringMethodOperator::format_packed;
                    }
                    const auto packed = packed_format
                            || op.operation
                                == StringMethodOperator::format_vhdl_time
                            || (op.operation == StringMethodOperator::format_time
                                && op.time_unit_femtoseconds != 0U)
                        ? packed_register(op.first)
                        : PackedLogic4 { 1, Logic4::zero };
                    execute_string_format(normalized, source, packed,
                        string_format ? string_register(op.argument).view()
                                      : std::string_view { },
                        kernel_now(), impl_.time_format);
                    give_back();
                } else {
                    const auto signed32 = [&](const RegisterId id)
                        -> std::optional<std::int32_t> {
                        const auto word = packed_register(id).low_word();
                        return word.bval == 0
                            ? std::optional<std::int32_t> {
                                  static_cast<std::int32_t>(
                                      static_cast<std::uint32_t>(word.aval)) }
                            : std::nullopt;
                    };
                    const bool compare
                        = op.operation == StringMethodOperator::compare
                        || op.operation == StringMethodOperator::icompare
                        || op.operation == StringMethodOperator::vhdl_logic9_compare
                        || op.operation
                            == StringMethodOperator::vhdl_enumeration_value
                        || op.operation
                            == StringMethodOperator::vhdl_physical_value;
                    const bool element = op.operation
                            == StringMethodOperator::vhdl_composite_element
                        || op.operation
                            == StringMethodOperator::vhdl_character_element
                        || op.operation == StringMethodOperator::vhdl_string_fill;
                    const bool has_first
                        = op.operation == StringMethodOperator::getc
                        || op.operation == StringMethodOperator::putc
                        || op.operation == StringMethodOperator::substr
                        || element
                        || (op.operation >= StringMethodOperator::itoa
                            && op.operation <= StringMethodOperator::realtoa);
                    const bool has_second
                        = op.operation == StringMethodOperator::putc
                        || op.operation == StringMethodOperator::substr
                        || element;
                    const auto first_word = has_first
                        ? std::optional { packed_register(op.first).low_word() }
                        : std::nullopt;
                    const auto argument = compare
                        ? string_register(op.argument).view() : std::string_view { };
                    const auto first = has_first ? signed32(op.first) : std::nullopt;
                    const auto second = has_second ? signed32(op.second) : std::nullopt;
                    const auto first_bits = op.operation == StringMethodOperator::realtoa
                            && first_word && first_word->bval == 0
                        ? std::optional<std::uint64_t> { first_word->aval }
                        : std::nullopt;
                    const auto ticks = op.operation
                                == StringMethodOperator::vhdl_physical_value
                            && op.time_unit_femtoseconds != 0U
                        ? (time_resolution_ != 0U
                                ? time_resolution_
                                : impl_.time_format.resolution_femtoseconds)
                        : 0U;
                    // A method that only reads its source works on the
                    // register's view (as execute_str_method does): no copy
                    // of the text and no compare-back per call.
                    StringMethodResult result;
                    if (string_method_changes_source(op.operation)) {
                        source = source_register.str();
                        result = execute_string_method(op.operation, source,
                            argument, first, second, first_bits, ticks);
                        give_back();
                    } else {
                        result = execute_string_method(op.operation,
                            source_register.view(), argument, first, second,
                            first_bits, ticks);
                    }
                    if (result.integer) {
                        packed_register(op.destination)
                            = PackedLogic4::from_aval_bval(
                                32, *result.integer, 0);
                    }
                    if (result.scalar_bits) {
                        packed_register(op.destination)
                            = PackedLogic4::from_aval_bval(
                                64, *result.scalar_bits, 0);
                    }
                    if (result.string) {
                        string_register(op.string_destination) = *result.string;
                    }
                }
            } catch (const std::exception& error) {
                fail(member_index, pc, error.what());
            }
        } else if constexpr (std::is_same_v<T, PlusArgSelect>) {
            if (op.host_value != 0U) {
                // $reset_count and $reset_value (IEEE 1800-2023 D.8).
                packed_register(op.destination) = PackedLogic4::from_aval_bval(
                    32, static_cast<std::uint32_t>(op.host_value == 1U
                            ? impl_.reset_count_result
                            : impl_.reset_value_result),
                    0);
                return;
            }
            const auto selected = select_plusarg(
                impl_.plusargs, string_register(op.query).view(), op.format_query);
            if (op.selected) {
                string_register(*op.selected) = selected.value_or(std::string_view { });
            }
            packed_register(op.destination) = PackedLogic4::from_aval_bval(
                32, selected ? 1U : 0U, 0);
        } else if constexpr (std::is_same_v<T, RandomValue>) {
            // $urandom, $urandom_range and $random (IEEE 1800-2023 18.13,
            // 20.15) draw from the process's own stream, like the reference
            // evaluator; a fork child's is its thread's (18.14).
            const auto maximum = op.maximum
                ? std::optional<PackedLogic4> { packed_register(*op.maximum) }
                : std::nullopt;
            const auto minimum = op.minimum
                ? std::optional<PackedLogic4> { packed_register(*op.minimum) }
                : std::nullopt;
            packed_register(op.destination) = impl_.random_value(
                *random_state_table()[member_index], op.kind, maximum, minimum);
        } else if constexpr (std::is_same_v<T, CallableFramePush>) {
            if (member.private_frame(op.identity)) {
                save_private_arrays(member, op);
            }
            if (member.frames_elided) {
                return;
            }
            if (op.identity == 0U) {
                fail(member_index, pc, "automatic callable frame identity is zero");
            }
            Member::Frame frame;
            frame.identity = op.identity;
            frame.depth = running_call_depth(member);
            frame.ids.assign(op.packed.begin(), op.packed.end());
            frame.values.reserve(frame.ids.size());
            for (const auto id : frame.ids) {
                const auto& value = packed_register(id);
                frame.bytes += sizeof(PackedLogic4)
                    + value.aval_words().size_bytes()
                    + value.bval_words().size_bytes();
                frame.values.push_back(value);
            }
            save_frame_storage(member_index, pc, op, frame);
            push_frame(member_index, pc, std::move(frame));
            if (const auto thread = running_thread_; member.thread_contexts
                && thread != no_slot && threads_[thread].member == member_index) {
                // The callee may shadow the caller's registers: escaping
                // activations keep the caller's writes since its last
                // suspension.
                store_contexts(thread);
                auto context = std::make_shared<CallableContext>();
                context->identity = op.identity;
                context->ids.assign(op.packed.begin(), op.packed.end());
                context->string_ids.assign(op.strings.begin(), op.strings.end());
                context->container_ids.assign(
                    op.containers.begin(), op.containers.end());
                threads_[thread].contexts.push_back(std::move(context));
            }
        } else if constexpr (std::is_same_v<T, CallableFramePop>) {
            const auto context_thread = member.thread_contexts
                    && running_thread_ != no_slot
                    && threads_[running_thread_].member == member_index
                ? running_thread_
                : no_slot;
            if (context_thread != no_slot) {
                // The activation ends for this thread; fork children still
                // inside it keep its final values (6.21), taken before the
                // frame restores the caller's.
                auto& contexts = threads_[context_thread].contexts;
                if (contexts.empty() || contexts.back()->identity != op.identity) {
                    fail(member_index, pc, "automatic callable context stack mismatch");
                }
                if (contexts.back()->escaping) {
                    store_context(member, *contexts.back());
                }
                contexts.pop_back();
            }
            if (member.private_frame(op.identity)) {
                restore_private_arrays(member_index, pc, op);
            }
            if (member.frames_elided) {
                return;
            }
            std::vector<PackedLogic4> packed;
            for (const auto id : op.preserve_packed) {
                packed.push_back(packed_register(id));
            }
            FrameResults kept;
            auto frame = pop_frame(member_index, pc, op, kept);
            for (std::size_t entry = 0U; entry < frame.ids.size(); ++entry) {
                packed_register(frame.ids[entry]) = std::move(frame.values[entry]);
            }
            if (context_thread != no_slot) {
                // Fork children may have written the escaping activations
                // the frame restore shadowed.
                load_contexts(context_thread, true);
            }
            for (std::size_t entry = 0U; entry < op.preserve_packed.size(); ++entry) {
                packed_register(op.preserve_packed[entry]) = std::move(packed[entry]);
            }
            keep_frame_results(member_index, pc, op, kept);
        } else if constexpr (std::is_same_v<T, LoadMemory>) {
            // $readmemb/$readmemh (IEEE 1800-2023 21.4) into a kernel array:
            // a private one, or the design memory a ReadContainerObject
            // binding aliases. The file loads into the current contents,
            // written back element by element as element writes would be.
            // An I/O error leaves the array as it was (the reference loads
            // a copy and never writes it back). $writememb/$writememh (21.5)
            // write the array's contents. A reference-format register
            // (an associative array, say) is the reference's own value.
            const bool dynamic = member.dynamic_container(op.target);
            const auto index = dynamic ? no_container : container_register(op.target);
            if (!dynamic && index == no_container) {
                fail(member_index, pc, "static kernel container register is not bound");
            }
            const auto bound = [&](const std::optional<RegisterId> source,
                                   const char* role) -> std::optional<std::int32_t> {
                if (!source) {
                    return std::nullopt;
                }
                const auto converted = packed_register(*source).known_signed_value();
                if (!converted
                    || *converted < std::numeric_limits<std::int32_t>::min()
                    || *converted > std::numeric_limits<std::int32_t>::max()) {
                    fail(member_index, pc,
                        std::string { role } + " must be a known 32-bit integral value");
                }
                return static_cast<std::int32_t>(*converted);
            };
            const auto start = bound(op.start,
                op.write ? "write-memory start" : "read-memory start");
            const auto finish = bound(op.finish,
                op.write ? "write-memory finish" : "read-memory finish");
            const auto write_file = [&](const ContainerValue& source) {
                try {
                    impl_.write_memory_file(member.process, string_register(op.path).str(),
                        source, op.hexadecimal, start, finish);
                } catch (const InterpreterError&) {
                    throw;
                } catch (const std::exception& error) {
                    fail(member_index, pc, error.what());
                }
            };
            if (dynamic) {
                MemberContainerAccess access { *this, member_index, pc };
                if (op.write) {
                    write_file(access.read_container(op.target));
                } else {
                    impl_.read_memory_file(member.process, pc, string_register(op.path).str(),
                        access.container(op.target), op.hexadecimal, start, finish);
                }
                access.give_back();
                return;
            }
            auto& container = containers_[index];
            ContainerValue value;
            value.type = container.type;
            value.elements.reserve(container.count);
            for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
                value.elements.push_back(container_element(container, ordinal));
            }
            if (op.write) {
                write_file(value);
                return;
            }
            impl_.read_memory_file(member.process, pc, string_register(op.path).str(), value,
                op.hexadecimal, start, finish);
            for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
                if (!(value.elements[ordinal] == container_element(container, ordinal))) {
                    write_container_element(container, ordinal, value.elements[ordinal],
                        member_index, pc);
                }
            }
        } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
            // The write-back of a binding to its own design memory (the
            // $readmem lowering): the binding aliases the memory, so there
            // is nothing to copy. A private array of the memory's type (a
            // task's output array, IEEE 1800-2023 13.5) is written element by
            // element, as element writes would be; a nonblocking write of one
            // (`a <= b`, 10.4.2) stages its elements for the NBA region.
            if (op.transaction_signal
                || container_object_of(member, op.object) >= container_of_object_.size()
                || container_of_object_[container_object_of(member, op.object)] == no_container) {
                fail(member_index, pc,
                    "static kernel container write is not a write-back of its binding");
            }
            const auto source = container_register(op.source);
            auto& target = containers_[container_of_object_[container_object_of(member, op.object)]];
            if (op.nonblocking) {
                if (source == no_container
                    || containers_[source].object != no_container_object
                    || !(containers_[source].type == target.type)
                    || containers_[source].count != target.count) {
                    fail(member_index, pc,
                        "static kernel container write needs a private array of its type");
                }
                for (std::uint32_t ordinal = 0U; ordinal < target.count; ++ordinal) {
                    push_container_element(container_of_object_[container_object_of(member, op.object)],
                        ordinal, container_element(containers_[source], ordinal),
                        member_index, pc);
                }
            } else if (source == container_of_object_[container_object_of(member, op.object)]) {
                // The write-back of a register that is the object
                // (Member::object_aliases): its element writes were the
                // object's; a dynamic object is published now, as a whole
                // write publishes it.
                if (target.storage == StaticKernelContainerStorage::dynamic) {
                    publish_dynamic_object(source);
                }
            } else if (source != container_of_object_[container_object_of(member, op.object)]) {
                if (source == no_container
                    || containers_[source].object != no_container_object
                    || !(containers_[source].type == target.type)
                    || containers_[source].count != target.count) {
                    fail(member_index, pc,
                        "static kernel container write needs a private array of its type");
                }
                // Arena storage copies its words (it has no readers to
                // notify); a memory held as signals writes the changed
                // elements (copy_container). No element is built for an
                // arena array (each was, twice, per write-back).
                copy_container(container_of_object_[container_object_of(member, op.object)],
                    source, member_index, pc);
            }
        } else if constexpr (std::is_same_v<T, ReadSignal>) {
            // A sampled value (IEEE 1800-2023 16.5.1, 16.9.3) from the
            // host's sampled state; its signals are host signals.
            if (op.kind == SignalReadKind::current && op.ticks == 1U
                && !op.clock && !op.gate) {
                handled = false;
                return;
            }
            MemberAssertionStorage storage { *this, member_index, pc };
            impl_.run_sampled_read(storage, op);
        } else if constexpr (std::is_same_v<T, SvaOperation>) {
            // A concurrent assertion's monitor (16.14), the reference's.
            MemberAssertionStorage storage { *this, member_index, pc };
            impl_.run_sva(storage, op);
        } else {
            handled = false;
        }
    }();
    return handled;
}

Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::behavioral_boundary(const std::uint32_t index,
    const std::uint32_t pc)
{
    return visit_operation([&](const auto& op) {
        return behavioral_boundary_op(index, pc, op);
    }, members_[threads_[index].member].operations()[pc]);
}

template <typename Op>
Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::behavioral_boundary_at(const std::uint32_t index,
    const std::uint32_t pc)
{
    return behavioral_boundary_op(index, pc,
        operation_get<Op>(members_[threads_[index].member].operations()[pc]));
}

const std::array<Interpreter::Impl::StaticKernel::BoundaryStep,
    operation_kind_count>&
Interpreter::Impl::StaticKernel::boundary_steps()
{
    static constexpr auto steps = []<std::size_t... K>(
                                      std::index_sequence<K...>) {
        return std::array<BoundaryStep, operation_kind_count> {
            &StaticKernel::behavioral_boundary_at<OperationKindAt<K>>...
        };
    }(std::make_index_sequence<operation_kind_count>());
    return steps;
}

template <typename Op>
Interpreter::Impl::StaticKernel::Boundary
Interpreter::Impl::StaticKernel::behavioral_boundary_op(const std::uint32_t index,
    const std::uint32_t pc, const Op& op)
{
    const auto member_index = threads_[index].member;
    auto& member = members_[member_index];
    const auto read = [&](const RegisterId reg) -> PackedLogic4 {
        if (member.compiled && !member.generic_mode) {
            const auto& body = *member.compiled;
            if (reg >= body.register_widths.size()) {
                fail(member_index, pc, "invalid register ID");
            }
            const auto width = body.register_widths[reg];
            if (width > 64U && reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
                return wide_value(body, body.registers.data(), reg, ValueKind::logic4);
            }
            if (width > 64U) {
                return body.wide_registers.at(reg);
            }
            return uword_value(body.registers[reg], 0U, width, ValueKind::logic4);
        }
        if (reg >= member.registers.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        return member.registers[reg];
    };
    auto outcome = Boundary::none;
    // process_suspend is raised once the wait (or halt) is registered.
    bool suspend_point = false;
    [&] {
        using T = Op;
        if constexpr (std::is_same_v<T, DebugPoint>) {
            // Debugger plan (also a deoptimized member's reference path):
            // the execution point of a statement, call, wait, assertion or
            // process entry. A requested stop pauses the thread right after
            // it; it resumes at the next operation when the run continues.
            if (debug_point_executable(op.kind)) {
                outcome = debug_point(index, pc) ? Boundary::suspend
                                                 : Boundary::advance;
            }
        } else if constexpr (std::is_same_v<T, WaitFor>) {
            suspend_point = true;
            auto delay = op.delay;
            if (op.source) {
                try {
                    delay = normalized_dynamic_wait_delay(op, read(*op.source));
                } catch (const std::exception& error) {
                    fail(member_index, pc, error.what());
                }
            }
            if (member.vhdl) {
                // IEEE 1076-2019 10.2: the process resumes when the time
                // expires, in the delta after that time's signal updates;
                // `wait for 0 ns` resumes in the next delta cycle.
                threads_[index].deadline.reset();
                threads_[index].timeout_result.reset();
                if (delay == 0U) {
                    ready_thread(index);
                } else {
                    const auto now = kernel_now();
                    // A wait beyond TIME'HIGH never resumes (14.7.5.1).
                    if (delay <= std::numeric_limits<SimulationTick>::max() - now) {
                        vhdl_timers_.push({ now + delay, threads_[index].order,
                            timer_sequence_++, index, threads_[index].epoch });
                    }
                }
            } else if (delay == 0U && member.phase != SchedulerPhase::active) {
                // A region member's #0 resumes in the Inactive region, as the
                // reference's queue_zero_delay_resume schedules it.
                if (member.phase == SchedulerPhase::postponed) {
                    fail(member_index, pc,
                        "static kernel #0 in the Postponed region");
                }
                ready_thread_in(index, SchedulerPhase::inactive);
            } else if (delay == 0U) {
                // #0 resumes in the Inactive region of this time step.
                inactive_threads_.push_back(index);
            } else {
                const auto now = kernel_now();
                // A wait beyond the last representable time never resumes.
                if (delay <= std::numeric_limits<SimulationTick>::max() - now) {
                    timers_.push({ now + delay, threads_[index].order,
                        timer_sequence_++, index, threads_[index].epoch });
                }
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, WaitRegion>) {
            // A later region of this time step (IEEE 1800-2023 4.4.2, 16.4),
            // or the region the thread runs in, where it continues after
            // the processes already queued there.
            suspend_point = true;
            // The kernel's start activation runs the time-zero threads, which
            // the reference runs in the Active region (IEEE 1800-2023 4.5).
            const auto current = impl_.scheduler.current_phase().value_or(
                SchedulerPhase::active);
            if (op.phase < current) {
                fail(member_index, pc,
                    "WaitRegion must target a later scheduler region");
            }
            ready_thread_in(index, op.phase);
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, WaitOn>) {
            suspend_point = true;
            auto& entries = wait_entries_;
            entries.clear();
            // A contextual program's wait on a slot waits on the
            // activation's actual (REPLAN R3 step 4c).
            const auto slots = member.wait_slots.find(pc);
            for (std::size_t entry = 0U; entry < op.signals.size(); ++entry) {
                const auto slot = slots != member.wait_slots.end()
                    ? slots->second[entry] : no_slot;
                entries.push_back({ slot != no_slot && slot < member.bound_signals.size()
                        ? member.bound_signals[slot] : op.signals[entry].id(),
                    op.edges.empty() ? EdgeKind::any : op.edges[entry] });
            }
            wait_on(index, entries);
            if (member.vhdl) {
                auto& thread = threads_[index];
                if (!op.timeout) {
                    thread.deadline.reset();
                    thread.timeout_result.reset();
                } else {
                    const auto now = kernel_now();
                    if (op.timeout_origin) {
                        // A re-wait of a wait-until condition keeps the
                        // deadline its first wait established (10.2).
                        if (!thread.deadline) {
                            fail(member_index, pc,
                                "WaitOn timeout rearm has no matching active deadline");
                        }
                    } else {
                        auto timeout = *op.timeout;
                        if (op.timeout_source) {
                            // A runtime TIME timeout (10.2); the lowering
                            // has already rejected a negative value.
                            WaitFor scale;
                            scale.delay = 1U;
                            scale.source = op.timeout_source;
                            scale.source_width = op.timeout_source_width;
                            scale.source_signed = true;
                            try {
                                timeout = normalized_dynamic_wait_delay(
                                    scale, read(*op.timeout_source));
                            } catch (const std::exception& error) {
                                fail(member_index, pc, error.what());
                            }
                        }
                        if (timeout
                            > std::numeric_limits<SimulationTick>::max() - now) {
                            fail(member_index, pc,
                                "simulation time overflow in WaitOn timeout");
                        }
                        thread.deadline = now + timeout;
                    }
                    thread.timeout_result = op.timeout_result;
                    if (*thread.deadline <= now) {
                        ready_thread(index);
                    } else {
                        vhdl_timers_.push({ *thread.deadline, thread.order,
                            timer_sequence_++, index, thread.epoch });
                    }
                }
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, EventArrayElement>) {
            // The element of a named-event array a run-time index selects
            // (IEEE 1800-2023 7.4, 15.5), a host signal (the planner keeps
            // the array's events on the host); an invalid index selects
            // none (7.4.6).
            const auto signal = event_array_element_signal(op, read(op.index));
            if (signal && owned(*signal)) {
                fail(member_index, pc,
                    "static kernel event-array element of a kernel signal");
            }
            switch (op.operation) {
            case EventArrayOperation::wait:
                // `@(e[i])` (9.4.2): without an element it never resumes.
                suspend_point = true;
                if (signal) {
                    auto& entries = wait_entries_;
                    entries.clear();
                    entries.push_back({ *signal, EdgeKind::any });
                    wait_on(index, entries);
                }
                outcome = Boundary::suspend;
                break;
            case EventArrayOperation::trigger:
            case EventArrayOperation::trigger_nonblocking:
                // `-> e[i]` and `->> e[i]` (15.5.1), as the host's update
                // of a named event.
                if (signal) {
                    auto value = unary_not(read_signal(*signal));
                    if (op.operation == EventArrayOperation::trigger) {
                        write_host(member_index, *signal, std::move(value),
                            std::nullopt, true,
                            SignalUpdateDomain::systemverilog_active);
                    } else if (op.delay) {
                        schedule_host_after(member_index, *signal,
                            std::move(value), std::nullopt,
                            SignalUpdateDomain::systemverilog_nba, *op.delay);
                    } else {
                        write_host(member_index, *signal, std::move(value),
                            std::nullopt, false,
                            SignalUpdateDomain::systemverilog_nba);
                    }
                }
                outcome = Boundary::advance;
                break;
            case EventArrayOperation::object:
                // The host's object for the event (15.5.5).
                if (!op.destination) {
                    fail(member_index, pc,
                        "EventArrayElement event object has no destination");
                }
                set_thread_register(member_index, pc, *op.destination,
                    PackedLogic4::from_aval_bval(64,
                        signal ? impl_.named_event_object(*signal) : 0U, 0));
                outcome = Boundary::advance;
                break;
            case EventArrayOperation::triggered:
                // `e[i].triggered` (15.5.3): the host stamps each trigger.
                if (!op.destination) {
                    fail(member_index, pc,
                        "EventArrayElement triggered state has no destination");
                }
                set_thread_register(member_index, pc, *op.destination,
                    PackedLogic4(1, signal && impl_.event_triggered_now(*signal)
                            ? Logic4::one : Logic4::zero));
                outcome = Boundary::advance;
                break;
            }
        } else if constexpr (std::is_same_v<T, WaitSensitivity>) {
            suspend_point = true;
            wait_on(index, member.wait_sensitivity);
            if (member.vhdl) {
                threads_[index].deadline.reset();
                threads_[index].timeout_result.reset();
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, WaitForever>) {
            suspend_point = true;
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, WaitFork>) {
            // wait fork (IEEE 1800-2023 9.6.1): until the thread's live
            // children end; without any, the reference requeues the process
            // in the current region (queue_current), which the next round is.
            suspend_point = true;
            if (only_detached_children(index)) {
                ready_thread(index);
            } else {
                threads_[index].waiting_children = true;
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, MailboxCreate>
            || std::is_same_v<T, MailboxPut> || std::is_same_v<T, MailboxGet>
            || std::is_same_v<T, MailboxNum> || std::is_same_v<T, SemaphoreCreate>
            || std::is_same_v<T, SemaphoreGet> || std::is_same_v<T, SemaphorePut>
            || std::is_same_v<T, DynamicEvent>) {
            // Mailboxes, semaphores and dynamic events (IEEE 1800-2023
            // 15.3-15.5) over the host's tables, as the reference runs them;
            // a blocked thread waits until a put, get or trigger resumes it.
            MemberSynchronizationClient client { *this, index, pc };
            const auto result = impl_.run_synchronization(client,
                member.operations()[pc]);
            if (result == Impl::SynchronizationResult::waiting) {
                suspend_point = true;
                outcome = Boundary::suspend;
            } else {
                outcome = Boundary::advance;
            }
        } else if constexpr (std::is_same_v<T, ProcessAwait>) {
            // await (IEEE 1800-2023 9.7): until the process ends; an ended
            // one requeues the thread in the current region (queue_current).
            suspend_point = true;
            auto [id, record] = handle_record(member_index, pc, read(op.source));
            if (!record->ended && record->thread == index) {
                fail(member_index, pc, "a process cannot await itself");
            }
            if (record->ended) {
                ready_thread(index);
            } else {
                record->awaiting.emplace_back(index, threads_[index].epoch);
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, ProcessKill>) {
            // kill (9.7): the process and its fork descendants end, also
            // those of one that has ended; then, as for the reference's
            // boundary, the thread requeues in the current region.
            suspend_point = true;
            auto [id, record] = handle_record(member_index, pc, read(op.source));
            if (!record->ended) {
                const auto target = record->thread;
                cancel_thread_descendants(target);
                kill_thread(target);
            } else if (const auto slot = record->thread; slot != no_slot
                && threads_[slot].ended_record && threads_[slot].order == id
                && threads_[slot].generation == record->generation) {
                cancel_thread_descendants(slot);
            }
            if (threads_[index].alive) {
                ready_thread(index);
                outcome = Boundary::suspend;
            } else {
                outcome = Boundary::killed;
            }
        } else if constexpr (std::is_same_v<T, Yield>) {
            // Resume in the active region of the next delta (the
            // reference's queue_next_delta).
            suspend_point = true;
            yield_wakes_.push_back({ index, threads_[index].epoch,
                impl_.scheduler.now(), impl_.scheduler.delta() });
            impl_.queue_next_delta(host_process_);
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, ProcessSuspend>) {
            // suspend (9.7): the process stops until resumed; then, as for
            // the reference's boundary, a caller that is not itself
            // suspended requeues in the current region.
            suspend_point = true;
            auto [id, record] = handle_record(member_index, pc, read(op.source));
            if (!record->ended && !threads_[record->thread].suspended) {
                const auto status = record_status(*record);
                auto& target = threads_[record->thread];
                target.suspended_running = status == ProcessStatus::running;
                target.suspended_wake = false;
                target.suspended = true;
            }
            if (!threads_[index].suspended) {
                ready_thread(index);
            }
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, ProcessResume>) {
            // resume (9.7): a suspended process runs again if it was running
            // or a wake reached it meanwhile; the caller continues.
            suspend_point = true;
            auto [id, record] = handle_record(member_index, pc, read(op.source));
            if (!record->ended && threads_[record->thread].suspended) {
                auto& target = threads_[record->thread];
                target.suspended = false;
                const bool runnable = target.suspended_wake || target.suspended_running;
                target.suspended_wake = false;
                target.suspended_running = false;
                if (runnable) {
                    ready_thread(record->thread);
                }
            }
            outcome = Boundary::advance;
        } else if constexpr (std::is_same_v<T, DisableFork>) {
            // disable fork (9.6.3), as the reference's DisableFork: every
            // descendant, the process then requeued in the current region;
            // or the children of one named fork, the process continuing.
            if (op.deferred_reports && !op.site) {
                // A deferred assertion flush point (16.4.2): the live
                // children of this thread's deferred Forks are its pending
                // reports; they end with their descendants and the thread
                // goes on.
                const auto& operations = members_[member_index].operations();
                for (const auto child : live_children(index)) {
                    const auto site = threads_[child].fork_site;
                    if (site == static_kernel_detail::no_slot
                        || site >= operations.size()) {
                        continue;
                    }
                    const auto* const fork
                        = fsim::runtime::simir::operation_get_if<Fork>(
                            &operations[site]);
                    if (fork != nullptr && fork->deferred_report
                        && threads_[child].alive
                        && deferred_report_pending(operations, *fork,
                            threads_[child].pc,
                            impl_.scheduler.current_phase().value_or(
                                SchedulerPhase::active))) {
                        cancel_thread_descendants(child);
                        kill_thread(child);
                    }
                }
                outcome = Boundary::advance;
            } else if (!op.site) {
                suspend_point = true;
                // A pending clocking drive is not a subprocess: with one
                // live, only the other children end, with their descendants.
                const auto children = live_children(index);
                if (std::ranges::none_of(children, [&](const std::uint32_t child) {
                        return threads_[child].detached;
                    })) {
                    cancel_thread_descendants(index);
                } else {
                    for (const auto child : children) {
                        if (!threads_[child].detached && threads_[child].alive) {
                            cancel_thread_descendants(child);
                            kill_thread(child);
                        }
                    }
                }
                ready_thread(index);
                outcome = Boundary::suspend;
            } else {
                disable_fork_site(index, static_cast<std::uint32_t>(*op.site));
                outcome = threads_[index].alive ? Boundary::advance
                                                : Boundary::killed;
            }
        } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
            // An invocation of a program that may suspend the thread (gate
            // BF P1), or one whose activation parked at a STOP while it ran
            // directly (park_stopped_activation: the thread waits for it);
            // another runs as the thread's step.
            if (subprogram_suspends(op.callee)
                || threads_[index].awaited_activation != no_slot
                || (op.callee < subprogram_stops_.size() && subprogram_stops_[op.callee] != 0U)) {
                outcome = invoke_boundary(index, pc, op);
                suspend_point = outcome == Boundary::wait_invocation;
            }
        } else if constexpr (std::is_same_v<T, ReturnSubprogram>) {
            // The end of a shared subprogram program's activation: its
            // thread ends, and invoke_subprogram copies the results back.
            // The invoking process goes on: no suspension point.
            subprogram_returned_ = true;
            outcome = Boundary::finish;
        } else if constexpr (std::is_same_v<T, Halt>) {
            suspend_point = true;
            outcome = Boundary::finish;
            if (op.program_exit) {
                // $exit (IEEE 1800-2023 24.7) ends the program's threads,
                // this one among them.
                const auto& owner = members_[member_index].program_owner;
                if (!owner) {
                    fail(member_index, pc,
                        "$exit requires a SystemVerilog program owner");
                }
                exit_program(*owner);
                if (!threads_[index].alive) {
                    outcome = Boundary::killed;
                }
            }
        } else if constexpr (std::is_same_v<T, ForkEnd>) {
            suspend_point = true;
            outcome = Boundary::finish;
        } else if constexpr (std::is_same_v<T, Stop>) {
            if (op.status) {
                const auto value = read(*op.status).known_signed_value();
                if (!value) {
                    fail(member_index, pc,
                        "STD.ENV simulator status is not a known signed INTEGER");
                }
                impl_.simulator_status = *value;
            } else {
                impl_.simulator_status.reset();
            }
            impl_.stopped_by_design = true;
            impl_.finish_in_final = impl_.finish_in_final || impl_.finals_ran;
            if (warp_time_) {
                // The host reaches the warped time step first, then stops.
                schedule_stop_at(*warp_time_);
            } else {
                impl_.scheduler.request_stop();
            }
            stopped_ = true;
            // The process halts here, as the reference's does at $finish.
            suspend_point = true;
            outcome = Boundary::finish;
        } else if constexpr (std::is_same_v<T, Pause>) {
            // $stop (IEEE 1800-2023 20.2) suspends the simulation at a safe
            // boundary: the host run ends as stopped, nothing is finished,
            // and the process resumes after the $stop when the run
            // continues.
            if (op.status) {
                const auto value = read(*op.status).known_signed_value();
                if (!value) {
                    fail(member_index, pc,
                        "STD.ENV simulator status is not a known signed INTEGER");
                }
                impl_.simulator_status = *value;
            } else {
                impl_.simulator_status.reset();
            }
            if (warp_time_) {
                schedule_stop_at(*warp_time_);
            } else {
                impl_.scheduler.request_stop();
                // As debug_stop: the host is requeued in this region so the
                // continued run activates the kernel and the paused thread
                // resumes there.
                impl_.queue_current(host_process_);
            }
            stopped_ = true;
            paused_thread_ = index;
            // A $stop in a final procedure leaves the simulation paused
            // although it has finished (the reference's paused_in_final).
            impl_.paused_in_final = impl_.paused_in_final
                || members_[member_index].final_block;
            outcome = Boundary::suspend;
        } else if constexpr (std::is_same_v<T, DisableBlock>) {
            outcome = op.scopes.empty() ? disable_block(index, pc, op)
                                        : disable_named_scope(index, pc, op.scopes);
        } else if constexpr (std::is_same_v<T, Fork>) {
            if (const auto filter = impl_.fork_spawn_filter;
                !op.branches.empty() && filter) {
                // The host may refuse the children (a disabled concurrent
                // assertion's attempts); the thread then requeues, as for
                // the reference's spawn_fork.
                if (impl_.fork_spawn_filter_observes) {
                    impl_.prepare_callback_observation();
                }
                if (!(*filter)(member.process)) {
                    suspend_point = true;
                    ready_thread(index);
                    outcome = Boundary::suspend;
                    return;
                }
            }
            if (op.branches.empty()) {
                // A fork without branches (IEEE 1800-2023 9.3.2) completes at
                // once; as for the reference's boundary, the thread requeues
                // in the current region.
                suspend_point = true;
                ready_thread(index);
                outcome = Boundary::suspend;
                return;
            }
            std::uint32_t group = no_slot;
            if (op.join != ForkJoinKind::none) {
                if (!free_fork_groups_.empty()) {
                    group = free_fork_groups_.back();
                    free_fork_groups_.pop_back();
                } else {
                    group = static_cast<std::uint32_t>(fork_groups_.size());
                    fork_groups_.emplace_back();
                }
                fork_groups_[group] = ForkGroup { index, op.join,
                    static_cast<std::uint32_t>(op.branches.size()), false };
            }
            for (const auto branch : op.branches) {
                const auto child
                    = spawn_thread(member_index, branch, index, group, pc,
                        op.isolate_register_frame);
                threads_[child].detached = op.detached;
                ready_thread(child);
            }
            outcome = op.join == ForkJoinKind::none ? Boundary::advance
                                                    : Boundary::suspend;
            suspend_point = op.join != ForkJoinKind::none;
        }
    }();
    (void)op;
    if (suspend_point && debug_points_) {
        debug_suspend(index, pc);
    }
    return outcome;
}

bool Interpreter::Impl::StaticKernel::debug_point(
    const std::uint32_t thread_index, const std::uint32_t pc)
{
    // The writes of the statements before this point are complete: their
    // changes reach the observers before the point does.
    flush_debug_writes();
    auto& thread = threads_[thread_index];
    auto& member = members_[thread.member];
    // A frame or constructor point only informs the foreign observers: the
    // debugger's notion of where the thread is stays at its last statement.
    const auto* const probe_point
        = operation_get_if<DebugPoint>(&member.operations()[pc]);
    const bool probe_only = probe_point != nullptr
        && (probe_point->kind == DebugPointKind::frame_entry
            || probe_point->kind == DebugPointKind::frame_exit
            || probe_point->kind == DebugPointKind::class_constructed
            || probe_point->kind == DebugPointKind::assertion_pass
            || probe_point->kind == DebugPointKind::assertion_fail
            || probe_point->kind == DebugPointKind::call_value
            || probe_point->kind == DebugPointKind::block_exit);
    if (!probe_only) {
        thread.last_point = pc;
        thread.last_point_member = no_slot;
        member.debug_pc = pc;
    }
    member.debug_reached_pc = pc;
    if (member.debug_hit.size() != member.operations().size()) {
        member.debug_hit.assign(member.operations().size(), 0U);
    }
    if (std::exchange(member.debug_hit[pc], std::uint8_t { 1 }) == 0U) {
        // A newly reached statement may have made more registers written.
        member.debug_defined_pc = no_slot;
    }
    if (!impl_.execution_point_hook) {
        return false;
    }
    const auto* const point = probe_point;
    if (point == nullptr) {
        return false;
    }
    // The kinds map as the reference evaluator maps them
    // (simir_execution_boundaries.cpp).
    auto kind = ExecutionPointKind::statement;
    switch (point->kind) {
    case DebugPointKind::statement:
        kind = ExecutionPointKind::statement;
        break;
    case DebugPointKind::call:
        kind = ExecutionPointKind::call;
        break;
    case DebugPointKind::wait:
        kind = ExecutionPointKind::wait;
        break;
    case DebugPointKind::assertion:
        kind = ExecutionPointKind::assertion;
        break;
    case DebugPointKind::process_entry:
        kind = ExecutionPointKind::process_entry;
        break;
    case DebugPointKind::call_return:
        kind = ExecutionPointKind::call_return;
        break;
    case DebugPointKind::frame_entry:
        kind = ExecutionPointKind::frame_start;
        break;
    case DebugPointKind::frame_exit:
        kind = ExecutionPointKind::frame_end;
        break;
    case DebugPointKind::class_constructed:
        kind = ExecutionPointKind::object_created;
        break;
    case DebugPointKind::assertion_pass:
        kind = ExecutionPointKind::assertion_pass;
        break;
    case DebugPointKind::assertion_fail:
        kind = ExecutionPointKind::assertion_fail;
        break;
    case DebugPointKind::call_value:
        kind = ExecutionPointKind::call_value;
        break;
    case DebugPointKind::block_exit:
        kind = ExecutionPointKind::block_exit;
        break;
    case DebugPointKind::block_entry:
        return false;
    }
    const auto instruction = static_cast<InstructionIndex>(
        pc < member.origin.size() ? member.origin[pc] : pc);
    // A member is a design process: its runtime and design ids agree; a fork
    // child has an id of its own.
    // A program member's point names the program and its activation (gate
    // BF P1): its tables describe the frame.
    const auto frame_program = point_frame_program(thread.member);
    impl_.notify_execution_point(
        thread.debug_process != no_slot ? thread.debug_process : member.process,
        member.process,
        frame_program ? member_program(thread.member) : program_of(member),
        instruction, kind,
        point->source, point->scope.str(), point->callee.str(), std::nullopt,
        point, frame_program ? &*frame_program : nullptr);
    if (probe_only || !impl_.scheduler.stop_requested()) {
        return false;
    }
    debug_stop(thread_index);
    return true;
}

void Interpreter::Impl::StaticKernel::debug_suspend(
    const std::uint32_t thread_index, const std::uint32_t pc)
{
    if (!impl_.execution_point_hook) {
        return;
    }
    const auto& thread = threads_[thread_index];
    const auto& member = members_[thread.member];
    SourceLocation source;
    std::string scope;
    const auto& last = thread.last_point_member != no_slot
        ? members_[thread.last_point_member] : member;
    if (thread.last_point < last.operations().size()) {
        if (const auto* point = operation_get_if<DebugPoint>(
                &last.operations()[thread.last_point])) {
            source = point->source;
            scope = point->scope.str();
        }
    }
    const auto instruction = static_cast<InstructionIndex>(
        pc < member.origin.size() ? member.origin[pc] : pc);
    impl_.notify_execution_point(
        thread.debug_process != no_slot ? thread.debug_process : member.process,
        member.process, program_of(member), instruction,
        ExecutionPointKind::process_suspend, source, scope);
    if (impl_.scheduler.stop_requested() && !impl_.stopped_by_design) {
        // The thread is already registered as waiting: only the run stops.
        // ($finish stops the run itself.)
        debug_stop(no_slot);
    }
}

void Interpreter::Impl::StaticKernel::debug_stop(const std::uint32_t paused)
{
    // The kernel stops like a design $stop (Pause): its drain loops end at
    // `stopped_`, ready threads stay ready, and `paused` resumes first. The
    // host process is requeued in this region so that the next run
    // activates the kernel again without waiting for an event.
    debug_stopped_ = true;
    stopped_ = true;
    if (paused != no_slot) {
        paused_thread_ = paused;
    }
    impl_.queue_current(host_process_);
}

bool Interpreter::Impl::StaticKernel::debug_member(
    const ProcessId process) const noexcept
{
    // Every member serves its process's locals (a registered or
    // combinational member's as well as a thread's), on the tier it runs.
    return std::ranges::any_of(members_, [&](const Member& member) {
        return member.process == process;
    });
}

PackedLogic4 Interpreter::Impl::StaticKernel::debug_register(
    const ProcessId process, const RegisterId reg,
    const std::size_t width, const std::size_t newer_activations,
    const bool written_here, const DebugFrameProgram& frame) const
{
    const auto target = debug_frame_target(process, frame);
    const auto found = members_.begin() + target.member;
    const auto& member = *found;
    if (width == 0U) {
        // A null array (IEEE 1076-2019 5.3.2.2) has no elements to leave
        // uninitialized; the reference shows it empty.
        return PackedLogic4 { };
    }
    if (target.state != nullptr) {
        // An activation set aside: its frame is in the state it keeps.
        if (newer_activations != 0U) {
            throw std::logic_error {
                "the saved frames of an invoking activation cannot be read"
            };
        }
        return saved_register(target.member, *target.state, reg, width);
    }
    // A value read at the probe point right after the operation that wrote
    // it (a system function's result) is defined by construction.
    if (!written_here && !debug_register_defined(member, reg)) {
        throw std::logic_error { "SimIR debug local has not been initialized" };
    }
    if (newer_activations != 0U) {
        // Entering an automatic callable again saves the registers of the
        // activation it shadows (CallableFramePush), so the saved values of
        // the frames that list this register, newest first, are those of the
        // activations before the current one. Frames of an acyclic call
        // chain are elided: it has no outer activation of one callable.
        // The frames a compiled body holds are in its own stack, which the
        // reference's list gets only when the body is left.
        const auto* frames = &member.frames.storage();
        std::vector<Member::Frame> compiled_frames;
        if (member.compiled && !member.generic_mode
            && member.compiled->frame_stack_base != 0U) {
            const auto& body = *member.compiled;
            compiled_frames = member.frames.storage();
            export_compiled_frames(
                static_cast<std::uint32_t>(found - members_.begin()), body,
                body.registers, body.frame_entries.entries,
                body.registers[body.frame_stack_base].a, compiled_frames);
            frames = &compiled_frames;
        }
        auto remaining = newer_activations;
        for (auto held = frames->rbegin(); held != frames->rend();
             ++held) {
            const auto saved = std::ranges::find(held->ids, reg);
            if (saved == held->ids.end() || --remaining != 0U) {
                continue;
            }
            auto outer = held->values[static_cast<std::size_t>(
                saved - held->ids.begin())];
            if (outer.width() != width) {
                throw std::logic_error {
                    "SimIR debug local has not been initialized"
                };
            }
            return outer;
        }
        throw std::logic_error { "SimIR debug local has no outer activation" };
    }
    PackedLogic4 value;
    // The reference registers hold a member's state until its first compiled
    // run (a registered or combinational member's first run is
    // reference-evaluated) and in generic mode.
    if (member.compiled && !member.generic_mode
        && !(member.fresh && member.kind != StaticKernelMemberKind::behavioral)) {
        const auto& body = *member.compiled;
        if (reg >= body.register_widths.size()
            || body.register_widths[reg] == 0U) {
            throw std::logic_error { "SimIR debug local has not been initialized" };
        }
        // The register's own kind and its 'U' and weak masks: a VHDL local
        // holds nine-value elements.
        auto exact = exact_register(body,
            static_cast<std::uint32_t>(found - members_.begin()), reg);
        if (!exact) {
            throw std::logic_error { "SimIR debug local has not been initialized" };
        }
        value = std::move(*exact);
    } else {
        if (reg >= member.registers.size()) {
            throw std::out_of_range { "invalid SimIR register ID" };
        }
        value = member.registers[reg];
    }
    if (value.width() != width) {
        throw std::logic_error { "SimIR debug local has not been initialized" };
    }
    return value;
}

Interpreter::Impl::StaticKernel::DebugFrameTarget
Interpreter::Impl::StaticKernel::debug_frame_target(
    const ProcessId process, const DebugFrameProgram& frame) const
{
    if (!frame.subprogram) {
        // The process's own frame: its member (a program member names the
        // invoking process only while it runs).
        const auto found = std::ranges::find_if(members_, [&](const Member& member) {
            return member.process == process && member.subprogram == no_slot;
        });
        if (found == members_.end()) {
            throw std::logic_error { "debug process is not a kernel member" };
        }
        return { static_cast<std::uint32_t>(found - members_.begin()), nullptr };
    }
    if (frame.activation_depth == 0U
        || frame.activation_depth > live_activations_.size()) {
        throw std::logic_error { "SimIR debug frame's activation has returned" };
    }
    const auto at = std::size_t { frame.activation_depth } - 1U;
    const auto& entry = live_activations_[at];
    if (members_[entry.member].subprogram != *frame.subprogram) {
        throw std::logic_error { "SimIR debug frame names another program" };
    }
    if (entry.state != nullptr) {
        return { entry.member, entry.state };
    }
    // A later activation of the same member set this one's state aside.
    for (auto later = at + 1U; later < live_activations_.size(); ++later) {
        if (live_activations_[later].member == entry.member) {
            if (live_activations_[later].set_aside == nullptr) {
                throw std::logic_error { "SimIR debug frame has no registers" };
            }
            return { entry.member, live_activations_[later].set_aside };
        }
    }
    return { entry.member, nullptr };
}

std::optional<DebugFrameProgram>
Interpreter::Impl::StaticKernel::point_frame_program(
    const std::uint32_t member) const
{
    const auto subprogram = members_[member].subprogram;
    if (subprogram == no_slot) {
        return std::nullopt;
    }
    for (auto at = live_activations_.size(); at-- > 0U;) {
        if (live_activations_[at].member == member) {
            DebugFrameProgram frame;
            frame.subprogram = static_cast<SubprogramId>(subprogram);
            frame.activation_depth = static_cast<std::uint32_t>(at + 1U);
            return frame;
        }
    }
    return std::nullopt;
}

PackedLogic4 Interpreter::Impl::StaticKernel::saved_register(
    const std::uint32_t member, const SubprogramActivationState& state,
    const RegisterId reg, const std::size_t width) const
{
    const auto& owner = members_[member];
    PackedLogic4 value;
    if (state.generic_mode || !owner.compiled) {
        if (reg >= state.reference.size()) {
            throw std::out_of_range { "invalid SimIR register ID" };
        }
        value = state.reference[reg];
    } else {
        const auto& body = *owner.compiled;
        if (reg >= body.register_widths.size() || body.register_widths[reg] == 0U
            || state.registers.size() != body.registers.size()) {
            throw std::logic_error { "SimIR debug local has not been initialized" };
        }
        if (body.register_widths[reg] > 64U
            && !(reg < body.wide_base.size() && body.wide_base[reg] != 0U)) {
            if (reg >= state.wide.size()) {
                throw std::logic_error { "SimIR debug local has not been initialized" };
            }
            value = state.wide[reg];
        } else {
            value = register_operand(body, state.registers.data(), member, 0U, reg);
        }
    }
    if (value.width() != width) {
        throw std::logic_error { "SimIR debug local has not been initialized" };
    }
    return value;
}

void Interpreter::Impl::StaticKernel::write_saved_register(
    const std::uint32_t member, SubprogramActivationState& state,
    const RegisterId reg, const PackedLogic4& value)
{
    auto& owner = members_[member];
    if (state.generic_mode || !owner.compiled) {
        if (reg >= state.reference.size()) {
            throw std::out_of_range { "invalid SimIR register ID" };
        }
        state.reference[reg] = value;
        return;
    }
    auto& body = *owner.compiled;
    if (reg >= body.register_widths.size()
        || body.register_widths[reg] != value.width()
        || state.registers.size() != body.registers.size()) {
        throw std::invalid_argument { "invalid SimIR scalar debug-local payload" };
    }
    if (value.width() > 64U
        && !(reg < body.wide_base.size() && body.wide_base[reg] != 0U)) {
        state.wide.at(reg) = value;
        return;
    }
    write_exact_register(body, state.registers.data(), reg, value);
}

std::optional<ProcessId> Interpreter::Impl::StaticKernel::debug_owner(
    const ProcessId process) const noexcept
{
    if (const auto child = debug_children_.find(process);
        child != debug_children_.end()) {
        return members_[child->second].process;
    }
    if (debug_member(process)) {
        return process;
    }
    return std::nullopt;
}

std::optional<std::vector<InstructionIndex>>
Interpreter::Impl::StaticKernel::call_sites(const ProcessId process)
{
    if (member_of_process_.empty()) {
        member_of_process_.reserve(members_.size());
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            member_of_process_.emplace_back(members_[member].process, member);
        }
        std::ranges::sort(member_of_process_);
    }
    const auto found = std::ranges::lower_bound(member_of_process_,
        std::pair { process, std::uint32_t { 0U } });
    if (found == member_of_process_.end() || found->first != process) {
        return std::nullopt;
    }
    const auto& state = members_[found->second];
    std::vector<InstructionIndex> sites;
    const auto add = [&](const InstructionIndex return_target) {
        if (return_target != 0U) {
            sites.push_back(return_target - 1U);
        }
    };
    if (!state.call_stack.empty()) {
        for (const auto entry : state.call_stack) {
            add(entry);
        }
    } else if (state.compiled && state.compiled->call_stack_base != 0U) {
        // A compiled body keeps its call stack in its own entries.
        const auto& body = *state.compiled;
        const auto depth = body.registers[body.call_stack_base].a;
        for (std::size_t entry = 0U;
             entry < depth && entry < body.call_entries.capacity; ++entry) {
            add(static_cast<InstructionIndex>(body.call_entries.entries[entry]));
        }
    }
    return sites;
}

ContainerValue Interpreter::Impl::StaticKernel::debug_container_register(
    const ProcessId process, const ContainerRegisterId reg,
    const DebugFrameProgram& frame) const
{
    const auto target = debug_frame_target(process, frame);
    if (target.state != nullptr) {
        if (reg >= target.state->containers.size()
            || !target.state->containers[reg]) {
            throw std::logic_error { "SimIR debug container local is unbound" };
        }
        return *target.state->containers[reg];
    }
    const auto found = members_.begin() + target.member;
    if (found->dynamic_container(reg)) {
        return *found->dynamic_containers[reg];
    }
    if (found == members_.end() || reg >= found->container_registers.size()
        || found->container_registers[reg] == no_container) {
        throw std::logic_error { "SimIR debug container local is unbound" };
    }
    // Kernel containers are fixed packed or scalar arrays, or queues and
    // dynamic arrays: element ordinal order is the reference value's
    // element order.
    const auto& container = containers_[found->container_registers[reg]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        return static_kernel_detail::dynamic_value(
            dynamic_headers_[container.dynamic_header], container.type);
    }
    ContainerValue value;
    value.type = container.type;
    value.elements.reserve(container.count);
    for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
        value.elements.push_back(container_element(container, ordinal));
    }
    return value;
}

void Interpreter::Impl::StaticKernel::debug_write_saved_register(
    const ProcessId process, const RegisterId reg, const PackedLogic4& value,
    const std::size_t newer_activations)
{
    const auto found = std::ranges::find_if(members_, [&](const Member& member) {
        return member.process == process;
    });
    if (found != members_.end()) {
        // The frames below are read and written in the body and the
        // threads' stacks alike.
        spill_resident_stack(static_cast<std::uint32_t>(found - members_.begin()));
    }
    if (found == members_.end()) {
        throw std::logic_error { "debug process is not a kernel member" };
    }
    auto remaining = newer_activations;
    if (found->compiled && !found->generic_mode
        && found->compiled->frame_stack_base != 0U) {
        // The frames of a compiled body are pairs of words in its own stack
        // (export_compiled_frames lays them out): the saved value of a
        // register of up to 64 bits is the pair of its item, and the pair of
        // its shadow item holds the unknown and weak masks.
        auto& body = *found->compiled;
        const auto pairs = body.registers[body.frame_stack_base].a;
        const auto* const words = body.frame_entries.entries;
        std::vector<std::pair<std::uint64_t, const CompiledBody::FrameSave*>>
            stack;
        for (std::uint64_t at = 0U; at < pairs;) {
            const auto identity = static_cast<std::uint32_t>(words[2U * at]);
            const CompiledBody::FrameSave* save = nullptr;
            for (const auto& candidate : body.frame_saves) {
                if (candidate.identity == identity
                    && (save == nullptr
                        || candidate.item_end - candidate.item_begin
                            > save->item_end - save->item_begin)) {
                    save = &candidate;
                }
            }
            if (save == nullptr || at + save->pairs > pairs) {
                break;
            }
            stack.emplace_back(at, save);
            at += save->pairs;
        }
        for (auto frame = stack.rbegin(); frame != stack.rend(); ++frame) {
            const auto& save = *frame->second;
            bool listed = false;
            for (auto item = save.register_begin; item < save.register_end;
                 ++item) {
                listed = listed
                    || (body.frame_registers[item] & 0x7fffffffU) == reg;
            }
            if (!listed || --remaining != 0U) {
                continue;
            }
            if (reg >= body.register_widths.size()
                || body.register_widths[reg] != value.width()) {
                throw std::invalid_argument { "invalid SimIR debug-local payload" };
            }
            const std::uint64_t base = frame->first;
            // The words are in the running body's stack and in the stack of
            // the thread the body resumes from (a probe stops a thread
            // between activations: behavioral_run loads the body's stack
            // from the thread's).
            const auto store = [&](const std::uint64_t pair,
                                   const std::uint64_t a,
                                   const std::uint64_t b) {
                body.frame_entries.entries[2U * pair] = a;
                body.frame_entries.entries[2U * pair + 1U] = b;
                for (auto& thread : threads_) {
                    if (!thread.alive
                        || thread.member != static_cast<std::uint32_t>(
                               found - members_.begin())
                        || thread.stack.empty()) {
                        continue;
                    }
                    const auto first = 1U + thread.stack.front().a;
                    if (thread.stack.front().b == pairs
                        && first + pair < thread.stack.size()) {
                        thread.stack[first + pair] = { a, b };
                    }
                }
            };
            if (value.width() > 64U) {
                // A wide register's chunks (and masks) are consecutive words
                // of the register file from its storage index: the value is
                // laid over a copy of the file, and the words of the frame's
                // item for it are stored.
                if (reg >= body.wide_base.size() || body.wide_base[reg] == 0U) {
                    throw std::logic_error {
                        "SimIR debug local has no writable outer activation"
                    };
                }
                const auto index = body.wide_base[reg] & ~wide_unknown_flag;
                const CompiledBody::FrameItem* wide_item = nullptr;
                for (auto item = save.item_begin; item < save.item_end; ++item) {
                    if (body.frame_items[item].index == index) {
                        wide_item = &body.frame_items[item];
                    }
                }
                if (wide_item == nullptr) {
                    throw std::logic_error {
                        "SimIR debug local has no writable outer activation"
                    };
                }
                auto image = body.registers;
                set_wide_value(body, image.data(), reg, value);
                for (std::uint32_t chunk = 0U; chunk < wide_item->count;
                     ++chunk) {
                    store(base + 1U + wide_item->offset + chunk,
                        image[index + chunk].a, image[index + chunk].b);
                }
                return;
            }
            const auto uword = exact_uword(value);
            const CompiledBody::FrameItem* value_item = nullptr;
            const CompiledBody::FrameItem* shadow_item = nullptr;
            for (auto item = save.item_begin; item < save.item_end; ++item) {
                const auto& entry = body.frame_items[item];
                if (entry.index == reg) {
                    value_item = &entry;
                } else if (body.shadow_base != 0U
                    && entry.index == body.shadow_base + reg) {
                    shadow_item = &entry;
                }
            }
            if (!uword || value_item == nullptr
                || (shadow_item == nullptr
                    && (uword->unknown | uword->weak) != 0U)) {
                throw std::logic_error {
                    "SimIR debug local has no writable outer activation"
                };
            }
            store(base + 1U + value_item->offset, uword->value.a,
                uword->value.b);
            if (shadow_item != nullptr) {
                store(base + 1U + shadow_item->offset, uword->unknown,
                    body.weak != 0U ? uword->weak : 0U);
            }
            return;
        }
        throw std::logic_error { "SimIR debug local has no outer activation" };
    }
    for (auto frame = found->frames.rbegin(); frame != found->frames.rend(); ++frame) {
        const auto saved = std::ranges::find(frame->ids, reg);
        if (saved == frame->ids.end() || --remaining != 0U) {
            continue;
        }
        auto& outer = frame->values[static_cast<std::size_t>(saved - frame->ids.begin())];
        if (outer.width() != value.width()) {
            throw std::invalid_argument { "invalid SimIR debug-local payload" };
        }
        outer = value;
        return;
    }
    throw std::logic_error { "SimIR debug local has no outer activation" };
}

void Interpreter::Impl::StaticKernel::debug_write_register(
    const ProcessId process, const RegisterId reg, const PackedLogic4& value,
    const DebugFrameProgram& frame)
{
    const auto target = debug_frame_target(process, frame);
    if (target.state != nullptr) {
        // An activation set aside gets the value back when it runs again.
        write_saved_register(target.member, *target.state, reg, value);
        return;
    }
    const auto found = members_.begin() + target.member;
    auto& member = *found;
    if (member.kind != StaticKernelMemberKind::behavioral) {
        // A registered or combinational member: its reference registers and
        // its compiled ones are kept coherent (set_member_register), with the
        // register's own kind.
        if (member.compiled && reg < member.compiled->register_widths.size()
            && member.compiled->register_widths[reg] != 0U
            && member.compiled->register_widths[reg] != value.width()) {
            throw std::invalid_argument {
                "invalid SimIR scalar debug-local payload"
            };
        }
        set_member_register(
            static_cast<std::uint32_t>(found - members_.begin()), reg, value);
        return;
    }
    if (member.compiled && !member.generic_mode) {
        auto& body = *member.compiled;
        if (reg >= body.register_widths.size()
            || body.register_widths[reg] != value.width()) {
            throw std::invalid_argument {
                "invalid SimIR scalar debug-local payload"
            };
        }
        // With the register's 'U' and weak masks (a VHDL variable holds
        // nine-value elements).
        if (value.width() > 64U && !(reg < body.wide_base.size()
                && body.wide_base[reg] != 0U)) {
            (void)body.wide_registers.at(reg);
        }
        write_exact_register(body, nullptr, reg, value);
        // Two-state code assumes known registers; recheck before using it.
        member.registers_known = false;
        return;
    }
    if (reg >= member.registers.size()) {
        throw std::out_of_range { "invalid SimIR register ID" };
    }
    member.registers[reg] = Impl::coerce_value_kind(value,
        reg < member.register_kinds.size() ? member.register_kinds[reg]
                                           : ValueKind::logic4);
}

std::string Interpreter::Impl::StaticKernel::debug_string_register(
    const ProcessId process, const StringRegisterId reg,
    const std::size_t newer_activations, const DebugFrameProgram& frame) const
{
    const auto target = debug_frame_target(process, frame);
    if (target.state != nullptr) {
        if (newer_activations != 0U || reg >= target.state->strings.size()) {
            throw std::logic_error { "SimIR debug string local is unavailable" };
        }
        return target.state->strings[reg].str();
    }
    const auto found = members_.begin() + target.member;
    if (reg >= found->strings.size()) {
        throw std::logic_error { "SimIR debug string local is unavailable" };
    }
    if (newer_activations != 0U) {
        // The strings of an outer activation are in the frames the newer
        // ones saved on entry (the runtime's part of a frame that lists
        // strings, also for a compiled body).
        auto remaining = newer_activations;
        for (auto held = found->frames.rbegin(); held != found->frames.rend();
             ++held) {
            const auto saved = std::ranges::find(held->string_ids, reg);
            if (saved == held->string_ids.end() || --remaining != 0U) {
                continue;
            }
            return held->strings[static_cast<std::size_t>(
                saved - held->string_ids.begin())].str();
        }
        throw std::logic_error { "SimIR debug string local has no outer activation" };
    }
    return found->strings[reg].str();
}

void Interpreter::Impl::StaticKernel::debug_write_container_register(
    const ProcessId process, const ContainerRegisterId reg,
    const ContainerValue& value, const DebugFrameProgram& frame)
{
    const auto target = debug_frame_target(process, frame);
    if (target.state != nullptr) {
        if (reg >= target.state->containers.size()) {
            throw std::logic_error { "SimIR debug container local is unbound" };
        }
        target.state->containers[reg] = std::make_shared<ContainerValue>(value);
        return;
    }
    const auto found = members_.begin() + target.member;
    if (found->dynamic_container(reg)) {
        found->dynamic_containers[reg] = std::make_shared<ContainerValue>(value);
        return;
    }
    // A kernel array is written element by element, as the reference value
    // orders them.
    if (reg >= found->container_registers.size()
        || found->container_registers[reg] == no_container) {
        throw std::logic_error { "SimIR debug container local is unbound" };
    }
    auto& container = containers_[found->container_registers[reg]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        if (!(value.type == container.type)) {
            throw std::logic_error {
                "SimIR debug container local has another type"
            };
        }
        static_kernel_detail::assign_dynamic_value(
            dynamic_headers_[container.dynamic_header], value);
        return;
    }
    if (value.elements.size() != container.count) {
        throw std::logic_error {
            "SimIR debug container local has another element count"
        };
    }
    const auto member = static_cast<std::uint32_t>(found - members_.begin());
    for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
        if (!(value.elements[ordinal] == container_element(container, ordinal))) {
            write_container_element(
                container, ordinal, value.elements[ordinal], member, 0U);
        }
    }
}

void Interpreter::Impl::StaticKernel::debug_write_string_register(
    const ProcessId process, const StringRegisterId reg,
    const std::string_view value, const std::size_t newer_activations,
    const DebugFrameProgram& frame)
{
    const auto target = debug_frame_target(process, frame);
    if (target.state != nullptr) {
        if (newer_activations != 0U || reg >= target.state->strings.size()) {
            throw std::logic_error { "SimIR debug string local is unavailable" };
        }
        target.state->strings[reg] = value;
        return;
    }
    const auto found = members_.begin() + target.member;
    if (reg >= found->strings.size()) {
        throw std::logic_error { "SimIR debug string local is unavailable" };
    }
    if (newer_activations != 0U) {
        auto remaining = newer_activations;
        for (auto held = found->frames.rbegin(); held != found->frames.rend();
             ++held) {
            const auto saved = std::ranges::find(held->string_ids, reg);
            if (saved == held->string_ids.end() || --remaining != 0U) {
                continue;
            }
            held->strings[static_cast<std::size_t>(
                saved - held->string_ids.begin())] = value;
            return;
        }
        throw std::logic_error { "SimIR debug string local has no outer activation" };
    }
    found->strings[reg] = value;
}

void Interpreter::Impl::StaticKernel::run_thread(const std::uint32_t index)
{
    // A program thread with a parked activation runs on that activation's
    // state (gate BF P1).
    if (threads_[index].parked_activation != no_slot && !threads_[index].suspended) {
        resume_parked_activation(index);
        return;
    }
    run_thread_body(index);
}

void Interpreter::Impl::StaticKernel::run_thread_body(const std::uint32_t index)
{
    if (threads_[index].suspended) {
        // A suspended process holds the wake until it is resumed (IEEE
        // 1800-2023 9.7), as the reference's execute does.
        threads_[index].suspended_wake = true;
        return;
    }
    // (A program thread resuming is part of the invoking process.)
    if (debug_points_ && impl_.execution_point_hook
        && std::exchange(threads_[index].entered, true)
        && members_[threads_[index].member].subprogram == no_slot) {
        notify_thread(index, ExecutionPointKind::thread_enter);
    }
    if (observe_pending_) [[unlikely]] {
        observe_pending_units();
    }
    const auto member_index = threads_[index].member;
    auto& member = members_[member_index];
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta();
        if (warp_time_) {
            std::cerr << " warp=" << *warp_time_;
        }
        std::cerr << " thread " << impl_.processes.program_view(member.process).name()
                  << '\n';
    }
    struct RunningThread {
        std::uint32_t& running;
        std::uint32_t saved;
        RunningThread(std::uint32_t& value, const std::uint32_t thread) noexcept
            : running(value)
            , saved(value)
        {
            running = thread;
        }
        ~RunningThread() { running = saved; }
        RunningThread(const RunningThread&) = delete;
        RunningThread& operator=(const RunningThread&) = delete;
    } running { running_thread_, index };
    // A fork child draws from its own stream (18.14): while it runs, the
    // state lives in random_live_ for generated code (KOp::random).
    struct ThreadRandom {
        StaticKernel& kernel;
        std::uint32_t thread;
        std::uint32_t member;
        std::uint32_t generation;
        bool child;
        std::uint64_t* saved_state { };
        std::uint64_t saved_live { };
        std::uint32_t saved_thread { };
        ThreadRandom(StaticKernel& owner, const std::uint32_t index)
            : kernel(owner)
            , thread(index)
            , member(owner.threads_[index].member)
            , generation(owner.threads_[index].generation)
            , child(owner.threads_[index].parent != no_slot)
        {
            if (!child) {
                return;
            }
            static_cast<void>(kernel.random_state_table());
            saved_state = kernel.random_states_[member];
            saved_live = kernel.random_live_[member];
            saved_thread = kernel.random_live_thread_[member];
            kernel.random_live_[member] = kernel.threads_[thread].random_state;
            kernel.random_live_thread_[member] = thread;
            kernel.random_states_[member] = &kernel.random_live_[member];
        }
        ~ThreadRandom()
        {
            if (!child) {
                return;
            }
            // The slot may have been reused once the thread ended.
            if (kernel.threads_[thread].generation == generation) {
                kernel.threads_[thread].random_state = kernel.random_live_[member];
            }
            kernel.random_live_[member] = saved_live;
            kernel.random_live_thread_[member] = saved_thread;
            kernel.random_states_[member] = saved_state;
        }
        ThreadRandom(const ThreadRandom&) = delete;
        ThreadRandom& operator=(const ThreadRandom&) = delete;
    } thread_random { *this, index };
    // KOp::sva_report rows name the running thread's process.
    struct ThreadProcess {
        std::int64_t& word;
        std::int64_t saved;
        ThreadProcess(std::int64_t& value, const std::int64_t process) noexcept
            : word(value)
            , saved(value)
        {
            word = process;
        }
        ~ThreadProcess() { word = saved; }
        ThreadProcess(const ThreadProcess&) = delete;
        ThreadProcess& operator=(const ThreadProcess&) = delete;
    } thread_process { sva_thread_process_,
        static_cast<std::int64_t>(
            ((static_cast<std::uint64_t>(threads_[index].member) + 1U) << 32U)
            | static_cast<std::uint64_t>(threads_[index].order)) };
    // The member's call stack and automatic frames belong to the running
    // thread; registers and strings are shared by all of its threads.
    member.call_stack.swap(threads_[index].call_stack);
    member.frames.swap(threads_[index].frames);
    std::swap(member.frame_bytes, threads_[index].frame_bytes);
    member.saved_arrays.swap(threads_[index].saved_arrays);
    member.saved_array_marks.swap(threads_[index].saved_array_marks);
    // An isolated child runs with its own frame; the shared one is restored
    // when it parks.
    std::optional<CallableContext> shared_frame;
    if (const auto& isolated = threads_[index].isolated) {
        shared_frame = whole_frame(member);
        load_context(member, *isolated);
    }
    if (member.thread_contexts) {
        load_contexts(index);
    }
    if (threads_[index].timeout_result) {
        // A VHDL wait with timeout resumed: the result register tells the
        // timeout from an event (an event at the deadline counts as the
        // timeout, as for the reference evaluator).
        auto& waiting = threads_[index];
        const auto reg = *waiting.timeout_result;
        const bool timed_out = waiting.deadline
            && *waiting.deadline <= kernel_now();
        if (member.compiled && !member.generic_mode) {
            // A compiled body keeps its own register file.
            set_thread_register(member_index, waiting.pc, reg,
                PackedLogic4::from_msb_string(timed_out ? "1" : "0"));
        } else {
            if (reg >= member.registers.size()) {
                fail(member_index, waiting.pc, "invalid register ID");
            }
            member.registers[reg] = Impl::coerce_value_kind(
                PackedLogic4::from_msb_string(timed_out ? "1" : "0"),
                reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                   : ValueKind::logic4);
        }
        waiting.timeout_result.reset();
    }
    // Mailbox values delivered while the thread waited (15.4), in the
    // order the puts delivered them.
    for (auto& result : threads_[index].delivered.empty()
             ? threads_[index].delivered
             : std::exchange(threads_[index].delivered, { })) {
        if (result.destination) {
            set_thread_register(member_index, threads_[index].pc,
                *result.destination, result.value);
        } else if (result.string_destination) {
            if (*result.string_destination >= member.strings.size()) {
                fail(member_index, threads_[index].pc,
                    "invalid string register ID");
            }
            member.strings[*result.string_destination] = result.text;
        } else if (result.container_destination) {
            if (!member.dynamic_container(*result.container_destination)) {
                fail(member_index, threads_[index].pc,
                    "invalid container register ID");
            }
            member.dynamic_containers[*result.container_destination]
                = std::make_shared<ContainerValue>(std::move(result.container));
        }
    }
    auto pc = threads_[index].pc;
    const auto size = static_cast<std::uint32_t>(member.operations().size());
    const auto park = [&](const std::uint32_t resume) {
        if (member.thread_contexts) {
            store_contexts(index);
        }
        if (shared_frame) {
            store_context(member, *threads_[index].isolated);
            load_context(member, *shared_frame);
        }
        auto& thread = threads_[index];
        member.call_stack.swap(thread.call_stack);
        member.frames.swap(thread.frames);
        std::swap(member.frame_bytes, thread.frame_bytes);
        member.saved_arrays.swap(thread.saved_arrays);
        member.saved_array_marks.swap(thread.saved_array_marks);
        thread.pc = resume;
    };
    // An invoked program halted (invoke_subprogram): the thread ends at
    // the invocation.
    try {
    for (;;) {
        if (pc >= size) {
            park(pc);
            fail(member_index, pc, "behavioral thread left its operation stream");
        }
        auto outcome = Boundary::none;
        if (threads_[index].awaited_activation != no_slot) {
            // Back at the invocation whose activation it waited for.
            outcome = behavioral_boundary(index, pc);
        } else if (member.compiled && !member.generic_mode) {
            const auto stopped_at = run_behavioral_compiled(index, pc);
            if (!stopped_at) {
                // Deoptimized: the member continues on the reference
                // evaluator from the returned position.
                pc = deopt_resume_;
                continue;
            }
            pc = *stopped_at;
            // Native code named the suspension's boundary helper; the
            // kernel bytecode tier did not.
            if (auto* helper = std::exchange(behavioral_boundary_helper_, nullptr)) {
                outcome = static_cast<Boundary>(
                    reinterpret_cast<std::uint32_t (*)(void*, std::uint32_t,
                        std::uint32_t)>(helper)(this, index, pc));
            } else {
                outcome = behavioral_boundary(index, pc);
            }
        } else if (const auto stopped = [&] {
                       // Native operation-tier code from `pc` to the next
                       // suspension or finish.
                       const auto outer = std::exchange(operation_tier_thread_, index);
                       const auto result = run_operation_tier(member_index, pc, true);
                       operation_tier_thread_ = outer;
                       return result;
                   }()) {
            if (*stopped != operation_tier_stop) {
                pc = *stopped;
                continue;
            }
            pc = operation_tier_pc_;
            outcome = operation_tier_boundary_;
        } else {
            outcome = behavioral_boundary(index, pc);
            if (outcome == Boundary::none) {
                const InterpretingScope scope { *this, member.compiled
                        ? InterpretedCause::generic_mode
                        : InterpretedCause::thread };
                const HeldContainerLoan held_containers { *this, member_index };
                if (behavioral_step(member_index, pc)) {
                    ++pc;
                } else {
                    pc = step_generic(member_index, pc);
                }
                continue;
            }
        }
        switch (outcome) {
        case Boundary::none:
            fail(member_index, pc, "behavioral thread stopped at a non-boundary");
        case Boundary::advance:
            ++pc;
            // An observer attached at this point (a statement callback
            // hooked a variable): the thread goes on in the hooked code.
            if (observe_pending_) [[unlikely]] {
                observe_pending_units();
            }
            continue;
        case Boundary::suspend:
            // A debugger plan: the writes of the thread's last statement
            // land before another thread runs.
            flush_debug_writes();
            park(pc + 1U);
            return;
        case Boundary::finish:
            flush_debug_writes();
            park(pc);
            finish_thread(index);
            return;
        case Boundary::redirect:
            // A disable ended the block the thread runs in.
            pc = redirect_pc_;
            continue;
        case Boundary::killed:
            // A disable ended the thread (its fork group already counts it).
            flush_debug_writes();
            park(pc);
            release_thread(index);
            return;
        case Boundary::wait_invocation:
            // It resumes at the invocation (invoke_boundary).
            flush_debug_writes();
            park(pc);
            return;
        }
    }
    } catch (const SubprogramHalted&) {
        flush_debug_writes();
        park(pc);
        finish_thread(index);
    }
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::run_behavioral_compiled(
    const std::uint32_t index, const std::uint32_t start)
{
    const auto member_index = threads_[index].member;
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    auto& thread = threads_[index];
    // The body's call stack (its depth word in the register file, the
    // return targets in its growable store) holds the running thread's
    // return targets. A thread that ran the body last finds them there
    // (Thread::stack_resident); another thread's go back to it first.
    if (body.call_stack_base != 0U && thread.stack_resident
        && member.resident_thread == index) {
        thread.stack_resident = false;
        member.resident_thread = no_slot;
    } else if (body.call_stack_base != 0U) {
        spill_resident_stack(member_index);
        const auto base = body.call_stack_base;
        body.registers[base] = { thread.stack.empty() ? 0U : thread.stack.front().a, 0U };
        if (thread.stack.size() > 1U) {
            body.call_entries.reserve(thread.stack.size() - 1U);
        }
        const auto depth = thread.stack.empty() ? 0U : thread.stack.front().a;
        for (std::size_t entry = 1U; entry <= depth && entry < thread.stack.size();
             ++entry) {
            body.call_entries.entries[entry - 1U] = thread.stack[entry].a;
        }
        if (body.frame_stack_base != 0U) {
            // The thread's frames follow its return targets (one register-file
            // pair per word; the first word's `b` counts them).
            const auto pairs = thread.stack.empty() ? 0U : thread.stack.front().b;
            body.registers[body.frame_stack_base] = { pairs, 0U };
            if (pairs != 0U) {
                body.frame_entries.reserve(2U * pairs);
                for (std::uint64_t pair = 0U; pair < pairs; ++pair) {
                    const auto word = thread.stack[1U + depth + pair];
                    body.frame_entries.entries[2U * pair] = word.a;
                    body.frame_entries.entries[2U * pair + 1U] = word.b;
                }
            }
        }
    }
    // FSIM_KERNEL_VERIFY: the activation's start, for its replay below, and
    // the shadow that records the compiled run's effects outside the slots.
    std::optional<VerifyThreadState> verify_before;
    // (Constructed for a verified run only.)
    std::optional<VerifyShadow> verify_shadow;
    // A member that runs inside another member's verified run (a call
    // the replay makes) gives the outer run its shadow back.
    struct ShadowReset {
        VerifyShadow*& pointer;
        VerifyShadow* const saved;
        ~ShadowReset() { pointer = saved; }
    } const shadow_reset { shadow_, shadow_ };
    const bool verify_candidate = verify_ && !member.generic_mode
        && verify_thread_skip_reason(member_index) == nullptr;
    const bool verify_this = verify_candidate && verify_thread_sampled(member_index);
    if (verify_candidate && !verify_this) {
        // A sampled-out activation runs unrecorded: inside another member's
        // verified run (a subprogram activation it invokes) its operations
        // are its own, never the outer run's records (shadow_ comes back at
        // shadow_reset), as a verified one records into its own shadow.
        shadow_ = nullptr;
    }
    if (verify_this) {
        verify_before.emplace();
        verify_before->registers = body.registers;
        verify_before->containers = native_container_values(member);
        verify_before->objects = native_object_values(member);
        verify_before->strings = member.strings;
        const auto note_string_object = [&](const StringObjectId id) {
            if (std::ranges::none_of(verify_before->string_objects,
                    [&](const auto& entry) { return entry.first == id; })) {
                verify_before->string_objects.emplace_back(
                    id, impl_.string_object_storage(id));
            }
        };
        for (const auto& inst : body.code) {
            if (inst.op == KOp::str
                && static_cast<static_kernel_detail::StrOp>(inst.sub)
                    == static_kernel_detail::StrOp::write_object) {
                note_string_object(static_cast<StringObjectId>(inst.imm_a));
            }
        }
        for (const auto& operation : member.operations()) {
            if (const auto* const scan = operation_get_if<FileScan>(&operation)) {
                for (const auto& conversion : scan->conversions) {
                    if (conversion.target.kind == InputScanTargetKind::string_object) {
                        note_string_object(conversion.target.id);
                    }
                }
            }
        }
        verify_before->random = *random_state_table()[member_index];
        verify_before->system_seed = impl_.system_random_seed;
        verify_before->time_format = impl_.time_format;
        if (body.call_stack_base != 0U) {
            const auto depth = body.registers[body.call_stack_base].a;
            verify_before->stack.assign(body.call_entries.entries,
                body.call_entries.entries + depth);
            if (body.frame_stack_base != 0U) {
                verify_before->frame_pairs = body.registers[body.frame_stack_base].a;
                verify_before->frames.assign(body.frame_entries.entries,
                    body.frame_entries.entries + 2U * verify_before->frame_pairs);
            }
        }
        verify_before->wide = body.wide_registers;
        verify_before->arena = verify_arena_copy();
        verify_before->marks = write_marks_;
        verify_before->writes = writes_.count;
        verify_before->generic = pending_generic_.size();
        verify_before->elements = nba_.size();
        // The thread's own (run_thread swapped them into the member).
        verify_before->saved_arrays = member.saved_arrays.storage();
        verify_before->saved_array_marks = member.saved_array_marks.storage();
        verify_before->runtime_frames = member.frames.storage();
        shadow_ = &verify_shadow.emplace();
    }
    run_behavioral_code(member_index, start);
    if (scratch().pending_deopt) {
        const auto deopt = *scratch().pending_deopt;
        scratch().pending_deopt.reset();
        // Counted as a member's deoptimization is (handle_deopt).
        ++interpreted_deopts_;
        if (verify_before) {
            ++verify_skipped_deopted_activations_;
        }
        if (profile_) {
            ++profile_deopts_;
        }
        // Every thread of this member continues on the reference evaluator:
        // move the compiled registers and this thread's stack into the
        // member's reference state.
        sync_behavioral_registers(member_index, deopt.executed ? deopt.keep
                                                               : no_slot);
        if (body.call_stack_base != 0U) {
            const auto depth = body.registers[body.call_stack_base].a;
            member.call_stack.clear();
            for (std::uint64_t entry = 0U; entry < depth; ++entry) {
                member.call_stack.push_back(static_cast<InstructionIndex>(
                    body.call_entries.entries[entry]));
            }
            if (body.frame_stack_base != 0U) {
                // The compiled frames continue as the reference's.
                const auto pairs = body.registers[body.frame_stack_base].a;
                export_compiled_frames(member_index, body, body.registers,
                    body.frame_entries.entries, pairs, member.frames);
                member.frame_bytes = 0U;
                for (const auto& frame : member.frames) {
                    member.frame_bytes += frame.bytes;
                }
                body.registers[body.frame_stack_base] = { };
            }
        }
        // Other threads of the member suspended in compiled code carry
        // their return targets in compiled form.
        for (std::uint32_t other = 0U; other < threads_.size(); ++other) {
            auto& state = threads_[other];
            if (other == index || !state.alive || state.member != member_index) {
                continue;
            }
            state.call_stack.clear();
            for (std::size_t entry = 1U;
                 entry < state.stack.size() && entry <= state.stack.front().a;
                 ++entry) {
                state.call_stack.push_back(
                    static_cast<InstructionIndex>(state.stack[entry].a));
            }
            state.stack.clear();
        }
        member.generic_mode = true;
        deopt_resume_ = deopt.executed ? deopt.resume + 1U : deopt.resume;
        if (scratch().pending_await != no_slot) {
            // (Only a direct activation's deoptimization takes it:
            // run_program_direct.)
            throw std::logic_error { "static kernel: a STOP-parked activation has no waiting thread" };
        }
        return std::nullopt;
    }
    if (!behavioral_suspended_) {
        fail(member_index, start, "behavioral thread ran past its operations");
    }
    if (verify_before) {
        verify_thread_activation(member_index, start, *behavioral_suspended_,
            *verify_before);
    }
    if (body.call_stack_base != 0U) {
        // The thread table may have grown while the body ran (a thread an
        // invoked subprogram program ran on, invoke_subprogram).
        auto& stack = threads_[index].stack;
        // They stay in the body until another thread runs it or something
        // reads the thread's stack (spill_resident_stack).
        stack.clear();
        threads_[index].stack_resident = true;
        members_[member_index].resident_thread = index;
    }
    return behavioral_suspended_;
}

void Interpreter::Impl::StaticKernel::run_behavioral_code(
    const std::uint32_t member_index, const std::uint32_t start)
{
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    behavioral_entry_ = start;
    behavioral_suspended_.reset();
    behavioral_boundary_helper_ = nullptr;
    if (member.native.entry == nullptr && member.native.lazy_template != no_slot) {
        note_lazy_run(member.native.lazy_template);
    }
    // Two-state code (a program copy specialized on constant arguments, R7
    // S7) runs while the registers hold known values: those an activation
    // reads first (its arguments, live_at_entry) checked now, the others'
    // marks cleared by registers_known after a run of the full code (not
    // before: the invocation reads that run's results).
    bool full = false;
    if (member.native.entry != nullptr && member.native.two_state) {
        // Two-state code that went off on X or 'U' values (initialization's
        // 'U' arguments: rs's gf multiplier copy after its first 16 runs, at
        // 0 ns) comes back once its registers are known, as in run().
        if (member.two_state_off) {
            retry_two_state(member_index);
        }
        if (!member.registers_known && !member.two_state_off) {
            member.registers_known = registers_known(body);
        }
        const auto inputs_known = [&] {
            for (std::size_t word = 0U; word < body.live_at_entry.size(); ++word) {
                for (auto bits = body.live_at_entry[word]; bits != 0U; bits &= bits - 1U) {
                    const auto reg = word * 64U
                        + static_cast<std::size_t>(std::countr_zero(bits));
                    if (reg >= body.registers.size() || body.registers[reg].b != 0U) {
                        return false;
                    }
                    if (body.shadow_base != 0U && reg < body.tracked.size()
                        && body.tracked[reg] != 0U
                        && (body.registers[body.shadow_base + reg].a != 0U
                            || body.registers[body.shadow_base + reg].b != 0U)) {
                        return false;
                    }
                }
            }
            // A program member that is no copy: what its callers' in copies
            // wrote since registers_known looked (program_in_copies_).
            if (member.subprogram != no_slot
                && member.program_specialization >= program_specializations_.size()) {
                if (!program_in_copies_ready_) {
                    return false;
                }
                bool known = true;
                each_program_entry_input(member, body, [&](const RegisterId reg) {
                    known = known && body.registers[reg].b == 0U
                        && !(body.shadow_base != 0U && reg < body.tracked.size()
                            && body.tracked[reg] != 0U
                            && (body.registers[body.shadow_base + reg].a != 0U
                                || body.registers[body.shadow_base + reg].b != 0U));
                });
                return known;
            }
            return true;
        };
        full = !member.registers_known || member.two_state_off || !inputs_known();
        if (profile_) {
            ++(member.two_state_off ? profile_full_two_state_off_
                    : !member.registers_known ? profile_full_registers_unknown_
                    : full ? profile_full_inputs_unknown_ : profile_two_state_runs_);
        }
        if (!full && member.program_specialization < program_specializations_.size()) {
            for (const auto reg : program_specializations_[member.program_specialization].unread) {
                body.registers[reg].b = 0U;
                if (body.shadow_base != 0U && reg < body.tracked.size()
                    && body.tracked[reg] != 0U) {
                    body.registers[body.shadow_base + reg] = { };
                }
            }
        }
        if (full) {
            member.registers_known = false;
            if (member.native.full_entry == nullptr) {
                compile_full_template(member.native.full_template);
            }
        }
    }
    try {
        if (member.native.entry != nullptr
            && (!full || member.native.full_entry != nullptr)) {
            run_native(member.native, body, member_index, full, 0U);
        } else {
            if (member.native.two_state) {
                member.registers_known = false;
            }
            // A behavioral member's run on kernel bytecode is a bytecode run
            // for the census (static-kernel-run kernel_bytecode_runs), as
            // execute() counts its own (owner 12-14: it was counted only
            // under FSIM_PROFILE_KERNEL).
            ++interpreted_bytecode_runs_;
            if (profile_) {
                note_bytecode_run(member_index,
                    member.native.entry == nullptr ? "behavioral" : "behavioral_full");
            }
            executed_steps_ = 0U;
            // The operation tier reads the time step and the arena through
            // sva_table_ as generated code does (bind_write_marks refreshes
            // it for a native frame): a thread resuming outside a batch
            // step (a later region's hosted list) would read the step it
            // was last refreshed at. Worker lanes only read it.
            if (sva_table_used_ && worker_lane_ == nullptr) {
                refresh_sva_table();
            }
            loop_entry_reported_ = 0U;
            loop_entry_.reset();
            loop_entry_allowed_ = true;
            try {
                execute_body(body, member_index);
            } catch (const KernelDeopt&) {
                loop_entry_allowed_ = false;
                if (member.native.lazy_template != no_slot) {
                    note_lazy_work(member.native.lazy_template,
                        executed_steps_ - std::exchange(loop_entry_reported_, 0U));
                }
                throw;
            }
            if (member.native.lazy_template != no_slot) {
                note_lazy_work(member.native.lazy_template,
                    executed_steps_ - std::exchange(loop_entry_reported_, 0U));
            }
            if (loop_entry_) {
                // The run goes on in its native code from the loop header
                // the bytecode stopped at (execute_body).
                behavioral_entry_ = *std::exchange(loop_entry_, std::nullopt);
                if (profile_) {
                    ++profile_counts_["runs continued in native code at a loop header"];
                }
                run_native(member.native, body, member_index, false, 0U);
            }
        }
    } catch (const KernelDeopt& deopt) {
        scratch().pending_deopt = deopt;
    }
}

bool Interpreter::Impl::StaticKernel::direct_activation(const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    if (member.direct_activation == 0U) {
        // A VHDL program whose compiled code ends only at its return: no
        // wait, halt or thread step returns to a thread runner (a failed
        // run-time check deoptimizes), and it keeps no call stack or
        // frames, which a thread would own (run_thread_body).
        constexpr bool enabled = true;
        // A SystemVerilog function runs in the invoking process too (IEEE
        // 1800-2023 13.4: it executes in zero time, in its caller's thread):
        // one whose compiled code takes no generic operation (whose
        // reference operations may consult the running thread) other than
        // library ones (library_generic: output, strings, bit counts; REPLAN
        // C1 B1) runs directly as a VHDL program's does.
        const auto& member_operations = std::as_const(member).operations();
        const char* why = !enabled ? "disabled"
            : member.subprogram == no_slot || !member.compiled ? "kind"
            : !member.vhdl
                && std::ranges::any_of(member.compiled->code,
                    [&](const KInst& inst) {
                        return inst.op == KOp::generic
                            && (inst.x >= member_operations.size()
                                || !library_generic(member_operations[inst.x]));
                    })
            ? "sv_generic"
            : !member.contextual_representatives.empty() ? "contextual"
            : member.thread_contexts ? "thread_contexts"
            // (A call stack is the activation's own: it starts empty and is
            // empty again at the return; run_program_direct.)
            : member.compiled->frame_stack_base != 0U ? "frame_stack"
            : nullptr;
        bool direct = why == nullptr;
        if (direct) {
            const auto& operations = std::as_const(member).operations();
            for (const auto& inst : member.compiled->code) {
                if (inst.op == KOp::step || inst.op == KOp::frame_push
                    || inst.op == KOp::frame_pop
                    || (inst.op == KOp::suspend
                        && (inst.x >= operations.size()
                            || !(operation_holds<ReturnSubprogram>(operations[inst.x])
                                || halt_ends_activation(operations[inst.x])
                                || stop_deoptimizes(operations[inst.x]))))) {
                    direct = false;
                    why = inst.op == KOp::step ? "step"
                        : inst.op == KOp::suspend ? "suspend" : "frame";
                    if (profile_ && inst.x < operations.size()) {
                        std::cerr << "fsim-kernel: indirect activation member=" << member_index
                                  << " (" << (member_index < profile_names_.size()
                                                 ? profile_names_[member_index] : std::string { })
                                  << ") " << why << " at operation " << inst.x << " ("
                                  << operation_type_name(operations[inst.x]) << ")\n";
                    }
                    break;
                }
            }
        }
        if (!direct && profile_) {
            std::cerr << "fsim-kernel: indirect activation member=" << member_index << " ("
                      << (member_index < profile_names_.size() ? profile_names_[member_index]
                                                               : std::string { })
                      << ") reason=" << why << " vhdl=" << member.vhdl
                      << " program=" << (member.subprogram != no_slot)
                      << " compiled=" << member.compiled.has_value()
                      << " not_compiled=" << (member_index < not_compiled_reason_.size()
                                                     && not_compiled_reason_[member_index]
                                                 ? not_compiled_reason_[member_index] : "")
                      << '\n';
        }
        member.direct_activation = direct ? 1U : 2U;
    }
    // (Verification replays, debugger plans, traces and observers being
    // attached take the thread runner.)
    return member.direct_activation == 1U && !member.generic_mode && !verify_
        && !debug_points_ && !trace_ && !observe_pending_;
}

std::uint32_t Interpreter::Impl::StaticKernel::run_program_direct(
    const std::uint32_t member_index, const NativeResume* const resume)
{
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    if (resume != nullptr) {
        // Generated code ran the activation's code (REPLAN C1 B1): its end,
        // as run_native would take it (a two-state callee ran its two-state
        // code, which may hand over to the full code).
        behavioral_entry_ = 0U;
        behavioral_suspended_.reset();
        behavioral_boundary_helper_ = nullptr;
        try {
            if (resume->status != 0U || resume->frame->status != 0U) {
                finish_native(member.native, body, member_index, *resume->frame,
                    resume->status, !member.native.two_state);
            }
        } catch (const KernelDeopt& deopt) {
            scratch().pending_deopt = deopt;
        }
    } else {
        if (body.call_stack_base != 0U) {
            // The activation's calls start on an empty stack (a thread that
            // ran the body last keeps its return targets:
            // run_behavioral_compiled).
            spill_resident_stack(member_index);
            body.registers[body.call_stack_base] = { };
        }
        run_behavioral_code(member_index, 0U);
    }
    if (!scratch().pending_deopt && behavioral_suspended_
        && *behavioral_suspended_ < member.operations().size()
        && stop_deoptimizes(member.operations()[*behavioral_suspended_])) {
        // A STOP or FINISH: the rest runs on a thread from it (not run yet),
        // which pauses or ends there as any thread does.
        scratch().pending_deopt = KernelDeopt { *behavioral_suspended_, false };
        behavioral_suspended_.reset();
    }
    if (scratch().pending_deopt) {
        // The activation continues on the reference evaluator, on a thread
        // from the deoptimizing operation (as run_behavioral_compiled hands
        // it to run_thread_body), with the return targets of the calls it
        // is in.
        const auto deopt = *scratch().pending_deopt;
        scratch().pending_deopt.reset();
        ++interpreted_deopts_;
        if (profile_) {
            ++profile_deopts_;
        }
        sync_behavioral_registers(member_index, deopt.executed ? deopt.keep : no_slot);
        std::vector<InstructionIndex> call_stack;
        if (body.call_stack_base != 0U) {
            const auto depth = body.registers[body.call_stack_base].a;
            for (std::uint64_t entry = 0U; entry < depth; ++entry) {
                call_stack.push_back(
                    static_cast<InstructionIndex>(body.call_entries.entries[entry]));
            }
            body.registers[body.call_stack_base] = { };
        }
        member.generic_mode = true;
        const auto thread = spawn_thread(member_index,
            deopt.executed ? deopt.resume + 1U : deopt.resume, no_slot, no_slot);
        threads_[thread].call_stack = std::move(call_stack);
        threads_[thread].entered = true;
        if (const auto awaited = std::exchange(scratch().pending_await, no_slot);
            awaited != no_slot) {
            // The program it invoked directly parked at a STOP (invoke_lean):
            // this thread resumes at that invocation and waits for it.
            threads_[thread].awaited_activation = awaited;
            parked_activations_[awaited]->caller_thread = thread;
        }
        run_thread(thread);
        return thread;
    }
    behavioral_boundary_helper_ = nullptr;
    if (behavioral_suspended_ && *behavioral_suspended_ < member.operations().size()
        && halt_ends_activation(member.operations()[*behavioral_suspended_])) {
        // A halt ends the activation as on its thread (behavioral_boundary):
        // nothing returns (subprogram_returned_ stays false) and the
        // invoking thread ends (SubprogramHalted).
        return no_slot;
    }
    if (!behavioral_suspended_
        || *behavioral_suspended_ >= member.operations().size()
        || !operation_holds<ReturnSubprogram>(member.operations()[*behavioral_suspended_])) {
        fail(member_index, behavioral_suspended_.value_or(0U),
            "a directly run subprogram program stopped before its return");
    }
    // Its return (behavioral_boundary's ReturnSubprogram).
    subprogram_returned_ = true;
    return no_slot;
}

void Interpreter::Impl::StaticKernel::note_bytecode_run(const std::uint32_t member_index,
    const char* path)
{
    // Named as the generic counts are (digits folded), with the reason the
    // member has no native code.
    std::string name = member_index < profile_names_.size() ? profile_names_[member_index]
                                                            : std::string { };
    std::erase_if(name, [](const char c) { return c >= '0' && c <= '9'; });
    const auto& member = members_[member_index];
    const char* why = member_index < not_compiled_reason_.size()
            && not_compiled_reason_[member_index] != nullptr
        ? not_compiled_reason_[member_index]
        : member.native.lazy_template != no_slot ? "lazy" : "";
    ++profile_counts_[std::string { "bytecode " } + path + " " + why + " " + name];
}

void Interpreter::Impl::StaticKernel::spill_resident_stack(
    const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    const auto index = std::exchange(member.resident_thread, no_slot);
    if (index == no_slot || index >= threads_.size()
        || !threads_[index].stack_resident) {
        return;
    }
    auto& thread = threads_[index];
    thread.stack_resident = false;
    if (!member.compiled || member.compiled->call_stack_base == 0U) {
        thread.stack.clear();
        return;
    }
    const auto& body = *member.compiled;
    auto& stack = thread.stack;
    const auto depth = body.registers[body.call_stack_base].a;
    const auto pairs = body.frame_stack_base != 0U
        ? body.registers[body.frame_stack_base].a : 0U;
    stack.assign(1U + depth + pairs, { });
    stack[0] = { depth, pairs };
    for (std::size_t entry = 0U; entry < depth; ++entry) {
        stack[1U + entry] = { body.call_entries.entries[entry], 0U };
    }
    for (std::uint64_t pair = 0U; pair < pairs; ++pair) {
        stack[1U + depth + pair]
            = { body.frame_entries.entries[2U * pair],
                  body.frame_entries.entries[2U * pair + 1U] };
    }
}

const char* Interpreter::Impl::StaticKernel::verify_thread_skip_reason(
    const std::uint32_t member_index)
{
    verify_thread_reason_.resize(members_.size(), nullptr);
    verify_thread_decided_.resize(members_.size(), 0U);
    if (verify_thread_decided_[member_index] != 0U) {
        return verify_thread_reason_[member_index];
    }
    verify_thread_decided_[member_index] = 1U;
    const char* reason = nullptr;
    // What the reference replay shadows: signal and host writes, delayed
    // writes, notifications, frames and the call stack; operations the
    // compiled body runs through the generic bridge (output, files, strings,
    // containers, foreign calls) ran once with their real effects and are
    // replayed from their recorded results, and so are the assertion monitors'
    // ticks. What it cannot repeat:
    if (debug_points_) {
        // A debugger plan stops threads at statements, outside the replay.
        reason = "debug_points";
    }
    verify_thread_reason_[member_index] = reason;
    if (reason != nullptr) {
        ++verify_skipped_members_[reason];
    }
    return reason;
}

bool Interpreter::Impl::StaticKernel::shadow_host_write(VerifyHostWrite record,
    const bool blocking, const PackedLogic4* const value)
{
    auto& shadow = *shadow_;
    if (!shadow.reference) {
        if (blocking && value != nullptr) {
            // The value the replay reads until its own write.
            shadow.host_values.try_emplace(record.signal, read_signal(record.signal));
        }
        shadow.compiled_host.push_back(std::move(record));
        shadow.host_mirrors.emplace_back();
        return false;
    }
    if (blocking && value != nullptr) {
        auto next = read_signal(record.signal);
        if (record.offset >= 0) {
            next = insert_value(std::move(next), *value,
                static_cast<std::uint32_t>(record.offset));
        } else {
            next = *value;
        }
        shadow.host_values.insert_or_assign(record.signal, std::move(next));
    }
    // The same write as the compiled run's: the host's response to it lands
    // in the kernel's mirror of the signal, as it did there (write_host).
    // The words are the host's (encoded from its store, and the compiled
    // mirror checked against them: verify_host_write_mirror), not the
    // compiled run's.
    const auto index = shadow.reference_host.size();
    if (index < shadow.compiled_host.size() && index < shadow.host_mirrors.size()
        && !shadow.host_mirrors[index].empty()
        && shadow.compiled_host[index] == record) {
        const auto input = input_of_signal_[record.signal];
        const auto& mirror = slots_[inputs_[input].mirror];
        std::ranges::copy(shadow.host_mirrors[index], arena_.data() + mirror.offset);
    }
    shadow.reference_host.push_back(std::move(record));
    return true;
}

bool Interpreter::Impl::StaticKernel::replay_generic_record(
    const std::uint32_t member_index, const std::uint32_t pc,
    std::string& mismatch)
{
    // FSIM_KERNEL_VERIFY: an operation the compiled body ran through the
    // generic bridge ran once, with its real effects (output, files,
    // strings, containers, foreign calls); the reference replay takes the
    // results it recorded, after checking the operands it read.
    if (shadow_ == nullptr) {
        return false;
    }
    auto& shadow = *shadow_;
    if (shadow.consumed >= shadow.generic.size()
        || shadow.generic[shadow.consumed].pc != pc) {
        return false;
    }
    auto& member = members_[member_index];
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    static_kernel_compiled_detail::operation_registers(
        member.operations()[pc], reads, write);
    const auto image = [&](const RegisterId reg) {
        return reg < member.registers.size()
            ? Impl::coerce_value_kind(member.registers[reg], ValueKind::logic9)
                  .to_msb_string()
            : std::string { };
    };
    const auto& record = shadow.generic[shadow.consumed++];
    auto& random_stream = *random_state_table()[member_index];
    if (random_stream != record.random_before) {
        mismatch = "random state before operation " + std::to_string(pc) + ": compiled "
            + std::to_string(record.random_before) + " reference "
            + std::to_string(random_stream);
    }
    random_stream = record.random_after;
    if (record.time_format) {
        impl_.time_format = *record.time_format;
    }
    std::ranges::copy(record.mirror, arena_.data() + record.mirror_offset);
    if (record.host_value) {
        shadow.host_values.insert_or_assign(record.host_value->first,
            record.host_value->second);
    }
    for (std::size_t index = 0U; mismatch.empty() && index < reads.size()
         && index < record.reads.size(); ++index) {
        if (image(reads[index]) != record.reads[index]) {
            mismatch = "operand r" + std::to_string(reads[index])
                + " of operation " + std::to_string(pc)
                + " compiled " + record.reads[index]
                + " reference " + image(reads[index]);
            break;
        }
    }
    if (mismatch.empty()) {
        for (const auto& [result_register, result_value] :
            record.results) {
            member.registers[result_register] = result_value;
        }
        for (const auto& [id, text] : record.strings) {
            if (id < member.strings.size()) {
                member.strings[id] = text;
            }
        }
        // (The replay's container registers: the member's, ReferenceContainerScope.)
        for (const auto& [id, value] : record.containers) {
            if (member.dynamic_containers.size() <= id) {
                member.dynamic_containers.resize(id + 1U);
            }
            member.dynamic_containers[id] = std::make_shared<ContainerValue>(value);
        }
        // The operation's signal writes, as it made them
        // (a host signal's is recorded, not made).
        for (const auto& [signal, value] : record.commits) {
            commit_file_target(member_index, pc, signal, value);
        }
        // The host updates it queued, which the replay's
        // queue replaces the compiled run's with
        // (queue_host_update).
        for (const auto& [object, value] : record.string_stores) {
            impl_.string_object_storage(object) = value;
        }
        for (const auto& update : record.host_updates) {
            push_generic_pending(update);
        }
        // A private frame's arena bookkeeping is the
        // replay's own: its push saves the arrays as the
        // replay has them, its pop restores them.
        if (const auto* push = operation_get_if<CallableFramePush>(
                &member.operations()[pc]);
            push != nullptr && member.private_frame(push->identity)) {
            save_private_arrays(member, *push);
        } else if (const auto* pop
            = operation_get_if<CallableFramePop>(
                &member.operations()[pc]);
            pop != nullptr && member.private_frame(pop->identity)) {
            restore_private_arrays(member_index, pc, *pop);
        }
        if (record.container != no_container) {
            auto& target = containers_[record.container];
            for (std::uint32_t ordinal = 0U;
                 ordinal < target.count
                 && ordinal < record.elements.size();
                 ++ordinal) {
                if (!(record.elements[ordinal]
                        == container_element(target, ordinal))) {
                    write_container_element(target, ordinal,
                        record.elements[ordinal], member_index,
                        pc);
                }
            }
        }
    }
    return true;
}

namespace {

// The host signal a force or release operation acts on.
[[nodiscard]] std::optional<SignalId> forced_signal(const Operation& operation)
{
    return visit_operation([](const auto& op) -> std::optional<SignalId> {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, ForceSignalSlice>
            || std::is_same_v<T, ReleaseSignalSlice>) {
            return op.signal.id();
        } else {
            return std::nullopt;
        }
    }, operation);
}

} // namespace

void Interpreter::Impl::StaticKernel::shadow_note_reads(
    const std::uint32_t member_index, const std::uint32_t pc,
    const std::vector<RegisterId>& reads)
{
    // The operands as the operation sees them, before it runs.
    const auto& member = members_[member_index];
    if (const auto forced = forced_signal(member.operations()[pc])) {
        // A force or release changes the host's value under the replay's
        // reads: until it, the replay reads the value before it.
        shadow_->host_values.try_emplace(*forced, read_signal(*forced));
    }
    shadow_->pending_reads.clear();
    shadow_->pending_commits.clear();
    shadow_->pending_host_updates.clear();
    shadow_->pending_string_stores.clear();
    shadow_->pending_strings = member.strings;
    shadow_->pending_random = *random_state_table()[member_index];
    shadow_->in_generic = true;
    for (const auto reg : reads) {
        shadow_->pending_reads.push_back(reg < member.registers.size()
                ? Impl::coerce_value_kind(member.registers[reg], ValueKind::logic9)
                      .to_msb_string()
                : std::string { });
    }
}

void Interpreter::Impl::StaticKernel::shadow_record_generic(
    const std::uint32_t member_index, const std::uint32_t pc,
    const std::vector<WrittenRegister>& writes)
{
    auto& member = members_[member_index];
    VerifyGenericRecord record;
    record.pc = pc;
    record.reads = std::move(shadow_->pending_reads);
    shadow_->pending_reads.clear();
    record.commits = std::move(shadow_->pending_commits);
    shadow_->pending_commits.clear();
    record.host_updates = std::move(shadow_->pending_host_updates);
    shadow_->pending_host_updates.clear();
    record.string_stores = std::move(shadow_->pending_string_stores);
    shadow_->pending_string_stores.clear();
    shadow_->in_generic = false;
    for (std::size_t id = 0U; id < member.strings.size(); ++id) {
        if (id >= shadow_->pending_strings.size()
            || member.strings[id] != shadow_->pending_strings[id]) {
            record.strings.emplace_back(
                static_cast<StringRegisterId>(id), member.strings[id].str());
        }
    }
    shadow_->pending_strings.clear();
    record.random_before = shadow_->pending_random;
    record.random_after = *random_state_table()[member_index];
    if (operation_holds<TimeFormatControl>(member.operations()[pc])) {
        record.time_format = impl_.time_format;
    }
    const auto forced = forced_signal(member.operations()[pc]);
    if (forced) {
        record.host_value.emplace(*forced, read_signal(*forced));
    }
    if (forced && *forced < input_of_signal_.size()
        && input_of_signal_[*forced] != no_slot
        && inputs_[input_of_signal_[*forced]].mirror != no_slot) {
        const auto& slot = slots_[inputs_[input_of_signal_[*forced]].mirror];
        const auto* const first = arena_.data() + slot.offset;
        record.mirror_offset = slot.offset;
        record.mirror.assign(first, first + std::size_t { slot.planes } * slot.words);
    }
    for (const auto& written : writes) {
        if (written.reg < member.registers.size()) {
            record.results.emplace_back(written.reg, member.registers[written.reg]);
        }
    }
    if (const auto* invoke = operation_get_if<InvokeSubprogram>(&member.operations()[pc])) {
        // The container registers its out copies wrote (store_activation_
        // results), as the invocation left them.
        for (const auto& copy : invoke->copies) {
            if (!copy.out || copy.kind != SubprogramRegisterKind::container
                || copy.caller >= member.container_registers.size()) {
                continue;
            }
            const auto id = static_cast<ContainerRegisterId>(copy.caller);
            if (member.dynamic_container(id)) {
                record.containers.emplace_back(id, *member.dynamic_containers[id]);
            } else if (const auto held = native_held_container(member, id);
                held != no_container) {
                record.containers.emplace_back(id, static_kernel_detail::dynamic_value(
                    dynamic_headers_[containers_[held].dynamic_header],
                    containers_[held].type));
            }
        }
    }
    if (const auto* binary = operation_get_if<FileBinaryRead>(&member.operations()[pc])) {
        // A $fread into an array writes its elements (kernel storage); the
        // replay writes the same ones.
        std::uint32_t index = no_container;
        if (binary->target_kind == FileBinaryTargetKind::container_register) {
            if (binary->target < member.container_registers.size()) {
                index = member.container_registers[binary->target];
            }
        } else if (binary->target_kind == FileBinaryTargetKind::container_object) {
            if (binary->target < container_of_object_.size()) {
                index = container_of_object_[binary->target];
            }
        }
        if (index != no_container) {
            record.container = index;
            const auto& target = containers_[index];
            for (std::uint32_t ordinal = 0U; ordinal < target.count; ++ordinal) {
                record.elements.push_back(container_element(target, ordinal));
            }
        }
    }
    shadow_->generic.push_back(std::move(record));
}

const std::vector<std::uint64_t>&
Interpreter::Impl::StaticKernel::verify_live_registers(const std::uint32_t member_index)
{
    verify_live_registers_.resize(members_.size());
    auto& live = verify_live_registers_[member_index];
    if (!live.empty()) {
        return live;
    }
    // A register's value at a suspension matters only if some later
    // activation reads it before writing it: the compiled body keeps
    // temporaries that are dead there in whatever form suits it (a constant
    // folded into its consumer, a four-state value where only four-state
    // slots read it). Backward liveness over the operations, with the
    // suspensions as ordinary fall-through.
    const auto& member = members_[member_index];
    const auto& body = *member.compiled;
    const auto operations = member.operations().size();
    const auto registers = member.registers.size();
    const std::size_t words = (registers + 63U) / 64U + 1U;
    live.assign(words, 0U);
    std::vector<std::vector<RegisterId>> reads(operations);
    std::vector<std::vector<WrittenRegister>> writes(operations);
    std::vector<std::uint32_t> return_targets;
    for (std::size_t pc = 0U; pc < operations; ++pc) {
        std::optional<RegisterId> ignored;
        static_kernel_compiled_detail::complete_operation_registers(
            member.operations()[pc], reads[pc], ignored);
        static_kernel_compiled_detail::operation_written_registers(
            member.operations()[pc], writes[pc]);
        if (const auto* call = operation_get_if<Call>(&member.operations()[pc])) {
            return_targets.push_back(call->return_target);
        }
    }
    std::vector<std::uint64_t> in(operations * words, 0U);
    std::vector<std::uint32_t> next;
    const auto successors = [&](const std::size_t pc) {
        next.clear();
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, Jump>) {
                next.push_back(op.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                next.push_back(op.when_true);
                next.push_back(op.when_false);
            } else if constexpr (std::is_same_v<T, Call>) {
                next.push_back(op.target);
            } else if constexpr (std::is_same_v<T, Return>) {
                next.insert(next.end(), return_targets.begin(), return_targets.end());
            } else if constexpr (std::is_same_v<T, Fork>) {
                next.insert(next.end(), op.branches.begin(), op.branches.end());
                next.push_back(static_cast<std::uint32_t>(pc) + 1U);
            } else if constexpr (std::is_same_v<T, DisableBlock>) {
                next.push_back(static_cast<std::uint32_t>(pc) + 1U);
                if (op.scopes.empty()) {
                    next.push_back(op.end);
                }
            } else if constexpr (std::is_same_v<T, Halt>
                || std::is_same_v<T, ForkEnd> || std::is_same_v<T, WaitForever>
                || std::is_same_v<T, WaitSensitivity>) {
            } else {
                next.push_back(static_cast<std::uint32_t>(pc) + 1U);
            }
        }, member.operations()[pc]);
        std::erase_if(next, [&](const std::uint32_t target) {
            return target >= operations;
        });
    };
    // WaitSensitivity ends a pass and the next one starts at the top.
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t pc = operations; pc-- > 0U;) {
            successors(pc);
            std::vector<std::uint64_t> out(words, 0U);
            for (const auto target : next) {
                for (std::size_t word = 0U; word < words; ++word) {
                    out[word] |= in[target * words + word];
                }
            }
            if (operation_holds<WaitSensitivity>(member.operations()[pc])) {
                for (std::size_t word = 0U; word < words; ++word) {
                    out[word] |= in[word];
                }
            }
            for (const auto& written : writes[pc]) {
                if (written.reg < registers) {
                    out[written.reg / 64U] &= ~(std::uint64_t { 1U } << (written.reg % 64U));
                }
            }
            for (const auto reg : reads[pc]) {
                if (reg < registers) {
                    out[reg / 64U] |= std::uint64_t { 1U } << (reg % 64U);
                }
            }
            for (std::size_t word = 0U; word < words; ++word) {
                if (in[pc * words + word] != out[word]) {
                    in[pc * words + word] = out[word];
                    changed = true;
                }
            }
        }
    }
    // The registers live where a thread resumes or starts.
    const auto add = [&](const std::size_t pc) {
        if (pc < operations) {
            for (std::size_t word = 0U; word < words; ++word) {
                live[word] |= in[pc * words + word];
            }
        }
    };
    add(0U);
    for (const auto& inst : body.code) {
        if (inst.op == KOp::suspend) {
            add(std::size_t { inst.x } + 1U);
        }
    }
    for (std::size_t pc = 0U; pc < operations; ++pc) {
        if (const auto* fork = operation_get_if<Fork>(&member.operations()[pc])) {
            for (const auto branch : fork->branches) {
                add(branch);
            }
        }
    }
    return live;
}

bool Interpreter::Impl::StaticKernel::verify_thread_sampled(const std::uint32_t member)
{
    // Every code path of a member runs in its first activations; the
    // periodic ones keep sampling its later data across the run.
    if (verify_sample_ == 0U) {
        return true;
    }
    if (verify_activation_counts_.size() <= member) {
        verify_activation_counts_.resize(members_.size() > member ? members_.size()
                                                                  : member + 1U);
    }
    const auto count = verify_activation_counts_[member]++;
    if (count < verify_sample_ || count % verify_sample_period == 0U) {
        return true;
    }
    ++verify_sampled_out_;
    return false;
}

const std::vector<std::uint8_t>& Interpreter::Impl::StaticKernel::verify_roles(
    const std::uint32_t member_index)
{
    if (verify_roles_.size() < members_.size()) {
        verify_roles_.resize(members_.size());
    }
    const auto& member = members_[member_index];
    const auto& body = *member.compiled;
    auto& cached = verify_roles_[member_index];
    const auto size = static_cast<std::uint32_t>(member.operations().size());
    if (cached.code == body.code.data() && cached.size == body.code.size()
        && cached.role.size() == size) {
        return cached.role;
    }
    // Per operation: 1 a suspension, 2 an operation the compiled body runs
    // through the generic bridge, 3 the same, run only when a library has
    // bound the attempt-start callback; 4..6 an assertion's tick, outcome
    // and report.
    auto& role = cached.role;
    role.assign(size, 0U);
    for (const auto& inst : body.code) {
        if (inst.op == KOp::suspend && inst.x < size) {
            role[inst.x] = 1U;
        } else if (inst.op == KOp::generic && inst.x < size) {
            role[inst.x] = inst.aux == 2U ? 3U : 2U;
        } else if ((inst.op == KOp::file || inst.op == KOp::string_report)
            && inst.x < size) {
            // E2 K2: recorded as a generic instruction's operation.
            role[inst.x] = 2U;
        } else if (inst.op == KOp::sva_tick && inst.x < size) {
            role[inst.x] = 4U;
        } else if (inst.op == KOp::sva_outcome && inst.x < size) {
            role[inst.x] = 5U;
        } else if (inst.op == KOp::sva_report && inst.x < size) {
            role[inst.x] = 6U;
        }
    }
    cached.code = body.code.data();
    cached.size = body.code.size();
    return role;
}

std::vector<std::uint64_t> Interpreter::Impl::StaticKernel::verify_arena_copy()
{
    std::vector<std::uint64_t> copy;
    if (!verify_arena_pool_.empty()) {
        copy = std::move(verify_arena_pool_.back());
        verify_arena_pool_.pop_back();
    }
    copy.assign(arena_.begin(), arena_.end());
    return copy;
}

void Interpreter::Impl::StaticKernel::verify_arena_release(
    std::vector<std::uint64_t>&& copy)
{
    if (copy.capacity() != 0U) {
        verify_arena_pool_.push_back(std::move(copy));
    }
}

void Interpreter::Impl::StaticKernel::verify_thread_activation(
    const std::uint32_t member_index, const std::uint32_t start,
    const std::uint32_t stopped, VerifyThreadState& before)
{
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    auto& shadow = *shadow_;
    const auto& live = verify_live_registers(member_index);
    // What the compiled activation did: the mirrors of the host signals it
    // wrote hold the host's values.
    verify_activation_mirrors(shadow.compiled_host);
    const auto compiled_writes = verify_writes(before.writes);
    const auto compiled_registers = verify_register_images(body);
    const auto after_registers = body.registers;
    const auto after_wide = body.wide_registers;
    // (Pooled copies, given back however the replay ends.)
    auto compiled_arena = verify_arena_copy();
    struct ArenaCopies {
        StaticKernel& kernel;
        std::vector<std::uint64_t>& compiled;
        std::vector<std::uint64_t>& before;
        ~ArenaCopies()
        {
            kernel.verify_arena_release(std::move(compiled));
            kernel.verify_arena_release(std::move(before));
        }
    } const arena_copies { *this, compiled_arena, before.arena };
    const auto compiled_frames = body.frame_stack_base == 0U
        ? 0U
        : compiled_frame_count(body, body.frame_entries.entries,
              after_registers[body.frame_stack_base].a);
    const auto compiled_stack = [&] {
        std::vector<InstructionIndex> out;
        if (body.call_stack_base != 0U) {
            const auto depth = after_registers[body.call_stack_base].a;
            for (std::uint64_t entry = 0U; entry < depth; ++entry) {
                out.push_back(
                    static_cast<InstructionIndex>(body.call_entries.entries[entry]));
            }
        }
        return out;
    }();
    // Replay it from the same state on the reference evaluator, with its
    // effects shadowed: slot changes are recorded, not delivered; host and
    // delayed writes are recorded, not made; generic operations take the
    // results the compiled run recorded.
    writes_.count = static_cast<std::uint32_t>(before.writes);
    pending_generic_.resize(before.generic);
    nba_.resize(before.elements);
    arena_ = before.arena;
    write_marks_ = before.marks;
    body.registers = before.registers;
    body.wide_registers = before.wide;
    // The registers as the compiled run started: exact values, with the 'U'
    // and weak masks.
    for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
        if (auto value = exact_register(body, member_index, static_cast<RegisterId>(reg))) {
            member.registers[reg] = std::move(*value);
        }
    }
    const auto size = static_cast<std::uint32_t>(member.operations().size());
    // (A copy: a nested verified run may grow verify_roles_.)
    const auto role = verify_roles(member_index);
    // The call stack and frames are the replay's own; the private arrays
    // saved by open private frames are the thread's at the start.
    auto saved_stack = std::exchange(member.call_stack,
        std::vector<InstructionIndex> { });
    auto saved_frames = std::exchange(member.frames, decltype(member.frames) { });
    auto saved_bytes = std::exchange(member.frame_bytes,
        decltype(member.frame_bytes) { });
    auto saved_arrays = std::exchange(member.saved_arrays, before.saved_arrays);
    auto saved_marks = std::exchange(member.saved_array_marks,
        before.saved_array_marks);
    for (const auto entry : before.stack) {
        member.call_stack.push_back(static_cast<InstructionIndex>(entry));
    }
    if (body.frame_stack_base != 0U) {
        member.frames = before.runtime_frames;
        export_compiled_frames(member_index, body, before.registers,
            before.frames.data(), before.frame_pairs, member.frames);
        for (const auto& frame : member.frames) {
            member.frame_bytes += frame.bytes;
        }
    }
    const auto image = [&](const RegisterId reg) {
        return reg < member.registers.size()
            ? Impl::coerce_value_kind(member.registers[reg], ValueKind::logic9)
                  .to_msb_string()
            : std::string { };
    };
    // The replay's queues and dynamic arrays: the kernel's at the start.
    const ReferenceContainerScope reference_containers { *this, member, before.containers };
    // The replay's design queues and arrays (storage dynamic): theirs at the
    // start; the compiled run's values stand.
    auto replay_objects = before.objects;
    struct ObjectScope {
        NativeObjectValues*& slot;
        ~ObjectScope() { slot = nullptr; }
    } object_scope { verify_objects_ };
    verify_objects_ = &replay_objects;
    // The replay's string registers: the activation's at the start.
    const ReferenceStringScope reference_strings { member, before.strings };
    // The string variables the compiled run wrote in place: the replay's
    // start from their values before it.
    std::vector<std::string> compiled_string_objects;
    compiled_string_objects.reserve(before.string_objects.size());
    for (const auto& [id, value] : before.string_objects) {
        auto& storage = impl_.string_object_storage(id);
        compiled_string_objects.push_back(std::exchange(storage, value));
    }
    // The replay draws the compiled run's random numbers again.
    auto* const random_stream = random_state_table()[member_index];
    const auto compiled_random = *random_stream;
    const auto compiled_seed = impl_.system_random_seed;
    *random_stream = before.random;
    impl_.system_random_seed = before.system_seed;
    impl_.time_format = before.time_format;
    shadow.reference = true;
    std::string mismatch;
    std::uint32_t pc = start;
    {
        const InterpretingScope scope { *this, InterpretedCause::verify };
        replaying_ = true;
        try {
            // The compiled run this replays has ended, so the replay is not
            // cut off by a step count: a loop over every element of a
            // large array is valid work (IEEE 1800-2023 7.12.3).
            while (mismatch.empty() && role[pc] != 1U) {
                if (role[pc] == 6U) {
                    // An assertion report's row (KOp::sva_report) is the
                    // compiled run's; the reference does not make it again.
                    ++pc;
                    continue;
                }
                if (role[pc] >= 4U) {
                    // A concurrent assertion's monitor (IEEE 1800-2023
                    // 16.14) is not ticked again: the tick of the compiled
                    // run (its operands compared, its result taken) or its
                    // inline outcome pop stands.
                    const auto* sva = operation_get_if<SvaOperation>(
                        &member.operations()[pc]);
                    if (sva == nullptr) {
                        mismatch = "assertion operation " + std::to_string(pc)
                            + " is not an assertion";
                        break;
                    }
                    if (role[pc] == 4U) {
                        if (shadow.sva_consumed >= shadow.sva.size()
                            || shadow.sva[shadow.sva_consumed].pc != pc) {
                            mismatch = "assertion tick " + std::to_string(pc)
                                + " runs in the reference but not in the compiled body";
                            break;
                        }
                        const auto& tick = shadow.sva[shadow.sva_consumed++];
                        std::vector<RegisterId> operands;
                        if (sva->guard_count != 0U) {
                            operands.push_back(sva->guards);
                        }
                        operands.push_back(sva->start);
                        operands.push_back(sva->disabled);
                        for (std::size_t index = 0U; index < operands.size()
                             && index < tick.operands.size(); ++index) {
                            if (image(operands[index]) != tick.operands[index]) {
                                mismatch = "assertion operand r"
                                    + std::to_string(operands[index]) + " of tick "
                                    + std::to_string(pc) + " compiled "
                                    + tick.operands[index] + " reference "
                                    + image(operands[index]);
                                break;
                            }
                        }
                        if (mismatch.empty() && sva->result < member.registers.size()) {
                            member.registers[sva->result] = tick.result;
                        }
                    } else if (shadow.sva_outcomes_consumed < shadow.sva_outcomes.size()
                        && shadow.sva_outcomes[shadow.sva_outcomes_consumed].first == pc) {
                        // The outcome of the compiled run's pop of the same
                        // operation (a loop pops once per pending outcome).
                        const auto& pop = shadow.sva_outcomes[shadow.sva_outcomes_consumed++];
                        if (sva->result < member.registers.size()) {
                            member.registers[sva->result] = pop.second;
                        }
                    } else {
                        mismatch = "assertion outcome pop " + std::to_string(pc)
                            + " runs in the reference but not in the compiled body";
                        break;
                    }
                    ++pc;
                    continue;
                }
                if (role[pc] >= 2U) {
                    if (replay_generic_record(member_index, pc, mismatch)) {
                        ++pc;
                        continue;
                    }
                    if (role[pc] == 3U) {
                        ++pc;
                        continue;
                    }
                    if (!operation_holds<DynamicPartInsert>(member.operations()[pc])) {
                        mismatch = "operation " + std::to_string(pc) + " ("
                            + operation_type_name(member.operations()[pc])
                            + ") runs in the reference but not in the compiled body";
                        break;
                    }
                    // A pure register operation the bridge left to inline code.
                }
                if (behavioral_step(member_index, pc)) {
                    ++pc;
                } else {
                    pc = step_generic(member_index, pc);
                }
                if (pc >= size) {
                    fail(member_index, pc,
                        "behavioral thread left its operation stream");
                }
            }
        } catch (...) {
            replaying_ = false;
            shadow.reference = false;
            member.call_stack = std::move(saved_stack);
            member.frames = std::move(saved_frames);
            member.frame_bytes = std::move(saved_bytes);
            member.saved_arrays = std::move(saved_arrays);
            member.saved_array_marks = std::move(saved_marks);
            throw;
        }
        replaying_ = false;
    }
    shadow.reference = false;
    const auto reference_stack = member.call_stack;
    const auto reference_frames = static_cast<std::uint32_t>(member.frames.size());
    // The private arrays saved by the frames left open, and where each
    // frame's saves start.
    const auto saves_agree = [&] {
        const auto& compiled = saved_arrays;
        const auto& reference = member.saved_arrays;
        if (compiled.size() != reference.size()
            || saved_marks.size() != member.saved_array_marks.size()) {
            return false;
        }
        for (std::size_t index = 0U; index < compiled.size(); ++index) {
            if (compiled[index].id != reference[index].id
                || compiled[index].container != reference[index].container
                || compiled[index].words != reference[index].words) {
                return false;
            }
        }
        for (std::size_t index = 0U; index < saved_marks.size(); ++index) {
            if (saved_marks[index].mark != member.saved_array_marks[index].mark
                || saved_marks[index].depth != member.saved_array_marks[index].depth) {
                return false;
            }
        }
        return true;
    }();
    const auto reference_saves = member.saved_arrays.size();
    member.call_stack = std::move(saved_stack);
    member.frames = std::move(saved_frames);
    member.frame_bytes = std::move(saved_bytes);
    member.saved_arrays = std::move(saved_arrays);
    member.saved_array_marks = std::move(saved_marks);
    const auto reference_writes = verify_writes(before.writes);
    // The suspension (and with it the wait, its timeout and the entry the
    // thread resumes at) is the same operation.
    if (mismatch.empty() && pc != stopped) {
        mismatch = "suspension: compiled at " + std::to_string(stopped)
            + " reference at " + std::to_string(pc);
    }
    if (mismatch.empty() && shadow.sva_outcomes_consumed != shadow.sva_outcomes.size()) {
        mismatch = "assertion outcome pops: compiled ran "
            + std::to_string(shadow.sva_outcomes.size()) + " reference reached "
            + std::to_string(shadow.sva_outcomes_consumed);
    }
    if (mismatch.empty() && shadow.sva_consumed != shadow.sva.size()) {
        mismatch = "assertion ticks: compiled ran " + std::to_string(shadow.sva.size())
            + " reference reached " + std::to_string(shadow.sva_consumed);
    }
    if (mismatch.empty()
        && (*random_stream != compiled_random || impl_.system_random_seed != compiled_seed)) {
        mismatch = "random state: compiled " + std::to_string(compiled_random) + "/"
            + std::to_string(compiled_seed) + " reference " + std::to_string(*random_stream)
            + "/" + std::to_string(impl_.system_random_seed);
    }
    if (mismatch.empty() && shadow.consumed != shadow.generic.size()) {
        mismatch = "generic operations: compiled ran "
            + std::to_string(shadow.generic.size()) + " reference reached "
            + std::to_string(shadow.consumed);
    }
    if (mismatch.empty()) {
        mismatch = verify_effect_mismatch(compiled_writes, reference_writes,
            before.marks);
    }
    // Immediate writes: the slots' words (and with them every notification
    // they cause) and the elements of private arrays.
    const auto arena_mismatch = [&]() -> std::string {
        // One comparison of the whole arena; the slots and arrays below
        // only name a difference.
        if (compiled_arena.size() == arena_.size()
            && std::equal(compiled_arena.begin(), compiled_arena.end(), arena_.begin())) {
            return { };
        }
        // The first differing word, as "word W compiled C reference R".
        const auto differs = [&](const std::size_t offset, const std::size_t count) {
            const auto first = compiled_arena.begin() + static_cast<std::ptrdiff_t>(offset);
            const auto [compiled, reference] = std::mismatch(first,
                first + static_cast<std::ptrdiff_t>(count),
                arena_.begin() + static_cast<std::ptrdiff_t>(offset));
            if (compiled == first + static_cast<std::ptrdiff_t>(count)) {
                return std::string { };
            }
            return "word " + std::to_string(compiled - first) + " compiled "
                + std::to_string(*compiled) + " reference " + std::to_string(*reference);
        };
        for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
            const auto& slot = slots_[index];
            const std::size_t count = slot.resolved
                ? 2U * net_block_words(slot) + 1U
                : std::size_t { slot.planes } * slot.words;
            if (slot.offset + count > arena_.size()) {
                continue;
            }
            if (auto difference = differs(slot.offset, count); !difference.empty()) {
                return "slot " + impl_.get_signal_cold(slot.signal).name
                    + " words differ (" + difference + ")";
            }
        }
        for (const auto& container : containers_) {
            if (container.storage != StaticKernelContainerStorage::elements) {
                continue;
            }
            const std::size_t count = std::size_t { container.element_stride() }
                * container.count;
            if (container.element_offset + count > arena_.size()) {
                continue;
            }
            if (auto difference = differs(container.element_offset, count);
                !difference.empty()) {
                return "private array " + std::to_string(container.object)
                    + " words differ (" + std::to_string(container.count) + " elements of "
                    + std::to_string(container.element_words) + " words, "
                    + difference + ")";
            }
        }
        return { };
    };
    if (mismatch.empty()) {
        mismatch = arena_mismatch();
        if (!mismatch.empty() && shadow.compiled_host == shadow.reference_host) {
            mismatch += "; the host writes agree ("
                + std::to_string(shadow.compiled_host.size()) + ")";
        }
    }
    if (mismatch.empty() && shadow.compiled_host != shadow.reference_host) {
        mismatch = "host writes: compiled " + std::to_string(shadow.compiled_host.size())
            + " reference " + std::to_string(shadow.reference_host.size());
        for (std::size_t index = 0U; index < shadow.compiled_host.size()
             && index < shadow.reference_host.size(); ++index) {
            if (!(shadow.compiled_host[index] == shadow.reference_host[index])) {
                mismatch = "host write " + std::to_string(index) + " of "
                    + impl_.get_signal_cold(shadow.compiled_host[index].signal).name
                    + " compiled " + shadow.compiled_host[index].value
                    + " reference " + shadow.reference_host[index].value;
                break;
            }
        }
    }
    if (mismatch.empty() && body.call_stack_base != 0U
        && reference_stack != compiled_stack) {
        mismatch = "call stack depth: compiled "
            + std::to_string(compiled_stack.size()) + " reference "
            + std::to_string(reference_stack.size());
    }
    if (mismatch.empty() && body.frame_stack_base != 0U
        && reference_frames != compiled_frames) {
        mismatch = "frame depth: compiled " + std::to_string(compiled_frames)
            + " reference " + std::to_string(reference_frames);
    }
    if (mismatch.empty() && !saves_agree) {
        mismatch = "private frame saves: compiled "
            + std::to_string(member.saved_arrays.size()) + " arrays, reference "
            + std::to_string(reference_saves) + " (or their words or frames differ)";
    }
    for (std::size_t reg = 0U; reg < member.registers.size() && mismatch.empty();
         ++reg) {
        if (body.register_widths[reg] == 0U || compiled_registers[reg].empty()
            || ((live[reg / 64U] >> (reg % 64U)) & 1U) == 0U) {
            continue;
        }
        const auto reference = image(static_cast<RegisterId>(reg));
        if (compiled_registers[reg] != reference) {
            mismatch = "register " + std::to_string(reg) + " compiled "
                + compiled_registers[reg] + " reference " + reference;
        }
    }
    if (mismatch.empty()) {
        mismatch = native_container_mismatch(member, before.containers);
    }
    for (const auto& [index, replay] : replay_objects) {
        if (!mismatch.empty()) {
            break;
        }
        const auto compiled = static_kernel_detail::dynamic_value(
            dynamic_headers_[containers_[index].dynamic_header], containers_[index].type);
        if (!(compiled == replay)) {
            mismatch = "design container " + std::to_string(index) + " compiled "
                + std::to_string(compiled.elements.size() + compiled.string_elements.size())
                + " elements, reference "
                + std::to_string(replay.elements.size() + replay.string_elements.size());
        }
    }
    if (mismatch.empty()) {
        mismatch = reference_strings.mismatch();
    }
    for (std::size_t index = 0U; index < before.string_objects.size(); ++index) {
        auto& storage = impl_.string_object_storage(before.string_objects[index].first);
        if (mismatch.empty() && storage != compiled_string_objects[index]) {
            mismatch = "string variable "
                + std::to_string(before.string_objects[index].first) + " compiled \""
                + compiled_string_objects[index] + "\" reference \"" + storage + "\"";
        }
        // The compiled run's value stands.
        storage = std::move(compiled_string_objects[index]);
    }
    // Self-test of this check: FSIM_KERNEL_VERIFY_INJECT=thread reports the
    // first verified activation as a mismatch.
    static bool inject = [] {
        const char* text = std::getenv("FSIM_KERNEL_VERIFY_INJECT");
        return text != nullptr && std::string_view { text } == "thread";
    }();
    if (mismatch.empty() && std::exchange(inject, false)) {
        mismatch = "injected mismatch";
    }
    if (!mismatch.empty()) {
        // A difference is a kernel bug: report it and fail the run.
        std::cerr << "fsim-kernel-verify: t=" << kernel_now() << " thread "
                  << impl_.processes.program_view(member.process).name() << ' '
                  << mismatch << '\n';
        throw std::runtime_error("FSIM_KERNEL_VERIFY: compiled thread "
            + std::string { impl_.processes.program_view(member.process).name() }
            + " differs from the reference evaluator");
    }
    ++verified_thread_runs_;
    // The compiled activation stands.
    arena_ = compiled_arena;
    body.registers = after_registers;
    body.wide_registers = after_wide;
}

std::optional<PackedLogic4> Interpreter::Impl::StaticKernel::exact_register(
    const CompiledBody& body, const std::uint32_t member_index, const RegisterId reg,
    const Word* registers) const
{
    // A compiled register's exact value, with its kind and its 'U' and weak
    // masks; none for a register the body does not use (or holds in no
    // storage).
    if (reg >= body.register_widths.size()) {
        return std::nullopt;
    }
    const auto width = body.register_widths[reg];
    if (width == 0U) {
        return std::nullopt;
    }
    if (width > 64U && !(reg < body.wide_base.size() && body.wide_base[reg] != 0U)
        && reg >= body.wide_registers.size()) {
        return std::nullopt;
    }
    return register_operand(body,
        registers != nullptr ? registers : body.registers.data(), member_index, 0U,
        reg);
}

void Interpreter::Impl::StaticKernel::export_compiled_frames(
    const std::uint32_t member_index, const CompiledBody& body,
    const std::span<const Word> image, const std::uint64_t* words,
    const std::uint64_t pairs, std::vector<Member::Frame>& out) const
{
    // The reference's frames for the frames compiled code holds (a header
    // pair with the identity, then the saved register-file pairs of the
    // frame's push): each saved register's exact value, read from the
    // register image `image` with the frame's pairs laid over it. The
    // frames `out` holds are the runtime's part of those that list strings
    // or containers (frame_storage), in the same order: each joins the
    // next exported frame of its identity.
    const auto& member = members_[member_index];
    auto storage = std::move(out);
    out.clear();
    std::size_t stored = 0U;
    std::vector<Word> frame_image;
    for (std::uint64_t at = 0U; at < pairs;) {
        const auto identity = static_cast<std::uint32_t>(words[2U * at]);
        // The identity's push lists every item (a pop leaves out kept ones).
        const CompiledBody::FrameSave* save = nullptr;
        for (const auto& candidate : body.frame_saves) {
            if (candidate.identity == identity
                && (save == nullptr
                    || candidate.item_end - candidate.item_begin
                        > save->item_end - save->item_begin)) {
                save = &candidate;
            }
        }
        if (save == nullptr || at + save->pairs > pairs) {
            break;
        }
        frame_image.assign(image.begin(), image.end());
        for (auto item = save->item_begin; item < save->item_end; ++item) {
            const auto& entry = body.frame_items[item];
            for (std::uint32_t pair = 0U; pair < entry.count; ++pair) {
                const auto index = 2U * (at + 1U + entry.offset + pair);
                frame_image[entry.index + pair] = { words[index], words[index + 1U] };
            }
        }
        Member::Frame frame;
        frame.identity = identity;
        for (auto reg = save->register_begin; reg < save->register_end; ++reg) {
            const auto id = static_cast<RegisterId>(
                body.frame_registers[reg] & 0x7fffffffU);
            frame.ids.push_back(id);
            auto value = exact_register(body, member_index, id, frame_image.data());
            frame.values.push_back(value ? std::move(*value) : member.registers[id]);
            frame.bytes += sizeof(PackedLogic4)
                + frame.values.back().aval_words().size_bytes()
                + frame.values.back().bval_words().size_bytes();
        }
        if (stored < storage.size() && storage[stored].identity == identity) {
            auto& part = storage[stored++];
            // Registers the body holds as reference values (frame_wide):
            // the part saved them, in the order of the push's register list.
            std::size_t next = 0U;
            for (std::size_t item = 0U; item < part.ids.size(); ++item) {
                while (next < frame.ids.size() && frame.ids[next] != part.ids[item]) {
                    ++next;
                }
                if (next == frame.ids.size()) {
                    throw std::logic_error {
                        "automatic callable frame storage does not match the compiled frames"
                    };
                }
                frame.values[next] = std::move(part.values[item]);
            }
            frame.depth = part.depth;
            frame.string_ids = std::move(part.string_ids);
            frame.strings = std::move(part.strings);
            frame.container_ids = std::move(part.container_ids);
            frame.containers = std::move(part.containers);
            frame.dynamic = std::move(part.dynamic);
            frame.bytes += part.bytes;
        }
        out.push_back(std::move(frame));
        at += save->pairs;
    }
    if (stored != storage.size()) {
        throw std::logic_error {
            "automatic callable frame storage does not match the compiled frames"
        };
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::compiled_frame_count(
    const CompiledBody& body, const std::uint64_t* words,
    const std::uint64_t pairs) const
{
    std::uint32_t count = 0U;
    for (std::uint64_t at = 0U; at < pairs; ++count) {
        const auto identity = static_cast<std::uint32_t>(words[2U * at]);
        std::uint32_t size = 0U;
        for (const auto& candidate : body.frame_saves) {
            if (candidate.identity == identity) {
                size = candidate.pairs;
                break;
            }
        }
        if (size == 0U) {
            break;
        }
        at += size;
    }
    return count;
}

void Interpreter::Impl::StaticKernel::save_frame_storage(
    const std::uint32_t member_index, const std::uint32_t pc,
    const CallableFramePush& op, Member::Frame& frame)
{
    // The strings, container bindings and reference-format values a frame
    // lists, with their bytes.
    auto& member = members_[member_index];
    frame.string_ids.assign(op.strings.begin(), op.strings.end());
    for (const auto id : frame.string_ids) {
        if (id >= member.strings.size()) {
            fail(member_index, pc, "invalid string register ID");
        }
        frame.strings.push_back(member.strings[id]);
        // The reference's frame accounting (simir_execution: a string's
        // object and its bytes).
        frame.bytes += sizeof(std::string) + frame.strings.back().size();
    }
    frame.container_ids.assign(op.containers.begin(), op.containers.end());
    for (const auto id : frame.container_ids) {
        if (id >= member.container_registers.size()) {
            fail(member_index, pc, "invalid container register ID");
        }
        frame.containers.push_back(member.container_registers[id]);
        if (member.dynamic_container(id)) {
            const auto& value = member.dynamic_containers[id];
            frame.bytes += sizeof(ContainerValue)
                + container_value_storage_bytes(*value);
            frame.dynamic.push_back(value);
        } else {
            frame.dynamic.push_back(nullptr);
        }
    }
}

void Interpreter::Impl::StaticKernel::push_frame(
    const std::uint32_t member_index, const std::uint32_t pc, Member::Frame frame)
{
    auto& member = members_[member_index];
    if (frame.bytes > maximum_container_storage_bytes
            - std::min(member.frame_bytes, maximum_container_storage_bytes)) {
        fail(member_index, pc,
            "automatic callable frames exceed their owning-storage budget");
    }
    member.frame_bytes += frame.bytes;
    member.frames.push_back(std::move(frame));
}

Interpreter::Impl::StaticKernel::Member::Frame
Interpreter::Impl::StaticKernel::pop_frame(const std::uint32_t member_index,
    const std::uint32_t pc, const CallableFramePop& op, FrameResults& kept)
{
    // The newest frame, which must be this callable's, goes; its strings
    // and container registers return (the caller restores its registers),
    // after the values the call's results keep are taken into `kept`.
    auto& member = members_[member_index];
    if (member.frames.empty() || member.frames.back().identity != op.identity) {
        fail(member_index, pc, "automatic callable frame stack mismatch");
    }
    for (const auto id : op.preserve_strings) {
        if (id >= member.strings.size()) {
            fail(member_index, pc, "invalid string register ID");
        }
        kept.strings.push_back(member.strings[id]);
    }
    for (const auto id : op.preserve_containers) {
        if (id >= member.container_registers.size()) {
            fail(member_index, pc, "invalid container register ID");
        }
        kept.containers.push_back(member.container_registers[id]);
        kept.dynamic.push_back(member.dynamic_container(id)
                ? member.dynamic_containers[id] : nullptr);
    }
    auto frame = std::move(member.frames.back());
    member.frames.pop_back();
    for (std::size_t entry = 0U; entry < frame.string_ids.size(); ++entry) {
        if (frame.string_ids[entry] >= member.strings.size()) {
            fail(member_index, pc, "invalid string register ID");
        }
        member.strings[frame.string_ids[entry]] = std::move(frame.strings[entry]);
    }
    for (std::size_t entry = 0U; entry < frame.container_ids.size(); ++entry) {
        if (frame.container_ids[entry] >= member.container_registers.size()) {
            fail(member_index, pc, "invalid container register ID");
        }
        member.container_registers[frame.container_ids[entry]]
            = frame.containers[entry];
        if (entry < frame.dynamic.size() && frame.dynamic[entry]) {
            member.dynamic_containers[frame.container_ids[entry]]
                = std::move(frame.dynamic[entry]);
        }
    }
    member.frame_bytes -= frame.bytes;
    return frame;
}

void Interpreter::Impl::StaticKernel::keep_frame_results(
    const std::uint32_t member_index, const std::uint32_t pc,
    const CallableFramePop& op, FrameResults& kept)
{
    // The call's string and container results, over the restored caller's.
    auto& member = members_[member_index];
    for (std::size_t entry = 0U; entry < op.preserve_strings.size()
         && entry < kept.strings.size(); ++entry) {
        member.strings[op.preserve_strings[entry]] = std::move(kept.strings[entry]);
    }
    for (std::size_t entry = 0U; entry < op.preserve_containers.size()
         && entry < kept.containers.size(); ++entry) {
        if (op.preserve_containers[entry] >= member.container_registers.size()) {
            fail(member_index, pc, "invalid container register ID");
        }
        member.container_registers[op.preserve_containers[entry]]
            = kept.containers[entry];
        if (kept.dynamic[entry]) {
            member.dynamic_containers[op.preserve_containers[entry]]
                = std::move(kept.dynamic[entry]);
        }
    }
}

void Interpreter::Impl::StaticKernel::frame_storage(
    const std::uint32_t member_index, const std::uint32_t pc, const bool push,
    CompiledBody* const instance, const CompiledBody* const program,
    const std::uint32_t save)
{
    // The runtime's part of a compiled recursive callable's frame
    // (KOp::frame_push and frame_pop sub 1): the frame's registers are on
    // the compiled frame stack, and the strings, container bindings,
    // reference-format values and private-array contents its push lists
    // (values the runtime library owns) go on the member's frames and
    // array stack, which the running thread owns, as a frame without
    // registers. Each activation of a subprogram elaborates its
    // declarations anew (IEEE 1076-2019 14.6 b), 4.3): a recursive call
    // gets fresh storage, and the return gives the caller's back.
    auto& member = members_[member_index];
    if (pc >= member.operations().size()) {
        fail(member_index, pc, "automatic callable frame operation is invalid");
    }
    const auto& operation = member.operations()[pc];
    if (push) {
        const auto* op = operation_get_if<CallableFramePush>(&operation);
        if (op == nullptr) {
            fail(member_index, pc, "automatic callable frame operation is not a push");
        }
        if (member.private_frame(op->identity)) {
            save_private_arrays(member, *op);
        }
        Member::Frame frame;
        frame.identity = op->identity;
        frame.depth = running_call_depth(member);
        save_frame_storage(member_index, pc, *op, frame);
        // Registers wider than the frame stack's words that the compiled
        // body holds as reference values (a run-time-width value).
        if (instance != nullptr && program != nullptr && save < program->frame_saves.size()) {
            const auto& entry = program->frame_saves[save];
            for (auto at = entry.wide_begin; at < entry.wide_end; ++at) {
                // A register the call's result keeps is not restored, as
                // the frame items leave it out (compile_member).
                if ((program->frame_wide[at] & 0x80000000U) != 0U) {
                    continue;
                }
                const auto index = program->frame_wide[at];
                if (index < instance->wide_registers.size()) {
                    frame.ids.push_back(index);
                    frame.values.push_back(instance->wide_registers[index]);
                    frame.bytes += sizeof(PackedLogic4)
                        + frame.values.back().aval_words().size_bytes()
                        + frame.values.back().bval_words().size_bytes();
                }
            }
        }
        push_frame(member_index, pc, std::move(frame));
        return;
    }
    const auto* op = operation_get_if<CallableFramePop>(&operation);
    if (op == nullptr) {
        fail(member_index, pc, "automatic callable frame operation is not a pop");
    }
    if (member.private_frame(op->identity)) {
        restore_private_arrays(member_index, pc, *op);
    }
    FrameResults kept;
    auto frame = pop_frame(member_index, pc, *op, kept);
    keep_frame_results(member_index, pc, *op, kept);
    if (instance != nullptr) {
        for (std::size_t item = 0U; item < frame.ids.size(); ++item) {
            if (frame.ids[item] < instance->wide_registers.size()) {
                instance->wide_registers[frame.ids[item]] = std::move(frame.values[item]);
            }
        }
    }
}

bool Interpreter::Impl::StaticKernel::saves_compiled_registers(
    const Member& member) const noexcept
{
    if (!member.compiled || member.generic_mode) {
        return false;
    }
    if (member.kind == StaticKernelMemberKind::behavioral) {
        return true;
    }
    // A registered or combinational member's reference registers are its
    // state until its first compiled run (debug_register).
    return member.vhdl && !member.fresh;
}

void Interpreter::Impl::StaticKernel::save_thread_registers()
{
    // A compiled behavioral member keeps its registers (a loop counter, a
    // process variable) in the compiled register file, which the saved
    // image does not hold: the reference copies, exact with their 'U' and
    // weak masks, are what is saved (run_state_io).
    // So does a compiled VHDL member of the other kinds, whose process
    // variables persist across its activations (IEEE 1076-2019 11.3), once
    // it has run compiled.
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        auto& member = members_[index];
        if (!saves_compiled_registers(member)) {
            continue;
        }
        const auto& body = *member.compiled;
        for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
            if (auto value = exact_register(body, index, static_cast<RegisterId>(reg))) {
                member.registers[reg] = std::move(*value);
            }
        }
        // A load the compiled code skips (elide_container_round_trips): a
        // restored reference evaluator reads the register as the element.
        for (const auto& [reg, container] : body.elided_loads) {
            if (reg < member.registers.size() && container < containers_.size()) {
                member.registers[reg] = container_element(containers_[container], 0U);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::restore_thread_registers()
{
    // The restored reference registers become the compiled register file.
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        if (saves_compiled_registers(member)) {
            sync_compiled_registers(index);
        }
    }
}

void Interpreter::Impl::StaticKernel::sync_behavioral_registers(
    const std::uint32_t member_index, const std::uint32_t keep)
{
    auto& member = members_[member_index];
    const auto& body = *member.compiled;
    // Exact values, with the registers' kinds and the 'U' and weak masks of a
    // tracked nine-value register: the reference evaluator continues from
    // them.
    for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
        if (reg == keep) {
            continue;
        }
        if (auto value = exact_register(body, member_index, static_cast<RegisterId>(reg))) {
            member.registers[reg] = std::move(*value);
        }
    }
    // A load the compiled code skips (elide_container_round_trips): the
    // reference evaluator's program still reads the register, which holds
    // the element wherever that program reads it.
    for (const auto& [reg, container] : body.elided_loads) {
        if (reg != keep && reg < member.registers.size() && container < containers_.size()) {
            member.registers[reg] = container_element(containers_[container], 0U);
        }
    }
}

void Interpreter::Impl::StaticKernel::collect_timers()
{
    const auto now = kernel_now();
    while (!timers_.empty() && timers_.top().time <= now) {
        const auto timer = timers_.top();
        timers_.pop();
        if (timer.net_delay) {
            // A delayed write's changes land before the threads of this
            // time step run: the update event of a delayed net (IEEE
            // 1800-2023 4.4.2.2).
            net_delay_mature(timer.thread, now);
            continue;
        }
        const auto& thread = threads_[timer.thread];
        if (thread.alive && !thread.queued && thread.epoch == timer.epoch) {
            ready_thread(timer.thread);
        }
    }
    // VHDL timers expire in the update phase of their time (vhdl_timer_due)
    // and resume their processes in the following delta.
    if (vhdl_timers_released_) {
        vhdl_timers_released_ = false;
        defer_splits_ = has_source_wires_;
        while (!vhdl_timers_.empty() && vhdl_timers_.top().time <= now) {
            const auto timer = vhdl_timers_.top();
            vhdl_timers_.pop();
            if (timer.projected) {
                // A projected transaction reaches its time: the driver's new
                // value is this update phase's, before the processes whose
                // wait expired at this time run (IEEE 1076-2019 14.7.5.3).
                if (projected_timer_live(timer)) {
                    projected_mature(timer.thread, now);
                }
                continue;
            }
            const auto& thread = threads_[timer.thread];
            if (thread.alive && !thread.queued && thread.epoch == timer.epoch) {
                ready_thread(timer.thread);
            }
        }
        if (has_source_wires_) {
            flush_split_updates();
        }
    }
}

std::optional<SimulationTick> Interpreter::Impl::StaticKernel::next_vhdl_timer()
{
    while (!vhdl_timers_.empty()) {
        const auto& top = vhdl_timers_.top();
        if (top.projected) {
            if (projected_timer_live(top)) {
                return top.time;
            }
            vhdl_timers_.pop();
            continue;
        }
        const auto& thread = threads_[top.thread];
        if (thread.alive && !thread.queued && thread.epoch == top.epoch) {
            return top.time;
        }
        vhdl_timers_.pop();
    }
    return std::nullopt;
}

void Interpreter::Impl::StaticKernel::arm_vhdl_timer()
{
    const auto next = next_vhdl_timer();
    if (!next || stopped_) {
        return;
    }
    const auto time = *next;
    // (The kernel's time: a warped step's timers up to it have run.)
    if (time <= kernel_now()) {
        return;
    }
    // A task already pending at this time, or at an earlier one (which
    // re-arms when it runs), covers the timer. A later pending task stays
    // scheduled: its time is not armed again (a second task at one time
    // would begin a second update cycle there, after the first one's
    // projected transactions were stamped; IEEE 1076-2019 16.2.4).
    if (const auto pending = armed_vhdl_timers_.upper_bound(impl_.scheduler.now());
        pending != armed_vhdl_timers_.end() && *pending <= time) {
        return;
    }
    armed_vhdl_timers_.insert(time);
    struct KernelVhdlTimerTask {
        Interpreter::Impl* owner { };
        SimulationTick time { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelVhdlTimerTask,
        +[](Scheduler&, const KernelVhdlTimerTask& scheduled) {
            if (scheduled.owner->static_kernel) {
                scheduled.owner->static_kernel->vhdl_timer_due(scheduled.time);
            }
        }>(KernelVhdlTimerTask { &impl_, time });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.vhdl_timer", task.invoke), true);
    static_cast<void>(registered_kind);
    // IEEE 1076-2019 14.7.5.3: the signals update first; the processes whose
    // timeout expired run in the next delta with those the updates wake.
    impl_.scheduler.schedule_internal_at(
        time, SchedulerPhase::update, host_process_, task);
}

void Interpreter::Impl::StaticKernel::vhdl_timer_due(const SimulationTick time)
{
    armed_vhdl_timers_.erase(time);
    // The host's time step: a step the kernel warped to before is past.
    warp_time_.reset();
    vhdl_timers_released_ = true;
    // The update phase of a new time begins a cycle: events and transactions
    // of the cycles before it are past (IEEE 1076-2019 16.2.4).
    begin_update_cycle();
    impl_.queue_next_delta(host_process_);
    mature_projected_due();
}

void Interpreter::Impl::StaticKernel::mature_projected_due()
{
    // The projected transactions that reach their time are this update phase's
    // (IEEE 1076-2019 14.7.5.3): the drivers' new values are written, and
    // published to the host's observers, here, before the delta in which the
    // processes they wake run.
    const auto now = kernel_now();
    bool matured = false;
    defer_splits_ = has_source_wires_;
    for (std::uint32_t site = 0U; site < projected_sites_.size(); ++site) {
        const bool due = std::ranges::any_of(projected_sites_[site].bits,
            [&](const std::vector<ProjectedTransaction>& list) {
                return !list.empty() && list.front().time <= now;
            });
        if (due) {
            projected_mature(site, now);
            matured = true;
        }
    }
    if (has_source_wires_) {
        flush_split_updates();
    }
    if (matured) {
        publish_pending_outputs();
    }
}

void Interpreter::Impl::StaticKernel::arm_timer()
{
    // A timer whose thread was killed or moved on (disable, disable fork)
    // still holds its time step, as the reference's scheduled resumption of
    // the process does: simulation time reaches it (collect_timers drops it).
    if (stopped_) {
        return;
    }
    drop_lapsed_net_delay_timers();
    if (timers_.empty()) {
        arm_warp_end();
        return;
    }
    const auto time = timers_.top().time;
    if (armed_timer_ && *armed_timer_ <= time
        && *armed_timer_ > impl_.scheduler.now()) {
        return;
    }
    if (warp_time_ && time <= impl_.scheduler.now()) {
        return;
    }
    armed_timer_ = time;
    struct KernelTimerTask {
        Interpreter::Impl* owner { };
        SimulationTick time { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelTimerTask,
        +[](Scheduler&, const KernelTimerTask& scheduled) {
            if (scheduled.owner->static_kernel) {
                scheduled.owner->static_kernel->timer_due(scheduled.time);
            }
        }>(KernelTimerTask { &impl_, time });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.timer", task.invoke), true);
    static_cast<void>(registered_kind);
    impl_.scheduler.schedule_internal_systemverilog_at(
        time, SchedulerPhase::active, host_process_, task);
}

void Interpreter::Impl::StaticKernel::arm_warp_end()
{
    if (!warp_time_ || *warp_time_ <= impl_.scheduler.now()) {
        return;
    }
    // The last warped step ended the run: time must still reach it, so the
    // run completes at the time of its last event.
    struct KernelWarpEndTask {
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelWarpEndTask,
        +[](Scheduler&, const KernelWarpEndTask&) { }>(
        KernelWarpEndTask { });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.warp_end", task.invoke), true);
    static_cast<void>(registered_kind);
    impl_.scheduler.schedule_internal_systemverilog_at(
        *warp_time_, SchedulerPhase::active, host_process_, task);
}

std::optional<SimulationTick> Interpreter::Impl::StaticKernel::next_timer()
{
    // Lapsed timers included (arm_timer): the time steps they hold are the
    // reference's too.
    drop_lapsed_net_delay_timers();
    if (timers_.empty()) {
        return std::nullopt;
    }
    return timers_.top().time;
}

void Interpreter::Impl::StaticKernel::append_timer_times(
    std::vector<SimulationTick>& times) const
{
    // Copies: a priority queue cannot be walked in place.
    for (auto queue = timers_; !queue.empty(); queue.pop()) {
        const auto& timer = queue.top();
        const bool live = timer.net_delay
            ? net_delay_timer_live(timer)
            : (timer.thread < threads_.size() && threads_[timer.thread].alive
                && threads_[timer.thread].epoch == timer.epoch);
        if (live) {
            times.push_back(timer.time);
        }
    }
    for (auto queue = vhdl_timers_; !queue.empty(); queue.pop()) {
        const auto& timer = queue.top();
        if (timer.projected
                ? projected_timer_live(timer)
                : (timer.thread < threads_.size() && threads_[timer.thread].alive
                    && threads_[timer.thread].epoch == timer.epoch)) {
            times.push_back(timer.time);
        }
    }
    for (auto queue = hosted_timers_; !queue.empty(); queue.pop()) {
        times.push_back(queue.top().time);
    }
}

bool Interpreter::Impl::StaticKernel::net_delay_timer_live(const Timer& timer) const
{
    return timer.thread < net_delay_sites_.size()
        && net_delay_sites_[timer.thread].pending.wakes.contains(timer.time);
}

void Interpreter::Impl::StaticKernel::drop_lapsed_net_delay_timers()
{
    // A delayed change that a later one superseded or a pulse filter
    // deleted leaves no wake; the reference cancels its task, so the time
    // step it held is not reached.
    while (!timers_.empty() && timers_.top().net_delay
        && !net_delay_timer_live(timers_.top())) {
        timers_.pop();
    }
}

PackedLogic4 Interpreter::Impl::StaticKernel::net_delay_driver_value(
    const std::uint32_t slot_index, const ProcessId process) const
{
    const auto& slot = slots_[slot_index];
    if (!slot.resolved) {
        return slot_value(slot_index);
    }
    // The member's own source of a net with several (Slot::net_processes).
    const auto words = slot.words;
    const auto* planes = arena_.data() + slot.offset
        + (slot.planes + 4U * net_source_index(slot_index, process)) * words;
    const auto plane = [&](const std::uint32_t index) {
        return std::span<const std::uint64_t> { planes + index * words, words };
    };
    return Impl::coerce_value_kind(
        PackedLogic4::from_logic9_word_planes(
            slot.width, plane(0U), plane(1U), plane(2U), plane(3U)),
        ValueKind::logic4);
}

void Interpreter::Impl::StaticKernel::net_delay_write(
    const std::uint32_t member_index, const std::uint32_t pc,
    const WriteNetDelay& operation, const PackedLogic4& source)
{
    if (shadow_ != nullptr) {
        VerifyHostWrite record;
        record.kind = 3U;
        record.signal = operation.signal.id();
        record.offset = operation.offset ? static_cast<std::int64_t>(*operation.offset) : -1;
        record.value = source.to_msb_string();
        if (shadow_host_write(std::move(record), false, nullptr)) {
            return;
        }
    }
    const auto signal = operation.signal.id();
    if (signal >= slot_of_signal_.size()) {
        fail(member_index, pc,
            "static kernel interconnect delay target is not a signal");
    }
    const std::uint32_t offset = operation.offset.value_or(0U);
    const auto width = static_cast<std::uint32_t>(source.width());
    // The part of the run that one slot holds: its slot, its first bit in
    // the slot, its first bit in the run and its width.
    struct Part {
        std::uint32_t slot { };
        std::uint32_t offset { };
        std::uint32_t source_offset { };
        std::uint32_t width { };
    };
    std::vector<Part> parts;
    const auto family = family_of_signal_[signal];
    const bool in_leaf = family != no_slot;
    if (in_leaf) {
        // A run of a proxy (an alias of several nets) is stored in the
        // leaves it covers, the way a delay-free write of it stores them;
        // a run over several leaves writes each leaf's part, and each part
        // has a site of its own.
        const std::uint64_t end = std::uint64_t { offset } + width;
        for (const auto& leaf : families_[family].leaves) {
            const std::uint64_t low = std::max<std::uint64_t>(offset, leaf.offset);
            const std::uint64_t high
                = std::min<std::uint64_t>(end, std::uint64_t { leaf.offset } + leaf.width);
            if (low >= high) {
                continue;
            }
            parts.push_back({ leaf.slot, static_cast<std::uint32_t>(low - leaf.offset),
                static_cast<std::uint32_t>(low - offset),
                static_cast<std::uint32_t>(high - low) });
        }
        std::uint64_t covered = 0U;
        for (const auto& part : parts) {
            covered += part.width;
        }
        if (parts.empty() || covered != width) {
            fail(member_index, pc,
                "interconnect delay write is outside the leaves of its target");
        }
    } else if (slot_of_signal_[signal] == no_slot) {
        // A signal the host owns (a mirrored input of the kernel, a signal
        // other processes write): the delayed write is the reference
        // algorithm's, and its commit reaches the kernel's mirror as any
        // host commit does (IEEE 1364-2005 16.2.4).
        impl_.schedule_net_delay(member_process_[member_index], operation,
            source);
        return;
    } else {
        parts.push_back({ slot_of_signal_[signal], offset, 0U, width });
    }
    const auto value = Impl::coerce_value_kind(source, ValueKind::logic4);
    const auto process = member_process_[member_index];
    const auto now = kernel_now();
    for (std::uint32_t part_index = 0U; part_index < parts.size(); ++part_index) {
        const auto& part = parts[part_index];
        const auto slot_index = part.slot;
        const auto& slot = slots_[slot_index];
        if (part.width == 0U || part.offset > slot.width
            || part.width > slot.width - part.offset
            || (!operation.offset && !in_leaf && part.width != slot.width)) {
            fail(member_index, pc,
                "interconnect delay write range is outside its target signal");
        }
        const auto piece = parts.size() == 1U
            ? value : value.extract_bits(part.source_offset, part.width);
        const auto current = net_delay_driver_value(slot_index, process);
        // Site by part, member and operation (net_delay_site_key).
        const auto key = net_delay_site_key(member_index, pc, part_index);
        auto found = net_delay_site_of_.find(key);
        if (found == net_delay_site_of_.end()) {
            // Nothing pending and nothing to change: the usual case.
            if (current.extract_bits(part.offset, part.width) == piece) {
                continue;
            }
            found = net_delay_site_of_.emplace(key,
                static_cast<std::uint32_t>(net_delay_sites_.size())).first;
            auto& made = net_delay_sites_.emplace_back();
            made.member = member_index;
            made.pc = pc;
            made.part = part_index;
            made.slot = slot_index;
            made.offset = part.offset;
            made.width = part.width;
            made.pending.bits.resize(part.width);
        } else if (net_delay_sites_[found->second].pending.wakes.empty()
            && current.extract_bits(part.offset, part.width) == piece) {
            continue;
        }
        const auto site_index = found->second;
        auto& site = net_delay_sites_[site_index];
        for (std::uint32_t bit = 0U; bit < part.width; ++bit) {
            // The table of the bit of the target signal (the reference's
            // rule, Impl::schedule_net_delay): a live reannotation may
            // retime some bits of the load alone.
            const auto limits = impl_.net_delay_limits(
                process, operation, offset + part.source_offset + bit);
            site.pending.change(bit, current.get(part.offset + bit), piece.get(bit),
                now, limits.delays, limits.rejects, limits.errors,
                [&](const SimulationTick, const SimulationTick time,
                    PendingNetDelayWrites::Wake&) {
                    timers_.push({ time, process, timer_sequence_++, site_index, 0U,
                        true });
                },
                [](PendingNetDelayWrites::Wake&) { });
        }
    }
}

bool Interpreter::Impl::StaticKernel::member_projects(
    const std::uint32_t member_index, const SignalId signal) const
{
    const auto key = (std::uint64_t { member_index } << 32U) | signal;
    {
        // (Compiles run in parallel, Q-C4-4: the answer is a pure function
        // of the key.)
        const std::scoped_lock shared { compile_shared_ };
        if (const auto cached = member_projects_cache_.find(key);
            cached != member_projects_cache_.end()) {
            return cached->second;
        }
    }
    const auto remember = [&](const bool value) {
        const std::scoped_lock shared { compile_shared_ };
        member_projects_cache_.emplace(key, value);
        return value;
    };
    // A driving program's assignments edit its invoking process's driver
    // (step 4d): what that process's other assignments and programs make
    // later transactions on, the program's compiled body assigns through
    // the waveform too (step 4d-2).
    if (const auto driver = members_[member_index].driver;
        driver != no_slot && member_projects(driver, signal)) {
        return remember(true);
    }
    for (const auto& operation : members_[member_index].operations()) {
        const bool found = visit_operation([&](const auto& op) -> bool {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                // A program the member invokes makes later transactions on
                // the actual of a slot (step 4d-2): on the member's driver,
                // the invoking process's (10.5.2.1).
                if (op.callee >= subprogram_projected_slots_.size()) {
                    return false;
                }
                for (const auto slot : subprogram_projected_slots_[op.callee]) {
                    if (slot < op.signals.size() && !op.signals[slot].is_slot()
                        && op.signals[slot].id() == signal) {
                        return true;
                    }
                }
                return false;
            } else if constexpr (requires { op.signal.id(); }) {
                return projects_transactions(op) && op.signal.id() == signal;
            } else {
                return false;
            }
        }, operation);
        if (found) {
            return remember(true);
        }
    }
    return remember(false);
}

void Interpreter::Impl::StaticKernel::projected_operation(
    const std::uint32_t member_index, const std::uint32_t pc,
    const std::function<PackedLogic4(RegisterId)>& read)
{
    SignalId signal { };
    std::optional<std::uint32_t> offset;
    // Inline for the one or two elements an assignment usually has (no
    // allocation per assignment).
    boost::container::small_vector<ProjectedWaveformValue, 2U> elements;
    SimulationTick rejection { };
    auto mode = ProjectedDelayMode::inertial;
    const auto dynamic_offset = [&](const DynamicIndex& selection) {
        try {
            return dynamic_index_offset(read(selection.index), selection);
        } catch (const std::invalid_argument& error) {
            fail(member_index, pc, error.what());
        }
    };
    visit_operation([&](const auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, WriteProjected>
            || std::is_same_v<T, WriteProjectedSlice>
            || std::is_same_v<T, WriteProjectedDynamicSlice>) {
            signal = op.signal.id();
            rejection = op.rejection;
            mode = op.mode;
            elements.push_back({ read(op.source), op.delay });
            if constexpr (std::is_same_v<T, WriteProjectedSlice>) {
                offset = static_cast<std::uint32_t>(op.offset);
            } else if constexpr (std::is_same_v<T, WriteProjectedDynamicSlice>) {
                offset = dynamic_offset(op.selection);
            }
        } else if constexpr (std::is_same_v<T, WriteProjectedWaveform>
            || std::is_same_v<T, WriteProjectedWaveformSlice>
            || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
            signal = op.signal.id();
            mode = op.mode;
            for (const auto& element : op.elements) {
                elements.push_back({ read(element.source),
                    Impl::projected_element_delay(element,
                        element.delay_source ? read(*element.delay_source)
                                             : read(element.source)),
                    element.null });
            }
            rejection = Impl::projected_rejection(op.rejection,
                std::span<const ProjectedWaveformValue> { elements.data(), elements.size() });
            if constexpr (std::is_same_v<T, WriteProjectedWaveformSlice>) {
                offset = static_cast<std::uint32_t>(op.offset);
            } else if constexpr (std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                offset = dynamic_offset(op.selection);
            }
        }
    }, members_[member_index].operations()[pc]);
    // An assignment to a contextual program's slot drives the activation's
    // actual (REPLAN R3 step 4d).
    if (const auto& member = members_[member_index]; !member.write_slots.empty()) {
        if (const auto found = member.write_slots.find(pc);
            found != member.write_slots.end()
            && found->second < member.bound_signals.size()) {
            signal = member.bound_signals[found->second];
        }
    }
    projected_write(member_index, pc, signal,
        std::span<const ProjectedWaveformValue> { elements.data(), elements.size() },
        offset, rejection, mode);
}

bool Interpreter::Impl::StaticKernel::shadow_projected(const SignalId signal,
    const std::optional<std::uint32_t> offset,
    std::span<const ProjectedWaveformValue> elements,
    const SimulationTick rejection, const ProjectedDelayMode mode)
{
    // A projected assignment edits the driver's waveform and schedules its
    // transactions: recorded, and in the reference replay not made.
    if (elements.size() == 1U && elements.front().delay == 0U && rejection == 0U
        && mode == ProjectedDelayMode::inertial) {
        // A single zero-delay inertial element of a driver without pending
        // transactions (the compiled code's plain store, which the planner
        // and the compiler only use for such a driver) lands in the same
        // update phase as a plain staged write: one record for both.
        VerifyHostWrite plain;
        plain.kind = 0U;
        plain.signal = signal;
        plain.offset = offset ? static_cast<std::int64_t>(*offset) : -1;
        plain.domain = static_cast<std::uint32_t>(SignalUpdateDomain::generic);
        plain.value = elements.front().value.to_msb_string();
        return shadow_host_write(std::move(plain), false, nullptr);
    }
    VerifyHostWrite record;
    record.kind = 4U;
    record.signal = signal;
    record.offset = offset ? static_cast<std::int64_t>(*offset) : -1;
    record.domain = static_cast<std::uint32_t>(mode);
    for (const auto& element : elements) {
        record.value += (element.null != 0U
                                ? std::string(element.null == 1U ? "null-bus"
                                                                 : "null-register")
                                : element.value.to_msb_string())
            + "@" + std::to_string(element.delay) + ";";
    }
    record.value += "|" + std::to_string(rejection);
    return shadow_host_write(std::move(record), false, nullptr);
}

void Interpreter::Impl::StaticKernel::projected_write(
    const std::uint32_t member_index, const std::uint32_t pc, const SignalId signal,
    std::span<const ProjectedWaveformValue> elements,
    const std::optional<std::uint32_t> offset, const SimulationTick rejection,
    const ProjectedDelayMode mode)
{
    if (signal >= slot_of_signal_.size()) {
        fail(member_index, pc, "static kernel projected write targets no signal");
    }
    if (!owned(signal)) {
        // A host signal: the host's driver holds the waveform. In the
        // reference replay the assignment is recorded, not made.
        if (shadow_ != nullptr && shadow_projected(signal, offset, elements, rejection, mode)) {
            return;
        }
        write_host_projected(member_index, signal, elements,
            offset ? std::optional<std::size_t> { *offset } : std::nullopt,
            rejection, mode);
        return;
    }
    // A driving program's assignment edits its invoking process's driver
    // (step 4d), which may have pending transactions of the process's own.
    const auto driver = members_[member_index].driver;
    if (elements.size() == 1U && elements.front().delay == 0U && rejection == 0U
        && mode == ProjectedDelayMode::inertial && elements.front().null == 0U
        && !member_projects(member_index, signal)
        && (driver == no_slot || !member_projects(driver, signal))) {
        // A single zero-delay inertial element of a driver that never has
        // pending transactions: applied in the round's update phase
        // (commit_round).
        if (slot_of_signal_[signal] == no_slot) {
            fail(member_index, pc,
                "static kernel VHDL write targets an aggregate proxy");
        }
        Pending pending;
        pending.kind = offset ? PendingKind::slice : PendingKind::whole;
        pending.member = member_index;
        pending.instruction = pc;
        pending.target = signal;
        pending.offset = offset.value_or(0U);
        pending.value = elements.front().value;
        push_generic_pending(std::move(pending));
        return;
    }
    projected_edit(member_index, pc, signal, elements, offset, rejection, mode);
}

void Interpreter::Impl::StaticKernel::projected_edit(
    const std::uint32_t member_index, const std::uint32_t pc, const SignalId signal,
    std::span<const ProjectedWaveformValue> elements,
    const std::optional<std::uint32_t> offset, const SimulationTick rejection,
    const ProjectedDelayMode mode)
{
    // IEEE 1076-2019 10.5.2.2: the new transactions edit the projected output
    // waveform of the member's driver, per scalar element, by the rules of
    // 10.5.2.2 a), b) and, for inertial delay, 1) to 5).
    const auto slot_index = slot_of_signal_[signal];
    if (slot_index == no_slot) {
        fail(member_index, pc, "static kernel projected write targets an aggregate proxy");
    }
    if (elements.empty()) {
        fail(member_index, pc, "a projected waveform must contain at least one element");
    }
    const auto& slot = slots_[slot_index];
    const auto width = static_cast<std::uint32_t>(elements.front().value.width());
    const auto first = offset.value_or(0U);
    for (const auto& element : elements) {
        if (element.value.width() != width) {
            fail(member_index, pc, "projected-waveform element widths do not match");
        }
    }
    if (width == 0U || first > slot.width || width > slot.width - first
        || (!offset && width != slot.width)) {
        fail(member_index, pc, "projected write range is outside its target signal");
    }
    const auto now = kernel_now();
    const auto first_delay = elements.front().delay;
    if (shadow_ != nullptr && shadow_->reference) {
        // The reference replay does not edit the waveform or arm timers; its
        // zero-delay element is queued like the compiled run's.
        static_cast<void>(shadow_projected(signal, offset, elements, rejection, mode));
        if (first_delay == 0U) {
            push_projected_pending(member_index, pc, signal, offset, elements.front());
        }
        return;
    }
    if (shadow_ != nullptr) {
        static_cast<void>(shadow_projected(signal, offset, elements, rejection, mode));
    }
    if (mode == ProjectedDelayMode::inertial && rejection > first_delay) {
        fail(member_index, pc,
            "projected-waveform rejection limit exceeds its first delay");
    }
    for (std::size_t index = 0U; index < elements.size(); ++index) {
        if (index != 0U && elements[index].delay <= elements[index - 1U].delay) {
            fail(member_index, pc, "projected-waveform delays must be strictly ascending");
        }
        if (elements[index].delay > std::numeric_limits<SimulationTick>::max() - now) {
            fail(member_index, pc,
                "simulation time overflow while scheduling projected waveform");
        }
    }
    // The driver's waveform: a driving program's assignment edits its
    // invoking process's (step 4d).
    const auto driver = members_[member_index].driver != no_slot
        ? members_[member_index].driver : member_index;
    const auto key = (std::uint64_t { driver } << 32U) | slot_index;
    auto found = projected_site_of_.find(key);
    if (found == projected_site_of_.end()) {
        found = projected_site_of_.emplace(key,
            static_cast<std::uint32_t>(projected_sites_.size())).first;
        auto& made = projected_sites_.emplace_back();
        made.member = driver;
        made.slot = slot_index;
        made.bits.resize(slot.width);
    }
    const auto site_index = found->second;
    auto& site = projected_sites_[site_index];
    // An element's code for a bit: its STD_ULOGIC character, or a null
    // element's (10.5.2.2) null code; a plain slot's bus null is its value,
    // 'Z', the resolution of no sources (14.7.3.2).
    const auto code_of = [&](const std::size_t element, const std::uint32_t bit) {
        const auto& value = elements[element];
        if (value.null == 2U || (value.null == 1U && slot.resolved)) {
            return value.null == 1U ? projected_null_bus : projected_null_register;
        }
        return static_cast<std::uint8_t>(to_char(value.value.get_logic9(bit)));
    };
    const auto first_time = now + first_delay;
    // Which old transactions an inertial assignment keeps: by element, or,
    // for a multi-bit VHDL scalar written whole, by the whole transaction
    // (10.5.2.2 compares value components of transactions, not of bits).
    // Per transaction flags; inline for the few transactions a driver
    // usually holds (no allocation per assignment).
    using TransactionFlags = boost::container::small_vector<std::uint8_t, 8U>;
    std::optional<TransactionFlags> scalar_retained;
    if (mode == ProjectedDelayMode::inertial && first == 0U && width == slot.width) {
        const auto scalar = impl_.vhdl_scalar_widths.find(signal);
        if (scalar != impl_.vhdl_scalar_widths.end() && scalar->second == width) {
            std::size_t old_count = std::numeric_limits<std::size_t>::max();
            bool aligned = true;
            for (std::uint32_t bit = 0U; bit < width && aligned; ++bit) {
                std::size_t kept { };
                while (kept < site.bits[bit].size()
                    && site.bits[bit][kept].time < first_time) {
                    ++kept;
                }
                if (old_count == std::numeric_limits<std::size_t>::max()) {
                    old_count = kept;
                } else if (kept != old_count) {
                    aligned = false;
                }
            }
            for (std::size_t index = 0U; aligned && index < old_count; ++index) {
                for (std::uint32_t bit = 1U; bit < width; ++bit) {
                    if (site.bits[bit][index].time != site.bits[0][index].time) {
                        aligned = false;
                        break;
                    }
                }
            }
            if (aligned && old_count != 0U
                && old_count != std::numeric_limits<std::size_t>::max()) {
                const auto threshold = first_time - rejection;
                const auto equals_next = [&](const std::size_t index) {
                    for (std::uint32_t bit = 0U; bit < width; ++bit) {
                        const auto here = site.bits[bit][index].code;
                        const auto next = index + 1U < old_count
                            ? site.bits[bit][index + 1U].code
                            : code_of(0U, bit);
                        if (here != next) {
                            return false;
                        }
                    }
                    return true;
                };
                TransactionFlags retained(old_count + 1U, std::uint8_t { 1U });
                for (std::size_t index = 0U; index < old_count; ++index) {
                    retained[index] = site.bits[0][index].time < threshold ? 1U : 0U;
                }
                for (std::size_t index = old_count; index-- > 0U;) {
                    if (retained[index] == 0U && retained[index + 1U] != 0U
                        && equals_next(index)) {
                        retained[index] = 1U;
                    }
                }
                retained.pop_back();
                scalar_retained = std::move(retained);
            }
        }
    }
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        auto& list = site.bits[first + bit];
        // a) Old transactions at or after the earliest new one are deleted.
        const auto first_deleted = std::ranges::lower_bound(list, first_time, {},
            &ProjectedTransaction::time);
        list.erase(first_deleted, list.end());
        const auto old_count = list.size();
        // b) The new transactions are appended in order.
        for (std::size_t element = 0U; element < elements.size(); ++element) {
            list.push_back({ now + elements[element].delay, code_of(element, bit) });
        }
        if (mode != ProjectedDelayMode::inertial || old_count == 0U) {
            continue;
        }
        // Inertial delay: 1) the new transactions are marked; 2) an old
        // transaction before the first new time minus the rejection limit is
        // marked; 3) an unmarked old transaction that immediately precedes a
        // marked one of the same value is marked; 4) the transaction that
        // gives the driver its current value has already matured and is not
        // in the list; 5) the unmarked are deleted.
        TransactionFlags marked(list.size(), std::uint8_t { 0U });
        for (std::size_t index = old_count; index < list.size(); ++index) {
            marked[index] = 1U;
        }
        if (scalar_retained && scalar_retained->size() == old_count) {
            for (std::size_t index = 0U; index < old_count; ++index) {
                marked[index] = (*scalar_retained)[index];
            }
        } else {
            const auto threshold = first_time - rejection;
            for (std::size_t index = 0U; index < old_count; ++index) {
                marked[index] = list[index].time < threshold ? 1U : 0U;
            }
            for (std::size_t index = list.size() - 1U; index-- > 0U;) {
                if (marked[index] == 0U && marked[index + 1U] != 0U
                    && list[index].code == list[index + 1U].code) {
                    marked[index] = 1U;
                }
            }
        }
        for (std::size_t index = old_count; index-- > 0U;) {
            if (marked[index] == 0U) {
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
            }
        }
    }
    // The transaction at the current time is this delta's update: queued
    // like a zero-delay assignment (committed with the round). The later ones
    // mature through timers.
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        auto& list = site.bits[first + bit];
        if (!list.empty() && list.front().time == now) {
            list.erase(list.begin());
        }
    }
    if (elements.front().delay == 0U) {
        push_projected_pending(member_index, pc, signal, offset, elements.front());
    }
    for (const auto& element : elements) {
        if (element.delay == 0U) {
            continue;
        }
        Timer timer;
        timer.time = now + element.delay;
        timer.order = member_process_[member_index];
        timer.sequence = timer_sequence_++;
        timer.thread = site_index;
        timer.projected = true;
        vhdl_timers_.push(timer);
    }
}

void Interpreter::Impl::StaticKernel::push_projected_pending(
    const std::uint32_t member_index, const std::uint32_t pc, const SignalId signal,
    const std::optional<std::uint32_t> offset, const ProjectedWaveformValue& element)
{
    // A zero-delay element is this delta's update, queued like a zero-delay
    // assignment. A null element of a register driver of a plain slot (one
    // driver per element) leaves the element as it is; of a bus driver it
    // is the value 'Z' (14.7.3.2); of a resolved slot's driver it
    // disconnects the driver's source (set_net_null).
    const bool resolved = slots_[slot_of_signal_[signal]].resolved;
    if (element.null == 2U && !resolved) {
        return;
    }
    Pending pending;
    pending.kind = offset ? PendingKind::slice : PendingKind::whole;
    pending.member = member_index;
    pending.instruction = pc;
    pending.target = signal;
    pending.offset = offset.value_or(0U);
    pending.value = element.value;
    pending.null = resolved ? element.null : std::uint8_t { };
    push_generic_pending(std::move(pending));
}

std::vector<std::vector<StaticKernelProjectedPending>>
Interpreter::Impl::StaticKernel::projected_pending(
    const ProcessId process, const SignalId signal) const
{
    std::vector<std::vector<StaticKernelProjectedPending>> result;
    if (signal >= slot_of_signal_.size() || slot_of_signal_[signal] == no_slot) {
        return result;
    }
    for (const auto& site : projected_sites_) {
        if (site.slot != slot_of_signal_[signal]
            || member_process_[site.member] != process) {
            continue;
        }
        result.resize(site.bits.size());
        for (std::size_t bit = 0U; bit < site.bits.size(); ++bit) {
            for (const auto& transaction : site.bits[bit]) {
                if (transaction.code == projected_null_bus
                    || transaction.code == projected_null_register) {
                    result[bit].push_back({ transaction.time, Logic9::x, true });
                    continue;
                }
                result[bit].push_back({ transaction.time,
                    PackedLogic4::from_logic9_msb_string(
                        std::string(1U, static_cast<char>(transaction.code)))
                        .get_logic9(0U) });
            }
        }
        break;
    }
    return result;
}

bool Interpreter::Impl::StaticKernel::projected_timer_live(const Timer& timer) const
{
    if (timer.thread >= projected_sites_.size()) {
        return false;
    }
    for (const auto& list : projected_sites_[timer.thread].bits) {
        for (const auto& transaction : list) {
            if (transaction.time == timer.time) {
                return true;
            }
        }
    }
    return false;
}

void Interpreter::Impl::StaticKernel::projected_mature(
    const std::uint32_t site_index, const SimulationTick now)
{
    auto& site = projected_sites_[site_index];
    const auto width = static_cast<std::uint32_t>(site.bits.size());
    // The new value of each bit that has a transaction at or before now
    // (inline for the narrow drivers most sites are).
    boost::container::small_vector<std::uint8_t, 64U> next(width, std::uint8_t { 0U });
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        auto& list = site.bits[bit];
        std::size_t matured { };
        while (matured < list.size() && list[matured].time <= now) {
            next[bit] = list[matured].code;
            ++matured;
        }
        list.erase(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(matured));
    }
    // Each run of bits that changed is one write of the driver.
    for (std::uint32_t bit = 0U; bit < width;) {
        if (next[bit] == 0U) {
            ++bit;
            continue;
        }
        // A run is of values or of one kind of null transaction.
        const auto null_kind = [](const std::uint8_t code) -> std::uint8_t {
            return code == projected_null_bus ? 1U
                : code == projected_null_register ? 2U
                : 0U;
        };
        const auto low = bit;
        const auto kind = null_kind(next[low]);
        while (bit < width && next[bit] != 0U && null_kind(next[bit]) == kind) {
            ++bit;
        }
        // A watched signal's transaction that leaves the value as it is is
        // still a transaction, and its driver is active (IEEE 1076-2019
        // 14.7.3.1); a changed value is published, and the host's commit
        // reports both.
        const auto& slot = slots_[site.slot];
        const bool watched = std::ranges::binary_search(transaction_slots_, site.slot);
        const WordSnapshot before(arena_.data() + slot.offset,
            (slot.resolved ? 2U : slot.planes) * slot.words);
        if (kind != 0U && !slot.resolved) {
            // A plain slot's register driver disconnected: the element keeps
            // its value (14.7.3.2).
            continue;
        }
        // The matured transaction is one on the signal, changed or not, and
        // precedes the event it may cause (IEEE 1076-2019 14.7.3.1, 16.2.4).
        history_transaction(site.slot, low, bit - low);
        if (kind != 0U) {
            write_slot_null(site.slot, low, bit - low, kind, site.member);
        } else if (!slot.resolved && bit - low <= 64U && bit <= slot.width) {
            // The run's Logic9 codes (Logic9's values) as code planes, stored
            // as compiled word stores are (store_slot_word): no packed value
            // per transaction. (write_slot_immediate's own steps: the
            // writer, the store, a change against the state before.)
            const auto run = bit - low;
            std::array<std::uint64_t, 4U> planes {};
            for (auto at = low; at < bit; ++at) {
                const auto parsed = parse_logic9(static_cast<char>(next[at]));
                if (!parsed) {
                    throw std::logic_error(
                        "a projected transaction holds an invalid value code");
                }
                const auto code = static_cast<std::uint8_t>(*parsed);
                for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                    planes[plane] |= static_cast<std::uint64_t>((code >> plane) & 1U)
                        << (at - low);
                }
            }
            const auto word = kernel_word::logic9_uword(
                planes[0], planes[1], planes[2], planes[3], run);
            last_writer_[site.slot] = member_process_[site.member];
            store_slot_word(site.slot, word.value, low, run, word.unknown, word.weak);
            if (!std::equal(before.begin(), before.end(), arena_.begin() + slot.offset)) {
                slot_changed(site.slot, 0U, before.data());
            }
        } else {
            // The run's values, bit `low` first.
            PackedLogic4 value(bit - low, Logic4::zero);
            for (auto at = low; at < bit; ++at) {
                const auto parsed = parse_logic9(static_cast<char>(next[at]));
                if (!parsed) {
                    throw std::logic_error(
                        "a projected transaction holds an invalid value code");
                }
                value.set_logic9(at - low, *parsed);
            }
            write_slot_immediate(site.slot, value, low, site.member, 0U);
        }
        follow_slot_update(site.slot);

        if (watched
            && std::equal(before.begin(), before.end(), arena_.begin() + slot.offset)) {
            impl_.note_signal_transaction(slot.signal, false,
                SignalChangeOrigin { ProcessSchedulingDomain::generic,
                    SchedulerPhase::active });
        }
        // The member's drivers of these bits are active, changed or not
        // (IEEE 1076-2019 14.7.2).
        if (impl_.driver_transaction_hook) {
            impl_.driver_transaction_hook(
                member_process_[site.member], slot.signal, low, bit - low);
        }
    }
    if (!conversion_queue_.empty() && !running_conversions_) {
        run_conversions();
    }
}

void Interpreter::Impl::StaticKernel::follow_slot_update(const std::uint32_t slot_index)
{
    // The formals wired to the slot, and those converted from it, take its
    // new value in the same update phase (IEEE 1076-2019 14.7.3.3); wires
    // chain.
    boost::container::small_vector<std::uint32_t, 8U> updated { slot_index };
    for (std::size_t at = 0U; at < updated.size(); ++at) {
        const auto slot = updated[at];
        if (slot < slot_wires_.size()) {
            const auto [begin, end] = slot_wires_[slot];
            for (auto index = begin; index < end; ++index) {
                const auto& wire = wires_[index];
                const auto& target = slots_[wire.target];
                const WordSnapshot before(arena_.data() + target.offset,
                    static_cast<std::size_t>(target.planes) * target.words);
                // A wire into a source row of a resolved actual (a
                // conversion driver); the mirror of a split formal feeds its
                // rows in propagate_split.
                if (wire.target_source != std::numeric_limits<std::uint32_t>::max()) {
                    if (slots_[slot].split_mirror) {
                        continue;
                    }
                    feed_source_wire(wire, true);
                    if (!std::equal(before.begin(), before.end(),
                            arena_.begin() + target.offset)) {
                        slot_changed(wire.target, 0U, before.data());
                        updated.push_back(wire.target);
                    }
                    continue;
                }
                if (copy_wire(wire)) {
                    slot_changed(wire.target, 0U, before.data());
                    updated.push_back(wire.target);
                }
            }
        }
        if (slot < slot_conversions_.size()) {
            for (const auto member : slot_conversions_[slot]) {
                if (conversion_queued_[member] == 0U) {
                    conversion_queued_[member] = 1U;
                    conversion_queue_.push_back(member);
                }
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::net_delay_mature(
    const std::uint32_t site_index, const SimulationTick now)
{
    auto& site = net_delay_sites_[site_index];
    const auto matured = site.pending.mature(now);
    if (matured.empty()) {
        return;
    }
    const auto process = member_process_[site.member];
    const auto low = matured.front().first;
    const auto high = matured.back().first;
    auto slice = net_delay_driver_value(site.slot, process)
                     .extract_bits(site.offset + low, high - low + 1U);
    for (const auto& [bit, value] : matured) {
        slice.set(bit - low, value);
    }
    // A nine-valued slot stores the strong value over its four planes.
    if (slots_[site.slot].planes == 4U) {
        write_slot_immediate(site.slot, std::move(slice), site.offset + low,
            site.member, site.pc);
        return;
    }
    write_slot_value(site.slot, slice, site.offset + low, site.member, site.pc);
}

void Interpreter::Impl::StaticKernel::schedule_stop_at(const SimulationTick time)
{
    warp_stopped_ = true;
    struct KernelStopTask {
        Interpreter::Impl* owner { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelStopTask,
        +[](Scheduler&, const KernelStopTask& scheduled) {
            scheduled.owner->scheduler.request_stop();
        }>(KernelStopTask { &impl_ });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.stop", task.invoke), true);
    static_cast<void>(registered_kind);
    impl_.scheduler.schedule_internal_systemverilog_at(
        time, SchedulerPhase::active, host_process_, task);
}

void Interpreter::Impl::StaticKernel::timer_due(const SimulationTick time)
{
    if (armed_timer_ && *armed_timer_ == time) {
        armed_timer_.reset();
    }
    activate_for_due_timer();
}

void Interpreter::Impl::StaticKernel::activate_for_due_timer()
{
    // A process whose delay expired runs in the Active round its time step
    // starts with (IEEE 1800-2023 4.4.2.2, 9.4.1), as on the reference
    // scheduler: the timer task activates the kernel itself, which collects
    // the due timers, as the host Inactive and NBA tasks do. Queueing the
    // host process instead would run them a round later, behind every other
    // process of the step.
    if (mixed_ || vhdl_) {
        // A VHDL or mixed kernel's rounds are deltas interleaved with the
        // host's (S16): it runs as its host process.
        impl_.queue_active_current(host_process_);
        return;
    }
    if (activate()) {
        impl_.queue_next_delta(host_process_);
    }
}

// E2 K2: file operations and computed reports on the kernel's own
// instructions (KOp::file, KOp::string_report). Each operation kind has its
// helper (generated code calls fsim_sk_file_<name> or fsim_sk_string_report
// directly); the helper moves the operation's registers between the
// register file and the member's registers, runs the one implementation the
// behavioral step runs too (run_member_file, run_string_report) and
// records the operation for FSIM_KERNEL_VERIFY's replay as a generic
// instruction's (the replay takes the recorded results; the output is not
// made twice).

void Interpreter::Impl::StaticKernel::run_string_report(const std::uint32_t member_index,
    const std::uint32_t pc, const StringReport& op, const PackedLogic4& encoded,
    const std::string& message)
{
    // A VHDL report or assertion with a computed message (IEEE 1076-2019
    // 10.8, 10.9): the reference evaluator's implementation
    // (run_vhdl_string_report), at the kernel's time.
    const auto& member = members_[member_index];
    run_vhdl_string_report(op, encoded, message, member.vhdl_2019, member.process,
        pc < member.origin.size() ? member.origin[pc] : pc,
        [&] {
            fail(member_index, pc, "VHDL severity expression produced an invalid value");
        },
        [&](const AssertionSeverity severity) {
            report_vhdl(member_index, pc, message, severity, op.source, op.standalone);
        },
        [&](const AssertionSeverity severity) {
            if (impl_.report_hook) {
                impl_.report_hook(member.process, message, severity, op.source,
                    kernel_now(), kernel_delta());
            }
        });
}

template <typename T>
bool Interpreter::Impl::StaticKernel::execute_file_operation(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const bool two_state_code)
{
    auto& member = members_[member_index];
    const auto& op = operation_get<T>(member.operations()[inst.x]);
    // The writes of the statements before reach a watching observer, as
    // the operation step of a non-behavioral member flushes them.
    if (member.kind != StaticKernelMemberKind::behavioral && debug_write_flag_ != 0U
        && member.statement_start(inst.x)) [[unlikely]] {
        flush_debug_writes();
    }
    // The operands, and the registers it may leave unchanged (a scan's
    // targets) with their compiled values, so that storing every result
    // back changes nothing it did not write.
    auto& reads = scratch().generic_reads;
    std::optional<RegisterId> write;
    static_kernel_compiled_detail::operation_registers_of(op, reads, write);
    auto& writes = scratch().generic_writes;
    static_kernel_compiled_detail::operation_written_registers_of(op, writes);
    generic_load_operands(body, registers, inst, member_index, reads);
    generic_load_written(body, registers, inst, member_index, reads, writes);
    if (shadow_ != nullptr && !shadow_->reference) {
        shadow_note_reads(member_index, inst.x, reads);
    }
    run_member_file(member_index, inst.x, op);
    if (reference_stores_reported()) [[unlikely]] {
        // As the behavioral step reports a hooked variable's store.
        note_reference_store(member_index, inst.x);
    }
    if (shadow_ != nullptr && !shadow_->reference) {
        shadow_record_generic(member_index, inst.x, writes);
    }
    return generic_store_results(body, registers, inst, member_index, writes,
        two_state_code);
}

bool Interpreter::Impl::StaticKernel::execute_file(CompiledBody& body, Word* registers,
    const KInst& inst, const std::uint32_t member_index, const bool two_state_code)
{
    // The bytecode tier's step to the helper of FileOp inst.sub.
    bool stop = false;
    const bool known = [&]<std::size_t... F>(std::index_sequence<F...>) {
        return ((inst.sub == F
                    && ((stop = execute_file_operation<
                             std::tuple_element_t<F, FileOperationTypes>>(
                             body, registers, inst, member_index, two_state_code)),
                        true))
            || ...);
    }(std::make_index_sequence<file_op_count>());
    if (!known) {
        fail(member_index, inst.x, "static kernel file instruction has no operation");
    }
    return stop;
}

template <std::size_t F>
void Interpreter::Impl::StaticKernel::native_file(StaticKernelNativeFrame* frame,
    Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::file);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        if (kernel.execute_file_operation<std::tuple_element_t<F, FileOperationTypes>>(
                *static_cast<CompiledBody*>(frame->instance), registers, program.code[at],
                frame->member, kernel.scratch().two_state_running)) {
            // The template's full code continues after the instruction.
            frame->reserved = at + 1U;
            frame->status = 4U;
        }
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

bool Interpreter::Impl::StaticKernel::execute_string_report(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index, const bool)
{
    auto& member = members_[member_index];
    const auto& op = operation_get<StringReport>(member.operations()[inst.x]);
    // The writes of the statements before reach a watching observer, as
    // the operation step of a non-behavioral member flushes them.
    if (member.kind != StaticKernelMemberKind::behavioral && debug_write_flag_ != 0U
        && member.statement_start(inst.x)) [[unlikely]] {
        flush_debug_writes();
    }
    auto& reads = scratch().generic_reads;
    reads.clear();
    reads.push_back(op.severity);
    generic_load_operands(body, registers, inst, member_index, reads);
    if (shadow_ != nullptr && !shadow_->reference) {
        shadow_note_reads(member_index, inst.x, reads);
    }
    if (op.severity >= member.registers.size() || op.message >= member.strings.size()) {
        fail(member_index, inst.x, "invalid register ID");
    }
    run_string_report(member_index, inst.x, op, member.registers[op.severity],
        member.strings[op.message].str());
    if (reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, inst.x);
    }
    if (shadow_ != nullptr && !shadow_->reference) {
        auto& writes = scratch().generic_writes;
        writes.clear();
        shadow_record_generic(member_index, inst.x, writes);
    }
    return false;
}

void Interpreter::Impl::StaticKernel::native_string_report(StaticKernelNativeFrame* frame,
    Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_report);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        (void)kernel.execute_string_report(*static_cast<CompiledBody*>(frame->instance),
            registers, program.code[at], frame->member);
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::emit_report(const std::uint32_t member_index,
    const std::uint32_t pc, const Report& op, const InstructionIndex instruction)
{
    // IEEE 1076-2019 10.9: the message goes through the assertion hook (in
    // 2019 mode, report_vhdl), as the reference evaluator emits it.
    const auto& member = members_[member_index];
    if (op.check != RunTimeCheck::none) {
        // A failed language check the lowerer reports (F-K-V174).
        throw AssertionError(member.process, instruction,
            std::string { op.message.str() }, AssertionSeverity::failure,
            op.source, false, op.check);
    }
    if (member.vhdl_2019) {
        report_vhdl(member_index, pc, op.message.str(), op.severity, op.source, true);
        return;
    }
    if (impl_.report_hook) {
        impl_.report_hook(member.process, op.message.str(), op.severity, op.source,
            kernel_now(), kernel_delta());
    }
    if (op.severity == AssertionSeverity::failure) {
        throw AssertionError(member.process, instruction,
            op.message.empty() ? std::string { "report failure" } : op.message.str(),
            op.severity, op.source, true);
    }
}

void Interpreter::Impl::StaticKernel::run_report(const std::uint32_t member_index,
    const std::uint32_t pc, const Report& op)
{
    const auto& member = members_[member_index];
    if (member.kind == StaticKernelMemberKind::behavioral) {
        emit_report(member_index, pc, op,
            pc < member.origin.size() ? member.origin[pc] : pc);
        return;
    }
    // On a worker the leader emits the message in the replay.
    if (replaying_ && op.severity != AssertionSeverity::failure) {
        return;
    }
    if (auto* const lane = worker_lane_;
        lane != nullptr && op.severity != AssertionSeverity::failure) {
        LaneOutput output;
        output.kind = LaneOutput::Kind::report;
        output.member = member_index;
        output.pc = pc;
        lane->outputs.push_back(std::move(output));
        return;
    }
    emit_report(member_index, pc, op, member.original_instruction(pc));
}

void Interpreter::Impl::StaticKernel::execute_report(const KInst& inst,
    const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    if (inst.x >= member.operations().size()) {
        fail(member_index, inst.x, "static kernel report instruction has no operation");
    }
    // The writes of the statements before reach a watching observer, as
    // the operation step of a non-behavioral member flushes them.
    if (member.kind != StaticKernelMemberKind::behavioral && debug_write_flag_ != 0U
        && member.statement_start(inst.x)) [[unlikely]] {
        flush_debug_writes();
    }
    if (shadow_ != nullptr && !shadow_->reference) {
        auto& reads = scratch().generic_reads;
        reads.clear();
        shadow_note_reads(member_index, inst.x, reads);
    }
    run_report(member_index, inst.x, operation_get<Report>(member.operations()[inst.x]));
    if (reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, inst.x);
    }
    if (shadow_ != nullptr && !shadow_->reference) {
        auto& writes = scratch().generic_writes;
        writes.clear();
        shadow_record_generic(member_index, inst.x, writes);
    }
}

void Interpreter::Impl::StaticKernel::native_report(StaticKernelNativeFrame* frame,
    Word*, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::report);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        kernel.execute_report(program.code[at], frame->member);
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::set_file_helpers(StaticKernelNativeHelpers& helpers)
{
    [&]<std::size_t... F>(std::index_sequence<F...>) {
        ((helpers.file_ops[F] = &StaticKernel::native_file<F>), ...);
    }(std::make_index_sequence<file_op_count>());
    helpers.string_report = &StaticKernel::native_string_report;
    helpers.report = &StaticKernel::native_report;
}

} // namespace fsim::runtime::simir
