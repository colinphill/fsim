// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "application_class_execution.hpp"
#include "application_class_hir_execution.hpp"
#include "application_internal.hpp"
#include "application_uvm_registry.hpp"
#include "fsim/runtime/class_randomize_graph.hpp"
#include "fsim/runtime/run_state_sections.hpp"
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/artifact/coverage_database.hpp"
#include "fsim/artifact/coverage_database_model.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/coverage_execution.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/runtime/class_heap.hpp"
#include "fsim/runtime/class_methods.hpp"
#include "fsim/runtime/class_randomize.hpp"
#include "fsim/runtime/class_static.hpp"
#include "fsim/runtime/code_coverage.hpp"
#include "fsim/runtime/constraint_solver.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/run_state_image.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/sva_storage.hpp"
#include "fsim/runtime/systemverilog_chandle.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/uvm_activity.hpp"
#include "fsim/runtime/uvm_callback.hpp"
#include "fsim/runtime/uvm_command_line.hpp"
#include "fsim/runtime/uvm_component.hpp"
#include "fsim/runtime/uvm_config_db.hpp"
#include "fsim/runtime/uvm_foreign.hpp"
#include "fsim/runtime/uvm_objection.hpp"
#include "fsim/runtime/uvm_phase.hpp"
#include "fsim/runtime/uvm_register_model.hpp"
#include "fsim/runtime/uvm_registry.hpp"
#include "fsim/runtime/uvm_report.hpp"
#include "fsim/runtime/uvm_resource.hpp"
#include "fsim/runtime/uvm_sequence.hpp"
#include "fsim/runtime/uvm_synchronization.hpp"
#include "fsim/runtime/uvm_test_runner.hpp"
#include "fsim/runtime/uvm_tlm1.hpp"
#include "fsim/runtime/uvm_tlm2.hpp"
#include "fsim/runtime/vhpi_object.hpp"
#include "fsim/runtime/vpi_abi.h"
#include "fsim/runtime/vpi_callback.hpp"
#include "fsim/runtime/vpi_coverage.hpp"
#include "fsim/runtime/vpi_data_read.hpp"
#include "fsim/runtime/vpi_object.hpp"
#include "fsim/runtime/vpi_system.hpp"
#include "fsim/runtime/vpi_time.hpp"
#include "fsim/runtime/vpi_types.hpp"
#include "fsim/runtime/vpi_value.hpp"
#include "fsim/runtime/vpi_value_control.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <exception>
#include <map>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>

namespace fsim::runtime::simir {
class StaticKernelCodegen;
}

namespace fsim::app {
using namespace application_detail;

// The specialization `id` names exactly, or null.
[[nodiscard]] inline const semantic::design::Specialization*
exact_specialization(const semantic::design::DesignIr& design,
    const semantic::design::SpecializationId id) noexcept
{
    const auto& specializations = design.specializations();
    return id.valid() && id.value() < specializations.size()
            && specializations[id.value()].id == id
        ? &specializations[id.value()]
        : nullptr;
}

struct Simulation::Impl {
    // The hook last given to set_systemverilog_dpi_function_hook.
    SystemVerilogDpiFunctionHook dpi_function_hook;

    struct ObserverDispatchGeneration {
        std::uint64_t high { };
        std::uint64_t low { };

        [[nodiscard]] ObserverDispatchGeneration next() const
        {
            auto result = *this;
            if (result.low == std::numeric_limits<std::uint64_t>::max()) {
                if (result.high == std::numeric_limits<std::uint64_t>::max()) {
                    throw std::overflow_error {
                        "observer dispatch generation exhausted"
                    };
                }
                ++result.high;
                result.low = 0;
            } else {
                ++result.low;
            }
            return result;
        }

        friend bool operator==(
            const ObserverDispatchGeneration&,
            const ObserverDispatchGeneration&) noexcept = default;

        friend bool operator<(
            const ObserverDispatchGeneration left,
            const ObserverDispatchGeneration right) noexcept
        {
            return left.high < right.high
                || (left.high == right.high && left.low < right.low);
        }
    };

    template <typename Callback>
    struct ObserverEntry {
        std::uint64_t token { };
        Callback callback;
        ObserverDispatchGeneration visible_from;
        std::optional<ObserverDispatchGeneration> visible_through;

        [[nodiscard]] bool visible_at(
            const ObserverDispatchGeneration generation) const noexcept
        {
            return !(generation < visible_from)
                && (!visible_through || !(generation < *visible_through));
        }
    };

    template <typename Callback>
    using ObserverSnapshot
        = std::vector<std::shared_ptr<ObserverEntry<Callback>>>;

    enum class Lifecycle {
        ready,
        finished,
        poisoned,
    };

    struct PendingConcurrentAssertionAction {
        bool report { };
        bool newline { };
        runtime::simir::AssertionSeverity severity {
            runtime::simir::AssertionSeverity::error
        };
        std::string text;
        runtime::simir::SourceLocation source;
    };

    struct PendingConcurrentAssertion {
        runtime::simir::ProcessId process { };
        runtime::simir::ProcessId design_process { };
        std::uint32_t slot { };
        ConcurrentAssertionCoverageKind kind {
            ConcurrentAssertionCoverageKind::assertion
        };
        std::string name;
        bool vacuous { };
        std::vector<PendingConcurrentAssertionAction> actions;
    };

    [[nodiscard]] std::filesystem::path coverage_database_file(
        const std::string_view filename) const;

    void load_coverage_database(const std::filesystem::path& path);

    void save_coverage_database();

    void control_coverage_database(
        const runtime::simir::CoverageDatabaseControlEvent& event);

    [[nodiscard]] static artifact::CoverageDatabaseIdentity
    coverage_identity_from_digest(
        const support::Sha256::Digest& digest) noexcept;

    static void coverage_hash_u64(
        support::Sha256& hasher, const std::uint64_t value) noexcept;

    [[nodiscard]] static artifact::CoverageDatabaseDigest
    coverage_digest(const support::Sha256::Digest& digest) noexcept;

    [[nodiscard]] artifact::CoverageDatabaseIdentity
    standard_run_identity();

    [[nodiscard]] std::optional<artifact::CoverageDatabaseContents>
    fallback_standard_coverage_database();

    [[nodiscard]] std::optional<artifact::CoverageDatabaseContents>
    current_standard_coverage_database();

    [[nodiscard]] std::optional<artifact::CoverageDatabaseContents>
    aggregate_standard_coverage_database();

    struct StandardCoverageSelection {
        std::vector<std::string> instances;
        std::vector<runtime::CodeCoverageCounterId> counters;
        std::set<artifact::CoverageDatabaseIdentity> identities;
        std::size_t available_instances { };
    };

    [[nodiscard]] static bool standard_module_name_matches(
        const std::string_view target,
        const std::string_view selector) noexcept;

    [[nodiscard]] std::optional<StandardCoverageSelection>
    select_standard_coverage(
        const std::int32_t scope_value,
        std::string selector,
        const std::string_view instance_context,
        const bool selector_is_instance,
        const runtime::CodeCoverageMetric metric) const;

    [[nodiscard]] static std::int32_t query_standard_coverage(
        const artifact::CoverageDatabaseContents& contents,
        const bool maximum,
        const std::set<artifact::CoverageDatabaseIdentity>* identities,
        const artifact::CoverageDatabaseMetricFamily family) noexcept;

    [[nodiscard]] std::int32_t access_standard_coverage(
        const runtime::simir::CoverageAccessEvent& event) noexcept;

    [[nodiscard]] std::int32_t control_standard_coverage(
        const runtime::simir::CoverageControlEvent& event) noexcept;

    [[nodiscard]] std::optional<
        runtime::SystemVerilogVpiCoverageStatistics>
    standard_vpi_coverage_statistics(
        const fsim_vpi_handle_v1 handle) const noexcept;

    [[nodiscard]] std::int32_t control_standard_vpi_coverage(
        const runtime::SystemVerilogVpiCoverageControlRequest& request) noexcept;

    void configure_standard_vpi_coverage();

    Impl(
        BuiltProject project,
        const std::uint64_t max_deltas,
        const SimulationEngine engine,
        const SystemVerilogVpiRuntimeUpdates vpi_runtime_updates);

    void setup_execution(SimulationEngine engine);

    [[nodiscard]] std::size_t ensure_concurrent_assertion_coverage(
        const runtime::simir::ProcessId process,
        const std::uint32_t slot,
        const ConcurrentAssertionCoverageKind kind,
        const std::string_view name);
    // A host request of the design (runtime::simir::HostRequest).
    void run_host_request(const runtime::simir::HostRequestEvent& event);
    // One outcome row of a concurrent assertion monitor (16.14, 39.4.2).
    /// Fills concurrent_assertion_design_processes from the monitors'
    /// registrations in their programs.
    void register_concurrent_assertions();
    void run_sva_outcome(const runtime::simir::HostRequestEvent& event,
        const runtime::simir::SvaOutcomeRequest& request);
    // $printtimescale with a hierarchical name argument (20.4.1).
    void run_print_timescale(runtime::simir::ProcessId process,
        std::string_view requested, SimulationTick time, std::uint64_t delta);

    void finish_concurrent_assertions(
        const SimulationTick time,
        const std::uint64_t delta);

    std::vector<runtime::SystemVerilogUvmCommandReportApplication>
    apply_uvm_report_settings(
        const std::string_view phase,
        const SimulationTick time);

    void schedule_uvm_report_settings();

    /// Scheduler event of a UVM report setting with a time (#128): kind
    /// "sim.uvm_report_setting", plain data (this simulation and the time
    /// offset, which is also the cancel key). The settings are rebuilt from
    /// the command line, so a restart re-creates their events from the saved
    /// ones and `bind_restored_event_handle` gives each handle back.
    struct UvmReportSettingEvent {
        struct Payload {
            Impl* owner { };
            SimulationTick offset { };
        };
        struct Domain {
            static constexpr std::string_view name { "simulation" };
        };
        struct Codec : runtime::OwnedFieldsSchedulerEventCodec<Payload, Impl,
                           Domain, &Payload::owner, &Payload::offset> {
            static std::uint64_t cancel_key(const Payload& payload)
            {
                return payload.offset;
            }
        };
        static void dispatch(runtime::Scheduler&, const Payload&);
    };
    /// Registers this simulation's event kinds (idempotent).
    static void register_event_kinds();
    [[nodiscard]] bool bind_restored_event_handle(std::string_view kind,
        std::uint64_t key, const runtime::ScheduledTaskHandle& handle);

    void validate_external_value(
        const SignalId signal,
        const PackedLogic4& value,
        const std::string_view operation) const;

    [[nodiscard]] const semantic::sv::ClassSpecialization&
    class_specialization(const std::string_view identity) const;

