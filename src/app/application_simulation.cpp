// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/vpi_control.hpp"
#include "application_simulation_internal.hpp"
#include "../runtime/simir_static_kernel_native.hpp"
#include "application_uvm_registry.hpp"
#include "fsim/app/sdf_reannotation.hpp"
#include "fsim/elaboration/sdf_net_delay_split.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "../runtime/simir_process_program.hpp"
#include "application_internal.hpp"
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/runtime/class_heap.hpp"
#include "fsim/runtime/class_methods.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/run_state_sections.hpp"
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/systemverilog_coverage_state.hpp"
#include "fsim/runtime/uvm_phase.hpp"
#include "fsim/runtime/vhdl_psl.hpp"
#include "fsim/runtime/vhpi_object.hpp"
#include "fsim/runtime/vpi_callback.hpp"
#include "fsim/runtime/vpi_data_read.hpp"
#include "fsim/runtime/vpi_object.hpp"
#include "fsim/runtime/vpi_time.hpp"
#include "fsim/runtime/vpi_value_control.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <ranges>
#include <set>
#include <tuple>
#include <type_traits>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <ratio>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::app {
using namespace application_detail;

Simulation::Simulation(
    BuiltProject project,
    const std::uint64_t max_deltas,
    const SimulationEngine engine,
    const SystemVerilogVpiRuntimeUpdates vpi_runtime_updates)
    : impl_(
          std::make_unique<Impl>(std::move(project), max_deltas,
              // `compiled` is an alias of engine v4: the per-process JIT is
              // retired (docs/simulation-engine-v4-progress.md).
              engine == SimulationEngine::compiled ? SimulationEngine::v4
                                                   : engine,
              vpi_runtime_updates))
{
    auto* const lifetime = impl_.get();
    impl_->hdl_vcd.remove_observer = [lifetime](const std::uint64_t token) {
        lifetime->remove_signal_observer(token);
    };
    impl_->hdl_vcd.current_time = [lifetime] {
        return lifetime->interpreter->scheduler().now();
    };
    application_detail::attach_hdl_vcd_control(
        *this, impl_->hdl_vcd, impl_->built.file_root);
}
Simulation::~Simulation() = default;
Simulation::Simulation(Simulation&& other) noexcept
    : impl_(std::move(other.impl_))
{
    if (impl_) {
        impl_->hdl_vcd.simulation = this;
    }
}

Simulation& Simulation::operator=(Simulation&& other) noexcept
{
    if (this != &other) {
        impl_ = std::move(other.impl_);
        if (impl_) {
            impl_->hdl_vcd.simulation = this;
        }
    }
    return *this;
}

const runtime::SystemVerilogClassPropertyValue&
Simulation::read_class_property(
    const runtime::SystemVerilogClassHandle handle,
    const std::string_view property) const
{
    return impl_->class_heap.property(handle, property);
}

void Simulation::deposit_class_property(
    const runtime::SystemVerilogClassHandle handle,
    const std::string_view property,
    runtime::PackedLogic4 value)
{
    if (impl_->lifecycle == Impl::Lifecycle::finished
        || impl_->lifecycle == Impl::Lifecycle::poisoned) {
        throw std::logic_error { "simulation class heap is no longer mutable" };
    }
    auto& destination = impl_->class_heap.property(handle, property);
    if (destination.packed.width() == 0
        || destination.packed.width() != value.width()) {
        throw std::invalid_argument {
            "class property deposit requires an equal-width packed property"
        };
    }
    if (destination.kind == runtime::SystemVerilogClassPropertyKind::Bit2) {
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            if (value.get(bit) != runtime::Logic4::zero
                && value.get(bit) != runtime::Logic4::one) {
                throw std::invalid_argument {
                    "class property deposit would place X/Z into two-state storage"
                };
            }
        }
    }
    destination.packed = std::move(value);
    if (impl_->class_property_change_hook) {
        impl_->class_property_change_hook(
            handle, property, destination.packed,
            impl_->interpreter->scheduler().now(),
            impl_->interpreter->scheduler().delta());
    }
}

runtime::SystemVerilogClassInvocationResult
Simulation::invoke_class_method(
    const std::string_view canonical_method,
    const runtime::SystemVerilogClassHandle this_handle,
    std::vector<runtime::SystemVerilogClassMethodValue>& actuals,
    const std::optional<std::uint32_t> virtual_slot)
{
    if (impl_->lifecycle == Impl::Lifecycle::finished
        || impl_->lifecycle == Impl::Lifecycle::poisoned) {
        throw std::logic_error { "simulation class methods are no longer mutable" };
    }
    return impl_->invoke_class_method(
        canonical_method, this_handle, actuals, virtual_slot);
}

runtime::SystemVerilogUvmPhaseExecutionResult
Simulation::execute_uvm_function_phase(
    const runtime::SystemVerilogUvmPhaseHandle phase)
{
    if (impl_->lifecycle == Impl::Lifecycle::finished
        || impl_->lifecycle == Impl::Lifecycle::poisoned) {
        throw std::logic_error { "simulation UVM phases are no longer mutable" };
    }
    return impl_->execute_uvm_function_phase(phase);
}

runtime::SystemVerilogUvmPhaseExecutionResult
Simulation::execute_uvm_task_phase(
    const runtime::SystemVerilogUvmPhaseHandle phase,
    const UvmTaskPhaseContinuation& continuation)
{
    if (impl_->lifecycle == Impl::Lifecycle::finished
        || impl_->lifecycle == Impl::Lifecycle::poisoned) {
        throw std::logic_error { "simulation UVM phases are no longer mutable" };
    }
    return impl_->execute_uvm_task_phase(phase, continuation);
}

void Simulation::schedule_class_method(
    const runtime::SimulationTick time,
    const runtime::StableOrder stable_order,
    std::string canonical_method,
    const runtime::SystemVerilogClassHandle this_handle,
    std::vector<runtime::SystemVerilogClassMethodValue> actuals,
    const std::optional<std::uint32_t> virtual_slot,
    ClassMethodCompletion completion)
{
    if (impl_->lifecycle != Impl::Lifecycle::ready) {
        throw std::logic_error {
            "class methods may only be scheduled on a ready simulation"
        };
    }
    // The method call and its completion belong to the embedding program, so
    // a run-state save refuses while it is pending (FSIM-SAVE-0004).
    impl_->interpreter->scheduler().schedule_at(
        time,
        runtime::SchedulerPhase::active,
        stable_order,
        runtime::host_closure_task("Simulation::schedule_class_method",
            [implementation = impl_.get(),
                canonical_method = std::move(canonical_method),
                this_handle,
                actuals = std::move(actuals),
                virtual_slot,
                completion = std::move(completion)](
                runtime::Scheduler&) mutable {
                const auto result = implementation->invoke_class_method(
                    canonical_method, this_handle, actuals, virtual_slot);
                if (completion)
                    completion(result, actuals);
            }));
}

std::uint32_t Simulation::mcd_open(const std::string_view name)
{
    return impl_->interpreter->mcd_open(name);
}

std::uint32_t Simulation::mcd_close(const std::uint32_t descriptor)
{
    return impl_->interpreter->mcd_close(descriptor);
}

std::optional<std::string> Simulation::mcd_name(
    const std::uint32_t descriptor) const
{
    return impl_->interpreter->mcd_name(descriptor);
}

bool Simulation::mcd_write(
    const std::uint32_t descriptor, const std::string_view text)
{
    return impl_->interpreter->mcd_write(descriptor, text);
}

bool Simulation::mcd_flush(const std::uint32_t descriptor)
{
    return impl_->interpreter->mcd_flush(descriptor);
}

void Simulation::deposit_string_object(
    const runtime::simir::StringObjectId object,
    const std::string_view value)
{
    impl_->interpreter->deposit_string_object(object, value);
}

void Simulation::deposit_container_object(
    const runtime::simir::ContainerObjectId object,
    runtime::simir::ContainerValue value)
{
    impl_->interpreter->deposit_container_object(
        object, std::move(value));
    impl_->refresh_observation_hooks();
}

void Simulation::release_signal(const SignalId signal)
{
    impl_->interpreter->release_signal(signal);
    impl_->refresh_observation_hooks();
}

bool Simulation::signal_is_forced(const SignalId signal) const
{
    return impl_->interpreter->signal_is_forced(signal);
}

bool Simulation::signal_is_assigned(const SignalId signal) const
{
    return impl_->interpreter->signal_is_assigned(signal);
}

bool Simulation::signal_kernel_owned(const SignalId signal) const
{
    return impl_->interpreter->signal_kernel_owned(signal);
}

void Simulation::start()
{
    if (impl_->lifecycle != Impl::Lifecycle::ready) {
        throw std::logic_error { "simulation is not ready to start" };
    }
    try {
        impl_->start_vpi();
        impl_->start_systemc();
        impl_->refresh_observation_hooks();
        impl_->start_interpreter();
    } catch (...) {
        impl_->lifecycle = Impl::Lifecycle::poisoned;
        throw;
    }
}

