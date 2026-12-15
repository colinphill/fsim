// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/simir.hpp"
#include "fsim/support/atomic_shared_ptr.hpp"
#include "fsim/support/rare_vector.hpp"

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

class ProcessProgramView;
struct StaticKernelRuntimeSpec;

/// Immutable register/layout metadata shared by process instances with an
/// exact match. Process-local identity, sensitivities, operation overrides,
/// and output ownership remain in ProcessInstanceProgram.
struct ProcessProgramTemplate {
    std::string language_standard;
    std::string compatibility_profile;
    std::size_t register_count { };
    std::size_t string_register_count { };
    std::size_t container_register_count { };
    std::vector<DebugLocal> debug_locals;
    std::vector<DebugLocal> call_results;
    std::vector<DebugLocal> frame_locals;
    CallFrameMap call_frames;
    std::vector<DebugStringLocal> debug_string_locals;
    std::vector<DebugContainerLocal> debug_container_locals;
    CopyOnWriteVector<ContainerType> container_register_types;
    CopyOnWriteVector<Process::StaticTriggerRegion> static_trigger_regions;
    CopyOnWriteVector<ValueKind> register_value_kinds;
    ExpressionProfileList expression_profiles;
    ProcessSchedulingDomain scheduling_domain {
        ProcessSchedulingDomain::generic
    };

    ProcessProgramTemplate() = default;
    explicit ProcessProgramTemplate(const Process& process);
    explicit ProcessProgramTemplate(const ProcessProgramView& process);
    [[nodiscard]] bool matches(const Process& process) const;
    [[nodiscard]] bool matches(const ProcessProgramView& process) const;
};

/// Dynamic/instance-owned half of a SimIR Process. This intentionally excludes
/// the potentially large, identical register/debug/type/profile vectors above.
/// The fields of a process instance few processes set (switches, gate
/// drivers, startup-writable sets, the debug view of static locals): held
/// out of line, so a process without them keeps none (Q-C4-7 s1; ~200 B of
/// each of ~52,000 SystemVerilog rs_thru_tb processes).
struct ProcessInstanceRare {
    std::optional<SignalId> switch_source;
    std::optional<SignalId> switch_target;
    std::optional<SignalId> switch_control;
    std::uint64_t switch_source_offset { };
    std::uint64_t switch_target_offset { };
    std::uint64_t switch_width { };
    bool switch_active_high { true };
    bool switch_bidirectional { };
    bool switch_resistive { };
    std::uint32_t gate_driver_output { };
    std::string gate_driver_instance;
    std::uint64_t startup_order { };
    std::uint32_t startup_package_owner_id { };
    std::vector<std::uint32_t> startup_writable_package_owner_ids;
    std::vector<StringObjectId> startup_writable_string_object_ids;
    std::vector<ContainerObjectId> startup_writable_container_object_ids;
    /// The static variables of the process's blocks, which are this
    /// instance's signals (IEEE 1800-2023 6.21).
    std::vector<DebugStaticLocal> debug_static_locals;

    /// Every field has its default value.
    [[nodiscard]] bool empty() const noexcept;
};

/// An instance program's fields but its operations. A banked constant
/// driver keeps only this (and its template) in its startup write bank,
/// whose data describes the operations; its ProcessProgramStorage is made
/// only when a caller needs a public facade or promotes it (Q-C4-7c, owner
/// 12-13). ProcessProgramView reads the instance through this part.
struct ProcessInstanceHead {
    ProcessId id { };
    std::string name;
    std::vector<Sensitivity> static_sensitivity;
    std::vector<Process::DriverRegion> driver_regions;
    /// Absent while every rare field has its default (rare_fields()).
    support::RareOptional<ProcessInstanceRare> rare;
    DriveStrength drive_strength;
    bool initialize { true };
    bool observed { };
    bool reactive { };
    std::optional<std::uint32_t> program_owner;
    bool postponed { };
    bool final { };
    ProcessStartupPhase startup_phase { ProcessStartupPhase::ordinary };
    support::GeneratedObjectOrigin origin {
        support::GeneratedObjectOrigin::none
    };
    support::GateDriverSlot gate_driver_slot {
        support::GateDriverSlot::none
    };

    [[nodiscard]] const ProcessInstanceRare& rare_fields() const noexcept;
    /// The rare fields to change (made when absent; a record left at its
    /// defaults is kept, as a copy of one with them would be).
    [[nodiscard]] ProcessInstanceRare& edit_rare_fields();
};

struct ProcessInstanceProgram : ProcessInstanceHead {
    OperationList operations;