    [[nodiscard]] runtime::SystemVerilogUvmRootHandle component_root(
        const std::string_view allocation_scope);

    // `names` selects the randomized properties. `no_properties` is the `randomize(null)` checker call (18.11.1).
    [[nodiscard]] runtime::PackedLogic4 invoke_source_randomize(
        const runtime::SystemVerilogClassHandle handle,
        const std::span<const std::string> names,
        const std::span<const runtime::SystemVerilogConstraintTemplate>
            inline_constraints,
        bool no_properties,
        std::optional<runtime::simir::ProcessId> calling_process
        = std::nullopt,
        bool callbacks_lowered = false);

    // A randomize() call whose pre_randomize and post_randomize callbacks
    // run as generated code (IEEE 1800-2023 18.6.1): the begin step
    // collects the objects that join the solve once the object's own
    // pre_randomize has run, the member step names the I-th of them
    // whose callbacks run (or null), the solve step solves without
    // running callbacks and the end step ends the call. Calls
    // nest when a callback randomizes another object.
    struct LoweredRandomizeCall {
        runtime::SystemVerilogClassHandle handle { };
        std::vector<runtime::SystemVerilogClassRandomizeMember> members;
    };
    std::vector<LoweredRandomizeCall> lowered_randomize_calls;
    // The generated pre_randomize and post_randomize calls running now,
    // innermost last, each in the process that called randomize(): a run
    // error they leave names them (18.6.1). A callback is a function, so
    // only the running process has entries here (13.4).
    struct RandomizeCallbackContext {
        runtime::simir::ProcessId process { };
        runtime::SystemVerilogClassHandle target { };
        std::string name;
    };
    std::vector<RandomizeCallbackContext> randomize_callback_contexts;
    // The calls and callbacks of the process that is killing a process
    // (IEEE 1800-2023 9.7), set aside until the kill returns: a process
    // that kills itself or an ancestor never returns, and its callbacks end
    // there.
    struct KilledRandomizeState {
        runtime::simir::ProcessId process { };
        std::vector<LoweredRandomizeCall> calls;
        std::vector<RandomizeCallbackContext> contexts;
    };
    // One entry per process inside a kill: a kill can suspend its caller,
    // so another process's kill may begin and end within it.
    std::vector<KilledRandomizeState> killing_randomize_states;
    // `message` of a run error, prefixed with each callback it left,
    // innermost first.
    [[nodiscard]] std::string randomize_callback_error(
        std::string message) const;
    // The class that declares `method`, a compilation-unit scope named
    // without its digest.
    [[nodiscard]] std::string randomize_callback_owner(
        const semantic::sv::SpecializedClassMethod& method) const;
    // The unit that declares the declaration `declaration` (its scope's
    // unit), nullptr when it has none.
    [[nodiscard]] const semantic::Unit* declaring_unit(
        semantic::DeclarationId declaration) const;
    // Run `name` (pre_randomize or post_randomize) of `target`'s class in
    // the class executor, if it has one (18.6.1).
    void run_randomize_callback(runtime::SystemVerilogClassHandle target,
        std::string_view name,
        std::optional<runtime::simir::ProcessId> calling_process);
    // A lowered randomize() step or process-kill step `hook` (`callback`
    // names the callback of a callback step).
    [[nodiscard]] runtime::PackedLogic4 invoke_lowered_randomize_step(
        runtime::simir::ProcessId process,
        runtime::SystemVerilogClassHandle handle,
        runtime::simir::ClassMethodHook hook, std::string_view callback,
        std::span<const runtime::PackedLogic4> actuals);

    [[nodiscard]] runtime::PackedLogic4 invoke_source_randomization_mode(
        const runtime::SystemVerilogClassHandle handle,
        const bool random_mode,
        const std::string_view target,
        const std::span<const runtime::PackedLogic4> actuals);

    [[nodiscard]] static runtime::PackedLogic4 resize_packed(
        const runtime::PackedLogic4& value,
        const std::size_t width);

    [[nodiscard]] static runtime::PackedLogic4 packed_property_value(
        const runtime::SystemVerilogClassPropertyValue& value);

    // `object_specialization` names the specialization of the object that
    // holds the property; a static property has none.
    void assign_property_value(
        runtime::SystemVerilogClassPropertyValue& destination,
        const std::string_view canonical_identity,
        const runtime::PackedLogic4& value,
        std::string_view object_specialization = { });

    [[nodiscard]] runtime::PackedLogic4 invoke_class_container(
        const runtime::SystemVerilogClassHandle receiver,
        const std::string_view property,
        const runtime::simir::ClassMethodHook hook,
        const std::span<const runtime::PackedLogic4> actuals);

    [[nodiscard]] runtime::PackedLogic4 invoke_checked_class_cast(
        const runtime::SystemVerilogClassHandle handle,
        const std::string_view owner_identity) const;

    // The owner identity and own name of the static property `identity`
    // a class service names, from the property records (gate BE R5: the
    // identity is never split).
    [[nodiscard]] std::pair<std::string_view, std::string_view>
    static_property_parts(const std::string_view identity) const;
    // Records the owner and name of each property of a class or
    // specialization (static_property_parts' index): its canonical
    // identity, and for a specialization the identity of its own storage of
    // the property (`specialization::name`, IEEE 1800-2023 8.25).
    template <typename Properties>
    void note_static_property_names(const Properties& properties,
        const std::string_view specialization = { }) const
    {
        for (const auto& property : properties) {
            static_property_names.try_emplace(property.canonical_identity,
                property.owner_identity, property.name);
            if (!specialization.empty()) {
                static_property_names.try_emplace(
                    support::member_identity(specialization, property.name),
                    std::string { specialization }, property.name);
            }
        }
    }
    struct StaticPropertyIdentityHash {
        using is_transparent = void;
        [[nodiscard]] std::size_t operator()(
            const std::string_view identity) const noexcept
        {
            return std::hash<std::string_view> { }(identity);
        }
    };
    mutable std::unordered_map<std::string,
        std::pair<std::string, std::string>, StaticPropertyIdentityHash,
        std::equal_to<>>
        static_property_names;
    // The static storage a method of `handle`'s object uses for a static
    // property declared by `owner`: `specialization` when the class
    // executor selected one (a static method's, IEEE 1800-2023 8.25.1),
    // else that object's specialization of the owner (8.25), or `owner`
    // itself.
    [[nodiscard]] std::string static_property_specialization(
        std::string_view owner,
        runtime::SystemVerilogClassHandle handle,
        std::string_view specialization = { }) const;
    // The specialization identity a class type names, its parameter
    // actuals evaluated in specialization `context` (none: constant
    // actuals only); made on first use when the design has no such
    // specialization yet (IEEE 1800-2023 8.25).
    [[nodiscard]] std::optional<std::string> class_type_specialization(
        const semantic::sv::TypeReference& type,
        std::string_view context) const;
    [[nodiscard]] std::optional<std::string> make_class_type_specialization(
        const semantic::sv::TypeReference& type,
        std::string_view context) const;

    [[nodiscard]] runtime::PackedLogic4 invoke_source_function(
        const runtime::SystemVerilogClassHandle handle,
        const std::string_view canonical_identity,
        const runtime::simir::ClassMethodHook builtin,
        std::vector<runtime::PackedLogic4>& actuals,
        std::vector<std::string>& string_actuals,
        const std::span<const std::string> actual_names,
        const std::span<const runtime::simir::CallActualRole> actual_roles,
        const std::span<const std::uint8_t> actual_directions,
        const bool virtual_dispatch,
        bool randomize_no_properties,
        application_detail::SystemVerilogClassHirExecution::ActualReferences
            actual_references = {},
        std::optional<runtime::simir::ProcessId> report_process
            = std::nullopt);

    // `static_specialization` is the specialization the static method runs
    // in (IEEE 1800-2023 8.25.1); empty when the call names none.
    [[nodiscard]] runtime::PackedLogic4 invoke_source_static_function(
        const std::string_view canonical_identity,
        const std::string_view static_specialization,
        std::vector<runtime::PackedLogic4>& actuals,
        std::vector<std::string>& string_actuals,
        const std::span<const std::string> actual_names,
        const std::span<const runtime::simir::CallActualRole> actual_roles,
        const std::span<const std::uint8_t> actual_directions,
        application_detail::SystemVerilogClassHirExecution::ActualReferences
            actual_references = {},
        std::optional<runtime::simir::ProcessId> report_process
            = std::nullopt);

    void invoke_source_constructor(
        const semantic::sv::ClassSpecialization& specialization,
        const runtime::SystemVerilogClassHandle handle,
        const std::span<const runtime::PackedLogic4> actuals,
        const std::span<const std::string> string_actuals,
        const std::span<const std::string> actual_names,
        std::optional<runtime::simir::ProcessId> report_process
            = std::nullopt);

    [[nodiscard]] runtime::SystemVerilogClassHandle allocate_class(
        const std::string_view specialization_identity,
        const std::string_view declared_type,
        const std::string_view allocation_scope = "$api");

    // How a host service (clone, the factory) has construct_class build the
    // class `specialization`: a user UVM class is constructed by generated
    // code (service), a library class by the simulation.
    [[nodiscard]] runtime::simir::ClassConstruction service_construction(
        std::string_view specialization);
    [[nodiscard]] runtime::SystemVerilogClassHandle construct_class(
        const std::string_view specialization_identity,
        const runtime::simir::ClassConstruction construction,
        const std::string_view declared_type,
        const std::span<const runtime::PackedLogic4> actuals,
        const std::span<const std::string> string_actuals,
        const std::span<const std::string> actual_names,
        const std::string_view allocation_scope,
        const runtime::SystemVerilogUvmRootHandle requested_root = 0,
        const std::optional<runtime::simir::ProcessId> owner_design_process
            = std::nullopt,
        const runtime::SystemVerilogClassHandle owner_context_handle = 0U,
        std::optional<runtime::simir::ProcessId> report_process
            = std::nullopt);

    using PackedSnapshot = std::map<
        std::pair<runtime::SystemVerilogClassHandle, std::string>,
        runtime::PackedLogic4>;

    using StaticPackedSnapshot = std::map<
        std::pair<std::string, std::string>, runtime::PackedLogic4>;

    [[nodiscard]] PackedSnapshot packed_class_snapshot() const;

    /// Reports the packed properties that differ from `before`.
    void notify_class_changes(const PackedSnapshot& before);

    [[nodiscard]] StaticPackedSnapshot packed_static_snapshot() const;

    void notify_static_changes(const StaticPackedSnapshot& before);

    /// What a wait or a change hook sees of a class property: its packed
    /// value or the handle it holds; none for another kind.
    [[nodiscard]] static std::optional<runtime::PackedLogic4>
    observed_property_value(
        const runtime::SystemVerilogClassPropertyValue& property);