runtime::RunResult Simulation::run(
    const std::optional<SimulationTick> until)
{
    if (impl_->lifecycle == Impl::Lifecycle::poisoned) {
        throw std::logic_error(
            "simulation is unavailable after a fatal runtime error");
    }
    if (impl_->lifecycle == Impl::Lifecycle::finished) {
        throw std::logic_error("simulation has finished");
    }
    if (until && *until < now()) {
        throw std::invalid_argument("run time limit is before the current time");
    }
    const bool profile_phase_split
        = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    const auto profile_run_begin = profile_phase_split
        ? std::chrono::steady_clock::now()
        : std::chrono::steady_clock::time_point { };
    try {
        impl_->start_vpi();
        impl_->start_systemc();
        impl_->refresh_observation_hooks();
        impl_->start_interpreter();
        const auto interpreter_begin = profile_phase_split
            ? std::chrono::steady_clock::now()
            : std::chrono::steady_clock::time_point { };
        // A closed static kernel may run its own time steps only when
        // nothing here observes the steps in between.
        runtime::simir::InterpreterProgramAccess::set_static_kernel_time_warp(
            *impl_->interpreter,
            !until && !(impl_->vhdl_psl && impl_->vhdl_psl->active())
                && !impl_->simulation_control_tasks
                && !impl_->signal_change_hook
                && impl_->signal_observers.empty()
                && !impl_->scalar_signal_change_hook
                && impl_->scalar_signal_observers.empty()
                && impl_->safe_point_observers.empty()
                && impl_->built.systemc_hierarchies.empty()
                && !impl_->built.systemc_hierarchy);
        // A loaded foreign library alone observes nothing: one that starts
        // observing time steps or values, or writing signals, ends the
        // kernel's own time steps then (Interpreter::open_external_observation,
        // the observation hooks of a watched object).
        auto result = impl_->interpreter->run(until);
        // A reset ends the run at a safe point; the design then starts over
        // at time zero (IEEE 1800-2023 D.8, 38.36.3).
        for (;;) {
            // A save that failed at the end of its time slot, or a restart
            // that did not take, ends the run with its FSIM-SAVE error.
            if (impl_->save_failure) {
                throw std::runtime_error { std::move(*impl_->save_failure) };
            }
            // $restart (IEEE 1800-2023 D.9) takes effect once the calling
            // task has returned: the state of the file replaces the run's,
            // and the run goes on from the saved time.
            if (impl_->restart_request) {
                if (!impl_->perform_restart()) {
                    throw std::runtime_error {
                        std::move(*impl_->save_failure) };
                }
                result = impl_->interpreter->run(until);
                continue;
            }
            if (impl_->reset_requests.empty()
                || impl_->vpi_control->state()
                    == runtime::SystemVerilogVpiControlState::Finished) {
                break;
            }
            if (!impl_->perform_reset()) {
                result = runtime::RunResult { runtime::RunStatus::stopped,
                    now(), delta(), 0, std::nullopt };
                break;
            }
            result = impl_->interpreter->run(until);
        }
        if (profile_phase_split) {
            const auto milliseconds = [](const auto duration) {
                return std::chrono::duration<double, std::milli> { duration }
                    .count();
            };
            const auto interpreter_end = std::chrono::steady_clock::now();
            std::cerr << "fsim-profile: run pre_interpreter_ms="
                      << milliseconds(interpreter_begin - profile_run_begin)
                      << " interpreter_ms="
                      << milliseconds(interpreter_end - interpreter_begin)
                      << '\n';
            // Engine v4 gate: a compiled simulation interprets nothing.
            const auto counts = runtime::simir::InterpreterProgramAccess::
                interpretation_counts(*impl_->interpreter);
            // A deoptimization continues in operation-tier code: it counts
            // as interpretation only through the operations it runs.
            std::cerr << "fsim-profile: static-kernel-run interpreted="
                      << (counts.executes + counts.kernel_bytecode_runs
                             + counts.kernel_operations)
                      << " executes=" << counts.executes
                      << " kernel_bytecode_runs=" << counts.kernel_bytecode_runs
                      << " kernel_operations=" << counts.kernel_operations
                      << " kernel_deopts=" << counts.kernel_deopts
                      << " constant_drivers=" << counts.constant_drivers
                      << " kernel_operations_by=";
            for (const auto& [cause, count] : counts.kernel_operations_by) {
                std::cerr << cause << ':' << count << ',';
            }
            std::cerr << '\n';
            // Delegation census (owner 12-14): operations compiled code hands
            // to the reference library; a compiled run delegates no
            // container operation.
            std::cerr << "fsim-profile: static-kernel-delegated operations="
                      << counts.delegated_operations
                      << " container_operations="
                      << counts.delegated_container_operations
                      << " container_loans=" << counts.container_loans
                      << " loaned_containers=" << counts.loaned_containers
                      << " by=";
            for (const auto& [kind, count] : counts.delegated_operations_by) {
                std::cerr << kind << ':' << count << ',';
            }
            std::cerr << '\n';
            // Operations the generic bridge ran on the kernel's
            // per-operation step (not generated code); a compiled run
            // steps no container operation.
            std::cerr << "fsim-profile: static-kernel-stepped operations="
                      << counts.stepped_operations
                      << " container_operations="
                      << counts.stepped_container_operations << " by=";
            for (const auto& [kind, count] : counts.stepped_operations_by) {
                std::cerr << kind << ':' << count << ',';
            }
            std::cerr << '\n';
            // Calls generated code made into runtime helpers (owner 12-15:
            // a helper is a slow path); compute_calls leaves out file
            // operations and reports.
            std::cerr << "fsim-profile: static-kernel-native-helpers calls="
                      << counts.native_helper_calls
                      << " compute_calls=" << counts.native_helper_compute_calls
                      << " by=";
            for (const auto& [helper, count] : counts.native_helpers_by) {
                std::cerr << helper << ':' << count << ',';
            }
            std::cerr << '\n';
            // The host class executor runs class code that no generated
            // code runs; a compiled run enters it never.
            std::cerr << "fsim-profile: class-executor invocations="
                      << impl_->class_hir_execution.invocations() << '\n';
            for (const auto& [site, count]
                : impl_->class_hir_execution.invocation_sites()) {
                std::cerr << "fsim-profile: class-executor-site " << site
                          << " count=" << count << '\n';
            }
            std::cerr << "fsim-profile: subprogram-programs programs="
                      << counts.subprogram_programs
                      << " operations=" << counts.subprogram_operations
                      << " invoked_programs=" << counts.invoked_subprogram_programs
                      << " invoked_operations="
                      << counts.invoked_subprogram_operations << '\n';
            for (const auto& [program, count] : counts.executed_programs) {
                auto name = program;
                std::ranges::replace(name, ' ', '_');
                std::cerr << "fsim-profile: static-kernel-executed program=" << name
                          << " count=" << count << '\n';
            }
        }
        if (impl_->vpi_control->state()
            == runtime::SystemVerilogVpiControlState::Finished) {
            const auto final_result = impl_->interpreter->finish();
            result.time = final_result.time;
            result.delta = final_result.delta;
            result.callbacks_executed += final_result.callbacks_executed;
            result.status = runtime::RunStatus::stopped;
        }
        if (result.status == runtime::RunStatus::completed
            || impl_->interpreter->stopped_by_design()
            || impl_->vpi_control->state()
                == runtime::SystemVerilogVpiControlState::Finished) {
            impl_->finish_concurrent_assertions(result.time, result.delta);
            impl_->vhdl_psl->finish(result.time, result.delta);
            impl_->save_coverage_database();
            impl_->end_vpi();
            impl_->end_systemc(result.time);
            impl_->lifecycle = Impl::Lifecycle::finished;
        }
        impl_->refresh_observation_hooks();
        return result;
    } catch (const runtime::simir::AssertionError&) {
        impl_->lifecycle = Impl::Lifecycle::poisoned;
        throw;
    } catch (const runtime::DeltaCycleLimitError&) {
        impl_->lifecycle = Impl::Lifecycle::poisoned;
        throw;
    } catch (const std::exception& error) {
        impl_->lifecycle = Impl::Lifecycle::poisoned;
        // An error a generated pre_randomize or post_randomize left names
        // the callback, as one the runtime runs does (18.6.1).
        // $finish ends the run where it is (IEEE 1800-2023 20.2): an error
        // of a final block after it is no callback's.
        if (!impl_->randomize_callback_contexts.empty()
            && !impl_->interpreter->stopped_by_design()) {
            throw std::runtime_error {
                impl_->randomize_callback_error(error.what()) };
        }
        throw;
    } catch (...) {
        impl_->lifecycle = Impl::Lifecycle::poisoned;
        throw;
    }
}

void Simulation::request_stop() noexcept
{
    impl_->interpreter->scheduler().request_stop();
}

void Simulation::clear_stop() noexcept
{
    if (impl_->lifecycle == Impl::Lifecycle::ready) {
        impl_->interpreter->scheduler().clear_stop();
    }
}

void Simulation::add_lifecycle_hook(LifecycleHook hook)
{
    impl_->lifecycle_hooks.push_back(std::move(hook));
}

void Simulation::notify_lifecycle(
    const LifecycleEvent event, const std::string_view location)
{
    // A hook may add another; index so the vector can grow underneath.
    for (std::size_t index = 0U; index < impl_->lifecycle_hooks.size();
         ++index) {
        impl_->lifecycle_hooks[index](event, location);
    }
}