    ProcessInstanceProgram() = default;
    explicit ProcessInstanceProgram(Process process);
    explicit ProcessInstanceProgram(const ProcessProgramView& process);
};

/// Moves every field but the operations out of `program`.
[[nodiscard]] ProcessInstanceHead take_instance_head(
    ProcessInstanceProgram&& program);
/// The instance program of `head` with no operations (a banked driver's
/// program view takes them from its bank).
[[nodiscard]] ProcessInstanceProgram instance_from_head(
    const ProcessInstanceHead& head);

/// Stable heap-owned program identity shared by compact and full process
/// state. ProcessProgramView borrows the template and instance inside this
/// record, so promoting execution state never relocates either object.
struct ProcessProgramStorage {
    std::shared_ptr<const ProcessProgramTemplate> program_template;
    ProcessInstanceProgram instance_program;
    mutable std::unique_ptr<Process> public_program_facade;
};

/// Lazy shared operation-body cache for processes that originally shared one
/// immutable operation body. The source view is retained only while processes
/// are registered, then released before execution starts.
class ProcessStartupWriteBodyCache {
public:
    explicit ProcessStartupWriteBodyCache(const OperationList& source);

    [[nodiscard]] std::shared_ptr<const OperationList>
    cached_operations() const noexcept;
    [[nodiscard]] std::shared_ptr<const OperationList> publish_or_get(
        std::shared_ptr<const OperationList> candidate);
    void release_registration_identity() noexcept;

private:
    mutable fsim::support::AtomicSharedPtr<const OperationList>
        materialized_operations_;
    std::optional<OperationList> registration_identity_;
};

/// Data-only form of an exact time-zero SystemVerilog constant whole write.
/// The interpreter executes these fields directly; the original tiny body is
/// reconstructed only for callers that request the exact program view.
struct ProcessStartupWriteBank {
    PackedLogic4 value;
    DebugPoint entry_point;
    std::optional<DebugPoint> statement_point;
    std::optional<CopyRegister> constant_copy;
    SignalId signal { };
    std::uint32_t offset { };
    bool slice { };
    SignalUpdateDomain update_domain {
        SignalUpdateDomain::systemverilog_active
    };
    std::size_t operation_count { };
    std::shared_ptr<ProcessStartupWriteBodyCache> body_cache;
    /// The driver's program template and instance fields, from which its
    /// ProcessProgramStorage is made on demand (Q-C4-7c).
    std::shared_ptr<const ProcessProgramTemplate> program_template;
    ProcessInstanceHead instance;

    [[nodiscard]] OperationList materialize_operations() const;
    [[nodiscard]] std::shared_ptr<const OperationList>
    cached_operations() const noexcept;
    [[nodiscard]] const OperationList& operations() const;

private:
    mutable fsim::support::AtomicSharedPtr<const OperationList>
        materialized_operations;
};

/// The fields changed by fixed-container normalization, or by an invoked
/// subprogram program (gate BF P1), which also has string registers of its
/// own. All other program metadata, the process's identity included,
/// continues to belong to the original instance and template.
struct ProcessProgramOverlay {
    std::size_t register_count { };
    std::size_t container_register_count { };
    OperationList operations;
    CopyOnWriteVector<ValueKind> register_value_kinds;
    CopyOnWriteVector<ContainerType> container_register_types;
    std::optional<std::size_t> string_register_count;
    /// The design subprogram program it is (gate BF P1), none for a
    /// normalization overlay: the frames it runs are that program's
    /// (DebugFrameProgram).
    std::optional<SubprogramId> subprogram;
    /// Its window registers (Process::windows) and, per register file, each
    /// register's window index (no_window: the frame's own register), sized
    /// to the file when it has windows and empty otherwise.
    std::vector<SubprogramWindow> windows;
    static constexpr std::uint32_t no_window
        = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> packed_windows;
    std::vector<std::uint32_t> string_windows;
    std::vector<std::uint32_t> container_windows;
};

/// One fused combinational cone installed by the elaboration fusion planner.
/// The sink ProcessId executes the fused body; the other members remain
/// installed with their original programs but never run (no sensitivity, no
/// initialization). Internal nets are not published while the cone is fused;
/// observing one recomputes the cone's internal values from the committed
/// boundary inputs and commits them under each original member's identity.
struct FusedConeRuntimeSpec {
    /// Topological order; includes the sink.
    std::vector<ProcessId> members;
    ProcessId sink { };
    /// The sink's original program, used only for materialization.
    Process sink_original;
    std::vector<SignalId> internal_signals;
    std::vector<SignalId> boundary_inputs;
};