    /// The class properties before a stretch of execution that may change
    /// them (an outermost class method call, constructor or process-level
    /// property write); publish() reports the changes and wakes the waits on
    /// class properties once (IEEE 1800-2023 9.4.2, 9.4.3).
    class ClassChangeWatch {
    public:
        ClassChangeWatch(Impl& impl, bool outermost);
        ClassChangeWatch(const ClassChangeWatch&) = delete;
        ClassChangeWatch& operator=(const ClassChangeWatch&) = delete;
        ~ClassChangeWatch();
        void publish();
        /// As publish, for a path that is leaving with an exception.
        void publish_quietly() noexcept;
        /// A change hook was set during the stretch: it sees the changes
        /// from now on.
        void observe();
        /// A change of simulation-held state (a UVM service's) inside the
        /// stretch: publish() announces it with the rest.
        void announce() noexcept { values_changed_ = true; }

    private:
        [[nodiscard]] bool end_values();

        Impl& impl_;
        PackedSnapshot packed_;
        StaticPackedSnapshot static_packed_;
        bool active_ { };
        bool values_ { };
        bool observed_ { };
        bool values_changed_ { };
    };
    /// The ClassChangeWatch that watches now; one inside it is part of it.
    ClassChangeWatch* class_change_watch { };

    [[nodiscard]] runtime::SystemVerilogClassInvocationResult
    invoke_class_method(
        const std::string_view canonical_method,
        const runtime::SystemVerilogClassHandle this_handle,
        std::vector<runtime::SystemVerilogClassMethodValue>& actuals,
        const std::optional<std::uint32_t> virtual_slot);

    [[nodiscard]] runtime::SystemVerilogUvmPhaseExecutionResult
    execute_uvm_function_phase(
        const runtime::SystemVerilogUvmPhaseHandle phase_handle);

    [[nodiscard]] runtime::SystemVerilogUvmPhaseExecutionResult
    execute_uvm_task_phase(const runtime::SystemVerilogUvmPhaseHandle phase_handle,
        const UvmTaskPhaseContinuation& continuation);

    // The native UVM `run_test` (IEEE 1800.2-2020 F.3.1.2). The lowered
    // caller runs `@uvm-run-test-begin` (the phases before run), forks the
    // run_phase of each `@uvm-run-test-component`, waits until
    // `@uvm-run-test-ended`, and finishes after `@uvm-run-test-end` (the
    // phases after run).
    [[nodiscard]] std::optional<runtime::PackedLogic4> invoke_uvm_run_test(
        std::string_view identity,
        std::span<const runtime::PackedLogic4> actuals,
        std::span<const std::string> string_actuals);
    // A method called on a phase object of the native run.
    [[nodiscard]] std::optional<runtime::PackedLogic4> invoke_uvm_phase_method(
        runtime::SystemVerilogClassHandle phase_object,
        support::UvmRole method,
        std::span<const runtime::PackedLogic4> actuals,
        std::span<const std::string> string_actuals);
    // The object a phase callback receives for a phase: a tagged handle
    // that only the phase methods above accept.
    [[nodiscard]] runtime::SystemVerilogClassHandle uvm_phase_object(
        const runtime::SystemVerilogUvmPhaseHandle& phase);
    static constexpr runtime::SystemVerilogClassHandle uvm_phase_object_tag {
        UINT64_C(0x7f00000000000000)
    };
    std::vector<runtime::SystemVerilogUvmPhaseHandle> uvm_phase_objects;
    struct UvmRunTestState {
        runtime::SystemVerilogUvmRootHandle root { };
        // Every root holding components: the test's, and the automatic root
        // of each scope that constructed components itself.
        std::vector<runtime::SystemVerilogUvmRootHandle> roots;
        std::vector<runtime::SystemVerilogClassHandle> components;
        // The run-phase processes, one per component, that the forked
        // run_phase tasks stand for.
        std::vector<runtime::SystemVerilogUvmPhaseProcessHandle> processes;
        // The function phase in progress and the components it has handed
        // out; build visits components its parents create on the way.
        std::optional<runtime::SystemVerilogUvmPhaseKind> phase;
        std::vector<runtime::SystemVerilogClassHandle> order;
        std::size_t next { };
        std::vector<runtime::SystemVerilogClassHandle> visited;
        bool raised { };
        bool ended { };
        // A report whose action holds UVM_EXIT ended the run (uvm_root::die,
        // IEEE 1800.2-2020 F.2.2.2, F.7.3.2): no more phase method runs, the
        // run phase ends, and the run finishes after the report summary.
        bool aborted { };
    };
    UvmRunTestState uvm_run_test;
    // The request the generated UVM dispatch process takes from the host
    // (kind 0: none; support::uvm_api_function_methods): a component's
    // library virtual function, called as generated code.
    struct UvmApiRequest {
        std::uint32_t kind { };
        runtime::SystemVerilogClassHandle receiver { };
        runtime::SystemVerilogClassHandle phase { };
        // The dispatch process has read the request.
        bool taken { };
        // The failure of the base construction of a construct request (a
        // duplicate component name): it is raised to the caller of the
        // request once the process has finished it.
        std::exception_ptr error;
    };
    UvmApiRequest uvm_api_request;
    // The dispatch process has been started and primed (start_uvm_api_dispatch).
    bool uvm_api_primed { };
    // Runs the library virtual function `method` of `component` in the
    // generated dispatch process and returns once it has finished; false
    // when the design has no such process or the method is not one it
    // dispatches.
    // Starts the run and settles its time-zero events before the first
    // phase call, so the dispatch process can be woken by a request.
    void start_uvm_api_dispatch();
    // Runs the constructor chain of `component`, allocated without being
    // constructed, in the generated dispatch process with the given name and
    // parent; true when a lowered chain ran it (the object no longer waits
    // in uvm_pending_constructions).
    [[nodiscard]] bool dispatch_uvm_api_construct(
        runtime::SystemVerilogClassHandle component);
    void dispatch_uvm_api_function(
        runtime::SystemVerilogClassHandle component,
        support::UvmRole method, runtime::SystemVerilogClassHandle phase);
    // The object each TLM port, export or imp was constructed for, and the
    // connections made from each analysis port or export (IEEE 1800.2-2020
    // 12.2.10).
    std::map<runtime::SystemVerilogClassHandle, runtime::SystemVerilogClassHandle>
        uvm_tlm_owners;
    // The port type, minimum and maximum connection counts each TLM port,
    // export or imp was constructed with (uvm_port_base::new, IEEE
    // 1800.2-2020 5.5.2.1).
    std::map<runtime::SystemVerilogClassHandle,
        std::tuple<std::int64_t, std::int64_t, std::int64_t>>
        uvm_tlm_port_shapes;
    // The implementations each TLM object reaches through its connections,
    // as the resolution at the start of end_of_elaboration found them
    // (1800.2-2020 5.5.2.12 size, uvm_root::phase_started); size() counts
    // them, and before the resolution a port has none.
    std::map<runtime::SystemVerilogClassHandle,
        std::vector<runtime::SystemVerilogClassHandle>>
        uvm_tlm_implementations;
    void resolve_uvm_tlm_bindings();
    std::map<runtime::SystemVerilogClassHandle,
        std::vector<runtime::SystemVerilogClassHandle>>
        uvm_analysis_connections;
    // The sequence-item handshake (IEEE 1800.2-2020 15.3, 14.2.6): the
    // sequencer each started sequence runs on, the items each sequencer
    // holds for its driver, the item a driver took with get_next_item, and
    // the items whose finish_item still waits for a driver.
    std::map<runtime::SystemVerilogClassHandle,
        runtime::SystemVerilogClassHandle>
        uvm_sequence_sequencers;
    std::map<runtime::SystemVerilogClassHandle,
        std::vector<runtime::SystemVerilogClassHandle>>
        uvm_sequencer_items;
    std::map<runtime::SystemVerilogClassHandle,
        runtime::SystemVerilogClassHandle>
        uvm_sequencer_current;
    std::set<runtime::SystemVerilogClassHandle> uvm_pending_items;
    [[nodiscard]] runtime::SystemVerilogClassHandle uvm_pull_sequencer(
        runtime::SystemVerilogClassHandle port) const;
    void construct_uvm_component_ports(
        const semantic::sv::ClassSpecialization& specialization,
        runtime::SystemVerilogClassHandle handle,
        std::string_view allocation_scope);
    // The UVM base state of a new object of a class deriving from the UVM
    // library, which the simulation's UVM services keep for the library
    // constructors: made from the actuals of the library constructor, and
    // what a failed construction undoes.
    struct UvmBaseConstruction {
        bool component { };
        bool object_initialized { };
        bool automatic_root_created { };
        runtime::SystemVerilogUvmRootHandle automatic_root { };
        std::string automatic_root_identity;
    };
    void construct_uvm_base(
        const semantic::sv::ClassSpecialization& specialization,
        runtime::SystemVerilogClassHandle handle,
        std::span<const runtime::PackedLogic4> actuals,
        std::span<const std::string> string_actuals,
        std::span<const std::string> actual_names,
        std::string_view allocation_scope,
        runtime::SystemVerilogUvmRootHandle requested_root,
        UvmBaseConstruction& state);
    // The objects a process allocated for a lowered constructor chain that
    // has not reached the library constructor yet, with the scope and root
    // of their allocation. Empty between process steps: a constructor is a
    // function and does not suspend (IEEE 1800-2023 8.7).
    struct UvmPendingConstruction {
        std::string allocation_scope;
        runtime::SystemVerilogUvmRootHandle requested_root { };
        // The name and parent the constructor chain gets (IEEE 1800.2-2020
        // 5.3.2, 13.1.2).
        std::string name;
        runtime::SystemVerilogClassHandle parent { };
        // The simulation made the UVM base state when it allocated the
        // object (a service a design process called), so the chain's
        // library constructor only completes the construction.
        bool base_made { };
    };
    std::map<runtime::SystemVerilogClassHandle, UvmPendingConstruction>
        uvm_pending_constructions;
    // The object a factory create or the run's test creation allocates
    // without constructing it when its class is among the newline-separated
    // `lowered` classes, whose constructor chains the calling process runs;
    // zero when the class is not one of them.
    [[nodiscard]] runtime::SystemVerilogClassHandle allocate_uvm_lowered(
        const runtime::SystemVerilogUvmTypeHandle wrapper,
        std::string_view lowered,
        runtime::SystemVerilogUvmRootHandle requested_root);
    // The report object of the root, for reports outside any component.
    runtime::SystemVerilogClassHandle uvm_root_report_object { };
    /// The root's report object, allocated on first use without running the
    /// library constructor (reports outside any component go through it).
    [[nodiscard]] runtime::SystemVerilogClassHandle uvm_root_report_handle();
    /// `h` is the object `uvm_root::get()` and `uvm_top` hold: its methods are
    /// the native component service's (IEEE 1800.2-2020 13.2, F.7).
    [[nodiscard]] bool is_uvm_root_handle(
        runtime::SystemVerilogClassHandle handle) const;
    /// A method of the uvm_root object answered from the native hierarchy;
    /// nullopt for a method it does not answer.
    /// The signal of the library's uvm_default_printer variable (searched
    /// once; the inner optional is empty when the design has none).
    std::optional<std::optional<runtime::simir::SignalId>>
        uvm_default_printer_signal;
    /// The run's one object of a UVM library singleton class (`uvm_root`,
    /// `uvm_cmdline_processor`, ...), made on the first request without
    /// running the library constructor. The root and the command line
    /// processor also go into the library's uvm_top and uvm_cmdline_proc
    /// variables, as uvm_root::m_uvm_get_root and
    /// uvm_cmdline_processor::get_inst do in 1800.2-2020.3.1.
    [[nodiscard]] runtime::SystemVerilogClassHandle uvm_singleton(
        const std::string& identity);
    /// The core service the library keeps in its static `inst` (IEEE
    /// 1800.2-2020 F.4.1.3): the simulation's native services stand for the
    /// initialization `uvm_init` makes, so a read of `inst` that finds no
    /// service finds the default one, made without running the library's
    /// initialization (which would make the root, report server and the
    /// rest a second time). A set of `inst` by `uvm_coreservice_t::set`
    /// is kept.
    void seed_uvm_coreservice(std::string_view owner, std::string_view name);
    /// The signals of the library's variables that hold a singleton
    /// (`uvm_top`, `uvm_cmdline_proc`), by variable name; searched once, the
    /// optional is empty when the design has none.
    std::map<std::string, std::optional<runtime::simir::SignalId>,
        std::less<>> uvm_singleton_variable_signals;
    // A method of the design's classes as the native UVM services see it:
    // its recorded role (support::UvmRole), the role of its class, and its
    // virtual slot.
    struct UvmMethodRole {
        support::UvmRole role { };
        support::UvmRole owner { };
        std::optional<std::uint32_t> virtual_slot { };
    };
    std::optional<std::map<std::string, UvmMethodRole, std::less<>>>
        uvm_method_roles;
    std::optional<std::uint32_t> uvm_object_type_slot { };
    // The method `canonical_identity` names, by its canonical identity.
    [[nodiscard]] UvmMethodRole uvm_method_role(
        std::string_view canonical_identity);
    // The virtual slot of the library's uvm_object::get_object_type; an
    // override of it in a derived class shares the slot.
    [[nodiscard]] std::optional<std::uint32_t>
    uvm_object_get_object_type_slot();
    /// The children of a component, or of the root, in name order.
    [[nodiscard]] std::vector<runtime::SystemVerilogClassHandle>
    uvm_sorted_children(runtime::SystemVerilogClassHandle component) const;
    [[nodiscard]] std::vector<runtime::SystemVerilogClassHandle>
    uvm_root_top_components() const;
    /// The object `uvm_root::get()` returns (0 before its first use).
    [[nodiscard]] runtime::SystemVerilogClassHandle uvm_root_object() const;
    /// uvm_root::find_all from `start` (0: the root): the matching
    /// components, children first in name order; the root closes the list
    /// when the pattern matches the empty full name.
    [[nodiscard]] std::vector<runtime::SystemVerilogClassHandle> uvm_find_all(
        std::string_view pattern,
        runtime::SystemVerilogClassHandle start) const;
    /// uvm_root::print_topology: the table of the native hierarchy.
    void print_uvm_topology(runtime::SystemVerilogClassHandle printer);
    [[nodiscard]] std::optional<runtime::PackedLogic4> invoke_uvm_root_method(
        support::UvmRole method,
        std::vector<runtime::PackedLogic4>& actuals,
        std::vector<std::string>& string_actuals,
        std::span<const std::string> actual_names,
        std::span<const runtime::simir::CallActualRole> actual_roles);
    /// The one object of each UVM library singleton class, allocated on the
    /// first `get()` (`uvm_root::get()` and its siblings, `@uvm-singleton:`).
    std::map<std::string, runtime::SystemVerilogClassHandle> uvm_singletons;