void Simulation::set_reset_source(
    std::function<std::unique_ptr<runtime::simir::Interpreter>()> source)
{
    impl_->interpreter->set_reset_source(std::move(source));
}

bool Simulation::restoring_state() const noexcept
{
    return impl_->restoring_state;
}

void Simulation::set_foreign_run_state_sections(
    runtime::RunStateSectionRegistry sections)
{
    impl_->foreign_section_registry = std::move(sections);
}

void Simulation::set_reset_design_source(
    std::function<std::optional<BuiltProject>()> reload,
    const std::uint64_t max_deltas, const SimulationEngine engine)
{
    auto* const impl = impl_.get();
    const auto effective = engine == SimulationEngine::compiled
        ? SimulationEngine::v4 : engine;
    impl->interpreter->set_reset_source(
        [impl, reload = std::move(reload), max_deltas, effective]()
            -> std::unique_ptr<runtime::simir::Interpreter> {
            auto fresh = reload();
            if (!fresh) {
                return nullptr;
            }
            return impl->make_reset_twin(
                std::move(*fresh), max_deltas, effective);
        });
}

bool Simulation::reset_supported() const noexcept
{
    return !impl_->has_systemc()
        && impl_->interpreter->can_reset_run_state();
}

std::string Simulation::reset_refusal() const
{
    return impl_->reset_refusal();
}

std::string Simulation::Impl::reset_refusal() const
{
    if (has_systemc()) {
        return "FSIM-SAVE-0018: the design has a SystemC part, which cannot "
               "be reset: the SystemC kernel has no operation that returns "
               "its modules, channels and suspended processes to their "
               "elaborated state, so the time-zero state of IEEE 1800-2023 "
               "D.8 cannot be reached";
    }
    if (const auto reason = uvm_unsaved_state(); !reason.empty()) {
        // The UVM services return to time zero (reset_uvm_state), except a
        // callback of the embedding program, which cannot be rebuilt.
        return "FSIM-SAVE-0018: " + reason + ", which a reset cannot return "
               "to its time-zero state (IEEE 1800-2023 D.8)";
    }
    if (const auto unused = uvm_unused_services(); !unused.empty()) {
        return "FSIM-SAVE-0018: the " + unused.front() + " holds state made "
               "through the embedding API, which a reset does not return to "
               "its time-zero state (IEEE 1800-2023 D.8)";
    }
    if (!foreign_structure.empty()
        && !interpreter->foreign_structure_journaled()) {
        // A reset keeps the processes and drivers vhpi_create made (IEEE
        // 1076-2019 20.9 resets their waveforms and removes none, 23.6): the
        // engine journals them and its twin makes them again
        // (Interpreter::reset_run_state). A run restored from a file holds
        // what the saved run created without that journal.
        return "FSIM-SAVE-0018: the run holds structure a foreign interface "
               "created (" + foreign_structure + ") before it was restored "
               "from a file, which carries no record a reset can rebuild it "
               "from (IEEE 1800-2023 D.8, IEEE 1076-2019 20.9)";
    }
    if (!interpreter->can_reset_run_state()) {
        return "FSIM-SAVE-0018: this engine cannot reset the run (IEEE "
               "1800-2023 D.8): no reset source is installed, or a process "
               "runs under an executor that keeps its own state";
    }
    return { };
}

bool Simulation::request_reset(const ResetRequest request)
{
    // Every reason a reset cannot reach the time-zero state refuses the
    // request here, as $reset does (IEEE 1800-2023 D.8, 38.4 vpiReset;
    // IEEE 1076-2019 23.5 vhpiReset): the caller reports reset_refusal().
    if (!impl_->reset_refusal().empty()) {
        return false;
    }
    impl_->reset_requests.push_back(request);
    // The routine that asked has returned by the next safe point (IEEE
    // 1800-2023 38.4 vpiReset, IEEE 1076-2019 23.5 vhpiReset).
    request_stop();
    return true;
}

std::uint32_t Simulation::reset_count() const noexcept
{
    return impl_->reset_count;
}

std::int32_t Simulation::reset_value() const noexcept
{
    return impl_->reset_value;
}

// A closed static kernel's own time step, while it runs one, is the time:
// a hook its process calls sees what the scheduler would have shown
// (docs/engine-v4-semantics.md S10).
SimulationTick Simulation::now() const noexcept
{
    return impl_->interpreter->current_time();
}

std::uint64_t Simulation::delta() const noexcept
{
    return impl_->interpreter->current_delta();
}

std::uint64_t Simulation::cycles() const noexcept
{
    return impl_->interpreter->scheduler().cycles();
}

bool Simulation::has_pending() const noexcept
{
    return impl_->interpreter->scheduler().has_pending();
}

std::optional<runtime::SimulationTick> Simulation::next_pending_time()
    const noexcept
{
    const auto& scheduler = impl_->interpreter->scheduler();
    if (scheduler.has_pending_activity_now()) {
        return scheduler.now();
    }
    return scheduler.next_pending_time();
}

std::vector<runtime::SimulationTick> Simulation::pending_times() const
{
    return impl_->interpreter->pending_times();
}

bool Simulation::finished() const noexcept
{
    return impl_->lifecycle == Impl::Lifecycle::finished;
}

void Simulation::end_foreign_simulation() noexcept
{
    try {
        impl_->end_vpi();
    } catch (...) {
    }
}

bool Simulation::paused_in_final() const noexcept
{
    return impl_->interpreter->paused_in_final();
}

bool Simulation::poisoned() const noexcept
{
    return impl_->lifecycle == Impl::Lifecycle::poisoned;
}

// The per-process JIT was removed in the engine-v4 migration; this API is
// kept as a stub that always reports zero.
std::size_t Simulation::compiled_process_count() const noexcept
{
    return 0U;
}

// Stub: the per-process JIT no longer exists, so no modules are compiled.
std::size_t Simulation::compiled_module_count() const noexcept
{
    return 0U;
}

// The v4 kernel's use of the code built ahead of time (elaborate --aot), as
// its code generator counts it; all zero without a code generator. The kernel
// compiles on the calling thread, so there is nothing to synchronize with.
NativeCacheStatistics Simulation::native_cache_statistics(
    const bool) const noexcept
{
    if (!impl_->static_kernel_codegen) {
        return { };
    }
    const auto counts = impl_->static_kernel_codegen->cache_statistics();
    NativeCacheStatistics statistics;
    statistics.hits = counts.hits;
    statistics.misses = counts.misses;
    statistics.stores = counts.stores;
    statistics.rejected_entries = counts.rejected_entries;
    statistics.load_failures = counts.load_failures;
    statistics.store_failures = counts.store_failures;
    return statistics;
}

// Stub: there is no background native compilation to await.
void Simulation::await_native_compilation() const
{
}

// Stub: there is no background native compilation to await.
void Simulation::await_all_native_compilation() const
{
}

std::vector<ConcurrentAssertionCoverage>
Simulation::concurrent_assertion_coverage() const
{
    auto result = impl_->concurrent_assertion_coverage;
    std::ranges::sort(
        result, { }, &ConcurrentAssertionCoverage::process);
    return result;
}

const runtime::SystemVerilogCoverageState&
Simulation::systemverilog_coverage() const noexcept
{
    impl_->functional_coverage.refresh_reports();
    return impl_->built.systemverilog_coverage;
}

const std::vector<runtime::VhdlPslAttemptSnapshot>&
Simulation::vhdl_psl_attempts() const noexcept
{
    return impl_->vhdl_psl->attempts();
}

std::vector<ConcurrentAssertionCoverage> Simulation::vhdl_psl_coverage() const
{
    return impl_->vhdl_psl->coverage();
}

runtime::VhdlVhpiObjectRegistry& Simulation::vhdl_vhpi_objects()
{
    if (!impl_->vhdl_vhpi_registry) {
        impl_->vhdl_vhpi_registry
            = application_detail::make_vhdl_debug_registry(impl_->built);
    }
    return *impl_->vhdl_vhpi_registry;
}

const runtime::VhdlVhpiObjectRegistry& Simulation::vhdl_vhpi_objects() const
{
    if (!impl_->vhdl_vhpi_registry) {
        impl_->vhdl_vhpi_registry
            = application_detail::make_vhdl_debug_registry(impl_->built);
    }
    return *impl_->vhdl_vhpi_registry;
}

runtime::SystemVerilogVpiObjectRegistry&
Simulation::systemverilog_vpi_objects() noexcept
{
    return *impl_->vpi_registry;
}

const runtime::SystemVerilogVpiObjectRegistry&
Simulation::systemverilog_vpi_objects() const noexcept
{
    return *impl_->vpi_registry;
}

runtime::SystemVerilogVpiTimeService&
Simulation::systemverilog_vpi_time() noexcept
{
    return *impl_->vpi_time;
}

const runtime::SystemVerilogVpiTimeService&
Simulation::systemverilog_vpi_time() const noexcept
{
    return *impl_->vpi_time;
}

runtime::SystemVerilogVpiDataReadService&
Simulation::systemverilog_vpi_data_read() noexcept
{
    return *impl_->vpi_data_read;
}

const runtime::SystemVerilogVpiDataReadService&
Simulation::systemverilog_vpi_data_read() const noexcept
{
    return *impl_->vpi_data_read;
}

runtime::SystemVerilogVpiCallbackManager&
Simulation::systemverilog_vpi_callbacks() noexcept
{
    return *impl_->vpi_callbacks;
}