/// Non-owning read view used by runtime consumers. Runtime views borrow the
/// stable template and instance records; temporary facade views borrow a
/// caller-owned Process. Constructing a view does not allocate or copy data.
class ProcessProgramView {
public:
    ProcessProgramView() = default;
    ProcessProgramView(
        const ProcessProgramTemplate& common,
        const ProcessInstanceProgram& instance,
        const ProcessStartupWriteBank* startup_write_bank = nullptr) noexcept;
    /// A banked constant driver's view: its instance fields and template
    /// from the bank, which also describes its operations (Q-C4-7c).
    explicit ProcessProgramView(
        const ProcessStartupWriteBank& startup_write_bank) noexcept;
    explicit ProcessProgramView(const Process& facade) noexcept;
    ProcessProgramView(const ProcessProgramView& original,
        const ProcessProgramOverlay& overlay) noexcept;

    [[nodiscard]] const ProcessId& id() const noexcept;
    [[nodiscard]] const std::string& name() const noexcept;
    [[nodiscard]] const std::string& language_standard() const noexcept;
    [[nodiscard]] const std::string& compatibility_profile() const noexcept;
    [[nodiscard]] const std::size_t& register_count() const noexcept;
    [[nodiscard]] const std::size_t& string_register_count() const noexcept;
    [[nodiscard]] const std::size_t& container_register_count() const noexcept;
    [[nodiscard]] const std::vector<DebugLocal>& debug_locals() const noexcept;
    [[nodiscard]] const std::vector<DebugLocal>& call_results() const noexcept;
    [[nodiscard]] const std::vector<DebugLocal>& frame_locals() const noexcept;
    [[nodiscard]] const CallFrameMap& call_frames() const noexcept;
    [[nodiscard]] const std::vector<DebugStringLocal>&
        debug_string_locals() const noexcept;
    [[nodiscard]] const std::vector<DebugContainerLocal>&
        debug_container_locals() const noexcept;
    [[nodiscard]] const std::vector<DebugStaticLocal>&
        debug_static_locals() const noexcept;
    [[nodiscard]] const CopyOnWriteVector<ContainerType>&
        container_register_types() const noexcept;
    [[nodiscard]] const std::vector<Sensitivity>&
        static_sensitivity() const noexcept;
    [[nodiscard]] const CopyOnWriteVector<Process::StaticTriggerRegion>&
        static_trigger_regions() const noexcept;
    [[nodiscard]] const OperationList& operations() const;
    [[nodiscard]] const std::vector<Process::DriverRegion>&
        driver_regions() const noexcept;
    [[nodiscard]] const DriveStrength& drive_strength() const noexcept;
    [[nodiscard]] const std::optional<SignalId>& switch_source() const noexcept;
    [[nodiscard]] const std::optional<SignalId>& switch_target() const noexcept;
    [[nodiscard]] const std::optional<SignalId>& switch_control() const noexcept;
    [[nodiscard]] const std::uint64_t& switch_source_offset() const noexcept;
    [[nodiscard]] const std::uint64_t& switch_target_offset() const noexcept;
    [[nodiscard]] const std::uint64_t& switch_width() const noexcept;
    [[nodiscard]] const bool& switch_active_high() const noexcept;
    [[nodiscard]] const bool& switch_bidirectional() const noexcept;
    [[nodiscard]] const bool& switch_resistive() const noexcept;
    [[nodiscard]] const CopyOnWriteVector<ValueKind>&
        register_value_kinds() const noexcept;
    [[nodiscard]] const bool& initialize() const noexcept;
    [[nodiscard]] const bool& observed() const noexcept;
    [[nodiscard]] const bool& reactive() const noexcept;
    [[nodiscard]] const std::optional<std::uint32_t>&
        program_owner() const noexcept;
    [[nodiscard]] const bool& postponed() const noexcept;
    [[nodiscard]] const bool& final() const noexcept;
    [[nodiscard]] const ExpressionProfileList&
        expression_profiles() const noexcept;
    [[nodiscard]] const ProcessSchedulingDomain&
        scheduling_domain() const noexcept;
    [[nodiscard]] const ProcessStartupPhase&
        startup_phase() const noexcept;
    [[nodiscard]] const support::GeneratedObjectOrigin&
        origin() const noexcept;
    [[nodiscard]] const support::GateDriverSlot&
        gate_driver_slot() const noexcept;
    [[nodiscard]] const std::uint32_t& gate_driver_output() const noexcept;
    [[nodiscard]] const std::string& gate_driver_instance() const noexcept;
    [[nodiscard]] const std::uint64_t& startup_order() const noexcept;
    [[nodiscard]] const std::uint32_t&
    startup_package_owner_id() const noexcept;
    [[nodiscard]] const std::vector<std::uint32_t>&
        startup_writable_package_owner_ids() const noexcept;
    [[nodiscard]] const std::vector<StringObjectId>&
        startup_writable_string_object_ids() const noexcept;
    [[nodiscard]] const std::vector<ContainerObjectId>&
        startup_writable_container_object_ids() const noexcept;