    [[nodiscard]] std::optional<runtime::simir::SignalId>
    backdoor_signal(const std::string_view path) const noexcept;


    ~Impl();

    [[nodiscard]] runtime::SystemVerilogVpiStoredValue vpi_value(
        const SignalId signal,
        PackedLogic4 value) const;

    [[nodiscard]] runtime::SystemVerilogVpiStoredValue vpi_driver_value(
        const SignalId signal,
        const SystemVerilogVpiDriverBinding& binding) const;
    void announce_vpi_driver(
        const SignalId signal,
        const SystemVerilogVpiDriverBinding& binding);

    static void require_vpi_value(
        const runtime::SystemVerilogVpiValueError error,
        const std::string_view operation);

    [[nodiscard]] runtime::SystemVerilogVpiValueError apply_vpi_value_state(
        const runtime::SystemVerilogVpiValueStateUpdate& update);
    // A force or release of a word of a net array whose elements a packed
    // bridge signal holds: the word's bits of that signal (IEEE 1800-2023
    // 37.17, 38.34).
    [[nodiscard]] runtime::SystemVerilogVpiValueError force_vpi_bridge_word(
        const runtime::SystemVerilogVpiValueStateUpdate& update,
        runtime::simir::ContainerObjectId container, std::size_t ordinal);

    void publish_vpi_stored_signal(const SignalId signal);


    /// `restoring` builds the engine's tables without running user code, for
    /// a restore to fill in (Interpreter::start_for_restore).
    void start_interpreter(bool restoring = false);

    void publish_vpi_driver(
        const runtime::simir::ProcessId process,
        const SignalId signal);

    // Creates and releases the words of a published dynamic array or queue
    // to match its current size (IEEE 1800-2023 37.17).
    void materialize_vpi_children(fsim_vpi_handle_v1 parent);
    // Create only the word of a deferred memory that `name` selects;
    // false when `parent` is not such a memory.
    [[nodiscard]] bool materialize_vpi_word(
        fsim_vpi_handle_v1 parent, std::string_view name);
    // A word of a fixed memory whose words are created on demand, read or
    // deposited alone (not through a copy of the whole memory).
    [[nodiscard]] runtime::SystemVerilogVpiStoredValue vpi_fixed_word_value(
        runtime::simir::ContainerObjectId container, std::size_t ordinal) const;
    [[nodiscard]] runtime::SystemVerilogVpiValueError deposit_vpi_fixed_word(
        runtime::simir::ContainerObjectId container, std::size_t ordinal,
        const runtime::SystemVerilogVpiStoredValue& value);
    [[nodiscard]] std::optional<runtime::SystemVerilogVpiStoredValue>
    vpi_live_value(fsim_vpi_handle_v1 handle, bool stored) const;
    // A memory's value as a foreign interface reads it: from the v4 kernel
    // when it owns the memory (Interpreter::kernel_container_object_value,
    // no observation barrier, as a signal's read), else the host snapshot.
    [[nodiscard]] runtime::simir::ContainerValue vpi_container_value(
        runtime::simir::ContainerObjectId object) const;
    // $scope, $showscopes and $showvars (IEEE 1800-2023 D.11-D.13), run by
    // the process that called it.
    void run_scope_task(runtime::simir::ProcessId process,
        const runtime::simir::ScopeTaskRequest& request, SimulationTick time,
        std::uint64_t delta);
    // The design objects the scope tasks list: the VPI registry when the
    // run publishes one, else one built on the first scope task.
    struct ScopeCatalog {
        runtime::SystemVerilogVpiObjectRegistry* registry { };
        const std::map<fsim_vpi_handle_v1, SignalId>* signals { };
        const std::map<SignalId, runtime::SystemVerilogScalarKind>*
            scalar_kinds { };
        const std::map<fsim_vpi_handle_v1, runtime::simir::StringObjectId>*
            strings { };
    };
    [[nodiscard]] ScopeCatalog scope_catalog();
    [[nodiscard]] std::string current_interactive_scope() const;
    [[nodiscard]] bool vpi_signal_watched(SignalId signal) const noexcept;
    [[nodiscard]] bool vpi_any_signal_watched() const noexcept
    {
        return vpi_watch_all_values || vpi_some_signal_watched;
    }
    /// Start announcing the value changes of `object` (a value change
    /// callback was registered on it); an object without a signal, word or
    /// driver binding watches every value.
    void watch_vpi_object(std::optional<fsim_vpi_handle_v1> object);
    // A watched string variable's value change is found by comparing its
    // string object's text at each safe point (IEEE 1800-2023 38.36.1).
    [[nodiscard]] std::optional<std::string> vpi_string_text(
        fsim_vpi_handle_v1 handle,
        std::map<runtime::simir::ContainerObjectId,
            runtime::simir::ContainerValue>& snapshots) const;
    void watch_vpi_string(fsim_vpi_handle_v1 handle);
    void publish_vpi_strings();
    void sync_vpi_live_memory(runtime::simir::ContainerObjectId object,
        const runtime::simir::ContainerValue& value);
    // The kernel container object of a static unpacked-array class property
    // (identity `owner::name`, holding specialization).
    [[nodiscard]] std::optional<runtime::simir::ContainerObjectId>
    class_static_container_object(
        std::string_view identity, std::string_view specialization) const;
    void publish_vpi_container(
        const runtime::simir::ContainerObjectId object);

    void publish_vpi_event(const SignalId event);

    void publish_vpi_signal(
        const SignalId signal,
        const PackedLogic4& value);

    void refresh_observation_hooks();

    void rebuild_signal_observer_snapshot();

    void compact_signal_observer_snapshot() noexcept;

    void remove_signal_observer(std::uint64_t token) noexcept;

    void rebuild_scalar_signal_observer_snapshot();

    void compact_scalar_signal_observer_snapshot() noexcept;

    // design_process, when the caller has it, finds the assertion object
    // without comparing the process's hierarchical name.
    void publish_vpi_assertion(const ConcurrentAssertionEvent& event,
        std::optional<runtime::simir::ProcessId> design_process
        = std::nullopt);

    void publish_assertion_attempt_start(
        runtime::simir::ProcessId design_process, std::int64_t start);
    // The attempt of the design process's assertion (its directive kind and
    // name) that started at `start` ended in the disabled state at `time`
    // (IEEE 1800-2023 16.12, 39.4.2).
    void publish_assertion_disabled(runtime::simir::ProcessId design_process,
        ConcurrentAssertionCoverageKind kind, std::string_view name,
        std::int64_t start, SimulationTick time, std::uint64_t delta);
    void publish_assertion_step(runtime::simir::ProcessId design_process,
        const runtime::sva::StepRecord& step);
    void publish_assertion_instance(runtime::simir::ProcessId design_process,
        const runtime::sva::InstanceReport& report);