void Simulation::publish_kernel_outputs()
{
    impl_->interpreter->publish_static_kernel_outputs();
}

const runtime::SystemVerilogVpiCallbackManager&
Simulation::systemverilog_vpi_callbacks() const noexcept
{
    return *impl_->vpi_callbacks;
}

runtime::SystemVerilogVpiValueControl&
Simulation::systemverilog_vpi_values() noexcept
{
    return *impl_->vpi_values;
}

const runtime::SystemVerilogVpiValueControl&
Simulation::systemverilog_vpi_values() const noexcept
{
    return *impl_->vpi_values;
}

runtime::SystemVerilogVpiControlService&
Simulation::systemverilog_vpi_control() noexcept
{
    return *impl_->vpi_control;
}

const runtime::SystemVerilogVpiControlService&
Simulation::systemverilog_vpi_control() const noexcept
{
    return *impl_->vpi_control;
}

runtime::SystemVerilogVpiAssertionApi&
Simulation::systemverilog_vpi_assertions() noexcept
{
    return *impl_->vpi_assertions;
}

const runtime::SystemVerilogVpiAssertionApi&
Simulation::systemverilog_vpi_assertions() const noexcept
{
    return *impl_->vpi_assertions;
}

std::optional<std::uint32_t> Simulation::systemverilog_vpi_assertion_occurrence(
    const fsim_vpi_handle_v1 assertion) const
{
    const auto found = impl_->vpi_assertion_occurrences.find(assertion);
    return found == impl_->vpi_assertion_occurrences.end()
        ? std::nullopt
        : std::optional { found->second };
}

void Simulation::set_safe_point_hook(SafePointHook hook)
{
    impl_->safe_point_hook = std::move(hook);
}

std::uint64_t Simulation::add_safe_point_hook(SafePointHook hook)
{
    if (!hook) {
        throw std::invalid_argument("safe-point observer cannot be empty");
    }
    if (impl_->next_safe_point_observer == 0) {
        throw std::overflow_error("safe-point observer token space exhausted");
    }
    const auto token = impl_->next_safe_point_observer++;
    impl_->safe_point_observers.emplace(token, std::move(hook));
    return token;
}

void Simulation::remove_safe_point_hook(const std::uint64_t token) noexcept
{
    impl_->safe_point_observers.erase(token);
}

std::uint64_t Simulation::add_initialization_hook(std::function<void()> hook)
{
    if (!hook) {
        throw std::invalid_argument("initialization observer cannot be empty");
    }
    if (impl_->next_initialization_observer == 0) {
        throw std::overflow_error(
            "initialization observer token space exhausted");
    }
    const auto token = impl_->next_initialization_observer++;
    impl_->initialization_observers.emplace(token, std::move(hook));
    return token;
}

void Simulation::remove_initialization_hook(const std::uint64_t token) noexcept
{
    impl_->initialization_observers.erase(token);
}

std::uint64_t Simulation::add_force_statement_hook(ForceStatementHook hook)
{
    if (!hook) {
        throw std::invalid_argument("force observer cannot be empty");
    }
    const auto token = impl_->next_activity_observer++;
    impl_->force_statement_observers.emplace(token, std::move(hook));
    if (impl_->force_statement_observers.size() == 1U) {
        impl_->interpreter->set_force_statement_hook(
            [impl = impl_.get()](const runtime::simir::ProcessId process,
                const SignalId signal, const std::size_t offset,
                const std::size_t width, const bool release) {
                for (const auto& [_, observer] :
                    impl->force_statement_observers) {
                    observer(process, signal, offset, width, release);
                }
            });
    }
    return token;
}

void Simulation::remove_force_statement_hook(
    const std::uint64_t token) noexcept
{
    if (impl_->force_statement_observers.erase(token) != 0U
        && impl_->force_statement_observers.empty()) {
        impl_->interpreter->set_force_statement_hook({});
    }
}

std::uint64_t Simulation::add_signal_transaction_hook(
    SignalTransactionHook hook)
{
    if (!hook) {
        throw std::invalid_argument("transaction observer cannot be empty");
    }
    const auto token = impl_->next_activity_observer++;
    impl_->signal_transaction_observers.emplace(token, std::move(hook));
    if (impl_->signal_transaction_observers.size() == 1U) {
        impl_->interpreter->set_signal_transaction_hook(
            [impl = impl_.get()](const SignalId signal) {
                for (const auto& [_, observer] :
                    impl->signal_transaction_observers) {
                    observer(signal);
                }
            });
    }
    return token;
}

void Simulation::remove_signal_transaction_hook(
    const std::uint64_t token) noexcept
{
    if (impl_->signal_transaction_observers.erase(token) != 0U
        && impl_->signal_transaction_observers.empty()) {
        impl_->interpreter->set_signal_transaction_hook({});
    }
}

std::uint64_t Simulation::add_driver_transaction_hook(
    DriverTransactionHook hook)
{
    if (!hook) {
        throw std::invalid_argument("driver observer cannot be empty");
    }
    const auto token = impl_->next_activity_observer++;
    impl_->driver_transaction_observers.emplace(token, std::move(hook));
    if (impl_->driver_transaction_observers.size() == 1U) {
        impl_->interpreter->set_driver_transaction_hook(
            [impl = impl_.get()](const runtime::simir::ProcessId process,
                const SignalId signal, const std::uint32_t offset,
                const std::uint32_t width) {
                for (const auto& [_, observer] :
                    impl->driver_transaction_observers) {
                    observer(process, signal, offset, width);
                }
            });
    }
    return token;
}

void Simulation::remove_driver_transaction_hook(
    const std::uint64_t token) noexcept
{
    if (impl_->driver_transaction_observers.erase(token) != 0U
        && impl_->driver_transaction_observers.empty()) {
        impl_->interpreter->set_driver_transaction_hook({});
    }
}