    [[nodiscard]] Process materialize() const;
    [[nodiscard]] Process materialize_transient() const;
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] const void* common_identity() const noexcept;
    [[nodiscard]] bool matches_registered_binding(
        ProcessId process,
        const ProcessExecutorProgramBinding& binding) const noexcept;
    [[nodiscard]] bool matches_forked_binding(
        ProcessId process,
        const ProcessExecutorProgramBinding& binding) const noexcept;

private:
    friend class InterpreterProgramAccess;

    [[nodiscard]] static ProcessExecutorProgramBinding executor_binding(
        const ProcessProgramView& registered,
        const ProcessProgramView& generated,
        ProcessId generated_process,
        std::shared_ptr<const ProcessSignalRemap> signal_remap);
    [[nodiscard]] static ProcessExecutorProgramBinding
    fork_access_attestation(
        const ProcessExecutorProgramBinding& binding);
    [[nodiscard]] Process materialize_impl(bool cache_startup_body) const;

    const ProcessProgramTemplate* common_ { };
    const ProcessInstanceHead* instance_ { };
    /// The instance's own operations; absent for a banked view.
    const OperationList* instance_operations_ { };
    const Process* facade_ { };
    const ProcessProgramOverlay* overlay_ { };
    const ProcessStartupWriteBank* startup_write_bank_ { };

};

namespace process_program_detail {

[[nodiscard]] bool operation_list_shareable(
    const OperationList& operations);
/// `shareable_checked`: the caller verified that both operation lists are
/// shareable (operation_list_shareable).
[[nodiscard]] bool share_operations(
    const ProcessProgramView& representative,
    Process& candidate,
    std::span<const Signal> signals,
    OperationList::Storage* recycled_operations = nullptr,
    bool shareable_checked = false);
[[nodiscard]] bool share_operations(
    const ProcessProgramView& representative,
    const ProcessProgramTemplate& candidate_common,
    ProcessInstanceProgram& candidate,
    std::span<const Signal> signals,
    OperationList::Storage* recycled_operations = nullptr,
    bool shareable_checked = false);

} // namespace process_program_detail

/// Interpretive work done so far. Engine v4 goal: every count is zero in a
/// compiled simulation (no SimIR operation is interpreted at run time).
struct InterpretationCounts {
    /// SimIR processes and programs run by the reference evaluator (host and
    /// hosted processes, VHDL resolver/conversion programs, startup).
    std::uint64_t executes { };
    /// Static kernel members run as kernel bytecode instead of native code.
    std::uint64_t kernel_bytecode_runs { };
    /// Operations the kernel ran on its reference evaluator (generic runs,
    /// generic instructions, behavioral runtime-library steps), without
    /// specialization's constant folding at kernel construction.
    std::uint64_t kernel_operations { };
    std::uint64_t kernel_deopts { };
    /// The reference evaluator's operations by cause (including folding).
    std::vector<std::pair<const char*, std::uint64_t>> kernel_operations_by;
    /// FSIM_PROFILE_PHASES: `executes` by program name.
    std::vector<std::pair<std::string, std::uint64_t>> executed_programs;
    /// FSIM_PROFILE_PHASES: the design's subprogram programs and their
    /// operations, and those the reference evaluator invoked.
    std::uint64_t subprogram_programs { };
    std::uint64_t subprogram_operations { };
    std::uint64_t invoked_subprogram_programs { };
    std::uint64_t invoked_subprogram_operations { };
    /// Compact constant drivers run (Impl::execute_compact_constant): one
    /// fixed routine per driver shape, which does not interpret operations.
    std::uint64_t constant_drivers { };
    /// Delegation census (owner 12-14): operations compiled kernel code
    /// handed to the reference library (StaticKernel::behavioral_operation_at),
    /// those on containers, and the container loans they made (each member's
    /// kernel containers converted to the reference format and back, whole).
    std::uint64_t delegated_operations { };
    std::uint64_t delegated_container_operations { };
    std::uint64_t container_loans { };
    std::uint64_t loaned_containers { };
    /// Delegated operations by kind (the operation type's name).
    std::vector<std::pair<std::string, std::uint64_t>> delegated_operations_by;
    /// Operations the generic bridge ran on the kernel's per-operation step
    /// (not generated code), those on containers, and by kind.
    std::uint64_t stepped_operations { };
    std::uint64_t stepped_container_operations { };
    std::vector<std::pair<std::string, std::uint64_t>> stepped_operations_by;
    /// Native-helper census (owner 12-15): calls generated code made into
    /// runtime helpers, those of computations (all but file operations and
    /// reports), and by helper (helper:instruction or helper:operation).
    std::uint64_t native_helper_calls { };
    std::uint64_t native_helper_compute_calls { };
    std::vector<std::pair<std::string, std::uint64_t>> native_helpers_by;
};