    void start_vpi(bool restoring = false);

    void end_vpi();

    void start_systemc();

    void end_systemc(
        const std::optional<runtime::SimulationTick> current_time = std::nullopt);

    /// Why the run cannot reset (empty when it can): Simulation::reset_refusal.
    [[nodiscard]] std::string reset_refusal() const;

    /// The design has a SystemC part (a native hierarchy registry).
    [[nodiscard]] bool has_systemc() const noexcept
    {
        return built.systemc_hierarchy != nullptr
            || !built.systemc_hierarchies.empty();
    }

    template <typename Callback>
    void for_each_systemc_registry(Callback&& callback)
    {
        if (built.systemc_hierarchies.empty()) {
            if (built.systemc_hierarchy) {
                callback(*built.systemc_hierarchy, built.systemc_roots);
            }
            return;
        }
        for (const auto& registry : built.systemc_hierarchies) {
            std::vector<std::uint64_t> roots;
            std::ranges::copy_if(
                built.systemc_roots,
                std::back_inserter(roots),
                [&](const auto handle) {
                    return registry->owns_handle(handle);
                });
            callback(*registry, roots);
        }
    }

    BuiltProject built;

    // Lookup maps over the finished tables of `built` (gate BD2 E1): `built`
    // does not change once the simulation owns it, so the maps are made on
    // first use. Every list is in table order, the order the replaced scans
    // visited, so first-match / unique-match / visit-all keep their meaning.
    struct RunLookupMaps {
        // Simulation::find_signal: by path id, the first signal-bearing
        // design object with a hierarchical name and a runtime signal index.
        std::unordered_map<std::uint32_t, const semantic::design::Object*>
            signal_objects_by_path;
        // Simulation::signal_path: by runtime index, the first
        // signal-bearing design object with a valid path.
        std::unordered_map<std::uint64_t, const semantic::design::Object*>
            signal_objects_by_runtime_index;
        // Design processes by runtime_index.
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::design::ProcessOccurrence*>>
            processes_by_runtime_index;
        // Instance occurrences by id and by hierarchical path text.
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::design::InstanceOccurrence*>>
            instances_by_id;
        std::unordered_map<std::string_view,
            std::vector<const semantic::design::InstanceOccurrence*>>
            instances_by_path;
        // SystemVerilog HIR units by id.
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::sv::Unit*>> units_by_id;
        // (scope, declaration) pairs of the declarations package units list.
        std::unordered_set<std::uint64_t> package_declarations;
        // The first class of each canonical identity.
        std::unordered_map<std::string_view,
            const semantic::sv::ClassDeclaration*> classes_by_identity;
        // `unit.declaration` of the first library-package declaration with
        // each UVM role.
        std::map<support::UvmRole, std::string> uvm_package_variable_paths;
        // The first SystemVerilog HIR unit of each (library, name).
        std::map<std::pair<std::string_view, std::string_view>,
            const semantic::sv::Unit*> units_by_library_name;
        // The first covergroup declaration of each canonical identity (unit
        // declarations, then class declarations).
        std::unordered_map<std::string_view,
            const semantic::sv::CovergroupDeclaration*> covergroup_declarations;
        // The UVM helpers' view of the class specializations.
        UvmSpecializationIndex uvm;
        VpiUnitIdentityIndex vpi_units;
        // The first class constraint of each canonical identity.
        std::unordered_map<std::string_view,
            const semantic::sv::ClassConstraint*> constraints_by_identity;
        // The HIR types of each name.
        std::unordered_map<std::string_view,
            std::vector<const semantic::sv::TypeDefinition*>> types_by_name;
        // Class specializations: the first of each specialization identity,
        // all of each declaration identity, the first default one of each
        // declaration identity, and the first with each UVM role.
        std::unordered_map<std::string_view,
            const semantic::sv::ClassSpecialization*> specialization_by_identity;
        std::unordered_map<std::string_view,
            std::vector<const semantic::sv::ClassSpecialization*>>
            specializations_by_declaration;
        std::unordered_map<std::string_view,
            const semantic::sv::ClassSpecialization*>
            default_specialization_by_declaration;
        std::map<support::UvmRole, const semantic::sv::ClassSpecialization*>
            specialization_by_role;
        // The value of the library's UVM_IMPLEMENTATION (IEEE 1800.2-2020
        // F.2.3); none when the design has no uvm_port_base.
        std::optional<std::uint64_t> uvm_port_implementation;
        // The tables the verify layer compares (every map the run reads; the
        // UVM and VPI helper views are made by their own builders).
        [[nodiscard]] friend bool operator==(
            const RunLookupMaps& left, const RunLookupMaps& right)
        {
            return left.signal_objects_by_path == right.signal_objects_by_path
                && left.signal_objects_by_runtime_index
                    == right.signal_objects_by_runtime_index
                && left.processes_by_runtime_index
                    == right.processes_by_runtime_index
                && left.instances_by_id == right.instances_by_id
                && left.instances_by_path == right.instances_by_path
                && left.units_by_id == right.units_by_id
                && left.package_declarations == right.package_declarations
                && left.classes_by_identity == right.classes_by_identity
                && left.uvm_package_variable_paths
                    == right.uvm_package_variable_paths
                && left.units_by_library_name == right.units_by_library_name
                && left.covergroup_declarations == right.covergroup_declarations
                && left.constraints_by_identity == right.constraints_by_identity
                && left.types_by_name == right.types_by_name
                && left.specialization_by_identity
                    == right.specialization_by_identity
                && left.specializations_by_declaration
                    == right.specializations_by_declaration
                && left.default_specialization_by_declaration
                    == right.default_specialization_by_declaration
                && left.specialization_by_role == right.specialization_by_role
                && left.uvm_port_implementation
                    == right.uvm_port_implementation;
        }
    };
    [[nodiscard]] const RunLookupMaps& run_lookup() const;
    // The tables of run_lookup(), built from the finished tables of `built`.
    [[nodiscard]] std::shared_ptr<RunLookupMaps> build_run_lookup() const;
    // The runtime coverage state's covergroup instances and option records by
    // runtime identity (first of each), as positions. Current while the
    // vectors keep their storage and size; reset by the writers that replace
    // or merge into built.systemverilog_coverage (core merge, run-state
    // restore).
    struct CoverageRuntimeMaps {
        const void* instances_data { };
        std::size_t instances_size { };
        const void* options_data { };
        std::size_t options_size { };
        std::unordered_map<std::string_view, std::size_t> instances;
        std::unordered_map<std::string_view, std::size_t> options;
        [[nodiscard]] friend bool operator==(const CoverageRuntimeMaps& left,
            const CoverageRuntimeMaps& right)
        {
            return left.instances == right.instances
                && left.options == right.options;
        }
    };
    mutable std::optional<CoverageRuntimeMaps> coverage_maps;
    [[nodiscard]] semantic::sv::CovergroupInstance* coverage_instance(
        std::string_view runtime_identity);
    [[nodiscard]] frontend::SystemVerilogCovergroupInstanceOptions*
    coverage_options(std::string_view runtime_identity);
    // The HIR covergroup declaration with this identity, or null. Instances
    // are the coverage state's (coverage_instance).
    [[nodiscard]] const semantic::sv::CovergroupDeclaration*
    hir_covergroup_declaration(std::string_view identity) const;
    mutable std::shared_ptr<const RunLookupMaps> run_lookup_maps;

    // The classes of loop-generate iterations a loaded design names: rebuilt
    // from their identities on first use (IEEE 1800-2017 27.4).
    mutable std::deque<semantic::sv::ClassSpecialization>
        generated_class_specializations;
    mutable std::unique_ptr<semantic::sv::ClassSpecializationIndex>
        generated_class_index;
    // How many of the index's specializations generated_class_specializations
    // has taken in; the ones after it were made at run time.
    mutable std::size_t generated_class_index_published { };
    // class_type_specialization answers by class type and running
    // specialization. A type is found by its address and compared, as a
    // caller may pass a type of its own that another one replaces there.
    struct ClassTypeAnswer {
        semantic::sv::TypeReference type;
        std::optional<std::string> specialization;
    };
    mutable std::map<std::pair<const semantic::sv::TypeReference*, std::string>,
        ClassTypeAnswer>
        class_type_specializations;
    // The class types and running specializations the run made new
    // specializations from, in order: a restored run makes them again before
    // it reads its objects and static properties back (IEEE 1800-2023 D.9).
    mutable std::deque<std::pair<semantic::sv::TypeReference, std::string>>
        class_specialization_recipes;
    [[nodiscard]] const semantic::sv::ClassSpecialization*
    generated_class_specialization(std::string_view identity) const;
    // The specialization index the run makes classes with: built from the
    // design on first use, then shared by every run-time specialization.
    [[nodiscard]] semantic::sv::ClassSpecializationIndex&
    runtime_class_index() const;
    // The parameters of the module, interface or program instance whose
    // class `specialization` is, by constraint binding identity
    // (`unit::name`) as decimal values; empty for any other class.
    [[nodiscard]] const std::map<std::string, std::string, std::less<>>&
    class_instance_parameters(
        const semantic::sv::ClassSpecialization& specialization) const;
    mutable std::map<std::string,
        std::map<std::string, std::string, std::less<>>, std::less<>>
        class_instance_parameter_cache;

    bool vpi_runtime_updates_enabled { true };

    // The interactive scope's hierarchical name, empty until the first
    // change (it is then the first top-level module). Kept by a lifecycle
    // hook, so vpi_control, the debugger and $scope all move it.
    std::string interactive_scope;
    // The VPI design built for the scope tasks of a run that publishes none.
    std::optional<SystemVerilogVpiPublishedDesign> scope_design;