SdfReannotationCommitResult Simulation::commit_sdf_reannotation(
    const SdfReannotationApplication& application,
    const elaboration::ElaboratedDesign* annotated,
    const std::span<const elaboration::SdfDeviceGateDelay> device_gates)
{
    static_assert(std::is_nothrow_move_assignable_v<
        elaboration::ElaboratedDesign>);
    // The interconnect and port delays follow the reannotation when the
    // annotated design splits the same loads as the running one; the design
    // is then the annotated one, whose records name the delayed copies.
    std::optional<std::vector<
        std::pair<runtime::simir::ProcessId, runtime::simir::NetDelayTable>>>
        retiming;
    if (annotated != nullptr)
        retiming = elaboration::sdf_net_delay_retiming(
            impl_->built.design, *annotated);
    // Without a retiming the running design keeps its own net delay state (the
    // loads it split, with their copy signals and driver processes, and the
    // processes it grafted), because the interpreter runs those: only the
    // module path and timing check timing is the application's. Replacing
    // the whole design would forget the earlier splits, and the loads that
    // are delayed already would be split a second time.
    std::optional<elaboration::ElaboratedDesign> replacement;
    if (retiming) {
        replacement = elaboration::ElaboratedDesign::from_state(
            annotated->state());
        if (!replacement)
            throw std::invalid_argument(
                "SDF reannotation has invalid design state");
    }
    // A DEVICE delay of an output that no module path ends at is the delay
    // of the gates that drive it (IEEE 1497-2001 5.4.1). Every gate is
    // checked before anything is committed, so a gate the engine cannot
    // retime fails the reannotation with the run untouched.
    std::vector<std::pair<runtime::simir::ProcessId,
        runtime::simir::TransitionDelays>> gate_puts;
    SdfReannotationCommitResult refused;
    for (const auto& device : device_gates) {
        for (const auto& primitive : impl_->built.design.verilog_primitives()) {
            if (primitive.instance != device.instance)
                continue;
            const bool drives = std::ranges::any_of(primitive.terminals,
                [&](const elaboration::VerilogPrimitiveTerminalInfo& terminal) {
                    return terminal.direction
                            == frontend::VerilogPrimitiveTerminalDirection::Output
                        && terminal.signal == device.signal;
                });
            if (!drives)
                continue;
            for (const auto driver : gate_driver_processes(primitive.full_name)) {
                std::string reason;
                if (!gate_delays_accepted(driver, device.delays, reason)) {
                    refused.diagnostics.push_back(frontend::Diagnostic {
                        frontend::DiagnosticSeverity::Error,
                        "FSIM-SDF-REANNOTATION-005",
                        "SDF DEVICE delay of " + device.object
                            + " cannot retime gate " + primitive.full_name
                            + ": " + reason,
                        { }, { } });
                }
                gate_puts.emplace_back(driver, device.delays);
            }
        }
    }
    if (!refused.diagnostics.empty())
        return refused;
    auto result = fsim::app::commit_sdf_reannotation(
        application, *impl_->interpreter);
    if (result.ok()) {
        if (retiming) {
            for (const auto& [driver, table] : *retiming)
                (void)impl_->interpreter->set_net_delay_table(
                    impl_->running_process(driver), table);
        }
        // The design's net delay records are the annotation's now, so the
        // values vpi_put_delays stored for the old ones are stale (38.32).
        if (annotated != nullptr)
            ++impl_->sdf_net_delay_epoch;
        if (replacement)
            impl_->built.design = std::move(*replacement);
        else
            impl_->built.design.replace_module_timing(
                application.design().verilog_specify_paths(),
                application.design().verilog_timing_checks());
        // The gates take their DEVICE delays (checked above).
        for (const auto& [driver, delays] : gate_puts)
            (void)put_gate_driver_delays(driver, delays);
        if (!retiming && annotated != nullptr) {
            // The annotation changes which loads are delayed: a load that
            // had no delay is split now, at this safe point
            // (request_net_delay_split), and one that lost its delay takes a
            // zero table, which is exact (no un-split).
            const auto same_load = [](const elaboration::SdfNetDelayInfo& left,
                                       const elaboration::SdfNetDelayInfo& right) {
                return left.destination.object == right.destination.object
                    && left.destination.select_width
                        == right.destination.select_width
                    && left.destination.select_left
                        == right.destination.select_left;
            };
            std::vector<elaboration::SdfNetDelayInfo> fresh;
            const runtime::simir::NetDelayTable none { };
            // The running design's records follow the tables given below, so
            // that VPI reads the delays the copies run with (IEEE 1800-2023
            // 38.32, vpi_get_delays).
            // The annotation lists every record from the baseline design on
            // (the session plans the cumulative files again), so the records
            // that retime a copy are made again below, in order.
            auto records = impl_->built.design.sdf_net_delays();
            std::erase_if(records, [](const elaboration::SdfNetDelayInfo& each) {
                return each.retimed;
            });
            const auto give_table = [&](const elaboration::SdfNetDelayInfo& record,
                                        const std::vector<runtime::simir::ProcessId>& drivers,
                                        const std::pair<std::uint32_t, std::uint32_t>& bits,
                                        const bool whole) {
                const auto table = elaboration::sdf_net_delay_table(
                    record.delays, record.reject, record.error);
                for (const auto driver : drivers) {
                    const auto process = impl_->running_process(driver);
                    (void)(whole
                            ? impl_->interpreter->set_net_delay_table(process, table)
                            : impl_->interpreter->set_net_delay_bits_table(
                                  process, bits.first, bits.second, table));
                }
            };
            for (const auto& record : annotated->sdf_net_delays()) {
                const auto& running = impl_->built.design.sdf_net_delays();
                // A record that retimes the copy of a split of the baseline
                // design (SdfNetDelayInfo::retimed): its drivers are the
                // running design's, and it takes them for its bits.
                if (record.delayed && record.retimed) {
                    if (const auto bits = elaboration::sdf_net_delay_terminal_bits(
                            impl_->built.design, record.destination)) {
                        give_table(record, record.drivers(), *bits,
                            bits->first == 0U
                                && bits->second
                                    == impl_->built.design
                                           .signals()[record.load_signal].width);
                        std::erase_if(records, [&](const auto& each) {
                            return each.retimed && same_load(each, record);
                        });
                        records.push_back(record);
                    }
                    continue;
                }
                if (!record.delayed) {
                    for (const auto& each : running) {
                        if (each.delayed && !each.retimed
                            && same_load(each, record)) {
                            for (const auto driver : each.drivers())
                                (void)impl_->interpreter->set_net_delay_table(
                                    impl_->running_process(driver), none);
                        }
                    }
                    continue;
                }
                const auto kept = std::ranges::find_if(running,
                    [&](const auto& each) {
                        return each.delayed && !each.retimed
                            && same_load(each, record);
                    });
                if (kept != running.end()) {
                    // A load that stays delayed takes the new delays for its
                    // later transitions when its copy driver serves this
                    // record alone (a driver shared by per-source records has
                    // one table per source group, which only a retiming of
                    // identical splits maps).
                    if (std::ranges::count_if(running, [&](const auto& each) {
                            return !each.retimed && each.driver == kept->driver;
                        }) == 1) {
                        for (const auto driver : kept->drivers())
                            (void)impl_->interpreter->set_net_delay_table(
                                impl_->running_process(driver),
                                elaboration::sdf_net_delay_table(
                                    record.delays, record.reject, record.error));
                        const auto held = std::ranges::find_if(records,
                            [&](const auto& each) {
                                return each.delayed && !each.retimed
                                    && same_load(each, record);
                            });
                        if (held != records.end()) {
                            held->delays = record.delays;
                            held->reject = record.reject;
                            held->error = record.error;
                        }
                    }
                    continue;
                }
                // Some bits of a load whose copy one driver of the running
                // design writes as a wider run (the whole port): the driver
                // keeps a table for those bits
                // (Interpreter::set_net_delay_bits_table), so no copy is
                // split for them. They take the record's delays from their
                // next change on and pending changes keep their times; a
                // later record of the same bits or of the whole load
                // replaces it (IEEE 1364-2005 16.2.4, 16.3).
                const auto bits = elaboration::sdf_net_delay_terminal_bits(
                    impl_->built.design, record.destination);
                const auto wider = !bits ? running.end()
                    : std::ranges::find_if(running, [&](const auto& each) {
                          if (!each.delayed || each.retimed
                              || each.destination.object
                                  != record.destination.object) {
                              return false;
                          }
                          const auto held
                              = elaboration::sdf_net_delay_terminal_bits(
                                  impl_->built.design, each.destination);
                          return held && held->first <= bits->first
                              && bits->first + bits->second
                                  <= held->first + held->second;
                      });
                if (wider != running.end()
                    && std::ranges::count_if(running, [&](const auto& each) {
                           return !each.retimed && each.driver == wider->driver;
                       }) == 1) {
                    const auto table = elaboration::sdf_net_delay_table(
                        record.delays, record.reject, record.error);
                    for (const auto driver : wider->drivers())
                        (void)impl_->interpreter->set_net_delay_bits_table(
                            impl_->running_process(driver), bits->first,
                            bits->second, table);
                    std::erase_if(fresh, [&](const auto& each) {
                        return same_load(each, record);
                    });
                    // The bits' own record, on the wider run's drivers; a
                    // later record of the same bits replaces it (16.3).
                    auto bits_record = record;
                    bits_record.delayed = true;
                    bits_record.retimed = true;
                    bits_record.load_signal = wider->load_signal;
                    bits_record.driver = wider->driver;
                    bits_record.run_drivers = wider->drivers();
                    bits_record.strength_drivers.clear();
                    std::erase_if(records, [&](const auto& each) {
                        return each.retimed && same_load(each, bits_record);
                    });
                    records.push_back(std::move(bits_record));
                    continue;
                }
                // Later records to one load replace earlier ones (16.3).
                std::erase_if(fresh, [&](const auto& each) {
                    return same_load(each, record);
                });
                fresh.push_back(record);
            }
            impl_->built.design.replace_sdf_net_delays(std::move(records));
            for (auto& record : fresh) {
                record.delayed = false;
                record.load_signal = { };
                record.driver = { };
                record.run_drivers.clear();
                request_net_delay_split(std::move(record));
            }
            // A split the engine refuses fails the reannotation; the timing
            // committed above stays.
            if (!fresh.empty()) {
                std::vector<std::string> failures;
                impl_->commit_net_delay_splits(&failures);
                for (const auto& failure : failures) {
                    result.diagnostics.push_back(frontend::Diagnostic {
                        frontend::DiagnosticSeverity::Error,
                        "FSIM-SDF-REANNOTATION-005",
                        "SDF net delay of " + failure
                            + " (the load was not split at the safe point)",
                        { }, { } });
                }
            }
        }
    }
    return result;
}

std::uint64_t Simulation::sdf_net_delay_epoch() const noexcept
{
    return impl_->sdf_net_delay_epoch;
}

bool Simulation::at_sdf_reannotation_safe_point() const noexcept
{
    return impl_->interpreter->scheduler().at_safe_point();
}

namespace {

// The port, or the bits of it, a split request names.
std::string net_delay_split_key(const elaboration::SdfNetDelayInfo& record)
{
    const auto& terminal = record.destination;
    return terminal.object + '[' + std::to_string(terminal.select_left) + "+:"
        + std::to_string(terminal.select_width) + ']';
}

} // namespace

void Simulation::request_net_delay_split(elaboration::SdfNetDelayInfo record)
{
    auto& requests = impl_->net_delay_split_requests;
    const auto key = net_delay_split_key(record);
    if (impl_->net_delay_split_refused.contains(key))
        return;
    const auto same = std::ranges::find_if(requests, [&](const auto& each) {
        return net_delay_split_key(each) == key;
    });
    if (same != requests.end()) {
        *same = std::move(record);
        return;
    }
    requests.push_back(std::move(record));
    if (impl_->net_delay_split_observer != 0U)
        return;
    // The split waits for a safe point, which the kernel's own time steps do
    // not reach (Interpreter::open_external_observation); the observer
    // removes itself once it has made the splits.
    impl_->net_delay_split_observer = add_safe_point_hook(
        [impl = impl_.get()](runtime::Scheduler& scheduler,
            const runtime::SchedulerPhase) {
            if (scheduler.at_safe_point())
                impl->commit_net_delay_splits();
        });
    open_external_observation();
}