/// Internal bridge for app/runtime code that needs a stable view without
/// materializing the public Process facade.
class InterpreterProgramAccess {
public:
    [[nodiscard]] static ProcessExecutorProgramBinding executor_binding(
        const ProcessProgramView& registered,
        const ProcessProgramView& generated,
        ProcessId generated_process,
        std::shared_ptr<const ProcessSignalRemap> signal_remap = { });
    [[nodiscard]] static ProcessExecutorProgramBinding
    fork_access_attestation(
        const ProcessExecutorProgramBinding& binding);
    [[nodiscard]] static ProcessProgramView view(
        const Interpreter& interpreter, ProcessId process);
    [[nodiscard]] static bool data_only_startup_write(
        const Interpreter& interpreter, ProcessId process) noexcept;
    [[nodiscard]] static std::size_t operation_count(
        const Interpreter& interpreter, ProcessId process);
    [[nodiscard]] static ProcessId add_program(
        Interpreter& interpreter,
        std::shared_ptr<const ProcessProgramTemplate> common,
        ProcessInstanceProgram instance);
    /// add_program for a dormant static-kernel member (the kernel runs it):
    /// without an initialization it is admitted without its interpreter
    /// record until something needs it (Q-C4-7 s1).
    [[nodiscard]] static ProcessId add_kernel_member_program(
        Interpreter& interpreter,
        std::shared_ptr<const ProcessProgramTemplate> common,
        ProcessInstanceProgram instance);
    /// Add `substitute` as the process `original` stands for (a fused
    /// cone's sink, the static kernel's host): it runs the substitute and
    /// registers what the original's operations register.
    [[nodiscard]] static ProcessId add_substituted_process(
        Interpreter& interpreter, Process substitute, const Process& original);
    [[nodiscard]] static ProcessId validate_program(
        Interpreter& interpreter,
        std::shared_ptr<const ProcessProgramTemplate> common,
        ProcessInstanceProgram instance);
    /// Install a report sink that consumes only the supplied message and
    /// metadata. It skips the implicit signal-observation barrier; before it
    /// inspects or mutates interpreter state it must call
    /// Interpreter::prepare_output_callback_observation().
    static void set_trusted_text_report_hook(
        Interpreter& interpreter, ReportHook hook);
    /// Install fused-cone metadata before start. `dormant` lists members that
    /// never execute while fused.
    static void install_fused_cones(Interpreter& interpreter,
        std::vector<FusedConeRuntimeSpec> cones,
        const std::vector<ProcessId>& dormant);
    [[nodiscard]] static bool fusion_dormant(
        const Interpreter& interpreter, ProcessId process) noexcept;
    /// Whether `process` is a VHDL resolution program, which the interpreter
    /// runs directly over each update's driving values.
    [[nodiscard]] static bool vhdl_resolver_program(
        const Interpreter& interpreter, ProcessId process) noexcept;
    /// Install the engine v4 static kernel before start. The host must
    /// already run its stub program; every other member must be dormant.
    static void install_static_kernel(Interpreter& interpreter,
        StaticKernelRuntimeSpec spec);
    /// Whether an installed closed static kernel may run its own next time
    /// steps: only when nothing outside the kernel (observers, PSL, VPI, a
    /// run limit) needs to see each step through the scheduler.
    static void set_static_kernel_time_warp(Interpreter& interpreter,
        bool allowed);
    [[nodiscard]] static InterpretationCounts interpretation_counts(
        const Interpreter& interpreter);
};

/// Startup-only interner. Operation-body identity narrows likely matches;
/// sharing still requires exact equality of every common field. Signal
/// remaps and operation overrides remain instance-owned.
class ProcessProgramTemplatePool {
public:
    [[nodiscard]] std::shared_ptr<const ProcessProgramTemplate> intern(
        const Process& process);
    [[nodiscard]] std::shared_ptr<const ProcessProgramTemplate> intern(
        const ProcessProgramView& process);
    void clear() noexcept;

private:
    std::unordered_map<const void*,
        std::vector<std::shared_ptr<const ProcessProgramTemplate>>> buckets_;
};

} // namespace fsim::runtime::simir