    runtime::SystemVerilogClassHeap class_heap;
    // The types class constraints give the properties they name, by
    // canonical property identity; built at the first class randomize.
    std::optional<std::map<std::string, semantic::sv::TypeReference,
        std::less<>>>
        class_constraint_property_types;
    // A unit-scope variable a class constraint reads as a state variable
    // (IEEE 1800-2017 18.5): the solver sees its value at the randomize
    // call as a fixed variable, so the value is read per solve.
    struct ConstraintStateVariable {
        std::string identity;
        semantic::DeclarationId declaration;
        semantic::sv::ConstraintBinding binding;
    };
    // The state variables of a class's composed constraints, by class
    // declaration identity; built at the first solve of the class.
    std::map<std::string, std::vector<ConstraintStateVariable>, std::less<>>
        class_constraint_state_variables;
    [[nodiscard]] const std::vector<ConstraintStateVariable>&
    constraint_state_variables(
        const semantic::sv::ClassSpecialization& specialization);
    void add_constraint_state_variables(
        runtime::SystemVerilogConstraintSolver& solver,
        runtime::SystemVerilogClassRandomizeVariables& variables,
        const semantic::sv::ClassSpecialization& specialization);
    // A static constraint's mode is shared by every object of its class
    // (IEEE 1800-2017 18.9), by canonical constraint identity.
    std::map<std::string, bool, std::less<>> static_constraint_modes;
    std::optional<std::set<std::string, std::less<>>>
        static_constraint_identities;
    [[nodiscard]] bool static_constraint(std::string_view identity);
    // Exact enclosing module/interface parameter values and owner process
    // captured by class objects. Declaration identity distinguishes same-name
    // parameters; the process recovers the exact unit and instance path.
    // UVM teardown removes entries when it releases the corresponding handle.
    using ClassOwnerParameterValues = std::map<
        semantic::DeclarationId,
        std::optional<runtime::PackedLogic4>>;
    struct ClassOwnerParameterContext {
        ClassOwnerParameterValues parameters;
        std::optional<runtime::simir::ProcessId> owner_design_process;
    };
    std::map<runtime::SystemVerilogClassHandle, ClassOwnerParameterContext>
        class_owner_parameter_values;

    runtime::SystemVerilogChandleRegistry chandle_registry;

    runtime::SystemVerilogClassStaticStore class_static_store;

    runtime::SystemVerilogClassMethodRuntime class_methods;

    runtime::SystemVerilogUvmObjectService uvm_objects;

    runtime::SystemVerilogUvmComponentService uvm_components;

    runtime::SystemVerilogUvmActivityService uvm_activity;

    runtime::SystemVerilogUvmPhaseService uvm_phases;

    runtime::SystemVerilogUvmObjectionService uvm_objections;

    runtime::SystemVerilogUvmTlm1Service uvm_tlm1;

    runtime::SystemVerilogUvmTlm2Service uvm_tlm2;

    runtime::SystemVerilogUvmSequenceService uvm_sequences;

    runtime::SystemVerilogUvmCallbackService uvm_callbacks;

    runtime::SystemVerilogUvmTransactionRecorderService uvm_transactions;

    runtime::SystemVerilogUvmRegisterModelService uvm_register_model;

    runtime::SystemVerilogUvmForeignService uvm_foreign;

    runtime::SystemVerilogUvmRegistryService uvm_registry;

    runtime::SystemVerilogUvmFactoryService uvm_factory;

    runtime::SystemVerilogUvmResourcePoolService uvm_resources;

    runtime::SystemVerilogUvmSynchronizationService uvm_synchronization;

    runtime::SystemVerilogUvmConfigDbService uvm_config_db;

    runtime::SystemVerilogUvmCommandLineService uvm_command_line;

    runtime::SystemVerilogUvmTestRunnerService uvm_test_runner;

    runtime::SystemVerilogUvmReportService uvm_reports;

    std::vector<runtime::ScheduledTaskHandle> uvm_report_setting_tasks;

    std::map<std::string, runtime::SystemVerilogUvmRootHandle, std::less<>>
        uvm_roots_by_scope;

    application_detail::SystemVerilogClassExecution class_execution;

    /// Parser-independent executable class-body path. The adjacent
    /// class_execution object is the explicitly bounded frontend adapter for
    /// heap layout, UVM services, constraints, and unsupported residuals.
    application_detail::SystemVerilogClassHirExecution class_hir_execution;

    /// The elaborated design's process count, taken before the interpreter
    /// takes its processes (a run-time split plans over them).
    std::size_t design_process_count {};
    /// A process runs $save, $incsave, $restart or $reset (ElaboratedDesign::
    /// uses_simulation_control, read before the interpreter takes the
    /// processes).
    bool simulation_control_tasks {};
    /// The container object that holds each class's static array, queue or
    /// associative array of values, by its storage identity (read before the
    /// interpreter takes the design; IEEE 1800-2023 8.9, 8.25.1).
    std::map<std::string, runtime::simir::ContainerObjectId, std::less<>>
        class_static_containers;
    /// The static kernel's code generator, which counts its use of the code
    /// built ahead of time (native_cache_statistics); null without one.
    /// Set by create_simulation_interpreter, so declared before interpreter.
    std::shared_ptr<runtime::simir::StaticKernelCodegen> static_kernel_codegen;
    // Filled while `interpreter` is created (declared before it).
    std::vector<diagnostic::Diagnostic> setup_diagnostics;
    std::unique_ptr<runtime::simir::Interpreter> interpreter;

    std::unique_ptr<runtime::SystemVerilogVpiObjectRegistry> vpi_registry;

    std::unique_ptr<runtime::SystemVerilogVpiTimeService> vpi_time;
    std::unique_ptr<runtime::SystemVerilogVpiDataReadService> vpi_data_read;

    std::unique_ptr<runtime::SystemVerilogVpiCallbackManager> vpi_callbacks;

    std::unique_ptr<runtime::SystemVerilogVpiValueControl> vpi_values;

    std::unique_ptr<runtime::SystemVerilogVpiControlService> vpi_control;

    std::unique_ptr<runtime::SystemVerilogVpiAssertionApi> vpi_assertions;

    std::unique_ptr<runtime::SystemVerilogVpiCoverageService> vpi_coverage;

    std::unique_ptr<runtime::SystemVerilogVpiSystemRegistry> vpi_systems;

    std::map<SignalId, std::vector<fsim_vpi_handle_v1>> vpi_signal_handles;

    std::vector<runtime::SystemVerilogVpiPort> vpi_ports;

    std::map<fsim_vpi_handle_v1, SignalId> vpi_handle_signals;

    std::map<fsim_vpi_handle_v1,
        std::vector<runtime::CodeCoverageCounterId>>
        vpi_statement_counters;

    // The concurrent assertion objects published as coverage targets.
    std::set<fsim_vpi_handle_v1> vpi_assertion_coverage_targets;

    std::map<SignalId, std::vector<SystemVerilogVpiDriverBinding>>
        vpi_driver_bindings;

    std::map<SignalId, std::vector<fsim_vpi_handle_v1>> vpi_event_handles;
    // The event a published named-event handle triggers (IEEE 1800-2023
    // 38.35).
    std::map<fsim_vpi_handle_v1, SignalId> vpi_event_signals;

    std::map<fsim_vpi_handle_v1, std::set<runtime::simir::ProcessId>>
        vpi_assertion_processes;
    // The design process occurrence each concurrent assertion object was
    // published for.
    std::map<fsim_vpi_handle_v1, std::uint32_t> vpi_assertion_occurrences;

    std::map<SignalId, runtime::SystemVerilogScalarKind> vpi_scalar_kinds;

    std::map<SignalId, runtime::SystemVerilogVpiValueCategory> vpi_categories;

    std::map<runtime::simir::ContainerObjectId,
        std::vector<std::pair<fsim_vpi_handle_v1, std::size_t>>>
        vpi_container_words;
    // The fixed memories whose words are created on demand, by memory
    // handle: the container, its type (for word names) and word count.
    struct VpiOnDemandMemory {
        runtime::simir::ContainerObjectId container { };
        runtime::simir::ContainerType type;
        std::size_t count { };
    };
    std::unordered_map<fsim_vpi_handle_v1, VpiOnDemandMemory>
        vpi_on_demand_memories;
    // The fixed memories whose words are created on demand, with their
    // word counts.
    std::unordered_map<runtime::simir::ContainerObjectId, std::size_t>
        vpi_fixed_word_counts;

    std::set<fsim_vpi_handle_v1> vpi_read_only_container_words;

    std::map<runtime::simir::ContainerObjectId, SystemVerilogVpiLiveMemory>
        vpi_live_memories;
    // A watcher of dynamic array and queue sizes (cbSizeChange), and of the
    // end of the simulation for the live class objects (cbReclaimObj); both
    // empty unless a foreign library registered such a callback.
    std::function<void(fsim_vpi_handle_v1, std::size_t, std::size_t)>
        vpi_size_change_hook;
    std::function<void()> class_reclaim_hook;
    // cbCreateObj under the execution probes: the objects of lowered
    // constructors that have not completed (innermost last), and the
    // listener told of each completed object (IEEE 1800-2023 38.36.1).
    std::function<void(runtime::SystemVerilogClassHandle)> class_created_hook;
    std::vector<runtime::SystemVerilogClassHandle> constructed_classes;

    std::unordered_map<fsim_vpi_handle_v1, SystemVerilogVpiDeferredChildren>
        vpi_deferred_children;

    std::unordered_map<fsim_vpi_handle_v1,
        std::pair<runtime::simir::ProcessId, SignalId>>
        vpi_driver_handles;
    // The value each watched driver object last announced, from its watch
    // on: a driver's callback hears of its own changes alone, whichever
    // hook reports them (IEEE 1364-2005 Table 88, IEEE 1800-2023 38.36.1).
    std::unordered_map<fsim_vpi_handle_v1,
        runtime::SystemVerilogVpiStoredValue>
        vpi_driver_announced;

    // The signals and memories whose value changes reach VPI observers; a
    // watched memory keeps its last announced value to find changed words.
    std::vector<std::uint8_t> vpi_watched_signals;
    std::map<runtime::simir::ContainerObjectId,
        std::optional<runtime::simir::ContainerValue>>
        vpi_watched_containers;
    bool vpi_watch_all_values { };
    bool vpi_some_signal_watched { };
    std::map<SignalId, std::vector<fsim_vpi_handle_v1>> vpi_watched_handles;
    [[nodiscard]] bool vpi_handle_watched(
        SignalId signal, fsim_vpi_handle_v1 handle) const;

    std::map<fsim_vpi_handle_v1,
        std::pair<runtime::simir::ContainerObjectId, std::size_t>>
        vpi_word_handles;

    // The string variables and string ports VPI reads and writes through the
    // interpreter's string objects (IEEE 1800-2023 37.17, 38.15).
    std::map<fsim_vpi_handle_v1, runtime::simir::StringObjectId>
        vpi_string_handles;
    // The object published for a HIR declaration in an instance (its path).
    std::map<std::pair<std::string, std::uint32_t>, fsim_vpi_handle_v1>
        vpi_declaration_objects;
    // The watched string variables with the text last announced, and the
    // safe-point observer that compares them (0 until one is watched).
    std::map<fsim_vpi_handle_v1, std::string> vpi_watched_strings;
    std::uint64_t vpi_string_watch_observer { };