Simulation::GateDelayPut Simulation::put_gate_driver_delays(
    const runtime::simir::ProcessId driver,
    const runtime::simir::TransitionDelays delays)
{
    if (set_verilog_driver_delays(driver, delays)) {
        return GateDelayPut::applied;
    }
    // A gate whose output write is a net delay (split here, or delayed by an
    // SDF DEVICE entry before the run) takes the delays as its table.
    if (set_verilog_net_delay_table(driver,
            runtime::simir::NetDelayTable::from_gate_delays(delays))) {
        return GateDelayPut::applied;
    }
    if (impl_->gate_delay_split.contains(driver)) {
        return GateDelayPut::refused;
    }
    if (impl_->gate_delay_refused.contains(driver)) {
        return GateDelayPut::refused;
    }
    // The split is checked now, so that a put the engine cannot take fails
    // visibly in the caller (vpi_chk_error) instead of at the safe point.
    {
        std::string reason;
        auto program = impl_->gate_delay_program(driver, delays, reason);
        if (program) {
            (void)impl_->interpreter->split_gate_delay(
                impl_->running_process(driver), std::move(*program), reason, true);
        }
        if (!reason.empty()) {
            impl_->gate_delay_error = reason;
            impl_->gate_delay_refused.insert(driver);
            impl_->gate_delay_split_refusals.push_back(
                process_program(impl_->running_process(driver)).name + ": " + reason);
            return GateDelayPut::refused;
        }
    }
    // A later put before the safe point replaces the first one's delays.
    impl_->gate_delay_requests.insert_or_assign(driver, delays);
    if (impl_->gate_delay_observer == 0U) {
        impl_->gate_delay_observer = add_safe_point_hook(
            [impl = impl_.get()](runtime::Scheduler& scheduler,
                const runtime::SchedulerPhase) {
                if (scheduler.at_safe_point())
                    impl->commit_gate_delay_splits();
            });
        open_external_observation();
    }
    return GateDelayPut::split_requested;
}

bool Simulation::gate_delays_accepted(const runtime::simir::ProcessId driver,
    const runtime::simir::TransitionDelays delays, std::string& reason)
{
    using namespace runtime::simir;
    // As put_gate_driver_delays, changing nothing: a slotted write takes the
    // delays, a net delay write their table, and a delay-free gate the split
    // the engine accepts.
    if (impl_->gate_delay_split.contains(driver))
        return true;
    for (const auto& operation :
        process_program(impl_->running_process(driver)).operations) {
        const auto* const write = operation_get_if<WriteDelayed>(&operation);
        if ((write != nullptr && write->slotted)
            || operation_get_if<WriteNetDelay>(&operation) != nullptr)
            return true;
    }
    if (impl_->gate_delay_refused.contains(driver)) {
        reason = impl_->gate_delay_error;
        return false;
    }
    auto program = impl_->gate_delay_program(driver, delays, reason);
    if (program
        && !impl_->interpreter->split_gate_delay(
            impl_->running_process(driver), std::move(*program), reason, true)
        && reason.empty())
        reason = "the simulation engine cannot give the gate a delay slot";
    return reason.empty();
}

namespace {

// Whether the process drives an output of the gate whose full name is given:
// its single driver, the value-one half of a bufif or notif, or one of its
// output drivers.
bool drives_gate_output(
    const runtime::simir::Process& program, const std::string_view full_name)
{
    return (program.gate_driver_slot == support::GateDriverSlot::single
               || program.gate_driver_slot == support::GateDriverSlot::one
               || program.gate_driver_slot == support::GateDriverSlot::output)
        && program.gate_driver_instance == full_name;
}

} // namespace

std::vector<runtime::simir::ProcessId> Simulation::undelayed_gate_drivers(
    const std::string_view full_name) const
{
    using namespace runtime::simir;
    std::vector<ProcessId> found;
    for (ProcessId id = 0U; id < impl_->design_process_count; ++id) {
        const auto& program = process_program(impl_->running_process(id));
        if (!drives_gate_output(program, full_name)) {
            continue;
        }
        const bool writes = std::ranges::any_of(program.operations,
            [](const Operation& operation) {
                return operation_get_if<WriteUpdate>(&operation) != nullptr
                    || operation_get_if<WriteUpdateSlice>(&operation) != nullptr;
            });
        if (writes) {
            found.push_back(id);
        }
    }
    return found;
}

std::vector<runtime::simir::ProcessId> Simulation::gate_driver_processes(
    const std::string_view full_name) const
{
    std::vector<runtime::simir::ProcessId> found;
    for (runtime::simir::ProcessId id = 0U; id < impl_->design_process_count; ++id) {
        if (drives_gate_output(
                process_program(impl_->running_process(id)), full_name)) {
            found.push_back(id);
        }
    }
    return found;
}

bool Simulation::put_tranif_control_delays(
    const std::string_view full_name, const runtime::simir::TransitionDelays delays)
{
    using namespace runtime::simir;
    const std::string name { full_name };
    const auto table = NetDelayTable::from_gate_delays(delays);
    if (const auto known = impl_->tranif_controls.find(name);
        known != impl_->tranif_controls.end()) {
        return set_verilog_net_delay_table(known->second, table);
    }
    if (impl_->tranif_requests.empty() || impl_->tranif_observer == 0U) {
        impl_->tranif_observer = add_safe_point_hook(
            [impl = impl_.get()](runtime::Scheduler& scheduler,
                const runtime::SchedulerPhase) {
                if (scheduler.at_safe_point())
                    impl->commit_tranif_control_splits();
            });
        open_external_observation();
    }
    impl_->tranif_requests.insert_or_assign(name, table);
    return true;
}

void Simulation::Impl::commit_tranif_control_splits()
{
    auto requests = std::move(tranif_requests);
    tranif_requests.clear();
    safe_point_observers.erase(tranif_observer);
    tranif_observer = 0U;
    for (auto& [name, table] : requests) {
        std::string reason;
        if (!split_tranif_now(name, table, reason, nullptr)) {
            report_deferred_split_failure(name, reason);
        }
    }
}

bool Simulation::Impl::split_tranif_now(const std::string& name,
    const runtime::simir::NetDelayTable& table, std::string& reason,
    const std::vector<runtime::simir::ProcessId>* const expected_ids)
{
    auto planned = elaboration::plan_tranif_control_graft(
        built.design, name, table, design_process_count,
        [this](const runtime::simir::ProcessId process)
            -> const runtime::simir::Process& {
            return interpreter->sensitive_process_program(process);
        },
        reason);
    std::vector<runtime::simir::ProcessId> planned_ids;
    if (planned) {
        for (const auto& process : planned->graft.processes)
            planned_ids.push_back(process.id);
        if (!interpreter->graft_net_delay(planned->graft, reason)
            && reason.empty())
            reason = "the simulation engine cannot add the delayed copy "
                     "of a switch control to a running design";
    }
    if (!planned || !reason.empty()) {
        gate_delay_split_refusals.push_back(name + ": " + reason);
        return false;
    }
    std::vector<runtime::simir::ProcessId> run_ids;
    for (std::size_t index = 0U; index < planned_ids.size(); ++index) {
        run_ids.push_back(planned->graft.processes[index].id);
        if (planned->graft.processes[index].id != planned_ids[index])
            grafted_process_ids.emplace(planned_ids[index],
                planned->graft.processes[index].id);
    }
    if (expected_ids != nullptr && *expected_ids != run_ids) {
        reason = "the switch control copy of the saved run had other "
                 "process ids (the run created fork children or foreign "
                 "drivers before it)";
        return false;
    }
    tranif_controls.emplace(name, planned->driver);
    built.design = std::move(*planned->grown);
    LateSplit record;
    record.kind = 1U;
    record.name = name;
    record.table = table;
    record.run_ids = std::move(run_ids);
    late_splits.push_back(std::move(record));
    return true;
}

const std::string& Simulation::gate_delay_error() const noexcept
{
    return impl_->gate_delay_error;
}

const std::vector<std::string>& Simulation::gate_delay_split_refusals()
    const noexcept
{
    return impl_->gate_delay_split_refusals;
}

std::optional<runtime::simir::Process> Simulation::Impl::gate_delay_program(
    const runtime::simir::ProcessId driver,
    const runtime::simir::TransitionDelays delays, std::string& reason)
{
    using namespace runtime::simir;
    Process program = interpreter->sensitive_process_program(running_process(driver));
    const auto table = NetDelayTable::from_gate_delays(delays).values();
    bool rewritten { };
    for (auto& operation : program.operations) {
        if (const auto* const update = operation_get_if<WriteUpdate>(&operation)) {
            operation = WriteNetDelay { update->signal, update->source,
                std::nullopt, table, update->domain };
            rewritten = true;
        } else if (const auto* const slice
            = operation_get_if<WriteUpdateSlice>(&operation)) {
            operation = WriteNetDelay { slice->signal, slice->source,
                slice->offset, table, slice->domain };
            rewritten = true;
        }
    }
    if (!rewritten) {
        reason = "the driver has no delay-free write of its output";
        return std::nullopt;
    }
    return program;
}

void Simulation::Impl::commit_gate_delay_splits()
{
    auto requests = std::move(gate_delay_requests);
    gate_delay_requests.clear();
    safe_point_observers.erase(gate_delay_observer);
    gate_delay_observer = 0U;
    for (const auto& [driver, delays] : requests) {
        std::string reason;
        if (!split_gate_now(driver, delays, reason)) {
            report_deferred_split_failure(
                interpreter->process_program(running_process(driver)).name, reason);
        }
    }
}

bool Simulation::Impl::split_gate_now(const runtime::simir::ProcessId driver,
    const runtime::simir::TransitionDelays delays, std::string& reason)
{
    using namespace runtime::simir;
    const auto running = running_process(driver);
    auto program = gate_delay_program(driver, delays, reason);
    const std::string name = program ? program->name : std::string {};
    if (program
        && !interpreter->split_gate_delay(running, std::move(*program), reason)
        && reason.empty()) {
        reason = "the simulation engine cannot give the gate a delay slot";
    }
    if (!reason.empty()) {
        gate_delay_refused.insert(driver);
        gate_delay_split_refusals.push_back(name + ": " + reason);
        return false;
    }
    gate_delay_split.insert(driver);
    LateSplit record;
    record.kind = 0U;
    record.driver = driver;
    record.delays = delays;
    late_splits.push_back(std::move(record));
    return true;
}

bool Simulation::Impl::replay_late_splits(
    const std::vector<LateSplit>& splits, std::string& reason)
{
    // The saved run made these puts after it started; this fresh run has made
    // none. Each is applied as the safe point applied it, in order, so the
    // engine's plan (the rewritten gate programs, the control copies and the
    // ids they took) is the saved run's before the saved state replaces the
    // tables (IEEE 1800-2023 D.9, 38.32).
    struct Replaying {
        runtime::simir::Interpreter& engine;
        explicit Replaying(runtime::simir::Interpreter& value) : engine(value)
        {
            engine.set_plan_replay(true);
        }
        ~Replaying() { engine.set_plan_replay(false); }
    } replaying { *interpreter };
    for (const auto& split : splits) {
        if (split.kind == 0U) {
            if (gate_delay_split.contains(split.driver)) {
                continue;
            }
            if (!split_gate_now(split.driver, split.delays, reason)) {
                reason = "FSIM-SAVE-0010: a gate delay split of the saved "
                         "run cannot be rebuilt: " + reason;
                return false;
            }
        } else if (split.kind == 2U) {
            if (std::ranges::any_of(late_splits, [&](const LateSplit& done) {
                    return done.kind == 2U && done.name == split.name;
                })) {
                continue;
            }
            if (!split_net_delay_now(split.net_delay, reason, &split.run_ids)) {
                reason = "FSIM-SAVE-0010: a port delay split of the saved "
                         "run cannot be rebuilt: " + reason;
                return false;
            }
        } else {
            if (tranif_controls.contains(split.name)) {
                continue;
            }
            if (!split_tranif_now(split.name, split.table, reason,
                    &split.run_ids)) {
                reason = "FSIM-SAVE-0010: a switch control split of the "
                         "saved run cannot be rebuilt: " + reason;
                return false;
            }
        }
    }
    return true;
}

bool Simulation::net_delay_split_pending() const noexcept
{
    return !impl_->net_delay_split_requests.empty();
}

const std::vector<std::string>& Simulation::net_delay_split_refusals()
    const noexcept
{
    return impl_->net_delay_split_refusals;
}

void Simulation::Impl::commit_net_delay_splits(std::vector<std::string>* const failures)
{
    auto requests = std::move(net_delay_split_requests);
    net_delay_split_requests.clear();
    safe_point_observers.erase(net_delay_split_observer);
    net_delay_split_observer = 0U;
    for (auto& record : requests) {
        // A later put took the delay back to none before the split was made.
        if (std::ranges::all_of(record.delays,
                [](const runtime::SimulationTick tick) { return tick == 0U; }))
            continue;
        std::string reason;
        const auto key = net_delay_split_key(record);
        const auto label = record.identity.empty() ? key : record.identity;
        if (!split_net_delay_now(std::move(record), reason, nullptr)) {
            report_deferred_split_failure(label, reason);
            if (failures != nullptr)
                failures->push_back(key + ": " + reason);
        }
    }
}

void Simulation::Impl::report_deferred_split_failure(
    const std::string& what, const std::string& reason)
{
    // The put returned success when it was made; the split it asked for
    // failed at the safe point, so the old timing stays. That is an error of
    // the run (IEEE 1800-2023 38.32): the next vpi_chk_error reports it and
    // the run ends with a failure status.
    deferred_split_errors.push_back("vpi_put_delays on " + what
        + " took no effect at the safe point: " + reason);
}

const std::vector<std::string>& Simulation::deferred_split_errors()
    const noexcept
{
    return impl_->deferred_split_errors;
}

std::optional<std::string> Simulation::take_deferred_split_error()
{
    if (impl_->deferred_split_errors_taken
        >= impl_->deferred_split_errors.size()) {
        return std::nullopt;
    }
    return impl_->deferred_split_errors[impl_->deferred_split_errors_taken++];
}

bool Simulation::Impl::split_net_delay_now(elaboration::SdfNetDelayInfo record,
    std::string& reason,
    const std::vector<runtime::simir::ProcessId>* const expected_ids)
{
    const auto key = net_delay_split_key(record);
    const auto identity = record.identity;
    // The request as the safe point took it, for the saved plan.
    const elaboration::SdfNetDelayInfo request = record;
    auto planned = elaboration::plan_sdf_net_delay_graft(
        built.design, std::move(record), design_process_count,
        [this](const runtime::simir::ProcessId process)
            -> const runtime::simir::Process& {
            return interpreter->sensitive_process_program(process);
        },
        reason);
    std::vector<runtime::simir::ProcessId> planned_ids;
    if (planned) {
        for (const auto& process : planned->graft.processes)
            planned_ids.push_back(process.id);
        if (!interpreter->graft_net_delay(planned->graft, reason)
            && reason.empty())
            reason = "the simulation engine cannot add the delayed copy "
                     "of a port to a running design";
    }
    if (!planned || !reason.empty()) {
        net_delay_split_refused.insert(key);
        net_delay_split_refusals.push_back(
            (identity.empty() ? key : identity) + ": " + reason);
        return false;
    }
    std::vector<runtime::simir::ProcessId> run_ids;
    for (std::size_t index = 0U; index < planned_ids.size(); ++index) {
        run_ids.push_back(planned->graft.processes[index].id);
        if (planned->graft.processes[index].id != planned_ids[index])
            grafted_process_ids.emplace(planned_ids[index],
                planned->graft.processes[index].id);
    }
    if (expected_ids != nullptr && *expected_ids != run_ids) {
        reason = "the delayed copy of the saved run had other process ids "
                 "(the run created fork children or foreign drivers "
                 "before it)";
        return false;
    }
    built.design = std::move(*planned->grown);
    LateSplit split;
    split.kind = 2U;
    split.name = key;
    split.net_delay = request;
    split.run_ids = std::move(run_ids);
    late_splits.push_back(std::move(split));
    return true;
}

void Simulation::install_execution_point_hooks()
{
    if (impl_->execution_point_observers.empty()
        && !impl_->execution_point_primary) {
        impl_->interpreter->set_execution_point_hook({ });
        return;
    }
    // Observers see a point before the debugger, which may stop the run. A
    // subprogram return is a point only for the foreign interfaces (IEEE
    // 1076-2019 21.3.4.6), as are the frame, thread and constructor points
    // of the execution probes (IEEE 1800-2023 37.43, 37.44, 38.36.1); the
    // debugger and the C API never see them.
    impl_->interpreter->set_execution_point_hook(
        [impl = impl_.get()](runtime::Scheduler& scheduler,
            const runtime::simir::ExecutionPoint& point) {
            for (const auto& [_, observer] : impl->execution_point_observers) {
                observer(scheduler, point);
            }
            using Kind = runtime::simir::ExecutionPointKind;
            if (impl->execution_point_primary
                && point.kind != Kind::call_return
                && point.kind != Kind::frame_start
                && point.kind != Kind::frame_end
                && point.kind != Kind::thread_start
                && point.kind != Kind::thread_end
                && point.kind != Kind::thread_enter
                && point.kind != Kind::object_created
                && point.kind != Kind::assertion_pass
                && point.kind != Kind::assertion_fail
                && point.kind != Kind::block_exit
                && point.kind != Kind::call_value) {
                impl->execution_point_primary(scheduler, point);
            }
        });
}

void Simulation::set_execution_point_hook(ExecutionPointHook hook)
{
    impl_->execution_point_primary = std::move(hook);
    install_execution_point_hooks();
}

std::uint64_t Simulation::add_execution_point_hook(ExecutionPointHook hook)
{
    if (!hook) {
        throw std::invalid_argument("execution-point observer cannot be empty");
    }
    const auto token = impl_->next_activity_observer++;
    impl_->execution_point_observers.emplace(token, std::move(hook));
    if (impl_->execution_point_observers.size() == 1U) {
        install_execution_point_hooks();
        // A probe observer reads the simulation time at its point, which
        // the kernel's own time steps do not keep (open_external_observation).
        open_external_observation();
    }
    return token;
}

void Simulation::remove_execution_point_hook(
    const std::uint64_t token) noexcept
{
    if (impl_->execution_point_observers.erase(token) != 0U
        && impl_->execution_point_observers.empty()) {
        install_execution_point_hooks();
    }
}

void Simulation::set_foreign_probes(const bool enabled) noexcept
{
    impl_->foreign_probes = enabled;
}