    std::map<runtime::simir::ContainerObjectId,
        runtime::SystemVerilogScalarKind>
        vpi_container_scalar_kinds;

    std::map<runtime::simir::ContainerObjectId,
        runtime::SystemVerilogVpiValueCategory>
        vpi_container_categories;

    std::optional<std::uint64_t> vpi_value_state_observer;

    std::set<SignalId> vpi_forced_signals;
    // The words of net arrays held by a packed bridge signal that a VPI
    // force holds (IEEE 1800-2023 37.17, 38.34).
    std::set<fsim_vpi_handle_v1> vpi_forced_words;

    std::recursive_mutex vpi_bridge_mutex;

    bool vpi_started { };
    /// Orders the signal updates foreign interfaces schedule for the next
    /// update phase (VHPI vhpiDepositPropagate, vhpiForcePropagate).
    std::uint64_t foreign_update_serial { };

    bool vpi_ended { };

    /// The foreign interfaces' save, restart and reset hooks, and the
    /// resets requested but not yet performed (IEEE 1800-2023 D.8).
    std::vector<Simulation::LifecycleHook> lifecycle_hooks;
    std::vector<Simulation::ResetRequest> reset_requests;
    /// What the first foreign-created structure of the run is (a driver, a
    /// driver owner or a process a library made): a reset rebuilds the design
    /// from the artifact and cannot recreate it, so it is refused while this
    /// is set (FSIM-SAVE-0018). Saved in app.control.
    std::string foreign_structure;
    std::uint32_t reset_count { };
    std::int32_t reset_value { };
    /// Run the oldest requested reset: start-of-reset before time changes,
    /// the engine's return to time zero, end-of-reset before the first
    /// statements run. False when the request enters interactive mode
    /// afterwards.
    [[nodiscard]] bool perform_reset();
    /// The application's share of a reset (class objects and static members,
    /// delayed VPI writes), after the engine's.
    void reset_application_state(bool class_state_rebuilt);
    /// A root, a phase object or a run_test is live (the UVM hierarchy and
    /// phase machinery have started).
    [[nodiscard]] bool uvm_state_live() const;
    /// The UVM services hold state that a run-state file carries (#188):
    /// section "app.uvm".
    [[nodiscard]] bool uvm_state_present() const;
    /// Why the UVM state cannot be written or reset (empty when it can): a
    /// callback of the embedding program lives in a service the section does
    /// not carry (config_db waiters, resource callbacks, report hooks and
    /// catchers, an objection or an observer in progress).
    [[nodiscard]] std::string uvm_unsaved_state() const;
    /// The services the section does not carry that hold state created
    /// through the embedding API (their names).
    [[nodiscard]] std::vector<std::string> uvm_unused_services() const;
    /// Returns every UVM service and the maps above to the state before the
    /// first object (IEEE 1800-2023 D.8).
    void reset_uvm_state();
    /// Applies the command line's factory overrides, configuration and report
    /// settings again, as the start of a run did.
    void reapply_uvm_command_line();
    /// The one description of the UVM section, for both directions.
    void uvm_run_state_io(runtime::RunStateArchive& archive);

    // ---- Run-state files (application_simulation_impl_save.cpp) ----
    /// The application's sections of a run-state image; the engine's are
    /// written by Interpreter::record_run_state.
    runtime::RunStateSectionRegistry section_registry;
    /// True while read_state_file() sets the run up for a restore: the
    /// foreign interfaces hear no start-of-simulation phase then (IEEE
    /// 1800-2023 D.9, IEEE 1076-2019 20.8; owner decision 2026-11-07).
    bool restoring_state { };
    /// "foreign.vpi" / "foreign.vhpi" (set_foreign_run_state_sections): saved
    /// after the end-of-save callbacks, restored before start-of-restart.
    runtime::RunStateSectionRegistry foreign_section_registry;
    /// The command line and libraries a restart must repeat.
    std::string state_file_identity;
    struct SaveRequest {
        std::filesystem::path file;
        bool incremental { };
    };
    /// Saves waiting for the end of the time slot, oldest first.
    std::deque<SaveRequest> save_requests;
    /// A $restart waiting for the safe point after the call.
    std::optional<std::filesystem::path> restart_request;
    /// The last full save of this run: the base of a following $incsave.
    std::optional<runtime::RunStateImage> last_full_save;
    std::filesystem::path last_full_save_file;
    /// A save that failed at the quiet point, reported when run() returns.
    std::optional<std::string> save_failure;
    /// $save, $incsave, $restart and $reset (D.8, D.9).
    void run_simulation_control(
        const runtime::simir::SimulationControlRequest& request,
        const std::array<std::optional<std::int64_t>, 4>& arguments);
    void register_save_sections();
    [[nodiscard]] std::string state_identity() const;
    [[nodiscard]] Simulation::StateFileResult write_state_file(
        const std::filesystem::path& file, bool incremental);
    [[nodiscard]] Simulation::StateFileResult read_state_file(
        const std::filesystem::path& file);
    /// Queue a save for the end of the current time slot (the scheduler's
    /// slot-end quiet point).
    void queue_save(SaveRequest request);
    static void save_quiet_point(void* context, runtime::Scheduler& scheduler);
    /// Run the queued $restart at a safe point of run(); false when it
    /// failed (the error is in save_failure).
    [[nodiscard]] bool perform_restart();

    mutable std::unique_ptr<runtime::VhdlVhpiObjectRegistry>
        vhdl_vhpi_registry;

    std::unique_ptr<VhdlPslExecution> vhdl_psl;

    SignalChangeHook signal_change_hook;

    std::map<std::uint64_t,
        std::shared_ptr<ObserverEntry<SignalChangeHook>>> signal_observers;

    std::shared_ptr<ObserverSnapshot<SignalChangeHook>>
        signal_observer_snapshot {
            std::make_shared<ObserverSnapshot<SignalChangeHook>>()
        };

    ObserverDispatchGeneration signal_observer_generation;

    bool signal_observer_snapshot_dirty { };

    std::size_t signal_observer_hook_depth { };

    bool signal_observation_bridge_installed { };

    std::uint64_t next_signal_observer { 1 };

    ScalarSignalChangeHook scalar_signal_change_hook;

    std::map<std::uint64_t,
        std::shared_ptr<ObserverEntry<ScalarSignalChangeHook>>>
        scalar_signal_observers;

    std::shared_ptr<ObserverSnapshot<ScalarSignalChangeHook>>
        scalar_signal_observer_snapshot {
            std::make_shared<ObserverSnapshot<ScalarSignalChangeHook>>()
        };

    ObserverDispatchGeneration scalar_signal_observer_generation;

    bool scalar_signal_observer_snapshot_dirty { };

    std::size_t scalar_signal_observer_hook_depth { };

    bool scalar_signal_observation_bridge_installed { };

    bool observation_hooks_refresh_pending { };

    bool native_signal_observation_hooks_installed { };

    bool vpi_observation_hooks_installed { };
    bool vpi_container_hook_installed { };

    std::uint64_t next_scalar_signal_observer { 1 };

    SafePointHook safe_point_hook;

    std::map<std::uint64_t, SafePointHook> safe_point_observers;
    std::map<std::uint64_t, std::function<void()>> initialization_observers;
    std::uint64_t next_initialization_observer { 1 };

    /// Splits of load ports asked for by a foreign module input port delay
    /// put (Simulation::request_net_delay_split), the safe-point observer
    /// that makes them (0 when none is waiting), why requests were refused,
    /// and the ports refused, which later puts do not ask for again.
    std::vector<elaboration::SdfNetDelayInfo> net_delay_split_requests;
    std::uint64_t net_delay_split_observer { 0U };
    /// Bumped by each live SDF reannotation that replaces the net delay
    /// records (Simulation::sdf_net_delay_epoch).
    std::uint64_t sdf_net_delay_epoch { 0U };
    std::vector<std::string> net_delay_split_refusals;
    /// The interpreter ids of the copy drivers a run-time split added, by
    /// their ids in `built.design` (the run's fork children and foreign
    /// drivers come between).
    std::unordered_map<runtime::simir::ProcessId, runtime::simir::ProcessId>
        grafted_process_ids;
    [[nodiscard]] runtime::simir::ProcessId running_process(
        runtime::simir::ProcessId design_process) const
    {
        const auto found = grafted_process_ids.find(design_process);
        return found == grafted_process_ids.end() ? design_process
                                                  : found->second;
    }
    /// Gate drivers asked to take a delay slot (Simulation::
    /// put_gate_driver_delays) with the delays of the latest put, the
    /// safe-point observer that splits them, the ones split, and why a split
    /// was refused.
    std::map<runtime::simir::ProcessId, runtime::simir::TransitionDelays>
        gate_delay_requests;
    std::uint64_t gate_delay_observer { 0U };
    std::set<runtime::simir::ProcessId> gate_delay_split;
    std::set<runtime::simir::ProcessId> gate_delay_refused;
    std::vector<std::string> gate_delay_split_refusals;
    /// The deferred splits (gate, switch control, load port) that failed at
    /// their safe point after the put had returned success, as FSIM-VPI-SPLIT-001
    /// messages, and how many vpi_chk_error has handed out.
    std::vector<std::string> deferred_split_errors;
    std::size_t deferred_split_errors_taken { };
    void report_deferred_split_failure(
        const std::string& what, const std::string& reason);
    void commit_gate_delay_splits();
    /// The run-time splits that vpi_put_delays made, in order: the plan
    /// journal of the application (the engine journals the programs for a
    /// reset; a restart rebuilds them from these requests, since a fresh
    /// process has not made the puts). A gate split keeps its driver and
    /// delays, a switch-control split its switch name, table and the ids the
    /// run gave the copy drivers. Saved in "app.late_splits" and replayed by
    /// replay_late_splits before the engine restores its state.
    struct LateSplit {
        // 0 gate delay slot, 1 tranif control copy, 2 port net-delay copy
        // (an SDF or vpi_put_delays split of a load port)
        std::uint8_t kind { };
        runtime::simir::ProcessId driver { };
        std::string name;
        runtime::simir::TransitionDelays delays { };
        runtime::simir::NetDelayTable table { };
        std::vector<runtime::simir::ProcessId> run_ids;
        elaboration::SdfNetDelayInfo net_delay;
    };
    std::vector<LateSplit> late_splits;
    /// The splits of a restart's file, applied to the restoring run; false,
    /// with `reason`, when one cannot be rebuilt as it was.
    [[nodiscard]] bool replay_late_splits(
        const std::vector<LateSplit>& splits, std::string& reason);
    /// The gate split of one driver now (commit_gate_delay_splits'
    /// per-driver work); false, with `reason`, when the engine refuses.
    [[nodiscard]] bool split_gate_now(runtime::simir::ProcessId driver,
        runtime::simir::TransitionDelays delays, std::string& reason);
    /// The control copy of one switch now (commit_tranif_control_splits'
    /// per-switch work); `expected_ids` are the ids a replay requires.
    [[nodiscard]] bool split_net_delay_now(elaboration::SdfNetDelayInfo record,
        std::string& reason,
        const std::vector<runtime::simir::ProcessId>* expected_ids);
    [[nodiscard]] bool split_tranif_now(const std::string& name,
        const runtime::simir::NetDelayTable& table, std::string& reason,
        const std::vector<runtime::simir::ProcessId>* expected_ids);
    /// Switches declared without a delay whose control a put asked to delay
    /// (Simulation::put_tranif_control_delays), the observer that grafts the
    /// control's delayed copy, and the copy drivers made (by switch name).
    std::map<std::string, runtime::simir::NetDelayTable> tranif_requests;
    std::uint64_t tranif_observer { 0U };
    std::map<std::string, runtime::simir::ProcessId> tranif_controls;
    void commit_tranif_control_splits();
    /// The driver's program with its delay-free output writes replaced by
    /// delayed ones (WriteNetDelay) for `delays`; nullopt, with `reason`,
    /// when it writes its output in no way the split rewrites.
    [[nodiscard]] std::optional<runtime::simir::Process> gate_delay_program(
        runtime::simir::ProcessId driver, runtime::simir::TransitionDelays delays,
        std::string& reason);
    std::string gate_delay_error;
    std::set<std::string> net_delay_split_refused;
    /// `failures`, when given, receives each split that failed (what and
    /// why) besides the run's deferred split errors.
    void commit_net_delay_splits(std::vector<std::string>* failures = nullptr);
    /// Declares the group-mode SDF load copies of the design to the
    /// interpreter (Interpreter::add_foreign_net_delay_load), from the copy
    /// drivers the split built: a foreign write of the net reaches such a
    /// copy after the smallest delay of its groups.
    /// Declares the delayed-load groups of the SDF net delays on `target`
    /// (the running interpreter, or the twin a reset builds).
    void register_foreign_net_delays(runtime::simir::Interpreter& target);
    /// Gives the drivers of each SDF net delay record that retimes the copy
    /// of an earlier split (SdfNetDelayInfo::retimed) the record's table for
    /// its bits, in the order of the records (IEEE 1364-2005 16.3).
    void install_retimed_net_delays();
    /// The fresh interpreter a reset takes the time-zero state from (IEEE
    /// 1800-2023 D.8): `fresh` is the design reloaded from its artifact,
    /// planned and configured as the running one was before start.
    [[nodiscard]] std::unique_ptr<runtime::simir::Interpreter> make_reset_twin(
        BuiltProject fresh, std::uint64_t max_deltas, SimulationEngine engine);

    std::uint64_t next_safe_point_observer { 1 };

    std::map<std::uint64_t, ForceStatementHook> force_statement_observers;

    ExecutionPointHook execution_point_primary;

    std::map<std::uint64_t, ExecutionPointHook> execution_point_observers;

    bool foreign_probes { };
    bool vhpi_end_of_step_timers { };

    std::map<std::uint64_t, SignalTransactionHook>
        signal_transaction_observers;

    std::map<std::uint64_t, DriverTransactionHook>
        driver_transaction_observers;

    std::uint64_t next_activity_observer { 1 };

    OutputHook output_hook;

    runtime::simir::Interpreter::OutputHook interpreter_output_hook;

    bool trusted_builtin_stdout_output { };

    ReportHook report_hook;
    // The installed report_hook only formats text and never observes state.
    bool trusted_text_report_hook { };

    application_detail::HdlVcdState hdl_vcd;

    std::vector<ConcurrentAssertionCoverage>
        concurrent_assertion_coverage;

    frontend::SystemVerilogCoverageExecutionState coverage_execution_state;

    frontend::SystemVerilogCoverageExecutionMode coverage_execution_mode {
        frontend::SystemVerilogCoverageExecutionMode::Interpreter
    };

    std::unordered_set<std::string> stopped_covergroups;

    std::vector<frontend::Diagnostic> coverage_diagnostics;

    std::optional<std::filesystem::path> coverage_database_path;

    std::optional<artifact::CoverageDatabaseContents>
        standard_coverage_history;

    std::optional<artifact::CoverageDatabaseIdentity>
        standard_coverage_run_identity;

    ConcurrentAssertionHook concurrent_assertion_hook;

    AssertionAttemptHook assertion_attempt_hook;
    AssertionStepHook assertion_step_hook;
    AssertionInstanceHook assertion_instance_hook;
    AssertionControlTaskHook assertion_control_task_hook;

    // The VPI assertion object of each design process that owns one.
    std::unordered_map<runtime::simir::ProcessId, fsim_vpi_handle_v1>
        vpi_process_assertions;

    VhdlPslAttemptHook vhdl_psl_attempt_hook;

    std::map<std::uint32_t, std::size_t>
        concurrent_assertion_indices;

    // The design process of each concurrent assertion directive's monitor,
    // with the directive kind and name its registration gives.
    std::map<runtime::simir::ProcessId,
        std::pair<ConcurrentAssertionCoverageKind, std::string>>
        concurrent_assertion_design_processes;

    std::map<std::uint32_t, bool>
        concurrent_assertion_actions_suppressed;

    std::map<runtime::simir::ProcessId, PendingConcurrentAssertion>
        pending_concurrent_assertions;
    // The end-of-simulation failure actions of each concurrent-property
    // monitor process, keyed by design process.
    std::map<runtime::simir::ProcessId, PendingConcurrentAssertion>
        sva_obligations;
    std::map<runtime::simir::ProcessId, PendingConcurrentAssertion>
        sva_vacuous_obligations;

    // The assertion control state (IEEE 1800-2023 20.11, 39.5.2) of one
    // assertion or expect statement: a concurrent assertion's process, or
    // the control sites (Interpreter::assertion_control_sites) of one
    // immediate or deferred assertion or expect statement of a process.
    struct AssertionControl {
        // Its assertion type (Table 20-6) and directive type (Table 20-7).
        std::uint32_t type { };
        std::uint32_t directive { };
        // The DesignIR scope of its process (none for an immediate
        // assertion the class executor runs), the task or function and
        // named blocks between that scope and it, outermost first, and its
        // label (empty for an unlabelled immediate assertion or expect
        // statement): its name as data (gate BE R5).
        std::optional<std::uint32_t> scope;
        std::vector<std::string> blocks;
        std::string label;
        // The design instances from the top to its process's scope
        // (21.7.1.2), 0 without a scope.
        std::int64_t depth { };
        bool on { true };
        bool pass { true };
        bool vacuous { true };
        bool fail { true };
        bool locked { };
        // The Kills that selected it (sva::control_generation_shift).
        std::uint32_t kills { };
        std::vector<std::size_t> sites;
    };
    // Built once from the artifact (build_assertion_controls); a save holds
    // each one's state (app.assertions), in this order.
    std::vector<AssertionControl> assertion_controls;
    std::map<runtime::simir::ProcessId, std::size_t>
        concurrent_assertion_controls;
    // The immediate assertions the class executor runs (a class method
    // called outside generated code), by HIR statement. They have no
    // control sites; the executor reads their word (assertion_word).
    std::unordered_map<std::uint32_t, std::size_t>
        executor_assertion_controls;
    // The control word (sva::control_*) of an assertion's state.
    [[nodiscard]] static std::int64_t assertion_word(
        const AssertionControl& control) noexcept;
    // The assertions a list item of an assertion control task can name,
    // by their process's scope and their blocks and label; the assertions
    // below each named block or task, by the scope and the blocks down to
    // it (none: those of the scope's processes).
    using AssertionControlKey
        = std::pair<std::uint32_t, std::vector<std::string>>;
    std::map<AssertionControlKey, std::vector<std::size_t>>
        assertion_control_names;
    std::map<AssertionControlKey, std::vector<std::size_t>>
        assertion_control_blocks;
    // The DesignIR scopes below each scope, and the design instances from
    // the top to each scope (21.7.1.2).
    std::vector<std::vector<std::uint32_t>> assertion_control_children;
    std::vector<std::int64_t> assertion_control_depths;
    // The DesignIR assertion controls of each design process, by its
    // runtime index.
    std::unordered_map<std::uint32_t, std::size_t> assertion_control_tables;
    void build_assertion_controls();
    // Sets the control words of its sites from its state.
    void publish_assertion_control(std::size_t index);
    // One $assertcontrol or convenience task request (20.11), with its
    // integer arguments control_type, assertion_type, directive_type and
    // levels.
    void run_assertion_control(runtime::simir::ProcessId process,
        runtime::simir::ProcessId design_process,
        const runtime::simir::AssertionControlRequest& request,
        const std::array<std::optional<std::int64_t>, 4>& arguments,
        SimulationTick time, std::uint64_t delta);
    // On, Off and Kill of one assertion (20.11, 39.5.2): Kill also aborts
    // its attempts and flushes its queued deferred reports.
    void set_assertion_checking(std::size_t index, int control);
    [[nodiscard]] const AssertionControl* concurrent_assertion_control(
        runtime::simir::ProcessId design_process) const;

    // Whether the action of an outcome (pass, vacuous, else fail) of a
    // design process's assertion runs.
    [[nodiscard]] bool concurrent_assertion_action_enabled(
        runtime::simir::ProcessId design_process,
        support::SvaOutcome outcome) const;

    ClassPropertyChangeHook class_property_change_hook;
    ClassPropertyContainerChangeHook class_property_container_change_hook;
    // The array properties whose elements a VPI value-change callback
    // watches: watch count by (object, property index).
    std::map<std::pair<runtime::SystemVerilogClassHandle, std::size_t>,
        std::uint32_t>
        class_container_watches;
    ClassStaticContainerChangeHook class_static_container_change_hook;
    // The static class containers a VPI watch follows: identity and
    // specialization by kernel container object.
    std::map<runtime::simir::ContainerObjectId,
        std::pair<std::string, std::string>>
        class_static_container_watches;

    // The elaborated notifier that waits on class properties depend on; it
    // toggles whenever a class property changes.
    std::optional<runtime::simir::SignalId> class_heap_change_signal;
    /// Wakes the waits on class properties: at once, or at the end of the
    /// stretch a ClassChangeWatch watches.
    void toggle_class_heap_change();
    /// The notifier's change itself, at once (the API dispatch process).
    void change_class_heap_signal();

    std::size_t source_function_dispatch_depth { };

    ClassStaticPropertyChangeHook class_static_property_change_hook;

    Lifecycle lifecycle { Lifecycle::ready };

    bool systemc_start_attempted { };

    bool systemc_ended { };
};

} // namespace fsim::app