bool Simulation::foreign_probes() const noexcept
{
    return impl_->foreign_probes;
}

void Simulation::set_vhpi_end_of_step_timers(const bool enabled) noexcept
{
    impl_->vhpi_end_of_step_timers = enabled;
}

bool Simulation::vhpi_end_of_step_timers() const noexcept
{
    return impl_->vhpi_end_of_step_timers;
}

void Simulation::set_systemverilog_plusargs(
    const std::span<const std::string> plusargs)
{
    impl_->interpreter->set_plusargs(plusargs);
}

void Simulation::set_system_command_hook(SystemCommandHook hook)
{
    impl_->interpreter->set_system_command_hook(std::move(hook));
}

void Simulation::set_systemverilog_dpi_function_hook(
    SystemVerilogDpiFunctionHook hook)
{
    impl_->dpi_function_hook = hook;
    impl_->interpreter->set_dpi_function_call_hook(std::move(hook));
}

void Simulation::set_systemverilog_dpi_site_hooks(
    SystemVerilogDpiSiteHooks hooks)
{
    impl_->interpreter->set_dpi_site_hooks(std::move(hooks));
}

Simulation::SystemVerilogDpiFunctionHook
Simulation::systemverilog_dpi_function_hook() const
{
    return impl_->dpi_function_hook;
}

void Simulation::set_vcd_control_hook(VcdControlHook hook)
{
    impl_->interpreter->set_vcd_control_hook(std::move(hook));
}

void Simulation::set_output_hook(OutputHook hook)
{
    if (impl_->trusted_builtin_stdout_output) {
        // Revoke the text-only contract before installing a caller-provided
        // callback. The runtime setter prepares its replacement before commit.
        impl_->interpreter->set_output_hook(impl_->interpreter_output_hook);
        impl_->trusted_builtin_stdout_output = false;
    }
    impl_->output_hook = std::move(hook);
}

void Simulation::set_builtin_stdout_output()
{
    OutputHook stdout_sink = [](
        const runtime::simir::ProcessId,
        const std::string_view text,
        const bool newline,
        const SimulationTick,
        const std::uint64_t) {
        if (!text.empty()) {
            (void)std::fwrite(text.data(), 1U, text.size(), stdout);
        }
        if (newline) {
            (void)std::fputc('\n', stdout);
        }
    };
    impl_->interpreter->set_trusted_text_output_hook(
        impl_->interpreter_output_hook);
    impl_->output_hook = std::move(stdout_sink);
    impl_->trusted_builtin_stdout_output = true;
}

void Simulation::set_report_hook(ReportHook hook)
{
    impl_->trusted_text_report_hook = false;
    impl_->report_hook = std::move(hook);
}

void Simulation::set_trusted_text_report_hook(ReportHook hook)
{
    impl_->report_hook = std::move(hook);
    impl_->trusted_text_report_hook = static_cast<bool>(impl_->report_hook);
}

void Simulation::set_concurrent_assertion_hook(
    ConcurrentAssertionHook hook)
{
    impl_->concurrent_assertion_hook = std::move(hook);
}

void Simulation::set_assertion_attempt_hook(AssertionAttemptHook hook)
{
    // The first library callback that needs attempt starts (cbAssertionStart,
    // IEEE 1800-2023 39.4.2) turns the evaluators' start reports on, at the
    // point of the call (before time 0 for a startup routine); a run that
    // never registers one never binds them.
    if (hook && impl_->interpreter) {
        impl_->interpreter->bind_assertion_start_reports();
    }
    impl_->assertion_attempt_hook = std::move(hook);
}

void Simulation::set_assertion_step_hook(AssertionStepHook hook)
{
    impl_->assertion_step_hook = std::move(hook);
}

void Simulation::set_assertion_instance_hook(AssertionInstanceHook hook)
{
    impl_->assertion_instance_hook = std::move(hook);
}

std::size_t Simulation::watch_assertion_instance(
    const std::uint64_t assertion, const bool sequence,
    const std::uint32_t line, const std::uint32_t column, const bool watched)
{
    const auto processes = impl_->vpi_assertion_processes.find(assertion);
    if (processes == impl_->vpi_assertion_processes.end()
        || !impl_->interpreter) {
        return 0U;
    }
    const std::vector<runtime::simir::ProcessId> selected {
        processes->second.begin(), processes->second.end()
    };
    return impl_->interpreter->set_sva_instance_watch(
        selected, sequence, line, column, watched);
}

void Simulation::set_assertion_control_task_hook(
    AssertionControlTaskHook hook)
{
    impl_->assertion_control_task_hook = std::move(hook);
}

Simulation::AssertionStepResult Simulation::set_assertion_step(
    const std::uint64_t assertion, const runtime::SimulationTick start,
    const bool enable)
{
    const auto processes = impl_->vpi_assertion_processes.find(assertion);
    if (processes == impl_->vpi_assertion_processes.end()
        || !impl_->interpreter) {
        return AssertionStepResult::no_assertion;
    }
    const std::vector<runtime::simir::ProcessId> selected {
        processes->second.begin(), processes->second.end()
    };
    return impl_->interpreter->set_sva_step(
               selected, static_cast<std::int64_t>(start), enable)
        ? AssertionStepResult::done
        : AssertionStepResult::attempt_started;
}

bool Simulation::kill_assertion_attempt(
    const std::uint64_t assertion, const runtime::SimulationTick start)
{
    const auto processes = impl_->vpi_assertion_processes.find(assertion);
    if (processes == impl_->vpi_assertion_processes.end()
        || !impl_->interpreter) {
        return false;
    }
    const std::vector<runtime::simir::ProcessId> selected {
        processes->second.begin(), processes->second.end()
    };
    return impl_->interpreter->kill_sva_attempt(
        selected, static_cast<std::int64_t>(start));
}

void Simulation::set_vhdl_psl_attempt_hook(VhdlPslAttemptHook hook)
{
    impl_->vhdl_psl_attempt_hook = std::move(hook);
}

std::uint64_t Simulation::add_uvm_activity_hook(UvmActivityHook hook)
{
    return impl_->uvm_activity.add_observer(std::move(hook));
}

void Simulation::remove_uvm_activity_hook(
    const std::uint64_t token) noexcept
{
    impl_->uvm_activity.remove_observer(token);
}

void Simulation::set_class_property_change_hook(
    ClassPropertyChangeHook hook)
{
    impl_->class_property_change_hook = std::move(hook);
    if (impl_->class_change_watch != nullptr) {
        impl_->class_change_watch->observe();
    }
}

void Simulation::set_class_property_container_change_hook(
    ClassPropertyContainerChangeHook hook)
{
    impl_->class_property_container_change_hook = std::move(hook);
}

void Simulation::watch_class_container(const runtime::SystemVerilogClassHandle handle,
    const std::size_t property, const bool watched)
{
    auto& watches = impl_->class_container_watches;
    const auto key = std::pair { handle, property };
    if (watched) {
        ++watches[key];
    } else if (const auto found = watches.find(key);
               found != watches.end() && --found->second == 0U) {
        watches.erase(found);
    }
    if (!impl_->interpreter) {
        return;
    }
    if (watches.empty()) {
        impl_->interpreter->set_class_container_watched_hook({ });
        return;
    }
    // A method's cached `this` array is written back to the object after
    // each statement that changes it, for a watched property only (IEEE
    // 1800-2023 38.36.1).
    impl_->interpreter->set_class_container_watched_hook(
        [impl = impl_.get()](const std::uint64_t object,
            const std::string_view identity) {
            const auto first
                = impl->class_container_watches.lower_bound({ object, 0U });
            if (first == impl->class_container_watches.end()
                || first->first.first != object
                || !impl->class_heap.contains(object)) {
                return false;
            }
            const auto named
                = impl->class_heap.property_slot(object, identity);
            return named
                && impl->class_container_watches.contains({ object, *named });
        });
}

std::optional<runtime::simir::ContainerValue>
Simulation::class_static_container_value(
    const std::string_view identity, const std::string_view specialization) const
{
    const auto object
        = impl_->class_static_container_object(identity, specialization);
    if (!object) {
        return std::nullopt;
    }
    return impl_->interpreter->container_object_value_snapshot(*object);
}

std::optional<runtime::simir::SynchronizationObject>
Simulation::synchronization_object(const std::uint64_t handle) const
{
    return impl_->interpreter->synchronization_object(handle);
}

bool Simulation::watch_class_static_container(
    const std::string_view identity, const std::string_view specialization)
{
    const auto object
        = impl_->class_static_container_object(identity, specialization);
    if (!object) {
        return false;
    }
    if (impl_->class_static_container_watches
            .try_emplace(*object, std::string { identity },
                std::string { specialization })
            .second) {
        impl_->interpreter->watch_container_object_changes(*object);
        impl_->refresh_observation_hooks();
    }
    return true;
}

void Simulation::set_class_static_container_change_hook(
    ClassStaticContainerChangeHook hook)
{
    impl_->class_static_container_change_hook = std::move(hook);
}

void Simulation::set_class_static_property_change_hook(
    ClassStaticPropertyChangeHook hook)
{
    impl_->class_static_property_change_hook = std::move(hook);
    if (impl_->class_change_watch != nullptr) {
        impl_->class_change_watch->observe();
    }
}

} // namespace fsim::app
