// SPDX-License-Identifier: Apache-2.0
//
// Engine v4 static kernel planning (docs/simulation-engine-v4-plan.md).
// Members are SystemVerilog processes with a static shape:
//
// - combinational: one any-change static wait and a loop jump;
// - sequential: one posedge/negedge static wait at the top and a loop jump;
// - once: no sensitivity, a terminating halt.
//
// Their bodies may use only the operations the kernel evaluates. A signal is
// kernel-owned when every writer is a member and nothing outside the members
// can observe it except through ordinary reads, which make it a boundary
// output. Memories are kernel-owned when every accessor is a member.
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/runtime/simir_shared_body_scan.hpp"
#include "fsim/support/parallel_for.hpp"
#include "elaborated_design_process_access.hpp"
#include "../runtime/simir_static_kernel.hpp"
#include "../runtime/simir_static_kernel_dynamic.hpp"

#include <typeindex>
#include <algorithm>
#include <cstdlib>
#include <cxxabi.h>
#include <typeinfo>
#include <chrono>
#include <iostream>
#include <map>
#include <set>
#include <tuple>
#include <string>
#include <string_view>
#include <limits>
#include <optional>
#include <ranges>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::elaboration {

// Whether `operation` may change the container register `container`
// (Lowerer::write_back_changed_hir_class_caches).
bool hir_operation_writes_container(
    const runtime::simir::Operation& operation,
    const runtime::simir::ContainerRegisterId container)
{
    // The operands only read: a write-back, a read, a copy's source.
    const auto read_only = runtime::simir::visit_operation([&](const auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, runtime::simir::ClassPropertyContainerWrite>
            || std::is_same_v<T, runtime::simir::ContainerRead>
            || std::is_same_v<T, runtime::simir::CompareContainers>) {
            return true;
        } else if constexpr (std::is_same_v<T, runtime::simir::ContainerElementRead>
            || std::is_same_v<T, runtime::simir::CopyContainerRegister>
            || std::is_same_v<T, runtime::simir::LocateContainer>) {
            return op.destination != container;
        } else {
            return false;
        }
    }, operation);
    if (read_only) {
        return false;
    }
    if (const auto* write = runtime::simir::operation_get_if<
            runtime::simir::ContainerWrite>(&operation)) {
        return write->target == container;
    }
    bool named = false;
    runtime::simir::static_kernel_container_operands(operation,
        [&](const runtime::simir::ContainerRegisterId id) {
            named = named || id == container;
        });
    return named;
}

using namespace runtime::simir;

namespace {

void collect_container_objects(
    const Operation& operation, std::vector<ContainerObjectId>& objects)
{
    visit_operation([&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, ReadContainerObject>
            || std::is_same_v<T, WriteContainerObject>
            || std::is_same_v<T, WriteContainerObjectElement>
            || std::is_same_v<T, WriteContainerObjectString>) {
            objects.push_back(design_object(value.object));
        } else if constexpr (std::is_same_v<T, PlaEvaluate>
            || std::is_same_v<T, WaitPla>) {
            objects.push_back(value.memory);
        } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
            if (value.target_kind == FileBinaryTargetKind::container_object) {
                objects.push_back(value.target);
            }
        }
    }, operation);
}

/// The operation's type name, for diagnostics.
[[nodiscard]] std::string operation_type_name(const Operation& operation)
{
    return visit_operation([](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        int status = 0;
        char* name = abi::__cxa_demangle(
            typeid(T).name(), nullptr, nullptr, &status);
        // The demangled C++ type name whole (gate BE R5: no name is split
        // at `::`).
        std::string text = name != nullptr ? name : "?";
        std::free(name);
        return text;
    }, operation);
}

[[nodiscard]] std::optional<InstructionIndex> branch_target_outside(
    const Operation& operation, const std::size_t count)
{
    return visit_operation([&](const auto& value)
        -> std::optional<InstructionIndex> {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Jump>) {
            return value.target >= count ? std::optional { value.target }
                                         : std::nullopt;
        } else if constexpr (std::is_same_v<T, Branch>) {
            if (value.when_true >= count) {
                return value.when_true;
            }
            return value.when_false >= count ? std::optional { value.when_false }
                                             : std::nullopt;
        } else {
            return std::nullopt;
        }
    }, operation);
}

struct Candidate {
    ProcessId process { };
    std::uint8_t kind { };
    bool run_at_start { };
    bool vhdl { };
    /// Behavioral members: starts one delta after time zero's other
    /// processes, as the scheduler starts the same program.
    bool start_late { };
    /// Behavioral members: an implicit signal's driver, armed on its static
    /// sensitivity at time zero without running.
    bool start_waiting { };
    std::uint32_t body_begin { };
    std::uint32_t body_end { };
    std::uint32_t exit_alt { std::numeric_limits<std::uint32_t>::max() };
    std::vector<Sensitivity> sensitivity;
    /// Behavioral members: signals named by their dynamic waits, and those
    /// waited on for an edge.
    std::vector<SignalId> waited;
    std::vector<SignalId> edge_waited;
};

/// Candidate::kind of a behavioral member (StaticKernelMemberKind).
constexpr std::uint8_t behavioral_kind = 3U;

} // namespace

namespace {

// The host of a kernel whose processes are all hosted (no member to replace):
// the stub alone, without the driver regions, region flags or startup role of
// the hosted process it is shaped from.
runtime::simir::Process synthetic_host(runtime::simir::Process stub)
{
    runtime::simir::Process host;
    host.name = "$static_kernel";
    host.language_standard = std::move(stub.language_standard);
    host.compatibility_profile = std::move(stub.compatibility_profile);
    host.static_sensitivity = std::move(stub.static_sensitivity);
    host.operations = std::move(stub.operations);
    host.scheduling_domain = stub.scheduling_domain;
    return host;
}

/// The process the kernel's host stub is shaped from: the first member, else
/// the first hosted process, else (a design whose only programs are commit
/// programs) the first valid process.
template <typename Valid>
ProcessId host_shape(const runtime::simir::StaticKernelRuntimeSpec& spec,
    const std::size_t process_count, Valid valid)
{
    if (!spec.members.empty()) {
        return spec.members.front().process;
    }
    if (!spec.hosted.empty()) {
        return spec.hosted.front().process;
    }
    ProcessId id = 0U;
    while (id < process_count && !valid(id)) {
        ++id;
    }
    return id;
}

/// The program the scheduler runs for the kernel's host process: it wakes
/// on the boundary inputs and activates the kernel.
runtime::simir::Process host_stub(const runtime::simir::ProcessProgramView& host,
    std::vector<runtime::simir::Sensitivity> sensitivity)
{
    using namespace runtime::simir;
    auto stub = host.materialize();
    stub.static_sensitivity = std::move(sensitivity);
    stub.debug_locals.clear();
    stub.call_results.clear();
    stub.frame_locals.clear();
    stub.call_frames = { };
    stub.debug_string_locals.clear();
    stub.debug_container_locals.clear();
    stub.debug_static_locals.clear();
    stub.expression_profiles = { };
    stub.register_value_kinds = { };
    stub.static_trigger_regions = { };
    stub.container_register_types = { };
    stub.register_count = 0U;
    stub.string_register_count = 0U;
    stub.container_register_count = 0U;
    stub.initialize = true;
    // The host process starts at time zero even when the member it replaces
    // is a final procedure (the kernel runs that one in run_finals) or a
    // package static initializer (the kernel runs it at its startup action).
    stub.final = false;
    // The kernel activates in the Active region even when the member it
    // replaces is an assertion's process or a postponed VHDL process (that
    // one resumes in its own region, StaticKernel::ready_thread_in).
    stub.observed = false;
    stub.reactive = false;
    stub.postponed = false;
    stub.startup_phase = ProcessStartupPhase::ordinary;
    stub.startup_order = 0U;
    stub.startup_package_owner_id = 0U;
    stub.startup_writable_package_owner_ids.clear();
    stub.startup_writable_string_object_ids.clear();
    stub.startup_writable_container_object_ids.clear();
    std::vector<Operation> body;
    // Without boundary inputs nothing on the host wakes the kernel; it runs at
    // start and then by its own timers (behavioral delays).
    if (stub.static_sensitivity.empty()) {
        body.push_back(WaitForever { });
    } else {
        body.push_back(WaitSensitivity { });
    }
    body.push_back(Jump { 0U });
    body.push_back(Yield { });
    body.push_back(Jump { 0U });
    stub.operations = OperationList { std::move(body) };
    return stub;
}

} // namespace

StaticKernelPlan ElaboratedDesign::plan_static_kernel(
    const StaticKernelAccessPlan& requested_access) const
{
    // The planner is the region graph's last consumer (the driver inventory
    // is finalized before it); a later reader rebuilds the same graph.
    struct RegionGraphRelease {
        const ElaboratedDesign& design;
        ~RegionGraphRelease()
        {
            detail::ElaboratedDesignProcessAccess::drop_region_graph(design);
        }
    } region_graph_release { *this };
    // SystemC co-simulation (engine-v4-semantics S26): the SystemC kernel
    // reads and writes HDL signals through the boundary context, outside any
    // SimIR operation, like a foreign library (S19). Every signal stays a
    // host signal, and each SystemC process runs in its process executor.
    const bool systemc = !systemc_processes_.empty() || !systemc_objects_.empty();
    const auto& access = requested_access;
    // The debugger examines, deposits and forces any signal through the
    // kernel's run-time access, as a foreign library does, so its signals
    // stay kernel-owned (S19). It stops any process at any statement:
    // every process is a behavioral thread or hosted, its debug points
    // executable (below), and dead logic and delta collapse stay off so that
    // every process runs. Foreign libraries and traces need no plan of their
    // own: they observe and write kernel-owned signals at run time (S19),
    // as does a simulation built through the library API.
    const bool host_all = systemc;
    // The access plan replaces the whole-design coverage, specify and
    // VCD-control gates (docs/engine-v4-semantics.md S19, S21);
    // FSIM_STATIC_KERNEL_ACCESS_PLAN=0 restores them.
    const bool access_plans = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_ACCESS_PLAN");
        return text == nullptr || std::string_view { text } != "0";
    }();
    // A mixed kernel can be refused where a single-language one is not;
    // the majority language's kernel is planned instead.
    bool mixed_planned = false;
    // Host-access objects: fixed arrays the kernel cannot hold (their
    // signals are forced, observed or otherwise host signals) that
    // SystemVerilog members reach through the host, as they reach dynamic
    // arrays (reference-format registers). A plan that finds new ones is
    // planned again with them.
    std::vector<std::uint8_t> host_access_objects(container_objects_.size(), 0U);
    bool host_access_grew = false;
    // Kernel dynamic objects: queues, dynamic and associative arrays and
    // sparse arrays of the design (IEEE 1800-2023 7.5-7.10) whose type the
    // kernel holds natively (static_kernel_detail::native_dynamic_type) and
    // that every access reaches through a whole read or a blocking write of
    // a binding (ReadContainerObject, WriteContainerObject). Each is kernel
    // storage (StaticKernelContainerStorage::dynamic) unless a host process
    // reaches it; such an object leaves the set and the design is planned
    // again (host_access_grew).
    std::vector<std::uint8_t> kernel_dynamic_objects;
    bool kernel_dynamic_known = false;
    const auto kernel_dynamic = [&](const ContainerObjectId object) {
        return object < kernel_dynamic_objects.size()
            && kernel_dynamic_objects[object] != 0U;
    };
    const auto plan_for = [&](const bool allow_mixed) -> StaticKernelPlan {
    StaticKernelPlan plan;
    // FSIM_PROFILE_PHASES: `static-kernel-plan-stage NAME_ms=` per phase
    // (repeated when the plan is computed again).
    const bool stage_profile = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    auto stage_begin = std::chrono::steady_clock::now();
    const auto stage = [&](const char* name) {
        if (!stage_profile) {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        std::cerr << "fsim-profile: static-kernel-plan-stage " << name << "_ms="
                  << std::chrono::duration<double, std::milli>(now - stage_begin)
                         .count()
                  << " end_s="
                  << std::to_string(std::chrono::duration<double>(
                         now.time_since_epoch()).count())
                  << '\n';
        stage_begin = now;
    };
    // Every signal stays a host signal, which members write through the
    // host commit path, for a VHDL opaque process (raised below).
    bool observe_all = false;
    // Census (FSIM_PROFILE_PHASES): the first reason each process stays on
    // the host. Opaque accesses come first: they refuse the whole design.
    // That refusal is then deferred until the processes are classified.
    const bool census = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    const bool plan_profile = std::getenv("FSIM_PROFILE_KERNEL_PLAN") != nullptr;
    std::vector<std::string> rejection(census ? this->process_count() : 0U);
    std::vector<std::string> opaque(rejection.size());
    std::vector<std::uint8_t> census_valid(rejection.size(), 1U);
    // Design memories a region member writes (a program's processes): they
    // stay host objects, reached through the host as region members reach
    // host signals (plan_access plans again with them).
    std::vector<ContainerObjectId> region_written_objects;
    std::vector<std::string> census_names(rejection.size());
    const auto reject = [&](const std::size_t index, const char* reason) {
        if (census && rejection[index].empty()) {
            rejection[index] = reason;
        }
    };
    // `hosted` marks the processes the kernel schedules and the reference
    // evaluator executes: they are kernel-owned (not counted as host), and
    // their reasons (why they are not native members) form their own rows.
    const auto take_census = [&](StaticKernelPlan& result,
                                 const std::vector<std::uint8_t>* members,
                                 const std::vector<std::uint8_t>* hosted
                                 = nullptr) {
        if (!census) {
            return;
        }
        std::map<std::string, StaticKernelHostReason> rows;
        std::map<std::string, StaticKernelHostReason> hosted_rows;
        for (std::size_t index = 0U; index < rejection.size(); ++index) {
            if (census_valid[index] == 0U) {
                continue;
            }
            ++result.processes;
            if (members != nullptr && (*members)[index] != 0U) {
                continue;
            }
            const bool is_hosted = hosted != nullptr && (*hosted)[index] != 0U;
            if (!is_hosted) {
                ++result.host_processes;
            }
            auto reason = !opaque[index].empty() ? opaque[index]
                : !rejection[index].empty()      ? rejection[index]
                : result.disabled
                    ? std::string { "design_" } + result.disabled_reason
                    : std::string { "planner_drop" };
            auto& row = (is_hosted ? hosted_rows : rows)[reason];
            if (row.count++ == 0U) {
                row.reason = std::move(reason);
                row.example = census_names[index];
            }
        }
        for (auto& [reason, row] : rows) {
            result.host_reasons.push_back(std::move(row));
        }
        for (auto& [reason, row] : hosted_rows) {
            result.hosted_reasons.push_back(std::move(row));
        }
    };
    const auto disable = [&](const char* reason) {
        StaticKernelPlan disabled;
        disabled.disabled = true;
        disabled.disabled_reason = reason;
        take_census(disabled, nullptr);
        return disabled;
    };
    // Coverage: the counters are host data that CodeCoverageHit operations
    // bump; members run them through the generic step (S20). Without access
    // plans the whole design stays off the kernel.
    if (code_coverage_inventory_ && !access_plans) {
        return disable("coverage");
    }
    if ((!verilog_specify_paths_.empty() || !verilog_timing_checks_.empty())
        && !access_plans) {
        return disable("specify");
    }

    const auto process_count = this->process_count();
    const auto signal_count = signals_.size();
    stage("access");
    std::vector<ProcessProgramView> views;
    views.reserve(process_count);
    for (std::size_t index = 0U; index < process_count; ++index) {
        views.push_back(detail::ElaboratedDesignProcessAccess::process_view(
            *this, index));
        if (census) {
            census_valid[index] = views.back().valid() ? 1U : 0U;
            census_names[index] = views.back().valid()
                ? std::string { views.back().name() } : std::string { };
        }
    }
    // A design without a single valid process has nothing to schedule: it is
    // admitted trivially (docs/engine-v4-semantics.md S3), not refused. The
    // plan carries no specification; the design runs with every signal a
    // host signal, which is exact because no process reads or writes one.
    if (std::ranges::none_of(views,
            [](const auto& view) { return view.valid(); })) {
        StaticKernelPlan trivial;
        trivial.disabled_reason = "trivial_no_processes";
        return trivial;
    }
    // Which processes control a dump, on the --jobs threads (one flag per
    // process).
    SharedBodyOperationScan vcd_operations { [](const Operation& operation) {
        return operation_holds<VcdControl>(operation);
    } };
    std::vector<std::uint8_t> vcd_control(process_count, 0U);
    std::vector worker_vcd_operations(
        support::parallel_workers(process_count), vcd_operations);
    support::parallel_for(process_count,
        [&](const std::size_t worker, const std::size_t index) {
        worker_vcd_operations[worker].visit_stored(views[index].operations(),
            [&](std::size_t, const Operation&) { vcd_control[index] = 1U; });
    });
    // $dumpvars scopes are run-time values (IEEE 1800-2023 21.7): the dump
    // watches the signals it selects when it begins, as a trace does (S19).
    if (!access_plans
        && std::ranges::any_of(vcd_control,
            [](const std::uint8_t control) { return control != 0U; })) {
        return disable("vcd_control");
    }
    if (std::ranges::any_of(signals_, [](const auto& signal) {
            return signal.initial_value.width()
                > std::numeric_limits<std::uint32_t>::max();
        })) {
        return disable("signal_width");
    }
    stage("views");
    const auto graph_owner
        = detail::ElaboratedDesignProcessAccess::region_graph(*this);
    const auto& graph = *graph_owner;
    stage("region_graph");
    const auto graph_signals = graph.signals();
    if (!kernel_dynamic_known) {
        kernel_dynamic_known = true;
        kernel_dynamic_objects.assign(container_objects_.size(), 0U);
        bool any = false;
        // Fixed string arrays one of whose elements a string object aliases
        // (a SystemVerilog string port connected to an element, IEEE
        // 1800-2017 23.3.3.5): that object is the element's storage in the
        // host's element vector.
        std::vector<std::uint8_t> string_aliased(container_objects_.size(), 0U);
        for (const auto& string_object : string_objects_) {
            if (string_object.element_alias
                && string_object.element_alias->object < string_aliased.size()) {
                string_aliased[string_object.element_alias->object] = 1U;
            }
        }
        for (std::size_t object = 0U; object < container_objects_.size(); ++object) {
            const auto& value = container_objects_[object];
            // A change signal a process reads is the implicit event of a
            // wait on the object (9.2.2.2.1), which a kernel write does not
            // toggle.
            const bool watched = value.change_signal
                && *value.change_signal < signal_count
                && !graph_signals[*value.change_signal].readers.empty();
            const bool arena = static_kernel_arena_container_type(value.initial_value.type);
            // A fixed-size array of strings an element of which a string
            // object aliases stays on the host. Others (a VHDL STRING or
            // LINE variable of a protected type, one element held as its
            // text: I6-2-P1, owner 12-19) are kernel text storage.
            const auto& object_type = value.initial_value.type;
            const auto* const type_reason = object_type.fixed
                    && object_type.element_kind == ContainerElementKind::String
                    && string_aliased[object] != 0U
                ? "dynamic_containers:type:fixed_string_object"
                : static_kernel_detail::native_dynamic_type_reason(object_type);
            if (!value.slice_alias && !watched && !arena && type_reason == nullptr) {
                kernel_dynamic_objects[object] = 1U;
                any = true;
            } else if (plan_profile && !arena) {
                std::cerr << "fsim-kernel-plan: host dynamic object=" << value.name
                          << " reason="
                          << (value.slice_alias ? "slice_alias"
                                  : watched     ? "change_signal_read"
                                                : type_reason)
                          << '\n';
            }
        }
        // Element writes, nonblocking or transaction writes and file reads
        // of an object go through the host's object services.
        for (std::size_t index = 0U; any && index < process_count; ++index) {
            const auto& view = views[index];
            if (!view.valid()) {
                continue;
            }
            const auto& operations = view.operations();
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                const auto host = [&](const ContainerObjectId object) {
                    if (object < kernel_dynamic_objects.size()) {
                        if (plan_profile && kernel_dynamic_objects[object] != 0U) {
                            std::cerr << "fsim-kernel-plan: host dynamic object="
                                      << container_objects_[object].name
                                      << " reason=object_service process="
                                      << view.name() << " pc=" << op << '\n';
                        }
                        kernel_dynamic_objects[object] = 0U;
                    }
                };
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, WriteContainerObject>) {
                        if (value.nonblocking || value.transaction_signal) {
                            host(design_object(value.object));
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                        // A blocking write of a whole element is a kernel
                        // element write (KOp::dyn).
                        if (value.nonblocking || value.transaction_signal
                            || value.dynamic_part || !value.members.empty()
                            || !value.levels.empty()) {
                            host(value.object);
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                        host(value.object);
                    } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                        if (value.target_kind == FileBinaryTargetKind::container_object) {
                            host(value.target);
                        }
                    } else if constexpr (std::is_same_v<T, PlaEvaluate>
                        || std::is_same_v<T, WaitPla>) {
                        host(value.memory);
                    }
                }, operation);
            }
            // An associative array of the kernel's wide layout
            // (static_kernel_detail::wide_dynamic_type) stays the kernel's
            // only when every operation on a register bound to it is one the
            // layout runs (an element read or write by key, exists, delete,
            // size, traversal, a binding, a copy); any other (an array
            // method, a string or linear index) keeps it on the host, whose
            // reference operations run it.
            constexpr auto unbound = std::numeric_limits<ContainerObjectId>::max();
            std::vector<ContainerObjectId> bound;
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                if (const auto* bind = operation_get_if<ReadContainerObject>(&operation);
                    bind != nullptr && !bind->object.is_slot()) {
                    const auto object = design_object(bind->object);
                    if (object < kernel_dynamic_objects.size() && kernel_dynamic_objects[object] != 0U
                        && runtime::simir::static_kernel_detail::wide_dynamic_type(
                            container_objects_[object].initial_value.type)) {
                        if (bound.size() <= bind->destination) {
                            bound.resize(bind->destination + 1U, unbound);
                        }
                        bound[bind->destination] = object;
                    }
                }
            }
            for (std::size_t op = 0U; !bound.empty() && op < operations.size(); ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                bool supported = true;
                bool other = false;
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, ContainerRead>
                        || std::is_same_v<T, ContainerWrite>) {
                        supported = !value.string_index && !value.linear_index;
                    } else if constexpr (std::is_same_v<T, ContainerExists>
                        || std::is_same_v<T, DeleteContainer>
                        || std::is_same_v<T, ContainerSize>
                        || std::is_same_v<T, TraverseContainer>
                        || std::is_same_v<T, ReadContainerObject>
                        || std::is_same_v<T, WriteContainerObject>
                        || std::is_same_v<T, CopyContainerRegister>) {
                        supported = true;
                    } else {
                        other = true;
                    }
                }, operation);
                if (supported && !other) {
                    continue;
                }
                runtime::simir::static_kernel_container_operands(operation,
                    [&](const ContainerRegisterId id) {
                        if (id >= bound.size() || bound[id] == unbound
                            || kernel_dynamic_objects[bound[id]] == 0U) {
                            return;
                        }
                        if (plan_profile) {
                            std::cerr << "fsim-kernel-plan: host dynamic object="
                                      << container_objects_[bound[id]].name
                                      << " reason=wide_layout_operation process="
                                      << view.name() << " pc=" << op << '\n';
                        }
                        kernel_dynamic_objects[bound[id]] = 0U;
                    });
            }
        }
    }
    const auto graph_processes = graph.processes();
    const char* deferred_refusal = nullptr;
    // Publish-all mode (docs/engine-v4-semantics.md S4, S19): a process whose
    // signal accesses are statically unknown (a class method call, a class
    // property write through a handle) may read or write ANY signal. It stays
    // a non-member, every kernel-owned signal is published to the host so its
    // reads are current, and a value the host commits to an owned signal is
    // imported into the kernel (StaticKernel::import_host_write). Scope is
    // SystemVerilog: an opaque generic-domain (VHDL) process, or a VHDL kernel
    // member, keeps the whole-design refusal, because VHDL signals have driver
    // and resolution semantics (IEEE 1076-2019 14.7.2, 14.7.3) that a
    // host-computed effective value cannot simply replace in a kernel slot.
    // FSIM_STATIC_KERNEL_PUBLISH_ALL=0 restores the refusal everywhere.
    bool publish_all = false;
    if (std::ranges::any_of(graph_processes,
            &RegionProcessNode::dependencies_unknown)) {
        const char* publish_all_switch
            = std::getenv("FSIM_STATIC_KERNEL_PUBLISH_ALL");
        const bool publish_all_allowed = (publish_all_switch == nullptr
                || std::string_view { publish_all_switch } != "0")
            && std::ranges::none_of(graph_processes, [](const auto& node) {
                   return node.dependencies_unknown
                       && node.scheduling_domain
                           != ProcessSchedulingDomain::systemverilog;
               });
        // A VHDL opaque process (a VHPIDIRECT foreign subprogram call, say)
        // keeps every signal a host object (S19, S21). Nothing is
        // kernel-owned, so nothing needs publishing and no host-computed
        // effective value replaces a kernel slot; the process is hosted like
        // any other non-member (S25a).
        const bool all_signals_host = publish_all_switch == nullptr
            || std::string_view { publish_all_switch } != "0";
        if (publish_all_allowed) {
            publish_all = true;
        } else if (all_signals_host) {
            // Accepted: no refusal, no publish-all mode.
            observe_all = true;
        } else {
            // Fail closed: an opaque access could read kernel-owned state.
            if (!census) {
                return disable("unknown_dependencies");
            }
            deferred_refusal = "unknown_dependencies";
        }
        if (census) {
            for (std::size_t index = 0U;
                 index < graph_processes.size() && index < process_count;
                 ++index) {
                const auto& node = graph_processes[index];
                if (!node.dependencies_unknown) {
                    continue;
                }
                const auto& operations = views[index].operations();
                opaque[index] = node.unknown_dependency_instruction
                        < operations.size()
                    ? "opaque_access:"
                        + operation_type_name(operations.expanded(
                            node.unknown_dependency_instruction))
                    : std::string { "opaque_access" };
            }
        }
    }
    // A named event whose handle no EventAlias assigns keeps its own
    // synchronization object (IEEE 1800-2023 15.5.5): only its own triggers
    // are its events, which the host reports to the kernel as revisions of
    // the event variable. An aliased one stays with host waiters.
    std::optional<std::vector<std::uint8_t>> aliased_events;
    const auto fixed_event = [&](const SignalId signal) {
        if (!aliased_events) {
            aliased_events.emplace(signal_count, std::uint8_t { 0U });
            for (const auto& view : views) {
                if (!view.valid()) {
                    continue;
                }
                const auto& operations = view.operations();
                for (std::size_t op = 0U; op < operations.size(); ++op) {
                    if (!operation_holds<EventAlias>(operations[op])) {
                        continue;
                    }
                    Operation expanded_scratch;
                    const auto& expanded = operations.expanded_ref(op, expanded_scratch);
                    const auto* alias = operation_get_if<EventAlias>(&expanded);
                    if (alias == nullptr) {
                        continue;
                    }
                    if (alias->target.id() < signal_count) {
                        (*aliased_events)[alias->target.id()] = 1U;
                    }
                    if (alias->has_source && alias->source.id() < signal_count) {
                        (*aliased_events)[alias->source.id()] = 1U;
                    }
                }
            }
        }
        return signal < signal_count && (*aliased_events)[signal] == 0U;
    };
    // A SystemVerilog process that runs in the Observed or Reactive region:
    // its own region, or one a WaitRegion moves it to (IEEE 1800-2023 4.4.2,
    // 16.4). As a member it runs outside the kernel's rounds.
    const auto region_member = [](const ProcessProgramView& view) {
        if (view.observed() || view.reactive()) {
            return true;
        }
        const auto& operations = view.operations();
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            if (operation_holds<WaitRegion>(operations[op])) {
                return true;
            }
        }
        return false;
    };
    // A process with assertion operations (static_kernel_assertion_operation)
    // or a region of its own.
    const auto assertion_member = [&](const ProcessProgramView& view) {
        if (region_member(view)) {
            return true;
        }
        const auto& operations = view.operations();
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            if (static_kernel_assertion_operation(operations[op])) {
                return true;
            }
        }
        return false;
    };
    // The programs of the update commit (IEEE 1076-2019 4.6, 6.5.7.1,
    // 14.7.3): a resolution function over drivers, a guarded signal's
    // variant for fewer connected drivers, a port association's conversion
    // of its sources, and an output port's conversion driver. Not scheduled
    // processes: the update commit runs one pass of each
    // (Impl::run_vhdl_resolver, run_vhdl_conversion_drivers), which a
    // behavioral member runs in the kernel (StaticKernel::run_resolver).
    std::vector<std::uint8_t> resolution_program(process_count, 0U);
    // The resolution function of a net of a user-defined nettype (IEEE
    // 1800-2023 6.6.7), a SystemVerilog program the update commit runs the
    // same way.
    std::vector<std::uint8_t> nettype_program(process_count, 0U);
    for (const auto& signal : signals_) {
        for (const auto& driver : signal.vhdl_conversion_drivers) {
            if (driver.program < process_count) {
                resolution_program[driver.program] = 1U;
            }
        }
        const auto& resolver = signal.vhdl_resolver;
        if (!resolver) {
            continue;
        }
        if (resolver->process < process_count) {
            resolution_program[resolver->process] = 1U;
            nettype_program[resolver->process]
                = resolver->systemverilog_nettype ? 1U : 0U;
        }
        for (const auto& variant : resolver->variants) {
            if (variant.process < process_count) {
                resolution_program[variant.process] = 1U;
            }
        }
        if (resolver->driving_resolver
            && resolver->driving_resolver->process < process_count) {
            resolution_program[resolver->driving_resolver->process] = 1U;
        }
    }
    // The driver of an implicit signal (S'DELAYED, S'TRANSACTION, S'STABLE,
    // S'QUIET; IEEE 1076-2019 16.2.4): a SystemVerilog-domain process that
    // is not initialized and runs whenever its prefix changes.
    const auto implicit_signal_driver = [](const ProcessProgramView& view) {
        return view.scheduling_domain() == ProcessSchedulingDomain::systemverilog
            && !view.initialize() && !view.postponed() && !view.observed()
            && !view.reactive() && !view.final()
            && view.origin() == support::GeneratedObjectOrigin::implicit_driver;
    };
    // The driver of S'DELAYED(T) (IEEE 1076-2019 16.2.4) copies its prefix
    // into the implicit signal as `S'DELAYED(T) <= transport S after T`: it
    // reads the prefix, projects the value and waits. The implicit signal is
    // then an ordinary VHDL signal that a member writes through a projected
    // transaction, which the kernel holds (StaticKernel::projected_edit).
    const auto delayed_copy_driver = [&](const ProcessProgramView& view) {
        if (!implicit_signal_driver(view)) {
            return false;
        }
        const auto& operations = view.operations();
        if (operations.size() != 4U) {
            return false;
        }
        Operation scratch;
        const auto* read = operation_get_if<ReadSignal>(
            &operations.expanded_ref(0U, scratch));
        if (read == nullptr) {
            return false;
        }
        const auto value = read->destination;
        const auto* project = operation_get_if<WriteProjected>(
            &operations.expanded_ref(1U, scratch));
        return project != nullptr && project->source == value
            && project->mode == ProjectedDelayMode::transport
            && operation_holds<WaitSensitivity>(operations.expanded_ref(2U, scratch))
            && operation_holds<Jump>(operations.expanded_ref(3U, scratch));
    };
    // The driver of the trigger signal of S'STABLE(T) or S'QUIET(T) (IEEE
    // 1076-2019 16.2.4, 14.7.4): after an event (or transaction) on S, a
    // transport waveform of FALSE then TRUE after T, or for T = 0 a toggle
    // one cycle later. The prefix whose events or transactions run it, or
    // nullopt.
    const auto state_trigger_prefix = [&](const ProcessProgramView& view)
        -> std::optional<SignalId> {
        if (!implicit_signal_driver(view)) {
            return std::nullopt;
        }
        const auto sensitivity = view.static_sensitivity();
        const auto& operations = view.operations();
        if (sensitivity.size() != 1U || sensitivity.front().width != 0U
            || (sensitivity.front().edge != EdgeKind::any
                && sensitivity.front().edge != EdgeKind::transaction)
            || operations.size() != 5U || view.driver_regions().size() != 1U) {
            return std::nullopt;
        }
        const auto trigger = view.driver_regions().front().signal;
        Operation scratch;
        const auto& first = operations.expanded_ref(0U, scratch);
        if (operation_holds<LoadConstant>(first)) {
            const auto* second = operation_get_if<LoadConstant>(
                &operations.expanded_ref(1U, scratch));
            const auto* waveform = operation_get_if<WriteProjectedWaveform>(
                &operations.expanded_ref(2U, scratch));
            if (second == nullptr || waveform == nullptr
                || waveform->signal.id() != trigger
                || waveform->mode != ProjectedDelayMode::transport) {
                return std::nullopt;
            }
        } else if (const auto* read = operation_get_if<ReadSignal>(&first)) {
            if (read->signal.id() != trigger) {
                return std::nullopt;
            }
            const auto value = read->destination;
            const auto* invert = operation_get_if<UnaryNot>(
                &operations.expanded_ref(1U, scratch));
            if (invert == nullptr || invert->source != value) {
                return std::nullopt;
            }
            const auto inverted = invert->destination;
            const auto* write = operation_get_if<WriteProjected>(
                &operations.expanded_ref(2U, scratch));
            if (write == nullptr || write->source != inverted
                || write->signal.id() != trigger || write->delay != 0U
                || write->mode != ProjectedDelayMode::transport) {
                return std::nullopt;
            }
        } else {
            return std::nullopt;
        }
        if (!operation_holds<WaitSensitivity>(operations.expanded_ref(3U, scratch))
            || !operation_holds<Jump>(operations.expanded_ref(4U, scratch))) {
            return std::nullopt;
        }
        return sensitivity.front().signal;
    };
    // A VHDL process whose container registers are all kernel rank-1 arrays
    // with run-time index ranges that only KOp::shaped operations name
    // (REPLAN R7 S1c, static_kernel_shaped_containers_only): the delta-mode
    // tiers take it, the kernel holding its arrays as bit planes.
    const auto shaped_register_type = [](const auto& types) {
        return [&types](const ContainerRegisterId id) -> const ContainerType* {
            return id < types.size() && static_kernel_detail::native_shaped_type(types[id])
                ? &types[id] : nullptr;
        };
    };
    const auto shaped_containers_only = [&](const ProcessProgramView& view) {
        if (view.container_register_count() == 0U) {
            return false;
        }
        const auto types = process_layout_detail::ProcessLayoutAccess::view(
            view.container_register_types());
        return static_kernel_shaped_containers_only(view.operations(),
            static_cast<std::uint32_t>(view.operations().size()),
            shaped_register_type(types));
    };
    // The first property that keeps a process off the kernel whatever its
    // body, or nullptr; `behavioral` applies the behavioral tier's rules.
    // With `all`, every such property is appended to it (the blockers
    // census).
    const auto flag_rejection = [&](const ProcessProgramView& view,
                                    const bool vhdl,
                                    const bool behavioral,
                                    std::vector<const char*>* all
                                    = nullptr) -> const char* {
        const char* first = nullptr;
        const auto hit = [&](const char* flag) {
            if (first == nullptr) {
                first = flag;
            }
            if (all != nullptr) {
                all->push_back(flag);
            }
            return all == nullptr;
        };
        // A SystemVerilog behavioral member runs in its process's region
        // (IEEE 1800-2023 4.4.2; StaticKernel::ready_thread_in).
        if (view.observed() && (!behavioral || vhdl) && hit("observed")) {
            return first;
        }
        if (view.reactive() && (!behavioral || vhdl) && hit("reactive")) {
            return first;
        }
        // A program's processes end the program, and with the last program
        // the simulation (IEEE 1800-2023 24.7): a SystemVerilog behavioral
        // member through the kernel (StaticKernel::complete_program_member),
        // any other through the host's process records.
        if (view.program_owner() && (!behavioral || vhdl) && hit("program")) {
            return first;
        }
        // A postponed VHDL process is a behavioral member in the postponed
        // region list (IEEE 1076-2019 11.3, 14.7.5.3).
        if (view.postponed() && (!behavioral || !vhdl) && hit("postponed")) {
            return first;
        }
        // A final procedure is a behavioral member only (its body rule is
        // static_kernel_final_operation).
        if (view.final() && (!behavioral || vhdl) && hit("final")) {
            return first;
        }
        // A final procedure does not start at time zero (run_finals). An
        // implicit signal's driver is a VHDL member (it runs, as the host
        // runs it, in the delta after its prefix changes, after the VHDL
        // processes): it waits on its static sensitivity from before time
        // zero, as the reference arms it (Interpreter::start), and runs from
        // its first operation when that wakes it: on any change of its
        // prefix, or on each of its transactions (StaticKernel::
        // wake_transaction_waiters).
        if (!view.initialize() && !view.final()
            && !(behavioral && view.id() < process_count
                && resolution_program[view.id()] != 0U
                && (vhdl || nettype_program[view.id()] != 0U))
            && !(behavioral && vhdl && implicit_signal_driver(view)
                && !view.static_sensitivity().empty())
            && hit("not_initialized")) {
            return first;
        }
        // Package static initializers run once, before time zero, in the
        // host's startup order (IEEE 1800-2023 6.21, 26.3): a SystemVerilog
        // behavioral member runs one at its startup action (its body rule
        // is static_kernel_startup_operation).
        if (startup_initializer_phase(view.startup_phase())
            && (!behavioral || vhdl)
            && hit("package_static_initializer")) {
            return first;
        }
        // A unidirectional switch (a MOS gate; IEEE 1800-2023 28.7) is a
        // SystemVerilog behavioral member: the host resolves its source's
        // strength, which its output takes (Impl::set_driver), and wakes it
        // when a driver of the source changes (StaticKernel::
        // wake_switch_reader). A bidirectional one is the host's switch
        // network.
        const bool unidirectional_switch = view.switch_source()
            && view.switch_target() && !view.switch_bidirectional();
        if ((view.switch_source() || view.switch_target()
                || view.switch_control() || view.switch_bidirectional()
                || view.switch_resistive())
            && !(behavioral && !vhdl && unidirectional_switch)
            && hit("switch")) {
            return first;
        }
        // A driver with a drive strength (IEEE 1800-2023 28.11, 28.14) is
        // a SystemVerilog behavioral member only: its targets stay host
        // signals, whose drivers the host resolves by strength.
        if (view.drive_strength() != DriveStrength { } && (!behavioral || vhdl)
            && hit("drive_strength")) {
            return first;
        }
        if (behavioral) {
            if (!view.static_trigger_regions().empty()
                && hit("static_trigger_regions")) {
                return first;
            }
            // Behavioral threads keep their registers and strings in the
            // member's reference-format files, of any value kind (a
            // SystemVerilog process's registers hold nine-valued values
            // across a port to a VHDL std_logic signal); their container
            // registers follow the container rule.
            if (std::ranges::any_of(view.static_sensitivity(),
                    [&](const Sensitivity& entry) {
                        return entry.signal >= signal_count
                            || (signals_[entry.signal].event_variable
                                && (entry.edge != EdgeKind::any
                                    || !fixed_event(entry.signal)));
                    })
                && hit("event_sensitivity")) {
                return first;
            }
            return first;
        }
        if (view.string_register_count() != 0U && hit("string_register")) {
            return first;
        }
        if (vhdl && view.container_register_count() != 0U && !shaped_containers_only(view)
            && hit("vhdl_container_register")) {
            return first;
        }
        if (!vhdl
            && std::ranges::any_of(view.register_value_kinds(),
                [](const ValueKind kind) { return kind != ValueKind::logic4; })
            && hit("register_kind")) {
            return first;
        }
        if (view.operations().size() < 2U && hit("trivial")) {
            return first;
        }
        return first;
    };
    // The blockers census (FSIM_PROFILE_KERNEL_BLOCKERS): every flag and
    // every unsupported operation kind of a process the behavioral tiers
    // reject, so the hosted work can be ranked by what it closes.
    const bool blockers_census = census
        && std::getenv("FSIM_PROFILE_KERNEL_BLOCKERS") != nullptr;
    const auto report_blockers = [&](const ProcessProgramView& view,
                                     const bool vhdl, const char* reason) {
        std::vector<const char*> flags;
        static_cast<void>(flag_rejection(view, vhdl, true, &flags));
        std::set<std::string> unsupported;
        const auto& operations = view.operations();
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            const auto operation = operations.expanded(op);
            if (!(vhdl ? static_kernel_vhdl_behavioral_operation_supported(operation)
                       : static_kernel_behavioral_operation_supported(operation))) {
                unsupported.insert(operation_type_name(operation));
            }
        }
        std::cerr << "fsim-profile: static-kernel-blockers vhdl=" << vhdl
                  << " reason=" << reason << " flags=";
        for (std::size_t entry = 0U; entry < flags.size(); ++entry) {
            std::cerr << (entry == 0U ? "" : ",") << flags[entry];
        }
        std::cerr << " ops=";
        bool comma = false;
        for (const auto& name : unsupported) {
            std::cerr << (comma ? "," : "") << name;
            comma = true;
        }
        std::cerr << " process=" << view.name() << '\n';
    };
    std::vector<std::uint8_t> alias_signal(signal_count, 0U);
    for (const auto& family : graph.signal_alias_families()) {
        if (family.proxy < signal_count) {
            alias_signal[family.proxy] = 1U;
        }
    }
    for (const auto& alias : container_signal_aliases_) {
        if (alias.signal < signal_count) {
            alias_signal[alias.signal] = 1U;
        }
    }
    for (const auto& alias : container_element_signal_aliases_) {
        if (alias.signal < signal_count) {
            alias_signal[alias.signal] = 1U;
        }
    }
    for (const auto& alias : container_aggregate_signal_aliases_) {
        if (alias.signal < signal_count) {
            alias_signal[alias.signal] = 1U;
        }
    }

    // A shared subprogram program (InvokeSubprogram, gate BF P1) runs in the
    // kernel as a member of its own that the invoking thread runs to its
    // ReturnSubprogram (StaticKernel::invoke_subprogram). The kernel takes
    // a program whose operations a thread of the invoking language runs
    // (a VHDL subprogram's program is invoked from VHDL processes, a
    // SystemVerilog subroutine's from SystemVerilog ones), that only reads
    // signals (with no sensitivity of its own; a wait suspends the invoking
    // thread inside it, StaticKernel::invoke_boundary); and so
    // does every program it invokes. Its container registers, and the
    // invoking member's that an invocation copies, are reference-format
    // values (StaticKernel::plan_reference_containers).
    // (By program and invoking language: [2 * id + vhdl].)
    std::vector<std::uint8_t> subprogram_state(2U * subprograms_.size(), 0U);
    const auto subprogram_check = [&](const auto& self,
                                      const SubprogramId id,
                                      const bool vhdl) -> bool {
        if (id >= subprograms_.size()) {
            return false;
        }
        // 1: being checked (a recursive invocation takes the outer
        // verdict), 2: supported, 3: not.
        auto& state = subprogram_state[2U * id + (vhdl ? 1U : 0U)];
        if (state != 0U) {
            return state != 3U;
        }
        state = 1U;
        const auto& program = subprograms_[id];
        // Its container registers stay reference-format, fresh at each
        // activation (StaticKernel::add_subprogram_members).
        // (A program with window registers, REPLAN R4 static link, takes
        // them as copies in the kernel: StaticKernel::add_subprogram_members.)
        const char* refused = nullptr;
        const auto count = program.operations.size();
        std::size_t at = 0U;
        for (; at < count && refused == nullptr; ++at) {
            Operation expanded_scratch;
            const auto& operation = program.operations.expanded_ref(at, expanded_scratch);
            refused = !(vhdl ? static_kernel_vhdl_behavioral_operation_supported(operation)
                             : static_kernel_behavioral_operation_supported(operation))
                ? "operation"
                // A SystemVerilog member with assertion operations runs on
                // the operation tier (see above); a program's would not.
                : !vhdl && static_kernel_assertion_operation(operation) ? "assertion"
                // (A file operation runs on the program's registers through
                // the reference's run_file, as a behavioral member's.)
                : branch_target_outside(operation, count) ? "branch_target"
                : [&] {
                      const auto* call = operation_get_if<Call>(&operation);
                      return call != nullptr
                          && (call->target >= count || call->return_target >= count);
                  }() ? "call_target"
                : visit_operation([&](const auto& value) -> const char* {
                      using T = std::decay_t<decltype(value)>;
                      if constexpr (operation_group_contains_v<T,
                                        SignalOperationGroup>) {
                          // A read of a signal's value or attribute, or a
                          // VHDL shared variable's blocking write (the
                          // lowering admits no other): a thread reads or
                          // writes it where it is, with no sensitivity of
                          // its own.
                          if constexpr (requires { value.signal; }) {
                              using Field = std::decay_t<decltype(value.signal)>;
                              if constexpr (std::is_same_v<Field,
                                                ::fsim::runtime::simir::SignalRef>) {
                                  // A contextual program's slot (REPLAN R3
                                  // step 4): a current-value read (4a), a
                                  // history attribute (4b) or an
                                  // assignment (4d), bound per activation
                                  // (StaticKernel::bind_activation).
                                  if (value.signal.is_slot()) {
                                      if constexpr (std::is_same_v<T, ReadSignal>) {
                                          return value.kind == SignalReadKind::current
                                                  && value.ticks == 1U && !value.clock
                                                  && !value.gate
                                              ? nullptr : "contextual_signal";
                                      } else if constexpr (std::is_same_v<T, SignalEvent>
                                          || std::is_same_v<T, SignalActive>
                                          || std::is_same_v<T, SignalLastValue>
                                          || std::is_same_v<T, SignalLastEvent>
                                          || std::is_same_v<T, SignalLastActive>) {
                                          return nullptr;
                                      } else if constexpr (std::is_same_v<T, WriteProjected>
                                          || std::is_same_v<T, WriteProjectedSlice>
                                          || std::is_same_v<T, WriteProjectedDynamicSlice>
                                          || std::is_same_v<T, WriteProjectedWaveform>
                                          || std::is_same_v<T, WriteProjectedWaveformSlice>
                                          || std::is_same_v<T,
                                              WriteProjectedWaveformDynamicSlice>) {
                                          // An assignment (step 4d, any
                                          // delay mechanism and waveform
                                          // 4d-2): it edits the invoking
                                          // process's driver of the actual
                                          // (StaticKernel::projected_write).
                                          return nullptr;
                                      }
                                      return "contextual_signal";
                                  }
                              }
                              if constexpr (::fsim::runtime::simir::is_signal_field_v<Field>) {
                                  return ::fsim::runtime::simir::signal_field_id(value.signal) < signal_count ? nullptr
                                                                     : "signal";
                              }
                          }
                          return std::is_same_v<T, ReadSimulationTime> ? nullptr
                                                                       : "signal";
                      } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                          // A contextual callee's slots are bound per
                          // activation (REPLAN R3 step 4a); its operands are
                          // the invoking body's signals or slots.
                          for (const auto ref : value.signals) {
                              if (!ref.is_slot() && ref.id() >= signal_count) {
                                  return "signal";
                              }
                          }
                          // (Its container slots, REPLAN R4, are bound per
                          // activation too: StaticKernel::invoke_subprogram.)
                          return !self(self, value.callee, vhdl) ? "callee" : nullptr;
                      } else {
                          return nullptr;
                      }
                  }, operation);
        }
        if (refused != nullptr && plan_profile) {
            std::cerr << "fsim-kernel-plan: subprogram refused id=" << id
                      << " reason=" << refused;
            if (at != 0U && at <= count) {
                Operation expanded_scratch;
                std::cerr << " kind=" << operation_type_name(
                    program.operations.expanded_ref(at - 1U, expanded_scratch));
            }
            std::cerr << " name=" << program.name << '\n';
        }
        state = refused == nullptr ? 2U : 3U;
        return refused == nullptr;
    };
    const auto subprogram_supported = [&](const SubprogramId id, const bool vhdl) {
        return subprogram_check(subprogram_check, id, vhdl);
    };
    // The VHDL programs a delta-mode member may invoke (REPLAN R7 S6a): the
    // kernel takes them (subprogram_check) and every activation returns to
    // the invoking member in the same step: neither they nor a program they
    // invoke waits, stops, halts, assigns a signal, recurses, or takes
    // signal or container slots. (Computed before the classify workers read
    // it.)
    std::vector<std::uint8_t> returning_programs(subprograms_.size(), 0U);
    {
        // 0 unvisited, 1 being checked (a recursive invocation: refused), 2
        // returns, 3 not.
        std::vector<std::uint8_t> state(subprograms_.size(), 0U);
        const auto returns = [&](const auto& self, const SubprogramId id) -> bool {
            if (id >= state.size() || state[id] == 1U) {
                return false;
            }
            if (state[id] != 0U) {
                return state[id] == 2U;
            }
            state[id] = 1U;
            bool ok = subprogram_supported(id, true);
            const auto& operations = subprograms_[id].operations;
            // A runtime check's halt after its failure report never runs
            // (static_kernel_halt_after_failure) unless a branch reaches it
            // or 2019 mode may disable failures (IEEE 1076-2019 16.5.6), as
            // in a process (unreachable_halt).
            std::vector<std::uint8_t> targeted;
            const bool failures_end = subprograms_[id].language_standard != "2019";
            if (ok && failures_end) {
                targeted.assign(operations.size(), 0U);
                const auto mark = [&](const std::size_t target) {
                    if (target < targeted.size()) {
                        targeted[target] = 1U;
                    }
                };
                for (std::size_t at = 0U; at < operations.size(); ++at) {
                    Operation scratch;
                    visit_operation([&](const auto& value) {
                        using T = std::decay_t<decltype(value)>;
                        if constexpr (std::is_same_v<T, Jump>) {
                            mark(value.target);
                        } else if constexpr (std::is_same_v<T, Branch>) {
                            mark(value.when_true);
                            mark(value.when_false);
                        } else if constexpr (std::is_same_v<T, Call>) {
                            mark(value.target);
                            mark(value.return_target);
                        }
                    }, operations.expanded_ref(at, scratch));
                }
            }
            const auto unreachable_halt = [&](const std::size_t at) {
                if (!failures_end || at == 0U || targeted[at] != 0U) {
                    return false;
                }
                Operation before_scratch;
                Operation scratch;
                return static_kernel_halt_after_failure(
                    operations.expanded_ref(at - 1U, before_scratch),
                    operations.expanded_ref(at, scratch));
            };
            std::size_t refused_at = 0U;
            for (std::size_t at = 0U; at < operations.size() && ok; ++at) {
                refused_at = at + 1U;
                Operation scratch;
                ok = visit_operation([&](const auto& value) -> bool {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                        return value.signals.empty() && value.containers.empty()
                            && self(self, value.callee);
                    } else if constexpr (operation_group_contains_v<T, SignalOperationGroup>) {
                        return std::is_same_v<T, ReadSignal> || std::is_same_v<T, SignalEvent>
                            || std::is_same_v<T, SignalActive>
                            || std::is_same_v<T, SignalLastValue>
                            || std::is_same_v<T, SignalLastEvent>
                            || std::is_same_v<T, SignalLastActive>
                            || std::is_same_v<T, ReadSimulationTime>;
                    } else {
                        if constexpr (std::is_same_v<T, Halt>) {
                            return unreachable_halt(at);
                        } else {
                            return !(std::is_same_v<T, WaitFor>
                                || std::is_same_v<T, WaitForever> || std::is_same_v<T, WaitOn>
                                || std::is_same_v<T, WaitSensitivity>
                                || std::is_same_v<T, Pause> || std::is_same_v<T, Stop>);
                        }
                    }
                }, operations.expanded_ref(at, scratch));
            }
            if (!ok && plan_profile) {
                std::cerr << "fsim-kernel-plan: program not returning id=" << id << " name="
                          << subprograms_[id].name;
                if (refused_at <= operations.size() && refused_at != 0U) {
                    Operation scratch;
                    std::cerr << " op=" << refused_at - 1U << " kind="
                              << operation_type_name(
                                     operations.expanded_ref(refused_at - 1U, scratch));
                } else {
                    std::cerr << " (not kernel-supported)";
                }
                std::cerr << '\n';
            }
            state[id] = ok ? 2U : 3U;
            return ok;
        };
        for (SubprogramId id = 0U; id < returning_programs.size(); ++id) {
            returning_programs[id] = returns(returns, id) ? 1U : 0U;
        }
    }
    // The shared programs a port association's conversion function or type
    // conversion (IEEE 1076-2019 6.5.7.1) may invoke in the kernel: it
    // returns to the conversion in the same pass (returning_programs) and
    // neither it nor a program it invokes reads or writes a signal, so the
    // conversion's result is a function of its source's value alone, as the
    // inline conversion's is (static_kernel_conversion_operation; the
    // kernel's pass refreshes only the mirrors its own body reads,
    // StaticKernel::run_resolver).
    std::vector<std::uint8_t> conversion_programs(subprograms_.size(), 0U);
    {
        // 0 unvisited, 1 being checked (recursion: refused), 2 pure, 3 not.
        std::vector<std::uint8_t> state(subprograms_.size(), 0U);
        const auto pure = [&](const auto& self, const SubprogramId id) -> bool {
            if (id >= state.size() || state[id] == 1U) {
                return false;
            }
            if (state[id] != 0U) {
                return state[id] == 2U;
            }
            state[id] = 1U;
            bool ok = returning_programs[id] != 0U;
            const auto& operations = subprograms_[id].operations;
            for (std::size_t at = 0U; at < operations.size() && ok; ++at) {
                Operation scratch;
                const auto& operation = operations.expanded_ref(at, scratch);
                if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
                    ok = invoke->signals.empty() && invoke->containers.empty()
                        && self(self, invoke->callee);
                } else {
                    // No signal operation at all: a conversion's callee reads
                    // no signal (and a contextual program's slots, REPLAN R3,
                    // have no signal id to test).
                    ok = !visit_operation([](const auto& value) {
                             using T = std::decay_t<decltype(value)>;
                             return operation_group_contains_v<T,
                                 SignalOperationGroup>;
                         }, operation)
                        && (operation_holds<ReturnSubprogram>(operation)
                            || static_kernel_conversion_operation(
                                operation, std::span<const SignalId> { }));
                }
            }
            state[id] = ok ? 2U : 3U;
            return ok;
        };
        for (SubprogramId id = 0U; id < conversion_programs.size(); ++id) {
            conversion_programs[id] = pure(pure, id) ? 1U : 0U;
        }
    }
    // An operation of a conversion program: static_kernel_conversion_operation,
    // or an invocation of a conversion_programs program with no signal or
    // container slots.
    const auto conversion_operation = [&](const Operation& operation,
                                          std::span<const SignalId> sources,
                                          const std::optional<SignalId> target) {
        if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
            return invoke->signals.empty() && invoke->containers.empty()
                && invoke->callee < conversion_programs.size()
                && conversion_programs[invoke->callee] != 0U;
        }
        return static_kernel_conversion_operation(operation, sources, target);
    };
    const auto delta_invocation = [&](const Operation& operation) {
        const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
        return invoke != nullptr && invoke->signals.empty() && invoke->containers.empty()
            && invoke->callee < returning_programs.size()
            && returning_programs[invoke->callee] != 0U;
    };

    stage("pre_classify");
    // 1. Classify member candidates.
    std::vector<std::optional<Candidate>> candidates(process_count);
    std::vector<std::vector<ContainerObjectId>> container_uses(process_count);
    // The container objects a shared body names outside ReadContainerObject
    // (the one alternative whose object is an instance field), and the
    // positions of its ReadContainerObject operations.
    struct BodyContainerUses {
        std::vector<ContainerObjectId> objects;
        std::vector<std::uint32_t> reads;
    };
    SharedBodyOperationScan wait_operations { [](const Operation& operation) {
        return operation_holds<WaitSensitivity>(operation);
    } };
    // Each process is classified on the --jobs threads: a worker writes only
    // the process's own candidate, container uses and census reason.
    const auto classify_workers = support::parallel_workers(process_count);
    std::vector<std::unordered_map<const void*, BodyContainerUses>>
        worker_body_container_uses(classify_workers);
    std::vector worker_wait_operations(classify_workers, wait_operations);
    support::parallel_for(process_count,
        [&](const std::size_t worker, const std::size_t index) {
        const auto& view = views[index];
        if (!view.valid()) {
            return;
        }
        const auto& operations = view.operations();
        const auto count = operations.size();
        // Stored operations (canonical or overridden) answer every question
        // below except instance fields, which only ReadContainerObject's
        // object and signal operands carry; those are expanded or remapped.
        if (operations.has_operation_overrides()) {
            for (std::size_t op = 0U; op < count; ++op) {
                const auto& stored = operations[op];
                if (operation_holds<ReadContainerObject>(stored)) {
                    collect_container_objects(
                        operations.expanded(op), container_uses[index]);
                } else {
                    collect_container_objects(stored, container_uses[index]);
                }
            }
        } else {
            auto [body, inserted]
                = worker_body_container_uses[worker].try_emplace(operations.body_identity());
            if (inserted) {
                for (std::size_t op = 0U; op < count; ++op) {
                    const auto& stored = operations[op];
                    if (operation_holds<ReadContainerObject>(stored)) {
                        body->second.reads.push_back(
                            static_cast<std::uint32_t>(op));
                    } else {
                        collect_container_objects(
                            stored, body->second.objects);
                    }
                }
            }
            container_uses[index] = body->second.objects;
            for (const auto op : body->second.reads) {
                collect_container_objects(
                    operations.expanded(op), container_uses[index]);
            }
        }
        std::ranges::sort(container_uses[index]);
        container_uses[index].erase(std::unique(container_uses[index].begin(),
            container_uses[index].end()), container_uses[index].end());
        const bool vhdl = view.scheduling_domain()
            != ProcessSchedulingDomain::systemverilog;
        if (access.debug) {
            // Debugger plan: no comb/seq/once shape. Every process is
            // classified by the behavioral tiers below (a resumable thread
            // that can stop at any debug point) or stays hosted.
            return;
        }
        // A host-access object is reached through reference-format
        // registers, which only behavioral members hold; so is a sparse
        // array the kernel keeps, whose elements have no fixed offsets.
        if (!vhdl && std::ranges::any_of(container_uses[index],
                [&](const ContainerObjectId object) {
                    return (object < host_access_objects.size()
                               && host_access_objects[object] != 0U)
                        || (kernel_dynamic(object)
                            && container_objects_[object]
                                   .initial_value.type.sparse);
                })) {
            return;
        }
        if (const char* flag = flag_rejection(view, vhdl, false)) {
            reject(index, flag);
            return;
        }
        Candidate member;
        member.process = static_cast<ProcessId>(index);
        member.vhdl = vhdl;
        const auto& sensitivity = view.static_sensitivity();
        std::optional<std::size_t> wait;
        bool shape_ok = true;
        worker_wait_operations[worker].visit_stored(operations,
            [&](const std::size_t op, const Operation&) {
                if (wait) {
                    shape_ok = false;
                }
                wait = op;
            });
        if (!shape_ok) {
            reject(index, "shape_waits");
            return;
        }
        const auto loop_jump = [&](const std::size_t op) {
            if (op >= count) {
                return false;
            }
            const auto* jump = operation_get_if<Jump>(&operations[op]);
            return jump != nullptr && jump->target == 0U;
        };
        // A runtime check's halt after its failure report never runs
        // (static_kernel_halt_after_failure) unless a branch reaches it.
        std::optional<std::vector<std::uint8_t>> targeted;
        const auto unreachable_halt = [&](const std::size_t op) {
            // In 2019 mode std.env may disable failures (IEEE 1076-2019
            // 16.5.6), so the halt can run.
            if (!vhdl || op == 0U || view.language_standard() == "2019"
                || !static_kernel_halt_after_failure(
                    operations[op - 1U], operations[op])) {
                return false;
            }
            if (!targeted) {
                targeted.emplace(count, 0U);
                const auto mark = [&](const std::size_t target) {
                    if (target < count) {
                        (*targeted)[target] = 1U;
                    }
                };
                for (std::size_t at = 0U; at < count; ++at) {
                    visit_operation([&](const auto& value) {
                        using T = std::decay_t<decltype(value)>;
                        if constexpr (std::is_same_v<T, Jump>) {
                            mark(value.target);
                        } else if constexpr (std::is_same_v<T, Branch>) {
                            mark(value.when_true);
                            mark(value.when_false);
                        } else if constexpr (std::is_same_v<T, Call>) {
                            mark(value.target);
                            mark(value.return_target);
                        }
                    }, operations[at]);
                }
            }
            return (*targeted)[op] == 0U;
        };
        // Structural operations excluded from the supported-operation check.
        std::size_t structural_a = count;
        std::size_t structural_b = count;
        // A SystemVerilog body that calls functions runs them expanded in
        // place (static_kernel_inline_calls); its callees follow the loop
        // jump.
        std::optional<StaticKernelInlinedProgram> inlined;
        const auto inline_calls = [&](const std::size_t at_wait,
                                      const std::size_t at_jump) {
            if (vhdl || std::ranges::none_of(std::views::iota(std::size_t { 0 }, count),
                    [&](const std::size_t op) {
                        return operation_holds<Call>(operations[op]);
                    })) {
                return false;
            }
            std::vector<Operation> expanded;
            expanded.reserve(count);
            for (std::size_t op = 0U; op < count; ++op) {
                expanded.push_back(operations.expanded(op));
            }
            inlined = static_kernel_inline_calls(expanded,
                static_cast<std::uint32_t>(at_wait), static_cast<std::uint32_t>(at_jump));
            return inlined.has_value();
        };
        if (vhdl) {
            // A VHDL process with one static wait W runs from operation 0 to
            // W at initialization; each activation resumes at W + 1 and runs
            // until it reaches W again. A process without sensitivity runs
            // once to its halt.
            if (sensitivity.empty()) {
                std::optional<std::size_t> halt;
                for (std::size_t op = 0U; op < count && shape_ok; ++op) {
                    if (const auto* value = operation_get_if<Halt>(&operations[op]);
                        value != nullptr && !unreachable_halt(op)) {
                        shape_ok = !halt && !value->program_exit;
                        halt = op;
                    }
                }
                if (wait || !halt || !shape_ok) {
                    reject(index, "shape_vhdl_once");
                    return;
                }
                member.kind = 2U;
                member.body_begin = 0U;
                member.body_end = static_cast<std::uint32_t>(*halt);
                structural_a = *halt;
            } else {
                const bool any = std::ranges::all_of(sensitivity,
                    [](const Sensitivity& entry) {
                        return entry.edge == EdgeKind::any;
                    });
                const bool edges = std::ranges::all_of(sensitivity,
                    [](const Sensitivity& entry) {
                        return entry.edge == EdgeKind::posedge
                            || entry.edge == EdgeKind::negedge
                            || entry.edge == EdgeKind::rising
                            || entry.edge == EdgeKind::falling;
                    });
                if (!wait || *wait + 1U >= count || !(any || edges)
                    || std::ranges::any_of(sensitivity,
                        [&](const Sensitivity& entry) {
                            return entry.signal >= signal_count;
                        })) {
                    reject(index, "shape_vhdl_sensitivity");
                    return;
                }
                member.kind = any ? 0U : 1U;
                member.run_at_start = *wait != 0U;
                member.body_begin = static_cast<std::uint32_t>(*wait + 1U);
                member.body_end = static_cast<std::uint32_t>(*wait);
                member.sensitivity = sensitivity;
                structural_a = *wait;
            }
        } else if (sensitivity.empty()) {
            const auto* halt = operation_get_if<Halt>(&operations[count - 1U]);
            if (wait || halt == nullptr || halt->program_exit) {
                reject(index, "shape_once");
                return;
            }
            member.kind = 2U;
            member.body_begin = 0U;
            member.body_end = static_cast<std::uint32_t>(count - 1U);
            structural_a = count - 1U;
        } else {
            if (!wait) {
                reject(index, "shape_no_wait");
                return;
            }
            const bool any = std::ranges::all_of(sensitivity,
                [](const Sensitivity& entry) {
                    return entry.edge == EdgeKind::any;
                });
            const bool edges = std::ranges::all_of(sensitivity,
                [](const Sensitivity& entry) {
                    return entry.edge == EdgeKind::posedge
                        || entry.edge == EdgeKind::negedge
                        || entry.edge == EdgeKind::rising
                        || entry.edge == EdgeKind::falling;
                });
            // SystemVerilog bodies end at the loop jump. VHDL subprogram
            // bodies may follow it and are reached only through Call.
            if (*wait != 0U && any && loop_jump(*wait + 1U)
                && (vhdl || *wait == count - 2U || inline_calls(*wait, *wait + 1U))) {
                member.kind = 0U;
                member.run_at_start = true;
                member.body_begin = 0U;
                member.body_end = static_cast<std::uint32_t>(*wait);
                member.exit_alt = static_cast<std::uint32_t>(*wait + 1U);
                structural_a = *wait;
                structural_b = *wait + 1U;
            } else if (*wait == 0U && (any || edges)) {
                std::size_t jump = 1U;
                while (jump < count && !loop_jump(jump)) {
                    ++jump;
                }
                if (jump == count
                    || (!vhdl && jump != count - 1U && !inline_calls(0U, jump))) {
                    reject(index, "shape_loop");
                    return;
                }
                member.kind = any ? 0U : 1U;
                member.body_begin = 1U;
                member.body_end = static_cast<std::uint32_t>(jump);
                member.exit_alt = 0U;
                structural_a = 0U;
                structural_b = jump;
            } else {
                reject(index, "shape_wait");
                return;
            }
            if (std::ranges::any_of(sensitivity, [&](const Sensitivity& entry) {
                    return entry.signal >= signal_count;
                })) {
                reject(index, "shape_sensitivity");
                return;
            }
            member.sensitivity = sensitivity;
        }
        bool supported = true;
        std::size_t unsupported_at = count;
        if (inlined) {
            // The expanded program replaces the stored one: its operations
            // are expanded, so their signals need no remapping.
            const auto wait_first = inlined->exit_alt == 0U;
            const auto inlined_a = wait_first ? 0U : inlined->body_end;
            const auto inlined_b = wait_first ? inlined->body_end : inlined->exit_alt;
            const auto inlined_count = inlined->operations.size();
            for (std::size_t op = 0U; op < inlined_count && supported; ++op) {
                if (op == inlined_a || op == inlined_b) {
                    continue;
                }
                const auto& operation = inlined->operations[op];
                supported = (static_kernel_operation_supported(operation)
                                || (member.kind == 1U
                                    && static_kernel_sequential_operation_supported(
                                        operation)))
                    && !branch_target_outside(operation, inlined_count);
                if (supported) {
                    visit_operation([&](const auto& value) {
                        if constexpr (requires { value.signal; }) {
                            if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                                supported = ::fsim::runtime::simir::signal_field_id(value.signal) < signal_count;
                            }
                        }
                    }, operation);
                }
            }
            // The stored callee code is checked as expanded above.
            structural_a = structural_b = count;
            if (!supported && census && rejection[index].empty()) {
                rejection[index] = "inlined_operation";
            }
        }
        // Its kernel arrays' operations (flag_rejection admitted them).
        const bool shaped_members = vhdl && shaped_containers_only(view);
        const auto shaped_types = process_layout_detail::ProcessLayoutAccess::view(
            view.container_register_types());
        const auto shaped_type = shaped_register_type(shaped_types);
        for (std::size_t op = 0U; op < count && supported && !inlined; ++op) {
            if (op == structural_a || op == structural_b) {
                continue;
            }
            unsupported_at = op;
            const auto& operation = operations[op];
            const bool overridden = &operation != operations.data() + op;
            supported = (vhdl ? static_kernel_vhdl_operation_supported(operation)
                                  || unreachable_halt(op)
                                  || delta_invocation(operation)
                                  || (shaped_members
                                      && static_kernel_shaped_member_operation(
                                          operation, shaped_type))
                              : static_kernel_operation_supported(operation)
                                  || (member.kind == 1U
                                      && static_kernel_sequential_operation_supported(
                                          operation)))
                && !branch_target_outside(operation, count);
            if (supported) {
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (requires { value.signal; }) {
                        if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                            supported = (overridden ? ::fsim::runtime::simir::signal_field_id(value.signal)
                                                    : operations.signal(::fsim::runtime::simir::signal_field_id(value.signal)))
                                < signal_count;
                        }
                    }
                    if constexpr (std::is_same_v<T, Call>) {
                        supported = value.target < count
                            && value.return_target < count;
                    }
                }, operation);
            }
        }
        if (!supported) {
            if (census && rejection[index].empty()) {
                rejection[index] = unsupported_at < count
                    ? "operation:"
                        + operation_type_name(operations.expanded(unsupported_at))
                    : std::string { "operation" };
            }
            return;
        }
        candidates[index] = std::move(member);
        if (census) {
            rejection[index].clear();
        }
    });
    stage("classify_loop");
    // The container registers of a behavioral member: arrays bound to design
    // memories or protected-type state (ReadContainerObject), used directly
    // (the kernel gives each private register its own storage) and saved by
    // automatic frames. Returns the reason the kernel cannot hold them, or
    // nullptr.
    // Members also hold registers in reference format
    // (static_kernel_dynamic_container_registers; a VHDL member's are those
    // its reference operations name, such as access values, IEEE 1076-2019
    // 5.4): their ReadContainerObject copies the object's value and their
    // WriteContainerObject writes it, as the reference's do. An object of
    // another shape than the arena's is a host object (never kernel
    // storage): the reference reads it from the signals its elements alias
    // and a write through the host changes them. Those signals stay host
    // signals (container_aliased below), and the kernel rescans its inputs
    // after a write. A family's leaves qualify only as host_family_ok says.
    // `dynamic_written` receives the host objects written.
    // A slice-alias view (an array slice connected to a port) is reached
    // through the host with its root object (slice_alias_root), whose
    // storage it is.
    const auto slice_alias_root = [&](ContainerObjectId object) {
        while (object < container_objects_.size()
            && container_objects_[object].slice_alias) {
            object = container_objects_[object].slice_alias->object;
        }
        return object;
    };
    // A forced value hides the driver's (IEEE 1800-2023 10.6.2); a port
    // segment force reaches nets by another name, so any force in the design
    // turns the mirroring of host signals and the ownership of undriven
    // actuals off.
    const bool forces = std::ranges::any_of(
        std::views::iota(std::size_t { 0U }, process_count),
        [&](const std::size_t index) {
            if (!views[index].valid()) {
                return false;
            }
            const auto& operations = views[index].operations();
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                const auto& operation = operations[op];
                if (operation_get_if<ForceSignalSlice>(&operation) != nullptr
                    || operation_get_if<ReleaseSignalSlice>(&operation) != nullptr) {
                    return true;
                }
            }
            return false;
        });
    // A signal the kernel never mirrors as a sole writer's update
    // (sole_writer_inputs below): the design forces, every signal is a host
    // signal (SystemC), its resolution is not a single driver's value, or
    // its drivers are several processes or have a drive strength. Its kernel
    // readers wake when the host commits it, as host readers do.
    const auto never_sole_writer = [&](const SignalId signal) {
        if (signal >= signal_count) {
            return false;
        }
        if (forces || host_all) {
            return true;
        }
        const auto& info = signals_[signal];
        if (!(info.resolution == ResolutionKind::none
                || (info.resolution == ResolutionKind::sv_wire
                    && !info.implicit_driver && !info.charge_strength))) {
            return true;
        }
        const auto& writers = graph_signals[signal].writers;
        return writers.empty()
            || std::ranges::any_of(writers, [&](const auto& writer) {
                   return writer.process != writers.front().process
                       || writer.process >= process_count
                       || views[writer.process].drive_strength() != DriveStrength { };
               });
    };
    // A family (an unpacked net array whose elements are signals, IEEE
    // 1800-2023 7.4) reached through the host keeps its leaves and proxy
    // host signals that the kernel does not mirror (container_aliased); the
    // host access is exact only where none of them would be mirrored
    // anyway, or the members' delta order of the leaves' updates changes.
    // BD2 E1 R2: the families of each object, built once per plan.
    std::unordered_map<ContainerObjectId,
        std::vector<const RegionSignalAliasFamilyDescriptor*>>
        alias_families_of_object;
    for (const auto& family : graph.signal_alias_families()) {
        alias_families_of_object[family.object].push_back(&family);
    }
    const auto host_family_ok = [&](const ContainerObjectId object) {
        const auto found = alias_families_of_object.find(object);
        const bool family_ok = found == alias_families_of_object.end()
            || std::ranges::all_of(found->second,
                [&](const RegionSignalAliasFamilyDescriptor* const family) {
                    return never_sole_writer(family->proxy)
                        && std::ranges::all_of(family->leaves,
                            [&](const auto& leaf) {
                                return never_sole_writer(leaf.signal);
                            });
                });
        return family_ok;
    };
    const auto host_container_ok = [&](const ContainerObjectId object) {
        const auto root = slice_alias_root(object);
        return object < container_objects_.size()
            && root < container_objects_.size()
            && host_family_ok(object) && host_family_ok(root);
    };
    // Container objects a member writes through the host (see below), and
    // those it reads through the host.
    std::vector<std::uint8_t> host_container_object(container_objects_.size(), 0U);
    std::vector<std::uint8_t> host_read_object(container_objects_.size(), 0U);
    const auto container_rule = [&](const auto& view, const bool vhdl,
                                    std::set<ContainerObjectId>* dynamic_written
                                    = nullptr) -> const char* {
        const auto& operations = view.operations();
        const auto count = operations.size();
        const auto types = process_layout_detail::ProcessLayoutAccess::view(
            view.container_register_types());
        const auto dynamic = static_kernel_dynamic_container_registers(count,
            [&](const std::size_t op) -> const Operation& {
                return operations[op];
            },
            types, vhdl ? nullptr : &host_access_objects,
            [&](const RegisterId reg) {
                return vhdl
                    && process_layout_detail::ProcessLayoutAccess::copy_at_or(
                           view.register_value_kinds(), reg, ValueKind::logic4)
                        != ValueKind::logic4;
            });
        const auto is_dynamic = [&](const ContainerRegisterId id) {
            return id < dynamic.size() && dynamic[id] != 0U;
        };
        // Why a reference-format register cannot reach an object: another
        // type, or signal alias structure the host access does not keep.
        const auto dynamic_object_reason = [&](const ContainerObjectId object,
                                               const ContainerRegisterId reg) {
            return object >= container_objects_.size() || reg >= types.size()
                    || !(container_objects_[object].initial_value.type == types[reg])
                ? "dynamic_container_type" : "dynamic_container_alias";
        };
        // An object of the arena's shape is kernel storage (container_uses
        // keeps it); another is a host object outside alias families.
        const auto dynamic_object_ok = [&](const ContainerObjectId object,
                                           const ContainerRegisterId reg) {
            if (object >= container_objects_.size() || reg >= types.size()
                || !(container_objects_[object].initial_value.type == types[reg])) {
                return false;
            }
            if ((static_kernel_arena_container_type(types[reg])
                    || kernel_dynamic(object))
                && host_access_objects[object] == 0U) {
                return true;
            }
            return host_container_ok(object);
        };
        std::set<ContainerRegisterId> bound_containers;
        std::set<ContainerRegisterId> private_containers;
        // Registers an element write targets.
        std::set<ContainerRegisterId> written_containers;
        // Registers element values move through (ContainerRead destinations,
        // ContainerWrite sources), with the container each moves to or from.
        std::set<std::pair<ContainerRegisterId, RegisterId>> element_registers;
        // Whole-register copies (CopyContainerRegister) between arrays of
        // one shape, and whether the next operation writes the destination
        // back to the memory it is bound to.
        struct ContainerCopy {
            ContainerRegisterId destination { };
            ContainerRegisterId source { };
            std::optional<ContainerObjectId> written_back;
        };
        std::vector<ContainerCopy> container_copies;
        // Registers bound to each design memory, and whole writes of a
        // register to a memory: the kernel supports the write-back of a
        // binding to its own memory (the $readmem lowering, a protected
        // method's update of its state) and the blocking write of a private
        // array of the memory's type (a task's output array copied out, IEEE
        // 1800-2023 13.5).
        std::map<ContainerRegisterId, std::set<ContainerObjectId>> binding_objects;
        struct ObjectWrite {
            ContainerObjectId object { };
            ContainerRegisterId source { };
            bool plain { };
            bool nonblocking { };
        };
        std::vector<ObjectWrite> object_writes;
        const char* dynamic_reason = nullptr;
        for (std::size_t op = 0U; op < count && dynamic_reason == nullptr; ++op) {
            Operation expanded_scratch;
            const auto& operation = operations.expanded_ref(op, expanded_scratch);
            visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, ReadContainerObject>) {
                    if (is_dynamic(value.destination)) {
                        if (!dynamic_object_ok(design_object(value.object), value.destination)) {
                            dynamic_reason = dynamic_object_reason(
                                design_object(value.object), value.destination);
                        }
                        return;
                    }
                    bound_containers.insert(value.destination);
                    binding_objects[value.destination].insert(design_object(value.object));
                } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                    // An element write of a host object (a dynamic array,
                    // queue or associative array of the design, IEEE
                    // 1800-2023 7.5-7.10, or a host-access array), through
                    // the host: blocking now, nonblocking from its NBA
                    // region (Impl::write_object_element).
                    if (!vhdl && design_object(value.object) < container_objects_.size()
                        && ((!static_kernel_arena_container_type(
                                    container_objects_[design_object(value.object)].initial_value.type)
                                && !kernel_dynamic(design_object(value.object)))
                            || host_access_objects[design_object(value.object)] != 0U)) {
                        if (!host_container_ok(design_object(value.object))) {
                            dynamic_reason = "dynamic_container_alias";
                        } else if (value.transaction_signal) {
                            dynamic_reason = "dynamic_container_transaction";
                        } else if (dynamic_written != nullptr) {
                            dynamic_written->insert(design_object(value.object));
                        }
                    }
                } else if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                    // A string element write of a host object (a string
                    // container is never kernel storage), through the host:
                    // blocking now, nonblocking from its NBA region
                    // (Impl::write_object_string_element).
                    if (vhdl || design_object(value.object) >= container_objects_.size()
                        || static_kernel_arena_container_type(
                            container_objects_[design_object(value.object)].initial_value.type)
                        || !host_container_ok(design_object(value.object))) {
                        dynamic_reason = "dynamic_container_alias";
                    } else if (dynamic_written != nullptr) {
                        dynamic_written->insert(design_object(value.object));
                    }
                } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                    // $fread into an array register: private storage (or
                    // a binding's copy of its memory), filled whole.
                    if (value.target_kind == FileBinaryTargetKind::container_register
                        && !is_dynamic(value.target)) {
                        private_containers.insert(value.target);
                        written_containers.insert(value.target);
                    }
                } else if constexpr (std::is_same_v<T, LoadMemory>) {
                    // A reference-format register loads or writes as the
                    // reference's does.
                    if (is_dynamic(value.target)) {
                        if (vhdl) {
                            dynamic_reason = "dynamic_container_load";
                        }
                        return;
                    }
                    private_containers.insert(value.target);
                } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
                    if (is_dynamic(value.source)) {
                        // A nonblocking write of a host object goes through
                        // the host's NBA region (Impl::write_object); one of
                        // a kernel array stages its elements for the kernel's.
                        const bool host = (!static_kernel_arena_container_type(
                                types[value.source])
                                && !kernel_dynamic(design_object(value.object)))
                            || (design_object(value.object) < host_access_objects.size()
                                && host_access_objects[design_object(value.object)] != 0U);
                        if (!dynamic_object_ok(design_object(value.object), value.source)) {
                            dynamic_reason = dynamic_object_reason(
                                design_object(value.object), value.source);
                        } else if (value.transaction_signal) {
                            dynamic_reason = "dynamic_container_transaction";
                        } else if (dynamic_written != nullptr && host) {
                            dynamic_written->insert(design_object(value.object));
                        }
                        return;
                    }
                    object_writes.push_back({ design_object(value.object), value.source,
                        !value.transaction_signal, value.nonblocking });
                } else if constexpr (std::is_same_v<T, ContainerRead>) {
                    if (is_dynamic(value.source)) {
                        return;
                    }
                    if (value.string_index) {
                        dynamic_reason = "container_string_index";
                        return;
                    }
                    private_containers.insert(value.source);
                    element_registers.emplace(value.source, value.destination);
                } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                    if (is_dynamic(value.target)) {
                        return;
                    }
                    if (value.string_index || value.associative_default) {
                        dynamic_reason = "container_string_index";
                        return;
                    }
                    private_containers.insert(value.target);
                    written_containers.insert(value.target);
                    element_registers.emplace(value.target, value.source);
                } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                    if (is_dynamic(value.destination)) {
                        // Both are (the copy connects them), of one type.
                        if (!(value.destination < types.size()
                                && value.source < types.size()
                                && types[value.destination] == types[value.source])) {
                            dynamic_reason = "container_copy_shape";
                        }
                        return;
                    }
                    private_containers.insert(value.destination);
                    private_containers.insert(value.source);
                    std::optional<ContainerObjectId> written_back;
                    if (op + 1U < count) {
                        const auto next = operations.expanded(op + 1U);
                        if (const auto* write
                            = operation_get_if<WriteContainerObject>(&next);
                            write != nullptr
                            && write->source == value.destination
                            && !write->nonblocking
                            && !write->transaction_signal) {
                            written_back = design_object(write->object);
                        }
                    }
                    container_copies.push_back({ value.destination,
                        value.source, written_back });
                }
            }, operation);
        }
        if (dynamic_reason != nullptr) {
            return dynamic_reason;
        }
        // Private storage must be a fixed packed array. A register both
        // bound and element-written is the reference's copy of its memory
        // (IEEE 1800-2023 7.4, 7.6; IEEE 1076-2019 6.4.2.4): the kernel gives
        // it private storage that each binding copies the memory into, and
        // its write-back copies it out.
        for (const auto id : private_containers) {
            if (bound_containers.contains(id) && !written_containers.contains(id)) {
                continue;
            }
            const bool fixed = id < types.size() && types[id].fixed
                && !types[id].associative && !types[id].vhdl_shaped
                && (types[id].element_kind == ContainerElementKind::Packed
                    || types[id].element_kind == ContainerElementKind::Scalar);
            if (!fixed) {
                return "private_container_shape";
            }
        }
        for (const auto id : written_containers) {
            if (!bound_containers.contains(id)) {
                continue;
            }
            for (const auto object : binding_objects[id]) {
                if (object >= container_objects_.size()
                    || !(container_objects_[object].initial_value.type == types[id])) {
                    return "bound_container_write";
                }
            }
        }
        for (const auto& [object, source, plain, nonblocking] : object_writes) {
            // A nonblocking copy-out (`a <= b`) stages the private array's
            // elements for the NBA region; a binding aliases its memory, so
            // its write-back is blocking only.
            const auto found = binding_objects.find(source);
            const bool write_back = !nonblocking && found != binding_objects.end()
                && found->second.size() == 1U
                && *found->second.begin() == object;
            const bool copy_out = plain && found == binding_objects.end()
                && source < types.size() && object < container_objects_.size()
                && types[source] == container_objects_[object].initial_value.type
                && types[source].fixed && !types[source].sparse;
            if (!write_back && !copy_out) {
                return "container_object_write";
            }
        }
        // A copy keeps the reference semantics between registers of
        // identical type (the reference requires the same type, IEEE
        // 1800-2023 7.6); its source may be bound to a design memory (an
        // array argument copied in, 13.5). The reference copies into a
        // binding's own copy of its memory and stores it at the write-back;
        // the kernel's binding aliases the memory, so a bound destination
        // needs the write-back of the binding to its one memory as the next
        // operation (a static task's array argument, 13.5).
        for (const auto& [destination, source, written_back] : container_copies) {
            const auto bound = binding_objects.find(destination);
            const bool published = written_back
                && bound != binding_objects.end()
                && bound->second.size() == 1U
                && *bound->second.begin() == *written_back;
            if ((bound_containers.contains(destination) && !published)
                || destination >= types.size() || source >= types.size()
                || !(types[destination] == types[source])
                || types[destination].sparse
                || types[destination].vhdl_shaped) {
                return "container_copy_shape";
            }
        }
        if (vhdl) {
            // A kernel array whose type has nine-valued elements (IEEE
            // 1076-2019 16.7) holds them with their 'U' and weak masks at any
            // width (ContainerType::logic9_elements,
            // StaticKernel::Container::element_planes; I6-2-B3); one of
            // another type holds two-plane (Logic4) elements, so nine-valued
            // ones stay on the host, as do arrays with run-time ranges.
            const auto four_planes = [](const ContainerType& type) {
                return type.logic9_elements && type.element_width >= 1U
                    && static_kernel_arena_container_type(type);
            };
            for (const auto& [container, reg] : element_registers) {
                if (container < types.size() && four_planes(types[container])) {
                    continue;
                }
                if (process_layout_detail::ProcessLayoutAccess::copy_at_or(
                        view.register_value_kinds(), reg, ValueKind::logic4)
                    != ValueKind::logic4) {
                    return "container_value_kind";
                }
            }
            for (const auto& [id, objects] : binding_objects) {
                for (const auto object : objects) {
                    if (object >= container_objects_.size()) {
                        return "container_value_kind";
                    }
                    const auto& value = container_objects_[object].initial_value;
                    const bool nine_valued = four_planes(value.type)
                        && id < types.size() && four_planes(types[id]);
                    if (value.type.vhdl_shaped
                        || (!nine_valued
                            && std::ranges::any_of(value.elements,
                                [](const runtime::PackedLogic4& element) {
                                    return element.is_logic9();
                                }))) {
                        return "container_value_kind";
                    }
                }
            }
            for (const auto& write : object_writes) {
                if (write.object >= container_objects_.size()
                    || container_objects_[write.object].initial_value.type.vhdl_shaped) {
                    return "container_value_kind";
                }
            }
        }
        return nullptr;
    };
    // Objects a behavioral member reaches only through reference-format
    // registers need no kernel ownership; those written stay host objects.
    // Rebuilds the member's container uses without them and returns, per
    // operation, whether it writes a host object (`systemverilog`: the
    // registers the member holds in reference format by type and for
    // host-access objects; static_kernel_dynamic_container_registers).
    const auto host_object_uses = [&](const auto& view, const std::size_t index,
                                      const std::set<ContainerObjectId>& dynamic_written,
                                      const bool systemverilog) {
        const auto& operations = view.operations();
        const auto count = operations.size();
        std::vector<std::uint8_t> host_container_write(count, 0U);
        const auto types = process_layout_detail::ProcessLayoutAccess::view(
            view.container_register_types());
        const auto dynamic = static_kernel_dynamic_container_registers(
            count,
            [&](const std::size_t op) -> const Operation& {
            return operations[op];
        },
            types, systemverilog ? &host_access_objects : nullptr,
            [&](const RegisterId reg) {
                return !systemverilog
                    && process_layout_detail::ProcessLayoutAccess::copy_at_or(
                           view.register_value_kinds(), reg, ValueKind::logic4)
                        != ValueKind::logic4;
            });
        const auto is_dynamic = [&](const ContainerRegisterId id) {
            return id < dynamic.size() && dynamic[id] != 0U;
        };
        // A reference-format register bound to, or written to, a host
        // object (dynamic or host-access).
        const auto host_object = [&](const ContainerObjectId object,
                                     const ContainerRegisterId reg) {
            return is_dynamic(reg)
                && ((!static_kernel_arena_container_type(types[reg])
                        && !kernel_dynamic(object))
                    || (object < host_access_objects.size()
                        && host_access_objects[object] != 0U));
        };
        for (std::size_t op = 0U; op < count; ++op) {
            Operation expanded_scratch;
            const auto& operation = operations.expanded_ref(op, expanded_scratch);
            if (const auto* write = operation_get_if<ContainerWrite>(&operation)) {
                host_container_write[op] = is_dynamic(write->target);
            } else if (const auto* object
                = operation_get_if<WriteContainerObject>(&operation)) {
                host_container_write[op] = host_object(design_object(object->object), object->source);
            } else if (const auto* element
                = operation_get_if<WriteContainerObjectElement>(&operation)) {
                host_container_write[op] = dynamic_written.contains(element->object);
            } else if (const auto* string_element
                = operation_get_if<WriteContainerObjectString>(&operation)) {
                host_container_write[op] = dynamic_written.contains(string_element->object);
            }
        }
        auto& uses = container_uses[index];
        const bool rebuild = !dynamic_written.empty()
            || std::ranges::any_of(dynamic,
                [](const std::uint8_t value) { return value != 0U; });
        if (rebuild) {
            uses.clear();
        }
        for (std::size_t op = 0U; rebuild && op < count; ++op) {
            Operation expanded_scratch;
            const auto& operation = operations.expanded_ref(op, expanded_scratch);
            if (const auto* bind = operation_get_if<ReadContainerObject>(&operation);
                bind != nullptr && host_object(design_object(bind->object), bind->destination)) {
                // A slice view reads its root's elements (slice_alias_root).
                for (const auto object : { design_object(bind->object), slice_alias_root(design_object(bind->object)) }) {
                    if (object < host_read_object.size()) {
                        host_read_object[object] = 1U;
                    }
                }
                continue;
            }
            if (const auto* write = operation_get_if<WriteContainerObject>(&operation);
                write != nullptr && host_object(design_object(write->object), write->source)) {
                continue;
            }
            if (const auto* element
                = operation_get_if<WriteContainerObjectElement>(&operation);
                element != nullptr && dynamic_written.contains(element->object)) {
                continue;
            }
            if (const auto* string_element
                = operation_get_if<WriteContainerObjectString>(&operation);
                string_element != nullptr
                && dynamic_written.contains(string_element->object)) {
                continue;
            }
            collect_container_objects(operation, uses);
        }
        std::ranges::sort(uses);
        uses.erase(std::unique(uses.begin(), uses.end()), uses.end());
        for (const auto object : dynamic_written) {
            for (const auto selected : { object, slice_alias_root(object) }) {
                if (selected < host_container_object.size()) {
                    host_container_object[selected] = 1U;
                }
            }
        }
        return host_container_write;
    };
    // Behavioral members: SystemVerilog testbench processes that run as
    // resumable kernel threads (plan §3.5). FSIM_STATIC_KERNEL_BEHAVIORAL=0
    // keeps them on the host.
    stage("classify");
    if (const char* behavioral = std::getenv("FSIM_STATIC_KERNEL_BEHAVIORAL");
        behavioral == nullptr || std::string_view { behavioral } != "0") {
        for (std::size_t index = 0U; index < process_count; ++index) {
            const auto& view = views[index];
            if (candidates[index] || !view.valid()
                || view.scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog) {
                continue;
            }
            // The behavioral tier is the general one: its reason replaces
            // the static tiers'.
            if (const char* flag = flag_rejection(view, false, true)) {
                if (census) {
                    rejection[index] = std::string { "behavioral_" } + flag;
                }
                if (blockers_census) {
                    report_blockers(view, false, flag);
                }
                continue;
            }
            const auto& operations = view.operations();
            const auto count = operations.size();
            Candidate member;
            member.process = static_cast<ProcessId>(index);
            member.kind = behavioral_kind;
            member.run_at_start = true;
            member.body_begin = 0U;
            member.body_end = static_cast<std::uint32_t>(count);
            member.sensitivity = view.static_sensitivity();
            bool supported = count != 0U;
            std::size_t failed_at = count;
            const char* failed_reason = "";
            for (std::size_t op = 0U; op < count && supported; ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                failed_at = op;
                if (!static_kernel_behavioral_operation_supported(operation)) {
                    supported = false;
                    failed_reason = "operation";
                    break;
                }
                // A contextual program (signal slots, REPLAN R3) runs with
                // its slots bound per activation (step 4a) when its slot
                // operations are the kernel's (subprogram_check).
                if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                    invoke != nullptr
                    && !subprogram_supported(invoke->callee, false)) {
                    supported = false;
                    failed_reason = invoke->signals.empty()
                        ? "invoked_subprogram" : "invoked_contextual_subprogram";
                    break;
                }
                if (branch_target_outside(operation, count)) {
                    supported = false;
                    failed_reason = "branch_target";
                    break;
                }
                failed_reason = "operand";
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (requires { value.signal; }) {
                        if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                            supported = supported && ::fsim::runtime::simir::signal_field_id(value.signal) < signal_count;
                        }
                    }
                    if constexpr (std::is_same_v<T, Call>) {
                        supported = supported && value.target < count
                            && value.return_target < count;
                    } else if constexpr (std::is_same_v<T, Fork>) {
                        supported = supported
                            && std::ranges::all_of(value.branches,
                                [&](const InstructionIndex branch) {
                                    return branch < count;
                                });
                    } else if constexpr (std::is_same_v<T, WaitOn>) {
                        for (std::size_t entry = 0U;
                             entry < value.signals.size() && supported; ++entry) {
                            const auto signal = value.signals[entry].id();
                            const auto edge = value.edges.empty()
                                ? EdgeKind::any : value.edges[entry];
                            // A vector's edge is its least significant
                            // bit's (IEEE 1800-2023 9.4.2), bit 0 of the
                            // signal's own slot or input.
                            supported = signal < signal_count
                                && (!signals_[signal].event_variable
                                    || (edge == EdgeKind::any
                                        && fixed_event(signal)))
                                && (edge == EdgeKind::any
                                    // A wait on S'TRANSACTION: the kernel
                                    // wakes it from the signal's history.
                                    || edge == EdgeKind::transaction
                                    || ((edge == EdgeKind::posedge
                                            || edge == EdgeKind::negedge)
                                        && signals_[signal].initial_value.width()
                                            != 0U));
                            if (supported) {
                                member.waited.push_back(signal);
                                if (edge != EdgeKind::any) {
                                    member.edge_waited.push_back(signal);
                                }
                            }
                        }
                    } else if constexpr (std::is_same_v<T, EventArrayElement>) {
                        // A wait on the element a run-time index selects
                        // may wait on any of them (IEEE 1800-2023 7.4.6,
                        // 9.4.2): the host activates the kernel when one
                        // is triggered.
                        if (value.operation == EventArrayOperation::wait) {
                            for (const auto signal : signal_ids(value.elements)) {
                                supported = supported && signal < signal_count;
                                if (supported) {
                                    member.waited.push_back(signal);
                                }
                            }
                        }
                    }
                }, operation);
            }
            for (std::size_t op = 0U; supported && view.final() && op < count;
                 ++op) {
                if (!static_kernel_final_operation(operations[op])) {
                    supported = false;
                    failed_at = op;
                    failed_reason = "final_body";
                }
            }
            for (std::size_t op = 0U; supported
                 && startup_initializer_phase(view.startup_phase())
                 && op < count; ++op) {
                if (!static_kernel_startup_operation(operations[op])) {
                    supported = false;
                    failed_at = op;
                    failed_reason = "package_static_initializer_body";
                }
            }
            std::set<ContainerObjectId> dynamic_written;
            // Container writes that change a reference-format register or a
            // host object (the planner keeps written objects on the host):
            // none notifies a kernel reader.
            std::vector<std::uint8_t> host_container_write(count, 0U);
            // Without container registers or objects both container passes
            // find nothing: no reason, no written object, no uses to rebuild.
            const bool container_free = container_uses[index].empty()
                && view.container_register_count() == 0U;
            if (supported && !container_free) {
                if (const char* reason
                    = container_rule(view, false, &dynamic_written)) {
                    supported = false;
                    failed_at = count;
                    failed_reason = reason;
                }
            }
            if (supported && !container_free) {
                host_container_write
                    = host_object_uses(view, index, dynamic_written, true);
            }
            // A region member runs outside the kernel's rounds: it writes
            // host signals (marked below), blocking assignments committed at
            // once and updates staged from its own region; its fork
            // children run in its region (the reference's queue_active_
            // current), and a constant delay resumes it there. It neither
            // waits #0, forces, disables nor writes design memories and
            // kernel containers (host_container_write).
            // A register no ReadContainerObject binds holds the member's
            // private array (container_rule): writing its elements touches
            // no design memory.
            std::set<ContainerRegisterId> bound_registers;
            const bool region_view = region_member(view);
            if (region_view) {
                for (std::size_t op = 0U; op < count; ++op) {
                    Operation expanded_scratch;
                    const auto& operation = operations.expanded_ref(op, expanded_scratch);
                    if (const auto* bind
                        = operation_get_if<ReadContainerObject>(&operation)) {
                        bound_registers.insert(bind->destination);
                    }
                }
            }
            for (std::size_t op = 0U; supported && op < count
                 && region_view; ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                const bool denied = visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, WriteContainerObjectElement>
                        || std::is_same_v<T, WriteContainerObjectString>
                        || std::is_same_v<T, WriteContainerObject>) {
                        if (host_container_write[op] == 0U
                            && design_object(value.object) < container_objects_.size()
                            && host_access_objects[design_object(value.object)] == 0U
                            && host_container_ok(design_object(value.object))) {
                            region_written_objects.push_back(design_object(value.object));
                        }
                        return true;
                    }
                    if constexpr (std::is_same_v<T, WaitFor>) {
                        // A delay resumes the thread in its region at the
                        // later time (Impl::queue_at), a #0 in this time
                        // step's Inactive region; a Postponed process's #0
                        // waits for the next delta instead.
                        (void)value;
                        return view.postponed();
                    }
                    if constexpr (std::is_same_v<T, ContainerWrite>) {
                        return bound_registers.contains(value.target);
                    }
                    return std::is_same_v<T, WriteAfter>
                        || std::is_same_v<T, WriteAfterSlice>
                        || std::is_same_v<T, WriteAfterDynamicSlice>
                        || std::is_same_v<T, WriteAfterDynamicPartSlice>
                        || std::is_same_v<T, WriteDelayed>
                        || std::is_same_v<T, WriteInertial>
                        || std::is_same_v<T, WriteInertialSlice>
                        || std::is_same_v<T, WriteNetDelay>
                        || std::is_same_v<T, ForceSignalSlice>
                        || std::is_same_v<T, ReleaseSignalSlice>
                        || std::is_same_v<T, DisableBlock>
                        || std::is_same_v<T, LoadMemory>
                        || std::is_same_v<T, FileBinaryRead>
                        || std::is_same_v<T, FileReadLine>
                        || std::is_same_v<T, FileErrorStatus>
                        || std::is_same_v<T, FileScan>;
                }, operation);
                if (denied && host_container_write[op] == 0U) {
                    supported = false;
                    failed_at = op;
                    failed_reason = "region_operation";
                }
            }
            if (!supported && census) {
                rejection[index] = std::string { "behavioral_" } + failed_reason
                    + (failed_at < count
                            ? ":" + operation_type_name(
                                  operations.expanded(failed_at))
                            : std::string { });
                if (blockers_census) {
                    report_blockers(view, member.vhdl, rejection[index].c_str());
                }
            }
            if (supported) {
                candidates[index] = std::move(member);
                if (census) {
                    rejection[index].clear();
                }
            } else if (plan_profile) {
                std::cerr << "fsim-kernel-plan: behavioral rejected process="
                          << view.name() << " op=" << failed_at
                          << " reason=" << failed_reason;
                if (failed_at < count) {
                    std::cerr << " kind="
                              << operation_type_name(
                                     operations.expanded(failed_at));
                }
                std::set<std::string> unsupported;
                for (std::size_t op = 0U; op < count; ++op) {
                    const auto operation = operations.expanded(op);
                    if (!static_kernel_behavioral_operation_supported(
                            operation)) {
                        unsupported.insert(operation_type_name(operation));
                    }
                }
                for (const auto& name : unsupported) {
                    std::cerr << " unsupported=" << name;
                }
                std::cerr << '\n';
            }
        }
    }
    // VHDL behavioral members: processes that fail the static VHDL shapes
    // (wait for, wait on, wait until, several waits, waits in procedures,
    // bare wait) run as resumable kernel threads (IEEE 1076-2019 11.3,
    // 10.2). Their signal assignments are the delta-mode ones: queued in the
    // thread's round and applied in the round's update phase (14.7.3.4); a
    // wait resumes in the delta after the event or timeout (14.7.5.3). Any
    // operation outside the supported set keeps the process on the host (and,
    // through the vhdl_partial rule, the whole VHDL design).
    // FSIM_STATIC_KERNEL_VHDL_BEHAVIORAL=0 disables this tier.
    stage("sv_behavioral");
    if (const char* behavioral = std::getenv("FSIM_STATIC_KERNEL_BEHAVIORAL");
        behavioral == nullptr || std::string_view { behavioral } != "0") {
        const char* vhdl_text = std::getenv("FSIM_STATIC_KERNEL_VHDL_BEHAVIORAL");
        const bool vhdl_enabled
            = vhdl_text == nullptr || std::string_view { vhdl_text } != "0";
        // By the refused operation types: the count, an example process with
        // its delta-stage reason, and the types' names.
        struct ThreadReason {
            std::size_t count { };
            std::string example;
            std::string example_reason;
            std::string kinds;
        };
        std::map<std::vector<std::type_index>, ThreadReason> thread_reasons;
        for (std::size_t index = 0U; vhdl_enabled && index < process_count;
             ++index) {
            const auto& view = views[index];
            if (candidates[index] || !view.valid()
                || (view.scheduling_domain()
                        == ProcessSchedulingDomain::systemverilog
                    && !implicit_signal_driver(view))) {
                continue;
            }
            if (const char* flag = flag_rejection(view, true, true)) {
                if (census) {
                    rejection[index] = std::string { "behavioral_" } + flag;
                }
                if (blockers_census) {
                    report_blockers(view, true, flag);
                }
                continue;
            }
            const auto& operations = view.operations();
            const auto count = operations.size();
            Candidate member;
            member.process = static_cast<ProcessId>(index);
            member.kind = behavioral_kind;
            member.vhdl = true;
            member.run_at_start = false;
            member.start_waiting = implicit_signal_driver(view);
            member.body_begin = 0U;
            member.body_end = static_cast<std::uint32_t>(count);
            const auto& sensitivity = view.static_sensitivity();
            bool supported = count != 0U;
            std::size_t failed_at = count;
            const char* failed_reason = "";
            // The implicit wait of a sensitivity list: a thread's waiter
            // filters an any-edge entry by its bit range and an edge entry
            // (a `rising_edge(clk)` process narrowed to the edge it tests)
            // by the transition of the signal's first bit.
            for (const auto& entry : sensitivity) {
                if (entry.signal >= signal_count
                    || alias_signal[entry.signal] != 0U
                    || (entry.edge != EdgeKind::any && entry.offset != 0U)) {
                    supported = false;
                    failed_reason = "sensitivity";
                    break;
                }
            }
            member.sensitivity = sensitivity;
            for (std::size_t op = 0U; op < count && supported; ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                failed_at = op;
                if (!static_kernel_vhdl_behavioral_operation_supported(
                        operation)) {
                    supported = false;
                    failed_reason = "operation";
                    break;
                }
                // A contextual program (signal slots, REPLAN R3) runs with
                // its slots bound per activation (step 4a) when its slot
                // operations are the kernel's (subprogram_check).
                if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                    invoke != nullptr
                    && !subprogram_supported(invoke->callee, true)) {
                    supported = false;
                    failed_reason = invoke->signals.empty()
                        ? "invoked_subprogram" : "invoked_contextual_subprogram";
                    break;
                }
                if (branch_target_outside(operation, count)) {
                    supported = false;
                    failed_reason = "branch_target";
                    break;
                }
                failed_reason = "operand";
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (requires { value.signal; }) {
                        if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                            supported = supported && ::fsim::runtime::simir::signal_field_id(value.signal) < signal_count;
                        }
                    }
                    if constexpr (std::is_same_v<T, Call>) {
                        supported = supported && value.target < count
                            && value.return_target < count;
                    } else if constexpr (std::is_same_v<T, WaitSensitivity>) {
                        supported = supported && !sensitivity.empty();
                    } else if constexpr (std::is_same_v<T, WaitOn>) {
                        for (std::size_t entry = 0U;
                             entry < value.signals.size() && supported; ++entry) {
                            const auto signal = value.signals[entry].id();
                            supported = signal < signal_count
                                && alias_signal[signal] == 0U
                                && !signals_[signal].event_variable;
                            if (supported) {
                                member.waited.push_back(signal);
                            }
                        }
                    }
                }, operation);
            }
            std::set<ContainerObjectId> dynamic_written;
            if (supported && !(container_uses[index].empty()
                    && view.container_register_count() == 0U)) {
                if (const char* reason
                    = container_rule(view, true, &dynamic_written)) {
                    supported = false;
                    failed_at = count;
                    failed_reason = reason;
                } else {
                    (void)host_object_uses(view, index, dynamic_written, false);
                }
            }
            if (!supported && census) {
                rejection[index] = std::string { "behavioral_" } + failed_reason
                    + (failed_at < count
                            ? ":" + operation_type_name(
                                  operations.expanded(failed_at))
                            : std::string { });
                if (blockers_census) {
                    report_blockers(view, member.vhdl, rejection[index].c_str());
                }
            }
            if (supported) {
                candidates[index] = std::move(member);
                if (plan_profile) {
                    // Why the process runs as a thread: the operation types
                    // the delta-mode shapes refuse (waits aside), by set.
                    std::map<std::type_index, std::string> refused;
                    for (std::size_t op = 0U; op < count; ++op) {
                        Operation scratch;
                        const auto& operation = operations.expanded_ref(op, scratch);
                        if (!static_kernel_vhdl_operation_supported(operation)
                            && !operation_holds<WaitSensitivity>(operation)
                            && !operation_holds<Halt>(operation)) {
                            const auto kind = visit_operation([](const auto& typed) {
                                return std::type_index { typeid(typed) };
                            }, operation);
                            refused.try_emplace(kind, operation_type_name(operation));
                        }
                    }
                    std::vector<std::type_index> kinds;
                    std::string names;
                    for (const auto& [kind, name] : refused) {
                        kinds.push_back(kind);
                        names += name + ",";
                    }
                    auto& entry = thread_reasons[std::move(kinds)];
                    if (entry.count++ == 0U) {
                        entry.example = view.name();
                        // The delta stage's own reason (FSIM_PROFILE_PHASES).
                        entry.example_reason = census ? rejection[index] : std::string { };
                        entry.kinds = names.empty() ? "waits" : names;
                    }
                }
                if (census) {
                    rejection[index].clear();
                }
            } else if (plan_profile) {
                std::cerr << "fsim-kernel-plan: vhdl behavioral rejected process="
                          << view.name() << " op=" << failed_at
                          << " reason=" << failed_reason;
                if (failed_at < count) {
                    std::cerr << " kind="
                              << operation_type_name(
                                     operations.expanded(failed_at));
                }
                std::cerr << '\n';
            }
        }
        for (const auto& [kinds, entry] : thread_reasons) {
            std::cerr << "fsim-kernel-plan: vhdl thread refused=" << entry.kinds
                      << " count=" << entry.count << " example=" << entry.example;
            if (!entry.example_reason.empty()) {
                std::cerr << " example_reason=" << entry.example_reason;
            }
            std::cerr << '\n';
        }
    }
    // The placeholder process of a foreign architecture runs no statement:
    // a VHPI program writes its drivers from the host (vhpi_create,
    // vhpi_schedule_transaction; IEEE 1076-2019 20.4.2, 23.6). It is no
    // member, so the signals it drives keep the host's driver values and
    // resolution.
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (candidates[index] && views[index].valid()
            && views[index].name().ends_with(
                vhdl_foreign_architecture_process_suffix)) {
            candidates[index].reset();
            if (census) {
                rejection[index] = "foreign_architecture";
            }
        }
    }
    if (publish_all && deferred_refusal == nullptr
        && std::ranges::any_of(candidates, [](const auto& candidate) {
               return candidate && candidate->vhdl;
           })) {
        // A VHDL member with an opaque process (see publish_all above).
        deferred_refusal = "unknown_dependencies";
        publish_all = false;
    }
    if (deferred_refusal != nullptr) {
        return disable(deferred_refusal);
    }
    stage("vhdl_behavioral");
    // A disable naming a block or task by hierarchical name (IEEE 1800-2023
    // 9.6.2) ends, for the first of its candidate names that a process
    // declares, that interval in every activation of the declaring
    // processes (Impl::disable_named_scope). The kernel does so for its
    // members (StaticKernel::disable_named_scope) and the host for its
    // processes: the disabling process and the declaring ones are members
    // together, or all stay on the host. So are a program's processes, whose
    // last one to end ends the program (IEEE 1800-2023 24.7; StaticKernel::
    // complete_program_member). enforce_process_groups is applied again
    // wherever a later rule drops a candidate.
    struct ProcessGroup {
        const char* reason { };
        std::vector<std::size_t> processes;
    };
    std::vector<ProcessGroup> process_groups;
    const auto enforce_process_groups = [&] {
        bool any = false;
        for (bool changed = true; changed;) {
            changed = false;
            for (const auto& [reason, group] : process_groups) {
                if (std::ranges::all_of(group, [&](const std::size_t index) {
                        return candidates[index].has_value();
                    })) {
                    continue;
                }
                for (const auto index : group) {
                    if (candidates[index]) {
                        if (plan_profile) {
                            std::cerr << "fsim-kernel-plan: rejected process="
                                      << views[index].name()
                                      << " reason=" << reason << '\n';
                        }
                        candidates[index].reset();
                        reject(index, reason);
                        changed = true;
                        any = true;
                    }
                }
            }
        }
        return any;
    };
    {
        // The disable, handle and synchronization body scans run on the
        // --jobs threads, each process's findings in its own slot; the
        // groups are built from them after, in process order.
        struct GroupUses {
            std::vector<std::vector<std::string>> disables;
            bool handle { };
            bool synchronization { };
        };
        SharedBodyOperationScan disable_blocks { [](const Operation& operation) {
            return operation_holds<DisableBlock>(operation);
        } };
        SharedBodyOperationScan handle_operations { [](const Operation& operation) {
            return operation_holds<ProcessSelf>(operation)
                || operation_holds<ProcessStatusQuery>(operation)
                || operation_holds<ProcessAwait>(operation)
                || operation_holds<ProcessKill>(operation)
                || operation_holds<ProcessSuspend>(operation)
                || operation_holds<ProcessResume>(operation)
                || operation_holds<ProcessGetRandState>(operation)
                || operation_holds<ProcessSetRandState>(operation)
                || operation_holds<ProcessSrandom>(operation);
        } };
        SharedBodyOperationScan synchronization_operations {
            [](const Operation& operation) {
                return operation_holds<MailboxCreate>(operation)
                    || operation_holds<MailboxPut>(operation)
                    || operation_holds<MailboxGet>(operation)
                    || operation_holds<MailboxNum>(operation)
                    || operation_holds<SemaphoreCreate>(operation)
                    || operation_holds<SemaphoreGet>(operation)
                    || operation_holds<SemaphorePut>(operation)
                    || operation_holds<DynamicEvent>(operation);
            }
        };
        std::vector<GroupUses> group_uses(process_count);
        const auto group_workers = support::parallel_workers(process_count);
        std::vector worker_disable_blocks(group_workers, disable_blocks);
        std::vector worker_handle_operations(group_workers, handle_operations);
        std::vector worker_synchronization_operations(
            group_workers, synchronization_operations);
        support::parallel_for(process_count,
            [&](const std::size_t worker, const std::size_t index) {
            const auto& view = views[index];
            if (!view.valid()) {
                return;
            }
            auto& uses = group_uses[index];
            worker_disable_blocks[worker].visit(view.operations(),
                [&](std::size_t, const Operation& expanded) {
                if (const auto* statement
                    = operation_get_if<DisableBlock>(&expanded);
                    statement != nullptr && !statement->scopes.empty()) {
                    uses.disables.push_back(statement->scopes);
                }
            });
            worker_handle_operations[worker].visit_stored(view.operations(),
                [&](std::size_t, const Operation&) { uses.handle = true; });
            worker_synchronization_operations[worker].visit_stored(
                view.operations(),
                [&](std::size_t, const Operation&) { uses.synchronization = true; });
        });
        std::vector<std::pair<std::size_t, std::vector<std::string>>> disables;
        for (std::size_t index = 0U; index < process_count; ++index) {
            for (auto& scopes : group_uses[index].disables) {
                disables.emplace_back(index, std::move(scopes));
            }
        }
        // The processes declaring each named interval, as the reference
        // pairs block_entry and block_exit points.
        std::map<std::string, std::set<std::size_t>> declaring;
        for (std::size_t index = 0U; !disables.empty() && index < process_count;
             ++index) {
            const auto& view = views[index];
            if (!view.valid()) {
                continue;
            }
            const auto& operations = view.operations();
            std::vector<std::string> open;
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                const auto* point = operation_get_if<DebugPoint>(&operations[op]);
                if (point == nullptr
                    || (point->kind != DebugPointKind::block_entry
                        && point->kind != DebugPointKind::block_exit)) {
                    continue;
                }
                const auto& actual = operations.debug_point(op, *point);
                const auto& scope = operations.debug_scope(actual.scope).str();
                if (point->kind == DebugPointKind::block_entry) {
                    open.push_back(scope);
                    continue;
                }
                for (auto entry = open.rbegin(); entry != open.rend(); ++entry) {
                    if (*entry == scope) {
                        declaring[scope].insert(index);
                        open.erase(std::next(entry).base());
                        break;
                    }
                }
            }
        }
        for (const auto& [disabler, scopes] : disables) {
            std::vector<std::size_t> group { disabler };
            for (const auto& scope : scopes) {
                if (const auto found = declaring.find(scope);
                    found != declaring.end()) {
                    group.insert(group.end(), found->second.begin(),
                        found->second.end());
                    break;
                }
            }
            if (group.size() > 1U) {
                process_groups.push_back({ "disabled_scope", std::move(group) });
            }
        }
        std::map<std::uint32_t, std::vector<std::size_t>> programs;
        for (std::size_t index = 0U; index < process_count; ++index) {
            const auto& view = views[index];
            if (view.valid() && view.program_owner() && !view.final()) {
                programs[*view.program_owner()].push_back(index);
            }
        }
        for (auto& [owner, group] : programs) {
            if (group.size() > 1U) {
                process_groups.push_back({ "program", std::move(group) });
            }
        }
        // A process handle (IEEE 1800-2023 9.7) names a kernel thread or a
        // host process, never both kinds: the processes that use handles
        // are members together (StaticKernel::handle_record), or all stay
        // on the host.
        std::vector<std::size_t> handle_users;
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (group_uses[index].handle) {
                handle_users.push_back(index);
            }
        }
        if (!handle_users.empty()) {
            process_groups.push_back({ "process_handle", std::move(handle_users) });
        }
        // The waiters of a mailbox, semaphore or dynamic event (IEEE
        // 1800-2023 15.3-15.5) resume in the order the reference queues
        // them only when they all run in one scheduler: the processes that
        // use them are members together, or all stay on the host.
        std::vector<std::size_t> synchronization_users;
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (group_uses[index].synchronization) {
                synchronization_users.push_back(index);
            }
        }
        if (!synchronization_users.empty()) {
            process_groups.push_back(
                { "synchronization", std::move(synchronization_users) });
        }
        static_cast<void>(enforce_process_groups());
    }
    // A SystemC process is neither a member nor a hosted step: its body is
    // native SystemC code that its process executor resumes (S26).
    std::vector<std::uint8_t> systemc_process(process_count, 0U);
    for (const auto& entry : systemc_processes_) {
        if (entry.process < process_count) {
            systemc_process[entry.process] = 1U;
            candidates[entry.process].reset();
            reject(entry.process, "systemc_process");
        }
    }
    // A thread that the scheduler would start one delta late (a process that
    // reads a settling signal and waits only on time, or not at all) starts
    // late in the kernel too, after time zero's continuous assignments and
    // event controls have settled.
    if (std::ranges::any_of(candidates, [](const auto& candidate) {
            return candidate && candidate->kind == behavioral_kind
                && !candidate->vhdl;
        })) {
        const auto late = runtime::simir::systemverilog_late_starters(
            process_count, signal_count,
            [&](const std::size_t id) -> const ProcessProgramView& {
                return views[id];
            },
            [&](const std::size_t id) { return !views[id].valid(); },
            [&](const std::size_t id) {
                return !(candidates[id] && candidates[id]->kind == behavioral_kind
                    && !candidates[id]->vhdl);
            },
            [&](const std::size_t signal) {
                return signals_[signal].resolution != ResolutionKind::none;
            },
            [](const std::size_t) { return false; });
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (candidates[index] && candidates[index]->kind == behavioral_kind
                && !candidates[index]->vhdl) {
                candidates[index]->start_late = late[index];
            }
        }
    }
    // VHDL members follow exact delta semantics, SystemVerilog members the
    // levelized Active-region schedule. A design with both runs one mixed
    // kernel that keeps both schedules (FSIM_STATIC_KERNEL_MIXED=0 instead
    // keeps only the majority language).
    std::size_t vhdl_candidates = 0U;
    std::size_t sv_candidates = 0U;
    stage("groups_disable");
    for (const auto& candidate : candidates) {
        if (candidate) {
            ++(candidate->vhdl ? vhdl_candidates : sv_candidates);
        }
    }
    const char* mixed_text = std::getenv("FSIM_STATIC_KERNEL_MIXED");
    const bool mixed = allow_mixed
        && (mixed_text == nullptr || std::string_view { mixed_text } != "0")
        && vhdl_candidates != 0U && sv_candidates != 0U;
    mixed_planned = mixed;
    // A design without a native member (no candidates of either language)
    // takes the language of its processes: its VHDL processes are hosted
    // (S25a) and its delta semantics are VHDL's (IEEE 1076-2019 14.7.5).
    // The driver of an implicit signal runs in the SystemVerilog scheduling
    // domain but belongs to the VHDL signal it observes, so it counts as
    // VHDL.
    std::size_t vhdl_processes = 0U;
    std::size_t sv_processes = 0U;
    for (const auto& view : views) {
        if (view.valid()) {
            ++(view.scheduling_domain()
                        == ProcessSchedulingDomain::systemverilog
                    && !implicit_signal_driver(view)
                    ? sv_processes
                    : vhdl_processes);
        }
    }
    const bool vhdl_mode = mixed || vhdl_candidates > sv_candidates
        || (vhdl_candidates == 0U && sv_candidates == 0U
            && vhdl_processes > sv_processes);
    for (std::size_t index = 0U; index < process_count; ++index) {
        auto& candidate = candidates[index];
        if (!mixed && candidate && candidate->vhdl != vhdl_mode) {
            candidate.reset();
            reject(index, "language_mode");
        }
        // Assertion members run in the SystemVerilog kernel's regions only.
        if (candidate && (mixed || vhdl_mode) && !candidate->vhdl
            && assertion_member(views[index])) {
            candidate.reset();
            reject(index, "assertion_language_mode");
        }
    }
    static_cast<void>(enforce_process_groups());
    // A module path delays the commit of its destination, measured from the
    // most recent transition of a path source (IEEE 1800-2023 30.4, 30.5).
    // The host applies that delay when the driver of the destination writes
    // it, and finds the source transition only once the source's own update
    // has committed. Path terminals are host signals (host_touched below),
    // and a path source is never a sole-writer input (sole_writer_inputs):
    // a member reading a source wakes only after the host commits its
    // update, as the reference's driver does, so a member may drive a
    // destination.
    std::vector<std::uint8_t> path_destination(signal_count, 0U);
    std::vector<std::uint8_t> path_source(signal_count, 0U);
    for (const auto& path : verilog_specify_paths_) {
        for (const auto& terminal : path.destinations) {
            if (terminal.signal < signal_count) {
                path_destination[terminal.signal] = 1U;
            }
        }
        for (const auto& terminal : path.sources) {
            if (terminal.signal < signal_count) {
                path_source[terminal.signal] = 1U;
            }
        }
    }
    // The programs of live wirings (below): VHDL port routing, whose formal
    // the kernel updates in the VHDL update phase (IEEE 1076-2008 6.5.7.1).
    std::vector<std::uint8_t> wiring_program(process_count, 0U);
    // The programs among them that are conversion functions or type
    // conversions (IEEE 1076-2019 6.5.7.1), not pure routing: behavioral
    // members the kernel runs as it runs a resolution function
    // (StaticKernel::wire_value); the wiring replaces them as writers of its
    // target only.
    std::vector<std::uint8_t> convert_program(process_count, 0U);
    const auto vhdl_written = [&](const SignalId signal) {
        return std::ranges::all_of(graph_signals[signal].writers,
            [&](const auto& writer) {
                return writer.process < process_count
                    && ((candidates[writer.process]
                            && candidates[writer.process]->vhdl)
                        || wiring_program[writer.process] != 0U);
            });
    };

    stage("groups_language");
    // 2. Alias structure: per-element arrays (leaves plus an optional
    // aggregate proxy) and memories stored as one packed signal are owned
    // as units together with their container object.
    const auto object_count = container_objects_.size();
    std::vector<std::vector<SignalId>> element_signals(object_count);
    std::vector<std::uint8_t> element_complete(object_count, 0U);
    // Only an object with an element alias can be complete, so the others
    // keep an empty list (an unaliased list would be all sentinels).
    for (const auto& alias : container_element_signal_aliases_) {
        if (alias.object < object_count
            && element_signals[alias.object].empty()) {
            element_signals[alias.object].assign(
                container_objects_[alias.object].initial_value.elements.size(),
                std::numeric_limits<SignalId>::max());
        }
    }
    for (const auto& alias : container_element_signal_aliases_) {
        if (alias.object < object_count
            && alias.ordinal < element_signals[alias.object].size()) {
            element_signals[alias.object][alias.ordinal] = alias.signal;
        }
    }
    for (std::size_t object = 0U; object < object_count; ++object) {
        element_complete[object] = !element_signals[object].empty()
            && std::ranges::none_of(element_signals[object],
                [](const SignalId signal) {
                    return signal == std::numeric_limits<SignalId>::max();
                })
            ? 1U : 0U;
    }
    std::vector<std::optional<SignalId>> packed_alias(object_count);
    std::vector<std::uint8_t> has_element_alias(object_count, 0U);
    for (const auto& alias : container_signal_aliases_) {
        if (alias.object < object_count) {
            packed_alias[alias.object] = alias.signal;
        }
    }
    for (const auto& alias : container_element_signal_aliases_) {
        if (alias.object < object_count) {
            has_element_alias[alias.object] = 1U;
        }
    }
    std::vector<const RegionSignalAliasFamilyDescriptor*> family_of_object(
        object_count, nullptr);
    std::vector<std::uint8_t> proxy_signal(signal_count, 0U);
    for (const auto& family : graph.signal_alias_families()) {
        if (family.object < object_count) {
            family_of_object[family.object] = &family;
        }
        if (family.proxy < signal_count) {
            proxy_signal[family.proxy] = 1U;
        }
    }
    // Every signal and container is a host object for SystemC, a VCD control
    // operation or a VHDL opaque process.
    const bool host_signals = host_all || observe_all;
    std::vector<std::uint8_t> container_shape_ok(object_count, 0U);
    for (std::size_t object = 0U; object < object_count; ++object) {
        const auto& container = container_objects_[object];
        const auto& type = container.initial_value.type;
        // A sparse array keeps only its written elements on the host
        // (static_kernel_arena_container_type).
        container_shape_ok[object] = !host_signals
            && ((type.fixed && !type.sparse && !type.associative
                    && !container.slice_alias
                    && (type.element_kind == ContainerElementKind::Packed
                        || type.element_kind == ContainerElementKind::Scalar)
                    && !(packed_alias[object] && has_element_alias[object]))
                || (kernel_dynamic(static_cast<ContainerObjectId>(object))
                    && !packed_alias[object] && has_element_alias[object] == 0U)
                // A flat structure variable or fixed array of them that
                // the host bridges to a packed signal (37.17): its leaves
                // are the signal's fields (DynOp::aggregate_unpack, _pack).
                // A net of a user-defined nettype takes its resolution
                // function's value in the update commit (6.6.7), so its
                // object stays the host's.
                || (kernel_dynamic(static_cast<ContainerObjectId>(object))
                    && packed_alias[object] && has_element_alias[object] == 0U
                    && static_kernel_detail::flat_aggregate_type(type)
                    && *packed_alias[object] < signal_count
                    && !signals_[*packed_alias[object]].vhdl_resolver
                    && signals_[*packed_alias[object]].resolution
                        == ResolutionKind::none
                    && signals_[*packed_alias[object]].initial_value.width()
                        == static_kernel_detail::aggregate_bridge_bits(type)))
            ? 1U : 0U;
        if (plan_profile && container_shape_ok[object] == 0U
            && kernel_dynamic(static_cast<ContainerObjectId>(object))) {
            std::cerr << "fsim-kernel-plan: dynamic object=" << container.name
                      << " shape=" << (host_signals ? "host_signals"
                                          : packed_alias[object] ? "packed_alias"
                                                                 : "element_alias")
                      << '\n';
        }
    }
    std::vector<std::uint8_t> vhdl_variable_storage(object_count, 0U);
    for (std::size_t object = 0U; object < object_count; ++object) {
        const auto& value = container_objects_[object].initial_value;
        // Two-plane elements, or nine-valued ones, which the kernel holds
        // with their 'U' and weak masks at any width (four planes,
        // StaticKernel::Container::element_planes; H4 owner 12-15).
        const bool four_planes = value.type.logic9_elements && value.type.fixed
            && !value.type.associative && value.type.element_width >= 1U
            && (value.type.element_kind == runtime::simir::ContainerElementKind::Packed
                || value.type.element_kind == runtime::simir::ContainerElementKind::Scalar);
        vhdl_variable_storage[object] = !packed_alias[object]
                && has_element_alias[object] == 0U && !value.type.vhdl_shaped
                && (four_planes
                    || std::ranges::none_of(value.elements,
                        [](const runtime::PackedLogic4& element) {
                            return element.is_logic9();
                        }))
            ? 1U : 0U;
    }
    std::vector<std::vector<ProcessId>> accessors(object_count);
    for (std::size_t index = 0U; index < process_count; ++index) {
        for (const auto object : container_uses[index]) {
            if (object < object_count) {
                accessors[object].push_back(static_cast<ProcessId>(index));
            }
        }
    }

    // Signals a non-member touches through anything but a current-value
    // read: writes, forces, history and event queries, sampled reads. None
    // of these may target kernel-owned state.
    std::vector<std::uint8_t> host_touched(signal_count, 0U);
    if (host_signals) {
        std::ranges::fill(host_touched, 1U);
    }
    // The wake bits of concurrent assertion monitors (SvaOperation::
    // wake_signal): no process writes them, but the host toggles them at
    // the start of a time step, so the kernel scans them as written inputs.
    std::vector<std::uint8_t> host_deposited(signal_count, 0U);
    stage("alias");
    // A member's delayed, transport or waveform signal assignment keeps its
    // target a host signal, an attribute query its prefix and a force its
    // target: the host holds the projected output waveform of the member's
    // driver, the signal's history and the force (static_kernel_host_signal).
    // A whole signal's history queries stay on the kernel when the signal is
    // a VHDL signal whose every writer is a VHDL member (history_signal): the
    // kernel keeps its events and transactions (StaticKernel::build_histories).
    // The reason a query keeps its signal on the host, or nullptr.
    const auto history_blocker = [&](const SignalId signal,
                                     const std::optional<SignalSelection>& selection)
        -> const char* {
        if (signal >= signal_count) {
            return "range";
        }
        const auto signal_width = static_cast<std::uint32_t>(
            signals_[signal].initial_value.width());
        if (selection
            && (selection->width == 0U || selection->offset > signal_width
                || selection->width > signal_width - selection->offset)) {
            return "selection";
        }
        const auto& node = graph_signals[signal];
        if (node.writes_undeclared) {
            return "undeclared_write";
        }
        if (node.descriptor.external_driver) {
            return "external_driver";
        }
        if ((static_cast<std::uint32_t>(node.observations)
                & static_cast<std::uint32_t>(RegionObservation::mutation
                    | RegionObservation::unknown))
            != 0U) {
            return "observed";
        }
        if (!std::ranges::all_of(node.writers,
                [&](const RegionAccess& writer) {
                    return writer.process < process_count
                        && candidates[writer.process]
                        && candidates[writer.process]->vhdl;
                })) {
            return "writer";
        }
        return nullptr;
    };
    SharedBodyOperationScan host_signal_operations {
        [](const Operation& operation) {
            return static_kernel_host_signal(operation).has_value()
                || static_kernel_history_query(operation).has_value()
                || operation_holds<SvaOperation>(operation)
                || operation_holds<EventArrayElement>(operation)
                || static_kernel_vital_operation(operation);
        }
    };
    // Each candidate's touched signals are collected on the --jobs threads
    // into its own list, then marked in process order.
    std::vector<std::vector<SignalId>> touched_by_process(process_count);
    std::vector<std::vector<std::pair<SignalId, const char*>>> blocked_by_process(
        plan_profile ? process_count : 0U);
    std::vector<std::vector<SignalId>> deposited_by_process(process_count);
    std::vector worker_host_signal_operations(
        support::parallel_workers(process_count), host_signal_operations);
    support::parallel_for(process_count,
        [&](const std::size_t worker, const std::size_t index) {
        if (!candidates[index]) {
            return;
        }
        auto& touched = touched_by_process[index];
        // The host records a signal's transactions (a thread waits on them
        // through it), and an implicit signal's driver updates its signal
        // as the reference's does, from its SystemVerilog domain (IEEE
        // 1076-2019 16.2.4).
        // The driver of the trigger of S'STABLE(T) or S'QUIET(T) is a member
        // when S has a kernel history (its events or transactions wake the
        // member: StaticKernel::history_transaction). A member sensitive to
        // the transactions of S (a sensitivity list with S'TRANSACTION, IEEE
        // 1076-2019 11.3) likewise needs that history; otherwise S stays a
        // host signal.
        const auto toggled = state_trigger_prefix(views[index]);
        const bool toggle_member = toggled && *toggled < signal_count
            && history_blocker(*toggled, std::nullopt) == nullptr;
        for (const auto& entry : candidates[index]->sensitivity) {
            if (entry.edge == EdgeKind::transaction
                && entry.signal < signal_count && !toggle_member
                && history_blocker(entry.signal, std::nullopt) != nullptr) {
                touched.push_back(entry.signal);
            }
        }
        if (implicit_signal_driver(views[index])
            && !delayed_copy_driver(views[index]) && !toggle_member) {
            for (const auto& region : views[index].driver_regions()) {
                if (region.signal < signal_count) {
                    touched.push_back(region.signal);
                }
            }
        }
        // A switch member's source and target: the host resolves the
        // source's strength and drives the target at it (IEEE 1800-2023
        // 28.13; Impl::set_driver).
        for (const auto endpoint : { views[index].switch_source(),
                 views[index].switch_target() }) {
            if (endpoint && *endpoint < signal_count) {
                touched.push_back(*endpoint);
            }
        }
        worker_host_signal_operations[worker].visit(views[index].operations(),
            [&](std::size_t, const Operation& operation) {
            if (const auto target = static_kernel_host_signal(operation);
                target && *target < signal_count) {
                touched.push_back(*target);
            }
            // The events of an array a run-time index selects from: the host
            // keeps their identities and trigger history (IEEE 1800-2023
            // 15.5), as for EventTriggered.
            if (const auto* array = operation_get_if<EventArrayElement>(&operation)) {
                for (const auto signal : signal_ids(array->elements)) {
                    if (signal < signal_count) {
                        touched.push_back(signal);
                    }
                }
            }
            // A VITAL call's signals stay host signals: its kernel helper
            // schedules through the host's drivers and reads the host's
            // history (StaticKernel::run_vital_delay / run_vital_check).
            {
                std::vector<SignalId> vital;
                static_kernel_vital_host_signals(operation, vital);
                for (const auto signal : vital) {
                    if (signal < signal_count) {
                        touched.push_back(signal);
                    }
                }
            }
            if (const auto query = static_kernel_history_query(operation);
                query && query->first < signal_count) {
                if (const auto* blocker
                    = history_blocker(query->first, query->second)) {
                    touched.push_back(query->first);
                    if (plan_profile) {
                        blocked_by_process[index].emplace_back(query->first, blocker);
                    }
                }
            }
            // A monitor's abort net, whose changes the host's commit path
            // follows, and its wake bit, which the host toggles (IEEE
            // 1800-2023 16.12.14; SvaOperation::wake_signal).
            if (const auto* sva = operation_get_if<SvaOperation>(&operation)) {
                if (sva->abort_signal && sva->abort_signal->id() < signal_count) {
                    touched.push_back(sva->abort_signal->id());
                }
                if (sva->wake_signal && sva->wake_signal->id() < signal_count) {
                    touched.push_back(sva->wake_signal->id());
                    deposited_by_process[index].push_back(sva->wake_signal->id());
                }
            }
        });
    });
    for (const auto& touched : touched_by_process) {
        for (const auto signal : touched) {
            host_touched[signal] = 1U;
        }
    }
    // A container object the host keeps toggles its change signal when the
    // host commits a write to it, the implicit event a process waiting on
    // the object sees (IEEE 1800-2023 9.2.2.2.1): a host-written signal.
    // No operation names it as its target, so it is a deposit: the kernel
    // scans it again within the activation that wrote the object.
    for (std::size_t object = 0U; object < container_objects_.size(); ++object) {
        const auto& value = container_objects_[object];
        if (value.change_signal && *value.change_signal < signal_count
            && !kernel_dynamic(static_cast<ContainerObjectId>(object))
            && !static_kernel_arena_container_type(value.initial_value.type)) {
            host_touched[*value.change_signal] = 1U;
            host_deposited[*value.change_signal] = 1U;
        }
    }
    // A string variable is the host's storage: so is its change signal.
    for (const auto& value : string_objects_) {
        if (value.change_signal && *value.change_signal < signal_count) {
            host_touched[*value.change_signal] = 1U;
            host_deposited[*value.change_signal] = 1U;
        }
    }
    if (plan_profile) {
        std::set<std::pair<SignalId, std::string>> reported;
        for (const auto& blocked : blocked_by_process) {
            for (const auto& [signal, reason] : blocked) {
                if (reported.emplace(signal, reason).second) {
                    std::cerr << "fsim-kernel-plan: history_host signal="
                              << signals_[signal].name << " reason=" << reason
                              << '\n';
                }
            }
        }
    }
    for (const auto& deposited : deposited_by_process) {
        for (const auto signal : deposited) {
            host_deposited[signal] = 1U;
        }
    }
    // A package static initializer runs before the kernel's first
    // activation and establishes the host's baseline (IEEE 1800-2023 6.21);
    // a final procedure runs after its last round (9.2.3). Their members
    // write host signals, which the host commits at once. A member driving
    // with a strength writes host signals too: the host resolves its
    // driver by strength (28.11-28.14).
    for (SignalId signal = 0U; signal < signal_count; ++signal) {
        if (std::ranges::any_of(graph_signals[signal].writers,
                [&](const auto& writer) {
                    return writer.process < process_count
                        && candidates[writer.process]
                        && (views[writer.process].final()
                            || startup_initializer_phase(
                                views[writer.process].startup_phase())
                            || views[writer.process].drive_strength()
                                != DriveStrength { });
                })) {
            host_touched[signal] = 1U;
        }
    }
    // Module paths and timing checks run on the host commit path and its
    // value-change events (IEEE 1800-2023 30.4, 31): their terminals,
    // conditions, data sources, notifiers and delayed copies stay host
    // signals, and a path destination takes the host's delayed commit, so
    // the kernel must not mirror an update the host applies later.
    {
        const auto touch = [&](const SignalId signal) {
            if (signal < signal_count) {
                host_touched[signal] = 1U;
            }
        };
        const auto touch_expression = [&](const ModulePathExpression& expression) {
            for (const auto& node : expression.nodes) {
                if (node.operation == ModulePathExpressionOperator::terminal) {
                    touch(node.terminal.signal);
                }
            }
        };
        for (const auto& path : verilog_specify_paths_) {
            for (const auto& terminal : path.sources) {
                touch(terminal.signal);
            }
            for (const auto& terminal : path.destinations) {
                touch(terminal.signal);
            }
            touch_expression(path.condition_program);
            touch_expression(path.data_source_program);
        }
        for (const auto& check : verilog_timing_checks_) {
            touch(check.reference.terminal.signal);
            touch_expression(check.reference.condition);
            if (check.data) {
                touch(check.data->terminal.signal);
                touch_expression(check.data->condition);
            }
            if (check.notifier) {
                touch(*check.notifier);
            }
            if (check.delayed_reference) {
                touch(check.delayed_reference->signal);
            }
            if (check.delayed_data) {
                touch(check.delayed_data->signal);
            }
            touch_expression(check.timestamp_condition);
            touch_expression(check.timecheck_condition);
        }
    }
    stage("nonmember_touch");
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (candidates[index]) {
            continue;
        }
        const auto& operations = views[index].operations();
        Operation expanded_scratch;
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    if (value.kind != SignalReadKind::current
                        || value.ticks != 1U || value.clock || value.gate) {
                        if (value.signal.id() < signal_count) {
                            host_touched[value.signal.id()] = 1U;
                        }
                    }
                } else if constexpr (std::is_same_v<T, WaitOn>) {
                    // A host process waiting on a signal's transactions
                    // (S'TRANSACTION) hears them through the host's commit,
                    // which a kernel signal's unchanged assignments never
                    // reach.
                    for (std::size_t entry = 0U; entry < value.edges.size()
                         && entry < value.signals.size(); ++entry) {
                        if (value.edges[entry] == EdgeKind::transaction
                            && value.signals[entry].id() < signal_count) {
                            host_touched[value.signals[entry].id()] = 1U;
                        }
                    }
                } else if constexpr (std::is_same_v<T, SvaOperation>) {
                    // A monitor's disable net: its commit disables the
                    // monitor's attempts (static_kernel_host_signal).
                    if (value.disable_signal
                        && value.disable_signal->id() < signal_count) {
                        host_touched[value.disable_signal->id()] = 1U;
                    }
                    // Its abort net and wake bit (SvaOperation::
                    // wake_signal).
                    if (value.abort_signal
                        && value.abort_signal->id() < signal_count) {
                        host_touched[value.abort_signal->id()] = 1U;
                    }
                    if (value.wake_signal
                        && value.wake_signal->id() < signal_count) {
                        host_touched[value.wake_signal->id()] = 1U;
                        host_deposited[value.wake_signal->id()] = 1U;
                    }
                } else if constexpr (requires { value.signal; }) {
                    if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                        if (::fsim::runtime::simir::signal_field_id(value.signal) < signal_count) {
                            host_touched[::fsim::runtime::simir::signal_field_id(value.signal)] = 1U;
                        }
                    }
                }
            }, operations.expanded_ref(op, expanded_scratch));
        }
    }
    // The signals that the elements of a host object members access alias
    // (IEEE 1800-2023 7.4, 23.3.3): the host keeps the object and its
    // signals coherent, so they stay host signals; those of an object a
    // member writes change inside an activation (alias_written). A member
    // reading the object or another alias reads the host's value, which a
    // mirrored update of one alias does not change (container_aliased).
    std::vector<std::uint8_t> alias_written(signal_count, 0U);
    std::vector<std::uint8_t> container_aliased(signal_count, 0U);
    {
        const auto alias = [&](const ContainerObjectId object,
                               const SignalId signal) {
            if (object >= container_objects_.size() || signal >= signal_count
                || (host_container_object[object] == 0U
                    && host_read_object[object] == 0U)) {
                return;
            }
            host_touched[signal] = 1U;
            container_aliased[signal] = 1U;
            if (host_container_object[object] != 0U) {
                alias_written[signal] = 1U;
            }
        };
        for (const auto& entry : container_signal_aliases_) {
            alias(entry.object, entry.signal);
        }
        for (const auto& entry : container_element_signal_aliases_) {
            alias(entry.object, entry.signal);
        }
        for (const auto& entry : container_aggregate_signal_aliases_) {
            alias(entry.object, entry.signal);
        }
        for (const auto& family : graph.signal_alias_families()) {
            alias(family.object, family.proxy);
            for (const auto& leaf : family.leaves) {
                alias(family.object, leaf.signal);
            }
        }
    }
    stage("terminal_paths");
    // The kernel keeps the sampled state of the signals its members sample
    // (StaticKernel::plan_sampled_state; IEEE 1800-2023 16.5.1, 16.9.3):
    // the Preponed value ($sampled) and the clocked histories ($past, $rose,
    // $fell, $stable, $changed and $sampled of a clocking event), so those
    // reads leave their signal, clock and gate kernel signals. The other
    // sampled reads use the host's state (run_sampled_read), whose values,
    // histories and events the host keeps: their signals, clocks and gates
    // are host signals. They are the global clocking comparisons, which
    // compare the current value with the sampled one (16.9.4), the
    // unclocked histories, and the reads of a current value with a delay,
    // clock or gate. A member rejected later reads all of them on the host
    // (sampled_kernel_readers, in the ownership fixpoint).
    const auto kernel_sampled_read = [](const ReadSignal& read) {
        switch (read.kind) {
        case SignalReadKind::sampled:
            return read.clock ? read.ticks != 0U : !read.gate.has_value();
        case SignalReadKind::rose:
        case SignalReadKind::fell:
        case SignalReadKind::stable:
        case SignalReadKind::changed:
        case SignalReadKind::past:
            return read.clock.has_value() && read.ticks != 0U;
        case SignalReadKind::current:
        case SignalReadKind::future:
        case SignalReadKind::rising:
        case SignalReadKind::falling:
        case SignalReadKind::steady:
        case SignalReadKind::changing:
            return false;
        }
        return false;
    };
    const auto touch_sampled_reads = [&](const std::size_t index,
                                         const bool kernel_reads) {
        const auto touch = [&](const SignalId signal) {
            if (signal < signal_count) {
                host_touched[signal] = 1U;
            }
        };
        const auto& operations = views[index].operations();
        Operation expanded_scratch;
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    if ((value.kind != SignalReadKind::current
                            || value.ticks != 1U || value.clock || value.gate)
                        && (kernel_reads || !kernel_sampled_read(value))) {
                        touch(value.signal.id());
                        if (value.clock) {
                            touch(value.clock->id());
                        }
                        if (value.gate) {
                            touch(value.gate->id());
                        }
                    }
                }
            }, operations.expanded_ref(op, expanded_scratch));
        }
    };
    // The assertion members whose kernel sampled reads left their signals
    // untouched; one the fixpoint rejects touches them (it is a host
    // process then, reading the host's sampled state).
    std::vector<std::size_t> sampled_kernel_readers;
    std::vector<std::uint8_t> sampled_kernel_touched(process_count, 0U);
    // A region member's writes are the host's: blocking ones commit at
    // once, updates are staged from the member's region
    // (StaticKernel::write_host, Impl::capture_signal_change_origin).
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (!candidates[index] || candidates[index]->vhdl
            || candidates[index]->kind != behavioral_kind
            || !assertion_member(views[index])) {
            continue;
        }
        const bool region = region_member(views[index]);
        const auto touch = [&](const SignalId signal) {
            if (signal < signal_count) {
                host_touched[signal] = 1U;
            }
        };
        touch_sampled_reads(index, false);
        sampled_kernel_readers.push_back(index);
        const auto& operations = views[index].operations();
        Operation expanded_scratch;
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteUpdateDynamicSlice>
                    || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                    if (region) {
                        touch(value.signal.id());
                    }
                }
            }, operations.expanded_ref(op, expanded_scratch));
        }
    }
    // The endpoints and controls of a switch or inout alias network take
    // their values from the host's network solution, which merges the
    // drivers of every joined net (IEEE 1800-2023 28.3, 23.3.3.1 and 6.6.1):
    // a kernel slot would hold only its own members' drivers. The signals
    // stay host signals; members read the solved value as an input.
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (!views[index].valid()) {
            continue;
        }
        for (const auto& signal : { views[index].switch_source(),
                 views[index].switch_target(), views[index].switch_control() }) {
            if (signal && *signal < signal_count) {
                host_touched[*signal] = 1U;
            }
        }
    }
    // A port-association program (a resolver with sources) runs on the
    // host in the cycle its sources update, so its sources stay host
    // signals (except pure routing, below). The program and the adapters it replaced (halted stubs) are
    // host programs, not VHDL processes the kernel must hold.
    std::vector<std::uint8_t> host_program(process_count, 0U);
    const auto wiring_signal_width = [&](const SignalId signal) {
        return static_cast<std::uint64_t>(
            signal < signal_count ? signals_[signal].initial_value.width()
                                  : 0U);
    };
    // An output formal associated with a static element or slice of its
    // actual drives that part (IEEE 1076-2008 6.5.7.1, 14.7.3.2): a
    // conversion driver whose program is pure routing over the formal is
    // kernel wiring when every conversion driver of the actual is, the
    // kernel copying the formal into the part in the update phase that
    // changes it. Otherwise the drivers run on the host, which writes the
    // resolved actual.
    struct DriverWiring {
        SignalId target { };
        SignalId source { };
        ProcessId stub { };
        ProcessId program { };
        bool live { };
        /// The source is the driving-value mirror of a split inout formal
        /// (VhdlSignalResolver::driving_mirror) and the target a
        /// user-resolved actual: the wire feeds the stub's source of the
        /// actual's resolution (IEEE 1076-2019 14.7.3.2).
        bool mirror { };
        /// The program is a conversion function or type conversion of the
        /// source, not routing (IEEE 1076-2019 6.5.7.1).
        bool convert { };
    };
    // The split inout formal each driving-value mirror belongs to.
    constexpr auto no_signal = std::numeric_limits<SignalId>::max();
    std::vector<SignalId> mirror_of(signals_.size(), no_signal);
    for (std::size_t index = 0U; vhdl_mode && index < signals_.size(); ++index) {
        const auto& resolver = signals_[index].vhdl_resolver;
        if (resolver && resolver->driving_mirror
            && *resolver->driving_mirror < signals_.size()) {
            mirror_of[*resolver->driving_mirror] = static_cast<SignalId>(index);
        }
    }
    // A conversion function or type conversion of one signal (IEEE 1076-2019
    // 6.5.7.1): a program the VHDL behavioral tier made a member, whose
    // operations are pure value operations and reads of `source`
    // (static_kernel_conversion_operation). The kernel runs it as it runs a
    // resolution function and carries its result like a wire's bits.
    const auto conversion_member = [&](const ProcessId program,
                                       const SignalId source) {
        if (!vhdl_mode || mixed || program >= process_count
            || source >= signal_count || !views[program].valid()
            || !candidates[program] || !candidates[program]->vhdl
            || candidates[program]->kind != behavioral_kind) {
            return false;
        }
        const auto& operations = views[program].operations();
        Operation scratch;
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            // A conversion function's history queries stay on the host.
            if (!conversion_operation(
                    operations.expanded_ref(op, scratch),
                    std::span<const SignalId> { &source, 1U }, std::nullopt)
                || operation_holds<SignalEvent>(operations.expanded_ref(op, scratch))
                || operation_holds<SignalActive>(operations.expanded_ref(op, scratch))) {
                return false;
            }
        }
        return operations.size() != 0U;
    };
    std::vector<DriverWiring> driver_wirings;
    stage("assertion_switch_regions");
    for (std::size_t index = 0U; index < signals_.size(); ++index) {
        const auto& drivers = signals_[index].vhdl_conversion_drivers;
        std::vector<DriverWiring> wired;
        for (const auto& driver : drivers) {
            // A conversion driver feeds a user-resolved actual's resolution
            // as one source (not a copy of its value); so does the mirror of
            // a split inout formal, whose driving value it carries.
            const bool single_source = driver.sources.size() == 1U
                && driver.sources.front() < signals_.size();
            const bool mirror_source = single_source
                && mirror_of[driver.sources.front()] != no_signal;
            const bool user_feed = vhdl_mode && !mixed && index < signal_count
                && signals_[index].vhdl_resolver
                && signals_[index].resolution == ResolutionKind::user_function
                // A resolved actual, or a split formal that is itself the
                // actual of an inner one (its own drivers include the stub).
                && (signals_[index].vhdl_resolver->driving_mirror
                    ? signals_[index].vhdl_resolver->sources.size() == 1U
                    : signals_[index].vhdl_resolver->sources.empty())
                && single_source;
            // Likewise a std_logic actual, which the kernel resolves over
            // its sources natively (IEEE 1076-2019 14.7.3.2).
            const bool native_feed = vhdl_mode && !mixed && index < signal_count
                && !signals_[index].vhdl_resolver
                && signals_[index].resolution == ResolutionKind::std_logic
                && signals_[index].value_kind == ValueKind::logic9
                && single_source;
            const bool mirror_feed = user_feed;
            if (!vhdl_mode || index >= signal_count
                || (signals_[index].vhdl_resolver && !mirror_feed)
                || driver.sources.size() != 1U
                || driver.program >= process_count || driver.stub >= process_count
                || !views[driver.program].valid()) {
                break;
            }
            auto wire = static_kernel_wiring(
                views[driver.program].operations(), driver.output,
                wiring_signal_width);
            const auto source = driver.sources.front();
            const auto target_width = wiring_signal_width(
                static_cast<SignalId>(index));
            const bool convert = !wire && source != index
                && source < signal_count
                && (mirror_source || user_feed || native_feed)
                && conversion_member(driver.program, source);
            if (convert) {
                // The stub's driver region is the part of the actual the
                // program's result drives.
                std::uint32_t part = static_cast<std::uint32_t>(target_width);
                if (driver.offset) {
                    for (const auto& region : views[driver.stub].driver_regions()) {
                        if (region.signal == index && !region.whole
                            && region.offset == *driver.offset) {
                            part = region.width;
                        }
                    }
                }
                wire = StaticKernelWiring { source, 0U, part };
            }
            if (!wire || wire->source != source || source >= signal_count
                || source == index
                || (driver.offset
                        ? *driver.offset + std::uint64_t { wire->width }
                            > target_width
                        : wire->width != target_width)
                || (!convert
                    && signals_[source].value_kind != signals_[index].value_kind)) {
                break;
            }
            wired.push_back({ static_cast<SignalId>(index), source,
                driver.stub, driver.program, true, (user_feed || native_feed) && mirror_source,
                convert });
        }
        if (!drivers.empty() && wired.size() == drivers.size()) {
            driver_wirings.insert(driver_wirings.end(), wired.begin(),
                wired.end());
        }
        for (const auto& driver : drivers) {
            for (const auto process : { driver.program, driver.stub }) {
                if (process < process_count) {
                    host_program[process] = 1U;
                }
            }
            if (wired.size() == drivers.size()) {
                continue;
            }
            for (const auto source : driver.sources) {
                if (source < signal_count) {
                    host_touched[source] = 1U;
                }
            }
            if (index < signal_count) {
                host_touched[index] = 1U;
            }
        }
    }
    // BD2 E1 R2: the driver wirings by (target, stub) as positions, built
    // once (driver_wirings is complete here; only `live` changes later).
    std::map<std::pair<SignalId, ProcessId>, std::vector<std::size_t>>
        driver_wirings_by_target_stub;
    for (std::size_t position = 0U; position < driver_wirings.size();
        ++position) {
        driver_wirings_by_target_stub[{ driver_wirings[position].target,
                                          driver_wirings[position].stub }]
            .push_back(position);
    }
    for (const auto& wiring : driver_wirings) {
        wiring_program[wiring.stub] = 1U;
    }
    // A pure-routing program (a formal fed by a bit range of one signal)
    // is kernel wiring rather than a host program: the kernel copies the
    // range into the formal in the update phase that changes the source, so
    // the formal updates in the same delta cycle (IEEE 1076-2008 6.5.7.1,
    // 14.7.3.3) and the source stays kernel-owned. A wiring whose source or
    // formal cannot be kernel-owned reverts to a host program below.
    struct Wiring {
        SignalId target { };
        SignalId source { };
        ProcessId program { };
        bool live { };
        /// The driving-value mirror of a split inout formal (the target),
        /// whose own drivers resolve into it; none for any other wiring.
        SignalId mirror { std::numeric_limits<SignalId>::max() };
        /// The program is a conversion function or type conversion of the
        /// source, not routing (IEEE 1076-2019 6.5.7.1).
        bool convert { };
    };
    std::vector<Wiring> wirings;
    std::vector<std::int32_t> wiring_of_target(signal_count, -1);
    for (SignalId target = 0U; vhdl_mode && target < signal_count; ++target) {
        const auto& resolver = signals_[target].vhdl_resolver;
        if (!resolver || resolver->sources.size() != 1U
            || !resolver->drivers.empty()
            // A guarded split formal has the variants of its driving
            // function for fewer connected drivers.
            || (resolver->driving_mirror
                    ? (resolver->guarded_kind == 0U
                            ? !resolver->variants.empty()
                            : resolver->variants.size()
                                > resolver->driving_drivers.size())
                    : (!resolver->variants.empty()
                        || resolver->guarded_kind != 0U))
            || (resolver->driving_mirror
                && !(vhdl_mode && !mixed && *resolver->driving_mirror < signal_count
                    && mirror_of[*resolver->driving_mirror] == target
                    && signals_[*resolver->driving_mirror].initial_value.width()
                        == signals_[target].initial_value.width()
                    && signals_[*resolver->driving_mirror].value_kind
                        == signals_[target].value_kind
                    && !signals_[*resolver->driving_mirror].vhdl_resolver
                    && (resolver->driving_resolver
                            ? !resolver->driving_drivers.empty()
                                && resolver->driving_resolver->process < process_count
                                && views[resolver->driving_resolver->process].valid()
                            // Drivers and no program: a std_logic or an
                            // unresolved formal, whose sources the kernel
                            // resolves natively.
                            : true)))
            || (!signals_[target].vhdl_conversion_drivers.empty()
                && !(resolver->driving_mirror
                    && std::ranges::all_of(
                        signals_[target].vhdl_conversion_drivers,
                        [&](const auto& driver) {
                            return driver.sources.size() == 1U
                                && driver.sources.front() < signal_count
                                && mirror_of[driver.sources.front()] != no_signal;
                        })))
            || resolver->process >= process_count
            || !views[resolver->process].valid()) {
            continue;
        }
        auto wire = static_kernel_wiring(
            views[resolver->process].operations(), resolver->output,
            wiring_signal_width);
        const auto source = resolver->sources.front();
        // Only the conversions of a split inout formal's driving value
        // (its mirror) and of its actual are wires; an ordinary port
        // conversion stays a conversion member (below).
        const bool convert = !wire && source != target
            && (resolver->driving_mirror
                || (source < signal_count && mirror_of[source] != no_signal))
            && conversion_member(resolver->process, source);
        if (convert) {
            wire = StaticKernelWiring { source, 0U,
                static_cast<std::uint32_t>(wiring_signal_width(target)) };
        }
        if (!wire || wire->source != source || source >= signal_count
            || source == target
            || wire->width != wiring_signal_width(target)
            || (!convert
                && signals_[source].value_kind != signals_[target].value_kind)) {
            continue;
        }
        wiring_of_target[target] = static_cast<std::int32_t>(wirings.size());
        wirings.push_back({ target, source, resolver->process, true,
            resolver->driving_mirror ? *resolver->driving_mirror : no_signal,
            convert });
        wiring_program[resolver->process] = 1U;
        convert_program[resolver->process] = convert ? 1U : 0U;
    }
    // A port-association conversion (IEEE 1076-2008 6.5.7.1, 14.7.3.3): a
    // resolver with sources and no drivers whose program is a pure function
    // of its sources (static_kernel_conversion_operation). The kernel runs
    // it in the update phase that changes a source, as the host's update
    // commit does, so the formal updates in the same simulation cycle. It
    // needs its sources and its formal kernel-owned; otherwise it reverts
    // to a host program below. A mixed kernel commits SystemVerilog writes
    // in the same round (commit_round), so it runs them there too.
    struct Conversion {
        SignalId target { };
        ProcessId program { };
        std::vector<SignalId> sources;
        bool live { };
    };
    std::vector<Conversion> conversions;
    std::vector<std::int32_t> conversion_of_target(signal_count, -1);
    for (SignalId target = 0U; vhdl_mode && target < signal_count;
         ++target) {
        const auto& resolver = signals_[target].vhdl_resolver;
        if (!resolver || resolver->sources.empty() || !resolver->drivers.empty()
            || !resolver->variants.empty() || resolver->guarded_kind != 0U
            || resolver->driving_mirror
            || !signals_[target].vhdl_conversion_drivers.empty()
            || wiring_of_target[target] >= 0
            || resolver->process >= process_count
            || !views[resolver->process].valid()
            || std::ranges::any_of(resolver->sources, [&](const SignalId source) {
                   return source >= signal_count || source == target;
               })) {
            continue;
        }
        const auto& operations = views[resolver->process].operations();
        bool pure = operations.size() != 0U;
        Operation expanded_scratch;
        for (std::size_t op = 0U; op < operations.size() && pure; ++op) {
            const auto& operation = operations.expanded_ref(op, expanded_scratch);
            pure = conversion_operation(
                operation, resolver->sources, target);
            // S'STABLE and S'QUIET read the history of a source, which the
            // kernel keeps when the source qualifies (history_blocker).
            if (const auto query = static_kernel_history_query(operation);
                pure && query) {
                pure = query->first < signal_count
                    && history_blocker(query->first, query->second) == nullptr;
            }
        }
        if (!pure) {
            continue;
        }
        conversion_of_target[target] = static_cast<std::int32_t>(conversions.size());
        conversions.push_back({ target, resolver->process, resolver->sources, true });
        wiring_program[resolver->process] = 1U;
    }
    for (SignalId index = 0U; index < signal_count; ++index) {
        const auto& signal = signals_[index];
        if (!signal.vhdl_resolver || signal.vhdl_resolver->sources.empty()) {
            continue;
        }
        if (signal.vhdl_resolver->process < process_count) {
            host_program[signal.vhdl_resolver->process] = 1U;
        }
        if (wiring_of_target[index] >= 0 || conversion_of_target[index] >= 0) {
            continue;
        }
        for (const auto source : signal.vhdl_resolver->sources) {
            if (source < signal_count) {
                host_touched[source] = 1U;
            }
        }
    }
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (!views[index].valid() || candidates[index]) {
            continue;
        }
        const auto& operations = views[index].operations();
        if (!views[index].initialize() && operations.size() == 1U
            && operation_holds<Halt>(operations[0U])) {
            host_program[index] = 1U;
        }
    }
    // Fork children of a behavioral member run as kernel threads, so their
    // writes stay inside the kernel like the member's own (only behavioral
    // members fork).
    const auto forks_in_kernel = [&](const SignalId signal) {
        const auto& writers = graph_signals[signal].writers;
        return !writers.empty()
            && std::ranges::all_of(writers, [&](const auto& writer) {
                   return writer.process < process_count
                       && candidates[writer.process];
               });
    };
    // A nine-value SystemVerilog net on a VHDL inout (several sources: one
    // that VHDL alone drives is four-state since validate_process_drivers):
    // the kernel resolves its members' sources (Slot::resolved), with the
    // VHDL 'L', 'H' and 'W' weak.
    // The signals a candidate drives with an interconnect delay
    // (WriteNetDelay, IEEE 1364-2005 16.2.4): the load copy of an SDF net.
    // Its drivers are members, and with several (one for each group of
    // sources) the kernel resolves them like the nine-value net above
    // (StaticKernel::build_fresh makes the slot resolved).
    std::vector<std::uint8_t> net_delayed(signal_count, 0U);
    std::vector<std::vector<SignalId>> net_delay_targets(process_count);
    {
        SharedBodyOperationScan net_delay_operations {
            [](const Operation& operation) {
                return operation_holds<WriteNetDelay>(operation);
            }
        };
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (!candidates[index]) {
                continue;
            }
            net_delay_operations.visit(views[index].operations(),
                [&](const std::size_t, const Operation& operation) {
                if (const auto* write = operation_get_if<WriteNetDelay>(&operation);
                    write != nullptr && write->signal.id() < signal_count) {
                    net_delayed[write->signal.id()] = 1U;
                    net_delay_targets[index].push_back(write->signal.id());
                }
            });
        }
    }
    const auto several_net_delay_writers = [&](const SignalId signal) {
        if (net_delayed[signal] == 0U) {
            return false;
        }
        const auto& info = signals_[signal];
        if (info.value_kind != ValueKind::logic4
            || info.resolution != ResolutionKind::sv_wire
            || !info.vhdl_conversion_drivers.empty()) {
            return false;
        }
        const auto& writers = graph_signals[signal].writers;
        return std::ranges::any_of(writers, [&](const auto& writer) {
            return writer.process != writers.front().process;
        });
    };
    const auto resolved_net = [&](const SignalId signal) {
        const auto& info = signals_[signal];
        return several_net_delay_writers(signal)
            || (vhdl_mode && mixed && info.value_kind == ValueKind::logic9
                && info.resolution == ResolutionKind::sv_wire
                && info.vhdl_conversion_drivers.empty());
    };
    // A VHDL signal with a resolution function of the design's own (IEEE
    // 1076-2019 4.6, 14.7.3.2) over a fixed set of drivers: no foreign
    // drivers (variants past the declared drivers), port-association
    // sources or conversion drivers. Its values are of two planes or nine
    // states (a function over STD_ULOGIC). The kernel holds each driver's
    // value as a source and runs the function's resolver member in the
    // update phase (Slot::user); of a guarded signal (6.4.2.3), the
    // variant for its connected drivers, and with none a bus takes
    // null_value and a register keeps its value.
    // Every conversion driver of a user-resolved actual feeds its resolution
    // the driving value of a split inout formal's mirror (a live driver
    // wiring, DriverWiring::mirror).
    const auto mirror_stubs_live = [&](const SignalId signal) {
        const bool stubs_live = std::ranges::all_of(
            signals_[signal].vhdl_conversion_drivers,
            [&](const auto& driver) {
                const auto bucket = driver_wirings_by_target_stub.find(
                    { signal, driver.stub });
                return bucket != driver_wirings_by_target_stub.end()
                    && std::ranges::any_of(bucket->second,
                        [&](const std::size_t position) {
                            return driver_wirings[position].live;
                        });
            });
        return stubs_live;
    };
    const auto user_resolved = [&](const SignalId signal) {
        const auto& info = signals_[signal];
        const auto& resolver = info.vhdl_resolver;
        // An inout formal split into its effective value (a live wiring from
        // its actual) and its driving value, which its own drivers give the
        // mirror (IEEE 1076-2019 14.7.3.2, 14.7.3.3).
        if (resolver && resolver->driving_mirror) {
            return wiring_of_target[signal] >= 0
                && wirings[static_cast<std::size_t>(wiring_of_target[signal])].live
                && (info.vhdl_conversion_drivers.empty()
                    || mirror_stubs_live(signal))
                && (info.value_kind == ValueKind::logic4
                    || info.value_kind == ValueKind::logic9);
        }
        // A net of a user-defined nettype resolves the same way, its drivers
        // SystemVerilog members (IEEE 1800-2023 6.6.7).
        return (vhdl_mode || (resolver && resolver->systemverilog_nettype))
            && info.resolution == ResolutionKind::user_function
            && (info.value_kind == ValueKind::logic4
                || info.value_kind == ValueKind::logic9)
            && resolver
            // A nettype net nothing drives still takes its function's
            // result for no drivers at time zero (IEEE 1800-2023 6.6.7).
            && (!resolver->drivers.empty() || resolver->systemverilog_nettype)
            && (resolver->guarded_kind != 0U
                    ? resolver->variants.size() <= resolver->drivers.size()
                    : resolver->variants.empty() && !resolver->null_value)
            && resolver->sources.empty()
            && !resolver->driving_mirror
            && (info.vhdl_conversion_drivers.empty()
                || mirror_stubs_live(signal))
            && resolver->process < process_count
            && views[resolver->process].valid();
    };
    // `undriven`: the signal has no writer, so its implicit driver (an
    // undriven net's 'Z', IEEE 1800-2023 6.6) is its only source and its
    // value stays the initial one.
    const auto basic_ok = [&](const SignalId signal, const bool undriven = false) {
        const auto& node = graph_signals[signal];
        const auto& info = signals_[signal];
        // Members make only zero-delay inertial projected writes, which
        // never leave pending transactions.
        return (!node.dynamic_fork_writers || forks_in_kernel(signal))
            && (vhdl_mode || !node.partial_projected_transactions)
            && host_touched[signal] == 0U
            && (info.value_kind == ValueKind::logic4
                || (vhdl_mode && (!mixed || vhdl_written(signal) || undriven))
                // A nine-value net nothing drives keeps its initial value,
                // which a SystemVerilog kernel's members read through the
                // four-state mapping of the port (IEEE 1800-2023 6.6).
                || (undriven && !vhdl_mode)
                || resolved_net(signal))
            // A real, shortreal, realtime or time variable is a 64-bit (32-bit)
            // payload of its kind (IEEE 1800-2023 6.12, 6.11; the canonical
            // SimIR payload), held as its plain bits; a chandle is a host
            // handle.
            && info.systemverilog_scalar != runtime::SystemVerilogScalarKind::Chandle
            && !info.event_variable && (undriven || !info.implicit_driver)
            && !info.charge_strength
            && signals_[signal].initial_value.width() != 0U
            // Any other nine-value SystemVerilog net maps even a sole
            // driver's 'H' to 1, so its resolution is not the identity (a net
            // nothing drives has no resolution to apply: it keeps its
            // initial value).
            && (resolved_net(signal) || undriven
                || !(info.value_kind == ValueKind::logic9
                    && info.resolution == ResolutionKind::sv_wire))
            && (info.resolution == ResolutionKind::none
                || info.resolution == ResolutionKind::sv_wire
                || (vhdl_mode && info.resolution == ResolutionKind::std_logic)
                // Nothing drives the net: no resolution applies.
                || (undriven && info.resolution == ResolutionKind::std_logic)
                // An alias family's proxy holds its leaves' values, each
                // resolved by its nettype (an array of nettype nets, IEEE
                // 1800-2023 6.6.7): the proxy itself has no resolution.
                || (proxy_signal[signal] != 0U
                    && info.resolution == ResolutionKind::user_function
                    && !info.vhdl_resolver)
                || user_resolved(signal));
    };
    // The positions in a process's driver regions that drive a signal, in
    // region order, indexed on first use (a process drives few signals but
    // may have many regions).
    std::vector<std::uint8_t> driver_index_built(views.size(), 0U);
    std::vector<std::unordered_map<SignalId, std::vector<std::uint32_t>>>
        driver_index(views.size());
    const auto driver_positions = [&](const ProcessId process,
                                      const SignalId signal)
        -> const std::vector<std::uint32_t>& {
        static const std::vector<std::uint32_t> none;
        if (driver_index_built[process] == 0U) {
            driver_index_built[process] = 1U;
            const auto& regions = views[process].driver_regions();
            for (std::uint32_t position = 0U; position < regions.size();
                 ++position) {
                driver_index[process][regions[position].signal].push_back(
                    position);
            }
        }
        const auto found = driver_index[process].find(signal);
        return found == driver_index[process].end() ? none : found->second;
    };
    const auto writers_ok = [&](const SignalId signal) {
        const auto& node = graph_signals[signal];
        // A wired actual's parts are written by its driver wirings' stubs.
        if (std::ranges::any_of(node.writers, [&](const auto& writer) {
                return writer.process >= process_count
                    || (!candidates[writer.process]
                        && wiring_program[writer.process] == 0U);
            })) {
            return false;
        }
        const auto resolution = signals_[signal].resolution;
        const auto width = static_cast<std::uint32_t>(
            signals_[signal].initial_value.width());
        if (resolved_net(signal)) {
            // Its sources overlap: every writer is a member (the kernel holds
            // each one's value) with the default strength.
            return std::ranges::all_of(node.writers, [&](const auto& writer) {
                return candidates[writer.process]
                    && views[writer.process].drive_strength() == DriveStrength { };
            });
        }
        if (resolution == ResolutionKind::user_function) {
            // An alias family's proxy over nettype nets (basic_ok): its
            // leaves' drivers write them; a write of the whole array stays
            // with the host.
            if (proxy_signal[signal] != 0U && !signals_[signal].vhdl_resolver) {
                return node.writers.empty();
            }
            // Each writer is one of the resolver's drivers, a VHDL member
            // (user_resolved).
            if (!user_resolved(signal)) {
                return false;
            }
            const auto& resolver = *signals_[signal].vhdl_resolver;
            const auto& drivers = resolver.driving_mirror
                ? resolver.driving_drivers : resolver.drivers;
            return std::ranges::all_of(node.writers, [&](const auto& writer) {
                // The program of a split formal's wiring, or the stub of a
                // mirror's driver wiring, is a writer the kernel replaces.
                if (wiring_program[writer.process] != 0U
                    && (!candidates[writer.process]
                        || convert_program[writer.process] != 0U)) {
                    return resolver.driving_mirror
                        || std::ranges::find(drivers, writer.process) != drivers.end();
                }
                return candidates[writer.process]
                    && candidates[writer.process]->vhdl
                        != resolver.systemverilog_nettype
                    && views[writer.process].drive_strength() == DriveStrength { }
                    && std::ranges::find(drivers, writer.process) != drivers.end();
            });
        }
        if (vhdl_mode && (resolution == ResolutionKind::sv_wire
                || resolution == ResolutionKind::std_logic)) {
            // Each element must have exactly one driving process, so the
            // resolution function is the identity. An element of a resolved
            // std_logic signal that no process drives has no source and
            // keeps the signal's default value (IEEE 1076-2019 14.7.3.2):
            // the kernel never writes it.
            std::map<ProcessId, std::vector<std::pair<std::uint32_t,
                std::uint32_t>>> per_process;
            for (const auto& writer : node.writers) {
                if (writer.width == 0U) {
                    per_process[writer.process].emplace_back(0U, width);
                } else {
                    per_process[writer.process].emplace_back(
                        writer.offset, writer.offset + writer.width);
                }
            }
            for (auto& [process, ranges] : per_process) {
                std::ranges::sort(ranges);
                // Merge this process's own ranges.
                std::vector<std::pair<std::uint32_t, std::uint32_t>> merged;
                for (const auto& range : ranges) {
                    if (!merged.empty() && range.first <= merged.back().second) {
                        merged.back().second
                            = std::max(merged.back().second, range.second);
                    } else {
                        merged.push_back(range);
                    }
                }
                ranges = std::move(merged);
            }
            std::vector<std::pair<std::uint32_t, std::uint32_t>> regions;
            for (const auto& [process, ranges] : per_process) {
                regions.insert(regions.end(), ranges.begin(), ranges.end());
            }
            std::ranges::sort(regions);
            std::uint32_t reach = 0U;
            bool overlapping = false;
            for (const auto& region : regions) {
                // Regions of different processes share elements.
                overlapping = overlapping || region.first < reach;
                reach = std::max(reach, region.second);
            }
            if (!overlapping) {
                return true;
            }
            // Several processes drive an element (IEEE 1076-2019 14.7.3.2):
            // the kernel resolves a std_logic signal over its drivers
            // (Slot::resolved, StaticKernel::resolve_nine_word) when every
            // driver is a VHDL member; an element no source drives keeps its
            // value. A resolution function of the design's own, a guarded
            // signal's variants, conversion drivers and drive strengths keep
            // the signal on the host.
            const auto& info = signals_[signal];
            // A conversion driver that feeds a source of the signal from the
            // driving-value mirror of a split inout formal is a writer the
            // kernel replaces (its stub).
            return resolution == ResolutionKind::std_logic
                && info.value_kind == ValueKind::logic9 && !info.vhdl_resolver
                && (info.vhdl_conversion_drivers.empty()
                    || mirror_stubs_live(signal))
                && std::ranges::all_of(node.writers, [&](const auto& writer) {
                       if (!candidates[writer.process]) {
                           return wiring_program[writer.process] != 0U
                               && !info.vhdl_conversion_drivers.empty();
                       }
                       return candidates[writer.process]->vhdl
                           && views[writer.process].drive_strength()
                               == DriveStrength { };
                   });
        }
        if (!vhdl_mode && resolution == ResolutionKind::none) {
            // Combinational members settle in dependency order, so which of
            // two members assigning the same bits of a variable writes last
            // is not the order the host scheduler gives them (process
            // order within a time step; IEEE 1800-2023 9.2.2.2.2 makes such
            // a variable an error for always_comb, and 4.7 leaves the
            // order of other processes unspecified). Such a variable stays
            // on the host, where the reference order applies.
            std::vector<ProcessId> combinational;
            for (const auto& writer : node.writers) {
                if (candidates[writer.process]->kind == 0U
                    && std::ranges::find(combinational, writer.process)
                        == combinational.end()) {
                    combinational.push_back(writer.process);
                }
            }
            if (combinational.size() > 1U) {
                std::vector<std::tuple<std::uint32_t, std::uint32_t, ProcessId>>
                    spans;
                for (const auto process : combinational) {
                    const auto& process_regions = views[process].driver_regions();
                    for (const auto position :
                         driver_positions(process, signal)) {
                        const auto& region = process_regions[position];
                        const auto begin = region.whole ? 0U : region.offset;
                        spans.emplace_back(begin,
                            begin + (region.whole ? width : region.width),
                            process);
                    }
                }
                std::ranges::sort(spans);
                std::uint32_t reach = 0U;
                ProcessId reach_process = 0U;
                for (std::size_t index = 0U; index < spans.size(); ++index) {
                    const auto& [begin, end, process] = spans[index];
                    if (index != 0U && begin < reach && process != reach_process) {
                        return false;
                    }
                    if (end > reach) {
                        reach = end;
                        reach_process = process;
                    }
                }
            }
        }
        if (resolution == ResolutionKind::sv_wire) {
            // A resolved net may be kernel-owned only when its drivers cover
            // pairwise-disjoint bits, so no resolution is needed.
            std::vector<ProcessId> writers;
            for (const auto& writer : node.writers) {
                writers.push_back(writer.process);
            }
            std::ranges::sort(writers);
            writers.erase(std::unique(writers.begin(), writers.end()),
                writers.end());
            if (writers.size() > 1U) {
                std::vector<std::pair<std::uint32_t, std::uint32_t>> regions;
                for (const auto writer : writers) {
                    const auto& writer_regions = views[writer].driver_regions();
                    for (const auto position : driver_positions(writer, signal)) {
                        const auto& region = writer_regions[position];
                        regions.emplace_back(
                            region.whole ? 0U : region.offset,
                            region.whole ? width : region.width);
                    }
                }
                std::ranges::sort(regions);
                for (std::size_t index = 1U; index < regions.size(); ++index) {
                    if (regions[index - 1U].first + regions[index - 1U].second
                        > regions[index].first) {
                        return false;
                    }
                }
            }
        }
        return true;
    };
    const auto signal_ok = [&](const SignalId signal) {
        return signal < signal_count && basic_ok(signal) && writers_ok(signal);
    };
    // Signals some candidate is edge-sensitive to (the kernel gives an
    // alias proxy no edge; a thread's any-change wait on one waits on the
    // leaves it overlaps); recomputed for each fixpoint pass (candidates
    // only drop out between passes).
    std::vector<std::uint8_t> edge_sensitive(signal_count, 0U);
    const auto mark_edge_sensitive = [&] {
        std::ranges::fill(edge_sensitive, 0U);
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (!candidates[index]) {
                continue;
            }
            for (const auto& entry : candidates[index]->sensitivity) {
                if (entry.edge != EdgeKind::any && entry.signal < signal_count) {
                    edge_sensitive[entry.signal] = 1U;
                }
            }
            for (const auto signal : candidates[index]->edge_waited) {
                if (signal < signal_count) {
                    edge_sensitive[signal] = 1U;
                }
            }
        }
    };
    const auto edge_sensitive_member = [&](const SignalId signal) {
        return signal < signal_count && edge_sensitive[signal] != 0U;
    };

    std::vector<std::uint8_t> owned(signal_count, 0U);
    std::vector<std::uint8_t> owned_container(object_count, 0U);
    std::vector<std::uint8_t> owned_family(object_count, 0U);
    std::vector<std::uint8_t> alias_role(signal_count, 0U);
    for (std::size_t object = 0U; object < object_count; ++object) {
        for (const auto signal : element_signals[object]) {
            if (signal < signal_count) {
                alias_role[signal] = 1U;
            }
        }
        if (packed_alias[object] && *packed_alias[object] < signal_count) {
            alias_role[*packed_alias[object]] = 1U;
        }
    }
    for (std::size_t signal = 0U; signal < signal_count; ++signal) {
        if (proxy_signal[signal] != 0U) {
            alias_role[signal] = 1U;
        }
    }
    for (const auto& alias : container_aggregate_signal_aliases_) {
        if (alias.signal < signal_count) {
            alias_role[alias.signal] = 1U;
        }
    }
    // Signals with no source at all: no process writes them, and no port
    // association (resolver, conversion driver, wiring) drives them.
    std::vector<std::uint8_t> undriven_actual(signal_count, 0U);
    for (SignalId signal = 0U; signal < signal_count; ++signal) {
        undriven_actual[signal] = !signals_[signal].vhdl_resolver
            && signals_[signal].vhdl_conversion_drivers.empty() ? 1U : 0U;
    }
    for (const auto& wiring : wirings) {
        undriven_actual[wiring.target] = 0U;
    }
    for (const auto& wiring : driver_wirings) {
        undriven_actual[wiring.target] = 0U;
    }
    for (const auto& conversion : conversions) {
        undriven_actual[conversion.target] = 0U;
    }
    // Unowned fixed arrays that rejected a SystemVerilog member: 1 when the
    // kernel cannot hold the array, 2 when only a hosted accessor keeps it
    // off the kernel (that accessor may become a member once the arrays of
    // the first kind are host-access objects).
    stage("alias_touch_wirings");
    std::vector<std::uint8_t> access_candidates(object_count, 0U);
    for (bool revalidate = true; revalidate;) {
    revalidate = false;
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto index : sampled_kernel_readers) {
            if (!candidates[index] && sampled_kernel_touched[index] == 0U) {
                sampled_kernel_touched[index] = 1U;
                touch_sampled_reads(index, true);
            }
        }
        mark_edge_sensitive();
        std::ranges::fill(owned, 0U);
        std::ranges::fill(owned_container, 0U);
        std::ranges::fill(owned_family, 0U);
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            const auto& node = graph_signals[signal];
            // A nettype net nothing drives takes its function's result for
            // no drivers (IEEE 1800-2023 6.6.7), which the kernel computes.
            const auto& resolver = signals_[signal].vhdl_resolver;
            const bool undriven_nettype = node.writers.empty() && resolver
                && resolver->systemverilog_nettype && resolver->drivers.empty()
                && !node.writes_undeclared && !node.writers_unknown
                && !node.descriptor.external_driver
                && alias_written[signal] == 0U && host_deposited[signal] == 0U;
            if (alias_role[signal] == 0U
                && (!node.writers.empty() || undriven_nettype)
                && signal_ok(signal)) {
                owned[signal] = 1U;
            }
        }
        // An actual no process drives keeps its default value for the whole
        // run (IEEE 1076-2019 14.7.3.1): unless a force changes it, it is a
        // constant the kernel owns (a foreign library's deposit is imported
        // into its slot), and a wiring or
        // conversion of it converts that value once (14.7.5.2).
        if (!forces && !host_signals) {
            const auto own_undriven = [&](const SignalId source) {
                if (source < signal_count && owned[source] == 0U
                    && alias_role[source] == 0U && proxy_signal[source] == 0U
                    // A split formal's mirror is written by the kernel's
                    // resolution of the formal's drivers, not undriven.
                    && mirror_of[source] == no_signal
                    && graph_signals[source].writers.empty()
                    // A write the graph does not list (a $fread target, a
                    // foreign driver) is a driver.
                    && !graph_signals[source].writes_undeclared
                    && !graph_signals[source].writers_unknown
                    && !graph_signals[source].descriptor.external_driver
                    && alias_written[source] == 0U
                    && host_deposited[source] == 0U
                    && undriven_actual[source] != 0U
                    && basic_ok(source, true)) {
                    owned[source] = 1U;
                }
            };
            for (const auto& wiring : wirings) {
                if (wiring.live) {
                    own_undriven(wiring.source);
                }
            }
            for (const auto& conversion : conversions) {
                if (conversion.live) {
                    std::ranges::for_each(conversion.sources, own_undriven);
                }
            }
            // So is any other signal no process drives (a declared signal
            // that only holds its initial value, a port left open): its
            // readers read its slot.
            for (SignalId undriven = 0U; undriven < signal_count; ++undriven) {
                own_undriven(undriven);
            }
        }
        // A wired formal is kernel-owned with its source; the program is its
        // only writer.
        for (bool again = true; again;) {
            again = false;
            for (const auto& wiring : wirings) {
                if (!wiring.live || owned[wiring.target] != 0U
                    || owned[wiring.source] == 0U
                    || alias_role[wiring.target] != 0U
                    || !basic_ok(wiring.target)
                    || !std::ranges::all_of(
                        graph_signals[wiring.target].writers,
                        [&](const auto& writer) {
                            return writer.process == wiring.program;
                        })) {
                    continue;
                }
                owned[wiring.target] = 1U;
                again = true;
            }
            // The driving-value mirror of a split formal is owned with it:
            // the kernel's resolution of the formal's drivers is its only
            // writer.
            for (const auto& wiring : wirings) {
                if (wiring.live && wiring.mirror != no_signal
                    && owned[wiring.target] != 0U && owned[wiring.mirror] == 0U
                    && alias_role[wiring.mirror] == 0U
                    && basic_ok(wiring.mirror)) {
                    owned[wiring.mirror] = 1U;
                    again = true;
                }
            }
            // A converted formal likewise, with every source: plain
            // signals, which the kernel reads in its update phase.
            for (const auto& conversion : conversions) {
                if (!conversion.live || owned[conversion.target] != 0U
                    || alias_role[conversion.target] != 0U
                    || proxy_signal[conversion.target] != 0U
                    || !basic_ok(conversion.target)
                    || !std::ranges::all_of(conversion.sources,
                        [&](const SignalId source) {
                            return owned[source] != 0U && alias_role[source] == 0U
                                && proxy_signal[source] == 0U;
                        })
                    || !std::ranges::all_of(
                        graph_signals[conversion.target].writers,
                        [&](const auto& writer) {
                            return writer.process == conversion.program;
                        })) {
                    continue;
                }
                owned[conversion.target] = 1U;
                again = true;
            }
        }
        std::vector<const char*> unowned_reason(object_count, "");
        for (std::size_t object = 0U; object < object_count; ++object) {
            // A VHDL variable's storage (a shared variable, protected-type
            // state; IEEE 1076-2019 6.4.2.4, 5.6.2) is kernel storage when
            // its elements are two-plane values; containers that alias VHDL
            // signals stay on the host.
            const bool vhdl_accessed = (vhdl_mode && !mixed)
                || (mixed && std::ranges::any_of(accessors[object],
                    [&](const ProcessId process) {
                        return candidates[process] && candidates[process]->vhdl;
                    }));
            if (host_access_objects[object] != 0U) {
                unowned_reason[object] = "host_access";
                continue;
            }
            if (container_shape_ok[object] == 0U) {
                unowned_reason[object] = "shape";
                continue;
            }
            if (host_container_object[object] != 0U) {
                unowned_reason[object] = "host_object";
                continue;
            }
            if (vhdl_accessed && !vhdl_variable_storage[object]) {
                unowned_reason[object] = "vhdl_storage";
                continue;
            }
            if (std::ranges::any_of(accessors[object],
                    [&](const ProcessId process) {
                        return !candidates[process];
                    })) {
                unowned_reason[object] = "host_accessor";
                continue;
            }
            if (packed_alias[object]) {
                const auto signal = *packed_alias[object];
                if (signal_ok(signal)) {
                    owned[signal] = 1U;
                    owned_container[object] = 1U;
                } else {
                    unowned_reason[object] = "packed_alias_signal";
                }
                continue;
            }
            if (has_element_alias[object] == 0U) {
                // An opaque process (publish_all) may touch any container,
                // for example a fixed array passed by reference to a method.
                // Privately stored elements have no signal through which the
                // host could write back, so such a container stays on the
                // host; signal-backed containers are imported as signals.
                if (publish_all) {
                    unowned_reason[object] = "publish_all";
                    continue;
                }
                owned_container[object] = 1U;
                continue;
            }
            if (element_complete[object] == 0U) {
                unowned_reason[object] = "elements_incomplete";
                continue;
            }
            const auto* family = family_of_object[object];
            if (family != nullptr
                && (!family->complete || family->proxy >= signal_count
                    || !signal_ok(family->proxy)
                    || edge_sensitive_member(family->proxy))) {
                unowned_reason[object] = !family->complete
                    ? "family_incomplete"
                    : family->proxy >= signal_count ? "family_proxy"
                    : !basic_ok(family->proxy) ? "family_proxy_signal"
                    : !writers_ok(family->proxy) ? "family_proxy_writers"
                    : "family_edge_sensitive";
                continue;
            }
            if (!std::ranges::all_of(element_signals[object], signal_ok)) {
                unowned_reason[object] = !std::ranges::all_of(
                        element_signals[object], basic_ok)
                    ? "element_signal" : "element_writers";
                continue;
            }
            for (const auto signal : element_signals[object]) {
                owned[signal] = 1U;
            }
            owned_container[object] = 1U;
            owned_family[object] = family != nullptr ? 1U : 0U;
        }
        if (plan_profile) {
            // Each design object the kernel does not own, and why.
            for (std::size_t object = 0U; object < object_count; ++object) {
                if (owned_container[object] == 0U) {
                    std::cerr << "fsim-kernel-plan: container object="
                              << container_objects_[object].name << " unowned="
                              << (unowned_reason[object][0] != '\0' ? unowned_reason[object]
                                                                     : "unset")
                              << " accessors=" << accessors[object].size() << '\n';
                }
            }
        }
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (candidates[index]
                && std::ranges::any_of(container_uses[index],
                    [&](const ContainerObjectId object) {
                        return object >= object_count
                            || owned_container[object] == 0U;
                    })) {
                // A kernel dynamic object the kernel cannot own is a host
                // object in the next plan, which its members reach through
                // reference-format registers.
                for (const auto object : container_uses[index]) {
                    if (object < object_count && owned_container[object] == 0U
                        && kernel_dynamic(object)) {
                        kernel_dynamic_objects[object] = 0U;
                        host_access_grew = true;
                    }
                }
                if (!candidates[index]->vhdl) {
                    for (const auto object : container_uses[index]) {
                        if (object < object_count && owned_container[object] == 0U
                            && !kernel_dynamic(object)
                            && host_access_objects[object] == 0U
                            && host_container_ok(object)) {
                            const std::uint8_t kind
                                = std::string_view { unowned_reason[object] }
                                    == "host_accessor" ? 2U : 1U;
                            if (access_candidates[object] == 0U
                                || kind < access_candidates[object]) {
                                access_candidates[object] = kind;
                            }
                        }
                    }
                }
                if (plan_profile) {
                    for (const auto object : container_uses[index]) {
                        if (object < object_count
                            && owned_container[object] == 0U) {
                            std::cerr << "fsim-kernel-plan: container process="
                                      << views[index].name() << " object="
                                      << container_objects_[object].name
                                      << " reason=" << unowned_reason[object]
                                      << '\n';
                        }
                    }
                }
                candidates[index].reset();
                reject(index, "container_unowned");
                changed = true;
            }
        }
        // A member's interconnect delay matures in its target's kernel slot
        // (StaticKernel::net_delay_write); a target the host keeps (a host
        // member reads or writes it, or the host resolves it by strength)
        // keeps its delay drivers on the host.
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (candidates[index]
                && std::ranges::any_of(net_delay_targets[index],
                    [&](const SignalId signal) { return owned[signal] == 0U; })) {
                candidates[index].reset();
                reject(index, "net_delay_unowned");
                changed = true;
            }
        }
        changed = enforce_process_groups() || changed;
    }
    // A wiring needs its source and its formal kernel-owned; otherwise its
    // program runs on the host and the source stays a host signal. A driver
    // wiring also needs its actual owned; otherwise every conversion driver
    // of the actual runs on the host.
    stage("ownership_fixpoint");
    // An actual's driver wirings are adjacent.
    for (std::size_t begin = 0U; begin < driver_wirings.size();) {
        auto end = begin + 1U;
        while (end < driver_wirings.size()
            && driver_wirings[end].target == driver_wirings[begin].target) {
            ++end;
        }
        const auto target = driver_wirings[begin].target;
        if (driver_wirings[begin].live
            && (owned[target] == 0U
                || std::ranges::any_of(
                    std::span { driver_wirings }.subspan(begin, end - begin),
                    [&](const DriverWiring& wiring) {
                        return owned[wiring.source] == 0U;
                    }))) {
            for (auto at = begin; at < end; ++at) {
                driver_wirings[at].live = false;
                wiring_program[driver_wirings[at].stub] = 0U;
                host_touched[driver_wirings[at].source] = 1U;
            }
            host_touched[target] = 1U;
            revalidate = true;
        }
        begin = end;
    }
    // BD2 E1 R2: counts of live mirror-feeding driver wirings and of live
    // wirings by source, kept current as wirings die in the loop below.
    std::unordered_map<SignalId, std::uint32_t> live_mirror_feeds_by_source;
    for (const auto& feed : driver_wirings) {
        if (feed.live && feed.mirror) {
            ++live_mirror_feeds_by_source[feed.source];
        }
    }
    std::unordered_map<SignalId, std::uint32_t> live_wirings_by_source;
    for (const auto& follow : wirings) {
        if (follow.live) {
            ++live_wirings_by_source[follow.source];
        }
    }
    for (auto& wiring : wirings) {
        if (wiring.live
            && (owned[wiring.source] == 0U || owned[wiring.target] == 0U
                || (wiring.mirror != no_signal
                    && (owned[wiring.mirror] == 0U
                        || (live_mirror_feeds_by_source[wiring.mirror] == 0U
                            // An unresolved actual converted from the mirror.
                            && live_wirings_by_source[wiring.mirror] == 0U))))) {
            --live_wirings_by_source[wiring.source];
            wiring.live = false;
            wiring_program[wiring.program] = 0U;
            convert_program[wiring.program] = 0U;
            host_touched[wiring.source] = 1U;
            wiring_of_target[wiring.target] = -1;
            revalidate = true;
        }
    }
    for (auto& conversion : conversions) {
        if (conversion.live
            && (owned[conversion.target] == 0U
                || std::ranges::any_of(conversion.sources,
                    [&](const SignalId source) { return owned[source] == 0U; }))) {
            conversion.live = false;
            wiring_program[conversion.program] = 0U;
            for (const auto source : conversion.sources) {
                host_touched[source] = 1U;
            }
            host_touched[conversion.target] = 1U;
            conversion_of_target[conversion.target] = -1;
            revalidate = true;
        }
    }
    }
    // New host-access objects plan the design again (plan_access).
    {
        const bool primary = std::ranges::any_of(access_candidates,
            [](const std::uint8_t kind) { return kind == 1U; });
        const auto make_host_access = [&](const ContainerObjectId object) {
            for (const auto selected : { object, slice_alias_root(object) }) {
                if (host_access_objects[selected] == 0U) {
                    host_access_objects[selected] = 1U;
                    host_access_grew = true;
                }
            }
        };
        for (std::size_t object = 0U; object < object_count; ++object) {
            if (access_candidates[object] == (primary ? 1U : 2U)) {
                make_host_access(static_cast<ContainerObjectId>(object));
            }
        }
        for (const auto object : region_written_objects) {
            make_host_access(object);
        }
    }

    stage("driver_groups");
    const bool diagnose = plan_profile;
    if (diagnose) {
        std::map<std::string, std::size_t> reasons;
        std::map<std::string, std::string> examples;
        std::size_t owned_count { };
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            owned_count += owned[signal] != 0U ? 1U : 0U;
        }
        std::cerr << "fsim-kernel-plan: signals total=" << signal_count
                  << " owned=" << owned_count << '\n';
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            if (owned[signal] != 0U || proxy_signal[signal] != 0U) {
                continue;
            }
            const auto& node = graph_signals[signal];
            if (node.writers.empty()) {
                const std::string reason = std::string { "undriven:" }
                    + (alias_role[signal] != 0U ? "alias" : "plain")
                    + (basic_ok(signal) ? "" : ":not_basic")
                    + (basic_ok(signal, true) ? "" : ":not_basic_undriven")
                    + (alias_written[signal] != 0U ? ":alias_written" : "")
                    + (host_deposited[signal] != 0U ? ":host_deposited" : "")
                    + (mirror_of[signal] != no_signal ? ":mirror" : "")
                    + ":kind" + std::to_string(static_cast<int>(signals_[signal].value_kind))
                    + ":res" + std::to_string(static_cast<int>(signals_[signal].resolution))
                    + (vhdl_mode ? ":vhdl_mode" : "") + (mixed ? ":mixed" : "")
                    + ":scalar" + std::to_string(static_cast<int>(signals_[signal].systemverilog_scalar))
                    + (signals_[signal].event_variable ? ":event_variable" : "")
                    + (signals_[signal].charge_strength ? ":charge" : "")
                    + (graph_signals[signal].dynamic_fork_writers ? ":fork" : "")
                    + (host_touched[signal] != 0U ? ":host_touched" : "")
                    + (graph_signals[signal].writes_undeclared ? ":undeclared" : "")
                    + (graph_signals[signal].writers_unknown ? ":unknown" : "")
                    + (graph_signals[signal].descriptor.external_driver ? ":external" : "")
                    + (undriven_actual[signal] == 0U ? ":driven_actual" : "")
                    + (forces ? ":forces" : "") + (host_signals ? ":host_signals" : "");
                ++reasons[reason];
                examples.emplace(reason, signals_[signal].name);
                continue;
            }
            std::string reason = alias_role[signal] != 0U ? "alias:" : "";
            if (!basic_ok(signal)) {
                reason += host_touched[signal] != 0U ? "host_touched" : "basic";
            } else if (std::ranges::any_of(node.writers, [&](const auto& writer) {
                           return !candidates[writer.process];
                       })) {
                reason += "host_writer";
            } else if (!writers_ok(signal)) {
                reason += "undeclared_or_resolved";
            } else {
                reason += "container_unit";
            }
            ++reasons[reason];
            examples.emplace(reason, signals_[signal].name);
        }
        for (const auto& [reason, count] : reasons) {
            std::cerr << "fsim-kernel-plan: unowned reason=" << reason
                      << " count=" << count << " example=" << examples[reason]
                      << '\n';
        }
        std::map<std::string, std::size_t> rejected;
        std::map<std::string, std::string> rejected_examples;
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (candidates[index] || !views[index].valid()) {
                continue;
            }
            const auto& operations = views[index].operations();
            std::string reason = "shape";
            std::set<std::string> unsupported;
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                const auto operation = operations.expanded(op);
                const bool vhdl_process = views[index].scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog;
                if (!(vhdl_process
                            ? static_kernel_vhdl_operation_supported(operation)
                            : static_kernel_operation_supported(operation))
                    && !operation_holds<WaitSensitivity>(operation)
                    && !operation_holds<Halt>(operation)) {
                    unsupported.insert(operation_type_name(operation));
                }
            }
            if (!unsupported.empty()) {
                reason = "ops:";
                for (const auto& name : unsupported) {
                    reason += name + ",";
                }
            }
            if (reason == "shape" && !container_uses[index].empty()) {
                reason = "container";
            }
            ++rejected[reason];
            rejected_examples.emplace(reason, views[index].name());
        }
        if (const char* dump = std::getenv("FSIM_PROFILE_KERNEL_PLAN_DUMP")) {
            std::size_t dumped = 0U;
            for (std::size_t index = 0U; index < process_count && dumped < 12U;
                 ++index) {
                if (!views[index].valid()
                    || views[index].name().find(dump) == std::string::npos) {
                    continue;
                }
                ++dumped;
                const auto& operations = views[index].operations();
                std::cerr << "fsim-kernel-plan-dump: " << views[index].name()
                          << " candidate=" << (candidates[index] ? 1 : 0)
                          << " kind="
                          << (candidates[index]
                                     ? static_cast<int>(candidates[index]->kind)
                                     : -1)
                          << " domain="
                          << static_cast<int>(views[index].scheduling_domain())
                          << " sens=";
                for (const auto& entry : views[index].static_sensitivity()) {
                    std::cerr << entry.signal << '/'
                              << static_cast<int>(entry.edge) << ',';
                }
                std::cerr << " kinds=";
                for (const auto kind : views[index].register_value_kinds()) {
                    std::cerr << static_cast<int>(kind);
                }
                std::cerr << '\n';
                for (std::size_t op = 0U; op < operations.size(); ++op) {
                    visit_operation([&](const auto& value) {
                        using T = std::decay_t<decltype(value)>;
                        int status = 0;
                        char* name = abi::__cxa_demangle(
                            typeid(T).name(), nullptr, nullptr, &status);
                        std::string text = name != nullptr ? name : "?";
                        std::free(name);
                        std::cerr << "  " << op << ' ' << text;
                        if constexpr (requires { value.destination; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.destination)>>) {
                                std::cerr << " d=" << value.destination;
                            }
                        }
                        if constexpr (requires { value.signal; }) {
                            if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(value.signal)>>) {
                                std::cerr << " sig=" << ::fsim::runtime::simir::signal_field_id(value.signal) << '('
                                          << signals_[::fsim::runtime::simir::signal_field_id(value.signal)].name << ')';
                            }
                        }
                        if constexpr (requires { value.source; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.source)>>) {
                                std::cerr << " src=" << value.source;
                            }
                        }
                        if constexpr (requires { value.left; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.left)>>) {
                                std::cerr << " l=" << value.left;
                            }
                        }
                        if constexpr (requires { value.right; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.right)>>) {
                                std::cerr << " r=" << value.right;
                            }
                        }
                        if constexpr (requires { value.condition; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.condition)>>) {
                                std::cerr << " c=" << value.condition;
                            }
                        }
                        if constexpr (requires { value.target; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.target)>>) {
                                std::cerr << " t=" << value.target;
                            }
                        }
                        if constexpr (requires { value.offset; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.offset)>>) {
                                std::cerr << " off=" << value.offset;
                            }
                        }
                        if constexpr (requires { value.width; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.width)>>) {
                                std::cerr << " w=" << value.width;
                            }
                        }
                        if constexpr (requires { value.operation; }) {
                            std::cerr << " op=" << static_cast<int>(value.operation);
                        }
                        if constexpr (requires { value.lhs; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.lhs)>>) {
                                std::cerr << " lhs=" << value.lhs
                                          << " rhs=" << value.rhs;
                            }
                        }
                        if constexpr (requires { value.delay; }) {
                            if constexpr (std::is_integral_v<std::decay_t<
                                              decltype(value.delay)>>) {
                                std::cerr << " delay=" << value.delay;
                            }
                        }
                        std::cerr << '\n';
                    }, operations.expanded(op));
                }
            }
        }
        for (const auto& [reason, count] : rejected) {
            std::cerr << "fsim-kernel-plan: rejected reason=" << reason
                      << " count=" << count
                      << " example=" << rejected_examples[reason] << '\n';
        }
    }

    // Hosted VHDL processes (engine-v4-semantics S25a): in a VHDL or mixed
    // kernel every VHDL process that is not a native member is hosted, so the
    // kernel schedules it in its delta rounds and the reference evaluator
    // executes it. The delta exactness the two rules below protect then holds
    // without a closed kernel: a hosted process wakes in the delta after the
    // update that woke it (the kernel yields to the host once per round) and
    // writes through the host's update phase of its own delta, and a signal a
    // member writes and another member reads crosses the host in that phase
    // too. FSIM_STATIC_KERNEL_HOSTED_VHDL=0 restores the refusals.
    const bool hosted_vhdl_enabled = vhdl_mode
        && [] {
               const char* text = std::getenv("FSIM_STATIC_KERNEL_HOSTED_VHDL");
               return text == nullptr || std::string_view { text } != "0";
           }();
    // A postponed VHDL process is hosted like any other (S25a): the kernel
    // keeps it in its postponed region list and runs it after the last delta
    // cycle of the time step (1076-2019 14.7.5.3).
    // FSIM_STATIC_KERNEL_HOSTED_POSTPONED=0 restores the vhdl_postponed
    // refusal.
    const bool hosted_postponed_enabled = hosted_vhdl_enabled
        && [] {
               const char* text
                   = std::getenv("FSIM_STATIC_KERNEL_HOSTED_POSTPONED");
               return text == nullptr || std::string_view { text } != "0";
           }();
    if (vhdl_mode) {
        // Delta exactness holds only inside a closed VHDL kernel: every VHDL
        // process is a member, and every signal one member writes and
        // another reads is kernel-owned (a host round trip would add deltas).
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (views[index].valid() && !candidates[index]
                && host_program[index] == 0U
                && views[index].scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog) {
                // A postponed process runs in the last delta of the time
                // step (1076-2019 14.7.5.3): the kernel has no end-of-slot
                // region yet (workstream C5c, migration phase P4), so it
                // keeps the design off the kernel.
                if (hosted_vhdl_enabled
                    && (!views[index].postponed() || hosted_postponed_enabled)) {
                    continue;
                }
                if (diagnose) {
                    std::cerr << "fsim-kernel-plan: vhdl_partial process="
                              << views[index].name() << '\n';
                }
                return disable(hosted_vhdl_enabled ? "vhdl_postponed"
                                                   : "vhdl_partial");
            }
        }
        // Signals a VHDL behavioral thread waits on (its wait statements
        // and implicit sensitivity wait): a wait is a read for this rule.
        std::vector<std::uint8_t> vhdl_waited(signal_count, 0U);
        for (const auto& candidate : candidates) {
            if (candidate && candidate->vhdl
                && candidate->kind == behavioral_kind) {
                for (const auto signal : candidate->waited) {
                    vhdl_waited[signal] = 1U;
                }
                for (const auto& entry : candidate->sensitivity) {
                    vhdl_waited[entry.signal] = 1U;
                }
            }
        }
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            if (owned[signal] != 0U) {
                continue;
            }
            const auto& node = graph_signals[signal];
            const auto member_access = [&](const auto& accesses) {
                return std::ranges::any_of(accesses, [&](const auto& access) {
                    return access.process < process_count
                        && candidates[access.process];
                });
            };
            // SystemVerilog members exchange host signals through the host
            // as in a SystemVerilog kernel; only VHDL accesses need the
            // closed kernel.
            const auto vhdl_access = [&](const auto& accesses) {
                return std::ranges::any_of(accesses, [&](const auto& access) {
                    return access.process < process_count
                        && candidates[access.process]
                        && candidates[access.process]->vhdl;
                });
            };
            if (!hosted_vhdl_enabled && member_access(node.writers)
                && (member_access(node.readers) || vhdl_waited[signal] != 0U)
                && (!mixed || vhdl_access(node.writers)
                    || vhdl_access(node.readers)
                    || vhdl_waited[signal] != 0U)) {
                if (diagnose) {
                    const auto& info = signals_[signal];
                    std::cerr << "fsim-kernel-plan: vhdl_unowned signal="
                              << info.name << " basic=" << basic_ok(signal)
                              << " writers_ok=" << writers_ok(signal)
                              << " host_touched=" << int { host_touched[signal] }
                              << " fork=" << node.dynamic_fork_writers
                              << " partial=" << node.partial_projected_transactions
                              << " kind=" << static_cast<int>(info.value_kind)
                              << " resolution=" << static_cast<int>(info.resolution)
                              << " implicit=" << info.implicit_driver.has_value()
                              << " width=" << signals_[signal].initial_value.width()
                              << " alias=" << int { alias_role[signal] }
                              << " writers=";
                    for (const auto& writer : node.writers) {
                        std::cerr << views[writer.process].name() << ',';
                    }
                    std::cerr << '\n';
                }
                return disable("vhdl_unowned");
            }
        }
    }

    // Hosted processes (StaticKernelMemberKind::hosted, engine-v4-semantics
    // S25): every valid SystemVerilog process that is neither a native member
    // nor a host program is scheduled by the kernel and executed by the
    // reference evaluator, so the host scheduler runs no SimIR process of an
    // admitted kernel. This only widens an admitted design; every design-level
    // refusal above is unchanged. VHDL and mixed kernels (delta rounds) keep
    // their host processes (Phase 2).
    // BEGIN P4 hosted regions: the processes of the observed, reactive and
    // postponed regions, final blocks and package static initializers are
    // hosted too (S25 region model). FSIM_STATIC_KERNEL_HOSTED_REGIONS=0
    // keeps them on the host scheduler.
    std::vector<std::uint8_t> hosted(process_count, 0U);
    {
        const char* hosted_text = std::getenv("FSIM_STATIC_KERNEL_HOSTED");
        const bool hosted_enabled = !vhdl_mode
            && (hosted_text == nullptr
                || std::string_view { hosted_text } != "0");
        const char* regions_text
            = std::getenv("FSIM_STATIC_KERNEL_HOSTED_REGIONS");
        const bool regions_enabled = regions_text == nullptr
            || std::string_view { regions_text } != "0";
        for (std::size_t index = 0U; hosted_enabled && index < process_count;
             ++index) {
            const auto& view = views[index];
            if (!view.valid() || candidates[index] || host_program[index] != 0U
                || systemc_process[index] != 0U
                || view.scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog) {
                continue;
            }
            if (!regions_enabled) {
                const char* region = view.observed()   ? "observed"
                    : view.reactive()                  ? "reactive"
                    : view.postponed()                 ? "postponed"
                    : view.final()                     ? "final"
                                                       : nullptr;
                if (region != nullptr) {
                    if (census) {
                        rejection[index]
                            = std::string { "hosted_region_" } + region;
                    }
                    continue;
                }
                if (startup_initializer_phase(view.startup_phase())) {
                    continue;
                }
            }
            hosted[index] = 1U;
        }
    }
    // END P4 hosted regions

    // Hosted VHDL processes (S25a): the VHDL processes that are neither
    // native members nor host programs. They read and write host signals
    // (host_touched above), wake through the host's signal fanout, and the
    // kernel runs them in its delta round. Host programs (resolvers and
    // conversion drivers) run inside the host's update commit
    // (run_vhdl_resolver) and are not scheduled processes, so they stay as
    // they are until the kernel owns that commit (C5b).
    stage("diagnose_containers");
    for (std::size_t index = 0U; hosted_vhdl_enabled && index < process_count;
         ++index) {
        const auto& view = views[index];
        if (!view.valid() || candidates[index] || host_program[index] != 0U
            || systemc_process[index] != 0U
            || view.scheduling_domain()
                == ProcessSchedulingDomain::systemverilog
            || (view.postponed() && !hosted_postponed_enabled)) {
            continue;
        }
        hosted[index] = 1U;
    }

    // SystemVerilog-domain processes of a VHDL kernel (S25a). The driver
    // process of S'DELAYED, S'TRANSACTION, S'STABLE and S'QUIET is a
    // scheduled process of the SystemVerilog scheduling domain with no
    // initial run; the processes of a Verilog unit that the kernel cannot
    // run natively (a register of a VHDL value kind read across the language
    // boundary, for example) are SystemVerilog-domain processes too. The
    // VHDL kernel hosts the Active-region ones like VHDL processes: a wake
    // from the other domain runs in the next delta (queue_next_delta, as the
    // host does; 1076-2019 14.7.5.3), one from its own domain in the current
    // Active region, and its assignments are the host's staged updates.
    // FSIM_STATIC_KERNEL_HOSTED_IMPLICIT=0 keeps them on the host.
    {
        const char* implicit_text
            = std::getenv("FSIM_STATIC_KERNEL_HOSTED_IMPLICIT");
        const bool implicit_enabled = hosted_vhdl_enabled
            && (implicit_text == nullptr
                || std::string_view { implicit_text } != "0");
        for (std::size_t index = 0U; implicit_enabled && index < process_count;
             ++index) {
            const auto& view = views[index];
            if (!view.valid() || candidates[index] || host_program[index] != 0U
                || systemc_process[index] != 0U
                || view.scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog
                || view.postponed() || view.observed() || view.reactive()
                || view.final()
                || startup_initializer_phase(view.startup_phase())) {
                continue;
            }
            hosted[index] = 1U;
        }
    }

    // Dead-logic removal (engine-v4 plan 3.1, 3.6): a member whose only
    // effects are writes that no live process reads, and that nothing
    // outside the processes observes, changes nothing a run can see except
    // a read of a named net on demand. Such a member is lazy: never
    // scheduled, and evaluated from its current inputs when what it writes
    // is read (StaticKernel::materialize), which the eligibility rule below
    // makes exact. Live roots are every process outside the native members,
    // every member that cannot be lazy (state, effects beyond plain writes:
    // output, assertion, randomization, a runtime error check, a nonblocking,
    // delayed or waveform write), every signal the host owns or touches,
    // and every signal a client outside the processes may observe. Liveness
    // flows from a live process to what it reads and from a live signal or
    // container to its writers. Members on a cycle of activations stay live:
    // such a cycle need not settle (IEEE 1800-2023 4.7). Coverage, the
    // debugger and publish-all turn the removal off; a foreign library or a
    // trace watching a dead signal revives its writers (StaticKernel::watch).
    std::vector<std::uint8_t> lazy(process_count, 0U);
    {
        const char* dead_text = std::getenv("FSIM_STATIC_KERNEL_DEAD_LOGIC");
        bool enabled = (dead_text == nullptr || std::string_view { dead_text } != "0")
            && !host_all && !observe_all && !access.coverage && !access.debug
            && !publish_all && graph.access_inventory_complete()
            && graph_processes.size() == process_count;
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            enabled = !views[index].valid() || !graph_processes[index].dependencies_unknown;
        }
        std::vector<std::uint8_t> live_process(process_count, 0U);
        std::vector<std::uint8_t> live_signal(signal_count, 0U);
        std::vector<std::uint8_t> live_container(object_count, 0U);
        std::vector<ProcessId> process_work;
        std::vector<SignalId> signal_work;
        std::vector<ContainerObjectId> container_work;
        const auto mark_process = [&](const std::size_t process) {
            if (process < process_count && live_process[process] == 0U) {
                live_process[process] = 1U;
                process_work.push_back(static_cast<ProcessId>(process));
            }
        };
        const auto mark_signal = [&](const SignalId signal) {
            if (signal < signal_count && live_signal[signal] == 0U) {
                live_signal[signal] = 1U;
                signal_work.push_back(signal);
            }
        };
        const auto mark_container = [&](const ContainerObjectId object) {
            if (object < object_count && live_container[object] == 0U) {
                live_container[object] = 1U;
                container_work.push_back(object);
            }
        };
        const auto propagate = [&] {
            while (!process_work.empty() || !signal_work.empty()
                || !container_work.empty()) {
                if (!process_work.empty()) {
                    const auto process = process_work.back();
                    process_work.pop_back();
                    const auto& node = graph_processes[process];
                    for (const auto& read : node.reads) {
                        mark_signal(read.signal);
                    }
                    for (const auto& sensitivity : node.sensitivities) {
                        mark_signal(sensitivity.signal);
                    }
                    for (const auto object : container_uses[process]) {
                        mark_container(object);
                    }
                } else if (!signal_work.empty()) {
                    const auto signal = signal_work.back();
                    signal_work.pop_back();
                    for (const auto& writer : graph_signals[signal].writers) {
                        mark_process(writer.process);
                    }
                } else {
                    const auto object = container_work.back();
                    container_work.pop_back();
                    for (const auto process : accessors[object]) {
                        mark_process(process);
                    }
                }
            }
        };
        // Operations whose only effects are register values and immediate
        // signal and container writes (blocking, or a continuous
        // assignment's update): a lazy run at a read has no later region to
        // defer a nonblocking update to. Per shared body, in a memo of the
        // caller's.
        using EffectFreeBodies = std::unordered_map<const void*, bool>;
        const auto effect_free = [&](EffectFreeBodies& effect_free_body,
                                     const ProcessProgramView& view) {
            // Operation overrides make one body's instances differ.
            const auto* const body = view.operations().has_operation_overrides()
                ? nullptr : view.operations().body_identity();
            if (body != nullptr) {
                if (const auto found = effect_free_body.find(body);
                    found != effect_free_body.end()) {
                    return found->second;
                }
            }
            const auto& operations = view.operations();
            bool free = true;
            for (std::size_t op = 0U; free && op < operations.size(); ++op) {
                free = visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, WriteUpdate>
                        || std::is_same_v<T, WriteUpdateSlice>
                        || std::is_same_v<T, WriteUpdateDynamicSlice>
                        || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                        // A continuous assignment's update applies at once;
                        // a nonblocking one waits for the NBA region.
                        return value.domain != SignalUpdateDomain::systemverilog_nba;
                    } else if constexpr (std::is_same_v<T, Halt>) {
                        // The end of a process that runs once; not an exit.
                        return !value.program_exit;
                    } else {
                        return std::is_same_v<T, LoadConstant>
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
                            || std::is_same_v<T, ConditionalSelect>
                            || std::is_same_v<T, ReadSignal>
                            || std::is_same_v<T, SignalEvent>
                            || std::is_same_v<T, SignalLastValue>
                            || std::is_same_v<T, SignalLastEvent>
                            || std::is_same_v<T, SignalActive>
                            || std::is_same_v<T, SignalLastActive>
                            || std::is_same_v<T, WriteBlocking>
                            || std::is_same_v<T, WriteBlockingSlice>
                            || std::is_same_v<T, WriteBlockingDynamicSlice>
                            || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                            || std::is_same_v<T, ContainerRead>
                            || std::is_same_v<T, ContainerWrite>
                            || std::is_same_v<T, ContainerElementRead>
                            || std::is_same_v<T, ContainerElementWrite>
                            || std::is_same_v<T, Jump>
                            || std::is_same_v<T, Branch>
                            || std::is_same_v<T, Call>
                            || std::is_same_v<T, Return>
                            || std::is_same_v<T, CallableFramePush>
                            || std::is_same_v<T, CallableFramePop>
                            || std::is_same_v<T, DebugPoint>
                            || std::is_same_v<T, WaitSensitivity>;
                    }
                }, operations.at(op));
            }
            if (body != nullptr) {
                effect_free_body.emplace(body, free);
            }
            return free;
        };
        // A dead member can be left unscheduled and evaluated when its
        // output is read only if its value then is the value it would have
        // had: a combinational SystemVerilog member that runs at time zero
        // (continuous assignment, always_comb) and is sensitive to every
        // kernel-owned signal it reads, with no container access and no
        // effect but its writes. Any other candidate is a root, so what it
        // reads stays computed.
        const auto lazy_ok = [&](EffectFreeBodies& effect_free_bodies,
                                 const std::size_t index) {
            const auto& candidate = candidates[index];
            if (!candidate || candidate->vhdl || !candidate->run_at_start
                || candidate->kind != static_cast<std::uint8_t>(
                       StaticKernelMemberKind::combinational)
                || !container_uses[index].empty()
                || !effect_free(effect_free_bodies, views[index])) {
                return false;
            }
            return std::ranges::all_of(graph_processes[index].reads,
                [&](const Sensitivity& read) {
                    return read.signal < signal_count && owned[read.signal] != 0U
                        && alias_role[read.signal] == 0U
                        && std::ranges::any_of(candidate->sensitivity,
                            [&](const Sensitivity& sensitivity) {
                                // Width 0 is the whole signal.
                                return sensitivity.signal == read.signal
                                    && sensitivity.edge == EdgeKind::any
                                    && (sensitivity.width == 0U
                                        || (read.width != 0U
                                            && sensitivity.offset <= read.offset
                                            && read.offset + read.width
                                                <= sensitivity.offset
                                                    + sensitivity.width));
                            });
                });
        };
        // Candidates whose trigger edges stay inside the dead set: lazy only
        // off a cycle of activations.
        std::vector<std::uint8_t> sensitive(signal_count, 0U);
        std::vector<std::vector<ProcessId>> triggered(signal_count);
        if (enabled) {
            // Which processes may be lazy, on the --jobs threads (one flag
            // per process, one body memo per worker).
            std::vector<std::uint8_t> may_be_lazy(process_count, 0U);
            std::vector<EffectFreeBodies> worker_effect_free_bodies(
                support::parallel_workers(process_count));
            support::parallel_for(process_count,
                [&](const std::size_t worker, const std::size_t index) {
                if (views[index].valid()
                    && lazy_ok(worker_effect_free_bodies[worker], index)) {
                    may_be_lazy[index] = 1U;
                }
            });
            for (std::size_t index = 0U; index < process_count; ++index) {
                const auto& candidate = candidates[index];
                if (!views[index].valid()) {
                    continue;
                }
                if (may_be_lazy[index] == 0U) {
                    mark_process(index);
                }
                if (!candidate) {
                    continue;
                }
                for (const auto& sensitivity : candidate->sensitivity) {
                    if (sensitivity.signal < signal_count) {
                        triggered[sensitivity.signal].push_back(
                            static_cast<ProcessId>(index));
                    }
                }
            }
            for (SignalId signal = 0U; signal < signal_count; ++signal) {
                const auto& node = graph_signals[signal];
                const auto& info = signals_[signal];
                if (owned[signal] == 0U || host_touched[signal] != 0U
                    || alias_role[signal] != 0U
                    || node.descriptor.observations != RegionObservation::none
                    || (static_cast<std::uint32_t>(node.observations)
                           & static_cast<std::uint32_t>(RegionObservation::unknown
                               | RegionObservation::coverage)) != 0U
                    || node.writers_unknown || node.descriptor.external_driver
                    || info.implicit_driver.has_value()) {
                    mark_signal(signal);
                }
            }
            for (std::size_t object = 0U; object < object_count; ++object) {
                if (packed_alias[object] || has_element_alias[object] != 0U) {
                    mark_container(static_cast<ContainerObjectId>(object));
                }
            }
            propagate();
            // Tarjan over the dead candidates' trigger edges (a write to a
            // signal another dead candidate is sensitive to); a member on a
            // cycle, a self-trigger included, becomes a root.
            for (bool cycles = true; cycles;) {
                cycles = false;
                std::vector<std::uint32_t> order(process_count, 0U);
                std::vector<std::uint32_t> low(process_count, 0U);
                std::vector<std::uint8_t> on_stack(process_count, 0U);
                std::vector<ProcessId> stack;
                std::uint32_t counter = 0U;
                const auto successors = [&](const ProcessId process) {
                    std::vector<ProcessId> next;
                    for (const auto& write : graph_processes[process].writes) {
                        if (write.signal < signal_count) {
                            for (const auto target : triggered[write.signal]) {
                                if (live_process[target] == 0U) {
                                    next.push_back(target);
                                }
                            }
                        }
                    }
                    return next;
                };
                struct Frame {
                    ProcessId process;
                    std::vector<ProcessId> next;
                    std::size_t at { };
                };
                for (ProcessId root = 0U; root < process_count; ++root) {
                    if (live_process[root] != 0U || !candidates[root]
                        || order[root] != 0U) {
                        continue;
                    }
                    std::vector<Frame> frames;
                    const auto enter = [&](const ProcessId process) {
                        order[process] = low[process] = ++counter;
                        stack.push_back(process);
                        on_stack[process] = 1U;
                        frames.push_back({ process, successors(process) });
                    };
                    enter(root);
                    while (!frames.empty()) {
                        auto& frame = frames.back();
                        if (frame.at < frame.next.size()) {
                            const auto target = frame.next[frame.at++];
                            if (target == frame.process) {
                                mark_process(target);
                                cycles = true;
                            } else if (order[target] == 0U) {
                                enter(target);
                            } else if (on_stack[target] != 0U) {
                                low[frame.process]
                                    = std::min(low[frame.process], order[target]);
                            }
                            continue;
                        }
                        const auto process = frame.process;
                        frames.pop_back();
                        if (!frames.empty()) {
                            low[frames.back().process]
                                = std::min(low[frames.back().process], low[process]);
                        }
                        if (low[process] != order[process]) {
                            continue;
                        }
                        std::vector<ProcessId> component;
                        ProcessId popped { };
                        do {
                            popped = stack.back();
                            stack.pop_back();
                            on_stack[popped] = 0U;
                            component.push_back(popped);
                        } while (popped != process);
                        if (component.size() > 1U) {
                            for (const auto member_process : component) {
                                mark_process(member_process);
                            }
                            cycles = true;
                        }
                    }
                }
                propagate();
            }
            for (std::size_t index = 0U; index < process_count; ++index) {
                lazy[index] = candidates[index] && live_process[index] == 0U ? 1U : 0U;
            }
        }
    }

    stage("hosted_lazy");
    // VHDL delta collapsing, exact subset (owner 2026-10-27). A VHDL member
    // whose any-edge sensitivity covers everything it reads and whose only
    // effects are zero-delay assignments to signals it alone drives computes
    // a function of its inputs. The kernel may evaluate such a member inside
    // the update phase that changed its inputs, writing its outputs in the
    // same phase, instead of one delta later, when no reader can tell: every
    // reader of what it writes is another such member (it recomputes from
    // the settled values), or a VHDL member that reads it only as data and
    // wakes only on signals that change before the first delta of a time
    // step. Such a member runs only in that first delta, when the delta
    // schedule has settled every chain anyway. A signal changes only before
    // the first delta when every writer is a SystemVerilog thread that
    // suspends only on a positive constant delay (a clock generator): the
    // kernel runs it before the time step's first round. The kernel confirms
    // each member's purity on its compiled code and keeps the subset closed
    // under the reader rule (StaticKernel::plan_delta_collapse). Coverage
    // and the debugger turn it off; a watch or a foreign write ends it at
    // run time (StaticKernel::open_boundary).
    std::vector<std::uint8_t> collapse(process_count, 0U);
    // First-delta members whose assignments are all zero-delay, and
    // delay-only threads: what they write changes at most once per time
    // step, no later than the update phase of its first delta
    // (StaticKernel::decide_delta_collapse's guarded groups).
    std::vector<std::uint8_t> first_delta_writer(process_count, 0U);
    {
        // FSIM_PROFILE_KERNEL_PLAN: why each candidate stays out.
        std::vector<const char*> why(diagnose ? process_count : 0U, nullptr);
        std::vector<ProcessId> why_reader(diagnose ? process_count : 0U,
            std::numeric_limits<ProcessId>::max());
        const char* collapse_text = std::getenv("FSIM_STATIC_KERNEL_DELTA_COLLAPSE");
        bool enabled = vhdl_mode
            && (collapse_text == nullptr || std::string_view { collapse_text } != "0")
            && !host_all && !observe_all && !access.coverage && !access.debug
            && !publish_all && graph.access_inventory_complete()
            && graph_processes.size() == process_count;
        // An operation whose accesses are opaque could write anything.
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            enabled = !views[index].valid() || !graph_processes[index].dependencies_unknown;
        }
        // A thread whose only suspensions are positive constant delays and
        // whose only effects are immediate or nonblocking writes.
        const auto clock_thread = [&](const ProcessId process) {
            if (process >= process_count || !candidates[process]
                || candidates[process]->kind != behavioral_kind
                || candidates[process]->vhdl || !candidates[process]->waited.empty()
                || !graph_processes[process].sensitivities.empty()
                || graph_processes[process].dependencies_unknown
                || !container_uses[process].empty()) {
                return false;
            }
            const auto& operations = views[process].operations();
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                if (const auto* wait = operation_get_if<WaitFor>(&operation)) {
                    if (wait->source || wait->delay == 0U) {
                        return false;
                    }
                    continue;
                }
                if (const auto* read = operation_get_if<ReadSignal>(&operation)) {
                    if (read->kind != SignalReadKind::current || read->clock
                        || read->gate) {
                        return false;
                    }
                    continue;
                }
                if (!(operation_holds<WaitForever>(operation)
                        || operation_holds<Halt>(operation)
                        || operation_holds<Jump>(operation)
                        || operation_holds<Branch>(operation)
                        || operation_holds<DebugPoint>(operation)
                        || operation_holds<LoadConstant>(operation)
                        || operation_holds<CopyRegister>(operation)
                        || operation_holds<ConvertToTwoState>(operation)
                        || operation_holds<UnaryNot>(operation)
                        || operation_holds<LogicalNot>(operation)
                        || operation_holds<LogicalBinary>(operation)
                        || operation_holds<Binary>(operation)
                        || operation_holds<Reduction>(operation)
                        || operation_holds<Shift>(operation)
                        || operation_holds<Extract>(operation)
                        || operation_holds<Concatenate>(operation)
                        || operation_holds<Insert>(operation)
                        || operation_holds<ConditionalSelect>(operation)
                        || operation_holds<WriteBlocking>(operation)
                        || operation_holds<WriteBlockingSlice>(operation)
                        || operation_holds<WriteUpdate>(operation)
                        || operation_holds<WriteUpdateSlice>(operation))) {
                    return false;
                }
            }
            return true;
        };
        const auto plain_signal = [&](const SignalId signal) {
            const auto& node = graph_signals[signal];
            return owned[signal] != 0U && alias_role[signal] == 0U
                && host_touched[signal] == 0U && !node.writes_undeclared
                && !node.writers.empty() && !node.descriptor.external_driver
                && !signals_[signal].implicit_driver.has_value();
        };
        // A host signal nothing writes keeps its initial value.
        const auto constant_input = [&](const SignalId signal) {
            const auto& node = graph_signals[signal];
            return node.writers.empty() && !node.writes_undeclared
                && host_touched[signal] == 0U && !node.descriptor.external_driver
                && (static_cast<std::uint32_t>(node.observations)
                       & static_cast<std::uint32_t>(RegionObservation::mutation
                           | RegionObservation::unknown))
                    == 0U;
        };
        // Signals that change only before a time step's first delta.
        std::vector<std::uint8_t> time_only(signal_count, 0U);
        for (SignalId signal = 0U; enabled && signal < signal_count; ++signal) {
            const auto& node = graph_signals[signal];
            time_only[signal] = (plain_signal(signal)
                    && (static_cast<std::uint32_t>(node.observations)
                           & static_cast<std::uint32_t>(RegionObservation::mutation
                               | RegionObservation::unknown))
                        == 0U
                    && std::ranges::all_of(node.writers,
                        [&](const RegionAccess& writer) {
                            // A process that runs once runs at time zero.
                            return clock_thread(writer.process)
                                || (writer.process < process_count
                                    && candidates[writer.process]
                                    && candidates[writer.process]->kind == 2U);
                        }))
                    || constant_input(signal)
                ? 1U : 0U;
        }
        // Readers that wake only on such signals.
        std::vector<std::uint8_t> first_delta(process_count, 0U);
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            const auto& candidate = candidates[index];
            first_delta[index] = candidate && candidate->vhdl
                    && candidate->kind != behavioral_kind && lazy[index] == 0U
                    && !candidate->sensitivity.empty()
                    && std::ranges::all_of(candidate->sensitivity,
                        [&](const Sensitivity& sensitivity) {
                            return sensitivity.signal < signal_count
                                && time_only[sensitivity.signal] != 0U;
                        })
                ? 1U : 0U;
        }
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            if (first_delta[index] == 0U || !views[index].valid()) {
                continue;
            }
            const auto& operations = views[index].operations();
            bool zero_delay = true;
            for (std::size_t op = 0U; zero_delay && op < operations.size(); ++op) {
                Operation expanded_scratch;
                const auto& operation = operations.expanded_ref(op, expanded_scratch);
                zero_delay = !(operation_holds<WriteAfter>(operation)
                    || operation_holds<WriteAfterSlice>(operation)
                    || operation_holds<WriteAfterDynamicSlice>(operation)
                    || operation_holds<WriteAfterDynamicPartSlice>(operation)
                    || operation_holds<WriteInertial>(operation)
                    || operation_holds<WriteInertialSlice>(operation)
                    || operation_holds<WriteNetDelay>(operation)
                    || operation_holds<WriteInertialDynamicSlice>(operation)
                    || operation_holds<WriteInertialDynamicPartSlice>(operation)
                    || operation_holds<WriteProjectedWaveform>(operation)
                    || operation_holds<WriteProjectedWaveformSlice>(operation)
                    || operation_holds<WriteProjectedWaveformDynamicSlice>(operation)
                    || operation_holds<WriteDelayed>(operation));
                // A VHDL assignment without `after` is projected at zero delay.
                if (const auto* write = operation_get_if<WriteProjected>(&operation)) {
                    zero_delay = zero_delay && write->delay == 0U;
                } else if (const auto* slice
                           = operation_get_if<WriteProjectedSlice>(&operation)) {
                    zero_delay = zero_delay && slice->delay == 0U;
                } else if (const auto* dynamic
                           = operation_get_if<WriteProjectedDynamicSlice>(&operation)) {
                    zero_delay = zero_delay && dynamic->delay == 0U;
                }
            }
            first_delta_writer[index] = zero_delay ? 1U : 0U;
        }
        // A delay-only thread's writes change signals before the first
        // delta (it resumes outside the kernel's rounds, and its writes wake
        // their readers into the next round); a process that runs once runs
        // at time zero, where nothing collapses.
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            if (clock_thread(static_cast<ProcessId>(index))
                || (candidates[index] && candidates[index]->kind == 2U)) {
                first_delta_writer[index] = 1U;
            }
        }
        // A slice driver: another VHDL kernel member may drive the rest of a
        // collapsed member's output. Each scalar subelement then has one
        // source (IEEE 1076-2019 14.7.2), so the kernel's commit of each
        // driver's bits is the signal's value whichever delta each runs in.
        const auto disjoint_writer = [&](const RegionSignalNode& written,
                                         const std::size_t index,
                                         const RegionAccess& writer) {
            if (writer.process == index) {
                return true;
            }
            if (writer.process >= process_count || !candidates[writer.process]
                || !candidates[writer.process]->vhdl) {
                return false;
            }
            return std::ranges::none_of(written.writers,
                [&](const RegionAccess& own) {
                    return own.process == index
                        && (own.width == 0U || writer.width == 0U
                            || (own.offset < writer.offset + writer.width
                                && writer.offset < own.offset + own.width));
                });
        };
        // Live pure-routing programs (wirings and port drivers): the kernel
        // copies each in the update phase that changes its source, so its
        // target changes in the same delta as the source does (IEEE
        // 1076-2019 14.7.3.3). A collapsed member's change reaches the
        // targets' readers in the phase the member runs in. A conversion
        // is not followed: its function may check, assert or report, and
        // would no longer see the source's intermediate values.
        std::vector<std::vector<SignalId>> follows(enabled ? process_count : 0U);
        for (const auto& wiring : driver_wirings) {
            // (A mirror feeds a resolution, which is not a copy.)
            if (enabled && wiring.live && !wiring.mirror
                && wiring.program < process_count) {
                follows[wiring.program].push_back(wiring.target);
            }
        }
        for (const auto& wiring : wirings) {
            if (enabled && wiring.live && wiring.program < process_count) {
                follows[wiring.program].push_back(wiring.target);
            }
        }
        const auto followed = [&](const SignalId target) {
            if (target >= signal_count) {
                return false;
            }
            const auto& node = graph_signals[target];
            return owned[target] != 0U && alias_role[target] == 0U
                && host_touched[target] == 0U
                && node.observations == RegionObservation::none
                && node.descriptor.observations == RegionObservation::none;
        };
        // Calls visit(reader) for each reader of `signal`, directly or
        // through live pure-routing programs, until it returns false;
        // false also when a followed target is observable outside the
        // kernel (no_reader is then the failing reader).
        constexpr ProcessId no_reader = std::numeric_limits<ProcessId>::max();
        const auto each_reader = [&](const auto& self, const SignalId signal,
                                     const auto& visit, ProcessId& failed,
                                     const std::uint32_t depth) -> bool {
            for (const auto& reader : graph_signals[signal].readers) {
                if (reader.process < process_count
                    && !follows[reader.process].empty()) {
                    for (const auto target : follows[reader.process]) {
                        if (depth == 16U || !followed(target)) {
                            failed = no_reader;
                            return false;
                        }
                        if (!support::with_stack([&] { return self(self, target, visit, failed, depth + 1U); })) {
                            return false;
                        }
                    }
                    continue;
                }
                if (!visit(reader.process)) {
                    failed = reader.process;
                    return false;
                }
            }
            return true;
        };
        for (std::size_t index = 0U; enabled && index < process_count; ++index) {
            const auto& candidate = candidates[index];
            if (!candidate || !candidate->vhdl || !candidate->run_at_start
                || lazy[index] != 0U
                || candidate->kind != static_cast<std::uint8_t>(
                       StaticKernelMemberKind::combinational)
                || !container_uses[index].empty() || !views[index].valid()
                || graph_processes[index].dependencies_unknown
                || graph_processes[index].writes.empty()) {
                continue;
            }
            const auto& node = graph_processes[index];
            const bool covered = std::ranges::all_of(node.reads,
                [&](const Sensitivity& read) {
                    return read.signal < signal_count
                        && (owned[read.signal] != 0U || constant_input(read.signal))
                        && alias_role[read.signal] == 0U
                        && std::ranges::any_of(candidate->sensitivity,
                            [&](const Sensitivity& sensitivity) {
                                return sensitivity.signal == read.signal
                                    && sensitivity.edge == EdgeKind::any
                                    && (sensitivity.width == 0U
                                        || (read.width != 0U
                                            && sensitivity.offset <= read.offset
                                            && read.offset + read.width
                                                <= sensitivity.offset
                                                    + sensitivity.width));
                            });
                });
            const bool outputs = std::ranges::all_of(node.writes,
                [&](const Process::DriverRegion& region) {
                    if (region.signal >= signal_count || !plain_signal(region.signal)) {
                        return false;
                    }
                    const auto& written = graph_signals[region.signal];
                    return written.observations == RegionObservation::none
                        && written.descriptor.observations == RegionObservation::none
                        && std::ranges::all_of(written.writers,
                            [&](const RegionAccess& writer) {
                                return disjoint_writer(written, index, writer);
                            });
                });
            collapse[index] = covered && outputs ? 1U : 0U;
            if (diagnose && collapse[index] == 0U) {
                why[index] = "outputs";
                for (const auto& read : node.reads) {
                    if (read.signal >= signal_count
                        || (owned[read.signal] == 0U && !constant_input(read.signal))) {
                        why[index] = "reads_unowned";
                        break;
                    }
                    if (alias_role[read.signal] != 0U) {
                        why[index] = "reads_alias";
                        break;
                    }
                }
                if (!covered && std::string_view { why[index] } == "outputs") {
                    why[index] = "reads_uncovered";
                }
                if (covered) {
                    for (const auto& region : node.writes) {
                        if (region.signal >= signal_count) {
                            break;
                        }
                        const auto& written = graph_signals[region.signal];
                        why[index] = owned[region.signal] == 0U ? "outputs_unowned"
                            : alias_role[region.signal] != 0U ? "outputs_alias"
                            : host_touched[region.signal] != 0U ? "outputs_host"
                            : !plain_signal(region.signal) ? "outputs_driver"
                            : written.observations != RegionObservation::none
                                || written.descriptor.observations != RegionObservation::none
                            ? "outputs_observed"
                            : !std::ranges::all_of(written.writers,
                                  [&](const RegionAccess& writer) {
                                      return disjoint_writer(written, index, writer);
                                  })
                            ? "outputs_writers" : nullptr;
                        if (why[index] != nullptr) {
                            break;
                        }
                    }
                }
            }
        }
        // Close the subset under the reader rule; a member on a cycle of
        // collapsed members (or reading its own output) leaves it.
        std::vector<std::uint32_t> indegree(process_count, 0U);
        std::vector<ProcessId> ready;
        for (bool changed = enabled; changed;) {
            changed = false;
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (collapse[index] == 0U) {
                    continue;
                }
                ProcessId failed = no_reader;
                const bool readers_ok = std::ranges::all_of(
                    graph_processes[index].writes,
                    [&](const Process::DriverRegion& region) {
                        return each_reader(each_reader, region.signal,
                            [&](const ProcessId reader) {
                                return reader < process_count && reader != index
                                    && (collapse[reader] != 0U
                                        || first_delta[reader] != 0U);
                            },
                            failed, 0U);
                    });
                if (!readers_ok) {
                    collapse[index] = 0U;
                    changed = true;
                    if (diagnose && why[index] == nullptr) {
                        // The first reader that fails the rule.
                        const auto other = failed;
                        const auto* found = other < process_count
                                && candidates[other]
                            ? &*candidates[other] : nullptr;
                        why_reader[index] = other;
                        why[index] = other == no_reader ? "reader_follow_observed"
                            : other == index ? "reader_self"
                            : found == nullptr ? "reader_host"
                            : found->kind == behavioral_kind
                            ? (found->vhdl ? "reader_vhdl_thread" : "reader_sv_thread")
                            : !found->vhdl ? "reader_sv"
                            : why[other] != nullptr ? "reader_vhdl_rejected"
                            : "reader_vhdl_wakes";
                    }
                }
            }
            if (changed) {
                continue;
            }
            // Kahn over writer -> collapsed reader: what remains is on or
            // behind a cycle.
            std::ranges::fill(indegree, 0U);
            const auto for_each_successor = [&](const std::size_t index,
                                                const auto& visit) {
                for (const auto& region : graph_processes[index].writes) {
                    ProcessId failed = no_reader;
                    each_reader(each_reader, region.signal,
                        [&](const ProcessId reader) {
                            if (reader < process_count && collapse[reader] != 0U) {
                                visit(reader);
                            }
                            return true;
                        },
                        failed, 0U);
                }
            };
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (collapse[index] != 0U) {
                    for_each_successor(index,
                        [&](const ProcessId reader) { ++indegree[reader]; });
                }
            }
            ready.clear();
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (collapse[index] != 0U && indegree[index] == 0U) {
                    ready.push_back(static_cast<ProcessId>(index));
                }
            }
            while (!ready.empty()) {
                const auto process = ready.back();
                ready.pop_back();
                for_each_successor(process, [&](const ProcessId reader) {
                    if (--indegree[reader] == 0U) {
                        ready.push_back(reader);
                    }
                });
            }
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (collapse[index] != 0U && indegree[index] != 0U) {
                    collapse[index] = 0U;
                    changed = true;
                    if (diagnose) {
                        why[index] = "cycle";
                    }
                }
            }
        }
        if (diagnose && enabled) {
            std::map<std::string, std::size_t> reasons;
            std::map<std::string, std::string> examples;
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (why[index] != nullptr) {
                    ++reasons[why[index]];
                    const auto reader = why_reader[index];
                    examples.try_emplace(why[index],
                        std::string { views[index].name() }
                            + (reader < process_count
                                    ? " <- " + std::string { views[reader].name() }
                                    : std::string { }));
                }
            }
            // The first sensitivity signal of each VHDL member that is not
            // time-only, by cause.
            std::map<std::string, std::size_t> clocks;
            std::map<std::string, std::string> clock_examples;
            for (std::size_t index = 0U; index < process_count; ++index) {
                const auto& candidate = candidates[index];
                if (!candidate || !candidate->vhdl || first_delta[index] != 0U
                    || candidate->kind == behavioral_kind) {
                    continue;
                }
                for (const auto& sensitivity : candidate->sensitivity) {
                    const auto signal = sensitivity.signal;
                    if (signal >= signal_count || time_only[signal] != 0U) {
                        continue;
                    }
                    const auto& node = graph_signals[signal];
                    std::string cause = owned[signal] == 0U ? "unowned"
                        : alias_role[signal] != 0U ? "alias"
                        : host_touched[signal] != 0U ? "host"
                        : node.writers.empty() ? "undriven"
                        : !plain_signal(signal) ? "driver"
                        : "writer";
                    if (cause == "writer") {
                        for (const auto& writer : node.writers) {
                            if (!clock_thread(writer.process)
                                && !(writer.process < process_count
                                    && candidates[writer.process]
                                    && candidates[writer.process]->kind == 2U)) {
                                const auto& found = writer.process < process_count
                                    ? candidates[writer.process] : std::nullopt;
                                cause = !found ? "writer_host"
                                    : found->kind != behavioral_kind
                                    ? (found->vhdl ? "writer_vhdl_member" : "writer_sv_member")
                                    : found->vhdl ? "writer_vhdl_thread"
                                    : "writer_sv_thread";
                                clock_examples.try_emplace(cause,
                                    views[writer.process].name());
                                break;
                            }
                        }
                    }
                    ++clocks[cause];
                    clock_examples.try_emplace(cause, views[index].name());
                    break;
                }
            }
            for (const auto& [cause, count] : clocks) {
                std::cerr << "fsim-kernel-plan: collapse-wake cause=" << cause
                          << " count=" << count << " example="
                          << clock_examples[cause] << '\n';
            }
            std::cerr << "fsim-kernel-plan: collapse admitted="
                      << std::ranges::count(collapse, 1U) << " time_only="
                      << std::ranges::count(time_only, 1U) << " first_delta="
                      << std::ranges::count(first_delta, 1U) << '\n';
            for (const auto& [reason, count] : reasons) {
                std::cerr << "fsim-kernel-plan: collapse-reject reason=" << reason
                          << " count=" << count << " example=" << examples[reason]
                          << '\n';
            }
        }
    }

    // 3. Members, specification, host and boundaries.
    stage("collapse");
    auto spec = std::make_shared<StaticKernelRuntimeSpec>();
    std::vector<std::uint8_t> member(process_count, 0U);
    for (std::size_t index = 0U; index < process_count; ++index) {
        // A live wiring's or conversion's program is the kernel's own update
        // (below), never a resolver member; a live conversion function or
        // type conversion of a wiring is one, run by the wiring.
        if (!candidates[index]
            || (resolution_program[index] != 0U && wiring_program[index] != 0U
                && convert_program[index] == 0U)) {
            continue;
        }
        member[index] = 1U;
        auto& candidate = *candidates[index];
        StaticKernelMemberSpec runtime_member;
        runtime_member.process = candidate.process;
        runtime_member.kind = static_cast<StaticKernelMemberKind>(candidate.kind);
        runtime_member.run_at_start = candidate.run_at_start;
        runtime_member.start_late = candidate.start_late;
        runtime_member.start_waiting = candidate.start_waiting;
        runtime_member.body_begin = candidate.body_begin;
        runtime_member.body_end = candidate.body_end;
        runtime_member.exit_alt = candidate.exit_alt;
        runtime_member.vhdl = candidate.vhdl;
        runtime_member.sensitivity = std::move(candidate.sensitivity);
        runtime_member.lazy = lazy[index] != 0U;
        runtime_member.collapse = collapse[index] != 0U;
        runtime_member.first_delta = first_delta_writer[index] != 0U;
        plan.lazy_members += lazy[index];
        plan.collapse_members += collapse[index];
        spec->members.push_back(std::move(runtime_member));
    }
    stage("spec_member_loop");
    // Live conversions: members the kernel runs in its update phase, never
    // scheduled. The body is the program followed by the formal's write, a
    // wait and the loop jump the kernel appends (StaticKernel), so it has a
    // combinational member's shape.
    for (const auto& conversion : conversions) {
        if (!conversion.live || member[conversion.program] != 0U) {
            continue;
        }
        member[conversion.program] = 1U;
        StaticKernelMemberSpec runtime_member;
        runtime_member.process = conversion.program;
        runtime_member.kind = StaticKernelMemberKind::combinational;
        runtime_member.body_begin = 0U;
        runtime_member.body_end = static_cast<std::uint32_t>(
            views[conversion.program].operations().size() + 1U);
        runtime_member.vhdl = true;
        runtime_member.conversion_target = conversion.target;
        spec->members.push_back(std::move(runtime_member));
    }
    // Commit programs (S25b): the programs of the update commit (resolvers,
    // conversion drivers and their stubs) are not scheduled processes; the
    // census counts them as kernel-owned rows of their program kind, never
    // as host processes. Whatever the candidate classification said about
    // their operations is replaced by that kind.
    const auto census_commit_programs = [&](std::vector<std::uint8_t>& kernel_rows,
                                            const std::vector<std::uint8_t>& wired) {
        if (!census) {
            return;
        }
        // The program's role in the update commit (IEEE 1076-2008 14.7.3):
        // a conversion of one source (an input port's conversion function),
        // a resolution function over drivers, a guarded variant, or an
        // output port's conversion driver.
        std::vector<const char*> role(process_count, nullptr);
        for (std::size_t signal = 0U; signal < signals_.size(); ++signal) {
            if (const auto& resolver = signals_[signal].vhdl_resolver) {
                if (resolver->process < process_count) {
                    role[resolver->process] = resolver->driving_mirror
                        ? "commit_program:formal"
                        : !resolver->drivers.empty()
                        ? "commit_program:resolution"
                        : resolver->sources.size() == 1U
                            && resolver->variants.empty()
                            && resolver->guarded_kind == 0U
                        ? "commit_program:conversion"
                        : "commit_program:resolver";
                }
                for (const auto& variant : resolver->variants) {
                    if (variant.process < process_count) {
                        role[variant.process] = "commit_program:guarded";
                    }
                }
                if (resolver->driving_resolver
                    && resolver->driving_resolver->process < process_count) {
                    role[resolver->driving_resolver->process]
                        = "commit_program:driving";
                }
            }
            for (const auto& driver : signals_[signal].vhdl_conversion_drivers) {
                if (driver.program < process_count) {
                    role[driver.program] = driver.sources.size() == 1U
                        ? "commit_program:driver"
                        : "commit_program:driver_multi";
                }
            }
        }
        // A stub (a halted record that never starts: a conversion driver's
        // driver identity, or an output adapter whose routes a composer
        // program took over) executes nothing on either side; the program
        // that does its work has its own row.
        const auto stub = [&](const std::size_t index) {
            const auto& view = views[index];
            return view.valid() && !view.initialize()
                && view.static_sensitivity().empty()
                && view.operations().size() == 1U
                && operation_holds<Halt>(view.operations().expanded(0U));
        };
        for (std::size_t index = 0U; index < process_count; ++index) {
            if (member[index] != 0U || host_program[index] == 0U) {
                continue;
            }
            if (wired[index] != 0U || stub(index)) {
                // A live wiring or conversion: the kernel drives its target
                // in its own update phase, and the host never runs it. A
                // stub runs nowhere.
                kernel_rows[index] = 0U;
                member[index] = 1U;
                continue;
            }
            const auto& view = views[index];
            kernel_rows[index] = 1U;
            rejection[index] = !view.valid() ? "commit_program"
                : view.switch_source() || view.switch_target()
                ? "commit_program_switch"
                : !view.initialize() && view.operations().size() == 1U
                ? "commit_program_stub"
                : role[index] != nullptr ? role[index]
                : "commit_program";
        }
    };
    // A design whose processes are all hosted still runs on the kernel: it
    // schedules them (engine-v4-semantics S25).
    if (spec->members.empty()
        && std::ranges::none_of(hosted, [](const auto flag) { return flag != 0U; })) {
        // Every valid process is a host program (port-association resolver,
        // conversion driver), run inline by the update commit, or a SystemC
        // process, run by the SystemC kernel: none is a scheduled HDL
        // process. The kernel still runs, with nothing to schedule: its
        // update commit runs the programs natively.
        const bool only_host_programs = [&] {
            bool any = false;
            for (std::size_t index = 0U; index < process_count; ++index) {
                if (views[index].valid() && host_program[index] == 0U
                    && systemc_process[index] == 0U) {
                    return false;
                }
                any = any || views[index].valid();
            }
            return any;
        }();
        if (!only_host_programs) {
            return disable("no_members");
        }
    }
    stage("spec_members");
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (hosted[index] != 0U) {
            StaticKernelMemberSpec hosted_member;
            hosted_member.process = static_cast<ProcessId>(index);
            hosted_member.kind = StaticKernelMemberKind::hosted;
            spec->hosted.push_back(std::move(hosted_member));
        }
    }
    // A VHDL kernel's hosted SystemVerilog-domain processes (implicit-signal
    // drivers) follow its VHDL ones: the synthetic host of a design with no
    // member is shaped from the first hosted process.
    if (vhdl_mode) {
        std::ranges::stable_partition(spec->hosted,
            [&](const StaticKernelMemberSpec& entry) {
                return views[entry.process].scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog;
            });
        // Implicit drivers alone give a VHDL kernel nothing to shape its
        // host from.
        if (spec->members.empty() && !spec->hosted.empty()
            && views[spec->hosted.front().process].scheduling_domain()
                == ProcessSchedulingDomain::systemverilog) {
            return disable("no_members");
        }
    }
    plan.hosted_processes = spec->hosted.size();
    spec->vhdl = vhdl_mode;
    spec->mixed = mixed;
    spec->import_host_writes = publish_all;
    // A live wiring's program reads its source on the host only as the
    // driver identity; the kernel copies the value.
    std::vector<std::uint8_t> wired_program(process_count, 0U);
    for (const auto& wiring : wirings) {
        if (wiring.live) {
            wired_program[wiring.program] = 1U;
        }
    }
    for (const auto& wiring : driver_wirings) {
        if (wiring.live) {
            wired_program[wiring.program] = 1U;
            wired_program[wiring.stub] = 1U;
        }
    }
    for (const auto& conversion : conversions) {
        if (conversion.live) {
            wired_program[conversion.program] = 1U;
        }
    }
    std::vector<std::uint8_t> virtual_owned(signal_count, 0U);
    const auto host_reader = [&](const SignalId signal) {
        return std::ranges::any_of(graph_signals[signal].readers,
            [&](const auto& reader) {
                return reader.process >= process_count
                    || (member[reader.process] == 0U
                        && wired_program[reader.process] == 0U);
            });
    };
    // An array's aggregate alias the host keeps (an array of nettype nets,
    // IEEE 1800-2023 6.6.7) holds its elements' values: its readers, host
    // processes or members reading the host's copy, read the elements'
    // signals, so owned elements publish to the host.
    std::vector<std::uint8_t> aggregate_read(signal_count, 0U);
    for (const auto& alias : container_aggregate_signal_aliases_) {
        if (alias.object < object_count && alias.signal < signal_count
            && (publish_all
                || (owned[alias.signal] == 0U && owned_family[alias.object] == 0U
                        ? !graph_signals[alias.signal].readers.empty()
                        : host_reader(alias.signal)))) {
            for (const auto signal : element_signals[alias.object]) {
                if (signal < signal_count) {
                    aggregate_read[signal] = 1U;
                }
            }
        }
    }
    // The design objects the kernel holds as one shared value each (REPLAN
    // C3a, StaticKernelRuntimeSpec::reference_objects): every operation that
    // names one, and every invocation that binds it to a program's container
    // slot (InvokeSubprogram::containers, a protected object's variables:
    // IEEE 1076-2008 5.6.2), runs in a kernel member, as do the invocations
    // of every program that names it or passes it on. A host process, or a
    // program one invokes, reaching it keeps it the host's. (A protected
    // type's access heap is named directly by its method programs, owner
    // 12-14 heap work H1.)
    // Objects named directly only by programs kernel members invoke (and no
    // host process or program a host process reaches): a protected object's
    // private variables named by its method copies (H4(b)), which the kernel
    // holds as element storage though no process names them (H4, owner
    // 12-15).
    std::vector<std::uint8_t> program_reached(object_count, 0U);
    // Program heaps (FSIM_STATIC_KERNEL_PROGRAM_HEAPS) the kernel holds as
    // dynamic storage (StaticKernelContainerSpec::program_heap).
    std::vector<std::uint8_t> program_heap(object_count, 0U);
    if (!host_all && !observe_all && !publish_all && !access.debug) {
        // Named by a host process or by a program a host process reaches.
        std::vector<std::uint8_t> named(object_count, 0U);
        // Named directly only by kernel members' processes and by programs no
        // host process reaches.
        std::vector<std::uint8_t> member_named(object_count, 0U);
        std::vector<std::uint8_t> host_bound(object_count, 0U);
        std::vector<std::uint8_t> member_bound(object_count, 0U);
        std::vector<std::uint8_t> host_reached(subprograms_.size(), 0U);
        // Whether a host process, or a program one reaches, binds any
        // container (an object or a slot it holds) to a program it invokes.
        bool host_binds_containers = false;
        std::vector<SubprogramId> host_work;
        const auto note_named = [&](const ContainerObjectId object) {
            if (object < object_count) {
                named[object] = 1U;
            }
        };
        for (std::size_t index = 0U; index < process_count; ++index) {
            const auto& view = views[index];
            if (!view.valid()) {
                continue;
            }
            const bool host = member[index] == 0U;
            for (const auto object : container_uses[index]) {
                if (host || object >= object_count) {
                    note_named(object);
                } else {
                    member_named[object] = 1U;
                }
            }
            const auto& operations = view.operations();
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                if (!operation_holds<InvokeSubprogram>(operations[op])) {
                    continue;
                }
                Operation scratch;
                const auto& invoke = *operation_get_if<InvokeSubprogram>(
                    &operations.expanded_ref(op, scratch));
                for (const auto ref : invoke.containers) {
                    if (!ref.is_slot() && ref.id() < object_count) {
                        (host ? host_bound : member_bound)[ref.id()] = 1U;
                    }
                }
                if (host && !invoke.containers.empty()) {
                    host_binds_containers = true;
                }
                if (host && invoke.callee < host_reached.size()
                    && std::exchange(host_reached[invoke.callee], 1U) == 0U) {
                    host_work.push_back(invoke.callee);
                }
            }
        }
        // Programs: their direct names, their invocations' bindings, and the
        // programs a host process reaches.
        std::vector<std::vector<ContainerObjectId>> program_bound(subprograms_.size());
        std::vector<std::vector<ContainerObjectId>> program_named(subprograms_.size());

        std::vector<std::vector<SubprogramId>> program_callees(subprograms_.size());
        std::vector<std::uint8_t> program_binds(subprograms_.size(), 0U);
        for (std::size_t id = 0U; id < subprograms_.size(); ++id) {
            const auto& operations = subprograms_[id].operations;
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                Operation scratch;
                const auto& operation = operations.expanded_ref(op, scratch);
                if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
                    if (!invoke->containers.empty()) {
                        program_binds[id] = 1U;
                    }
                    for (const auto ref : invoke->containers) {
                        if (!ref.is_slot() && ref.id() < object_count) {
                            program_bound[id].push_back(ref.id());
                        }
                    }
                    program_callees[id].push_back(invoke->callee);
                    continue;
                }
                // A program's direct names count as a host's when a host
                // process reaches the program (below).
                const auto note_program_named = [&](const ContainerObjectId object) {
                    program_named[id].push_back(object);
                };
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, ReadContainerObject>
                        || std::is_same_v<T, WriteContainerObject>) {
                        if (!value.object.is_slot()) {
                            note_program_named(value.object.id());
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>
                        || std::is_same_v<T, WriteContainerObjectString>) {
                        note_program_named(value.object);
                    } else if constexpr (std::is_same_v<T, PlaEvaluate>
                        || std::is_same_v<T, WaitPla>) {
                        // Memories stay the host's however they are named.
                        note_named(value.memory);
                    } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                        if (value.target_kind == FileBinaryTargetKind::container_object) {
                            note_named(value.target);
                        }
                    }
                }, operation);
            }
        }
        while (!host_work.empty()) {
            const auto id = host_work.back();
            host_work.pop_back();
            for (const auto callee : program_callees[id]) {
                if (callee < host_reached.size()
                    && std::exchange(host_reached[callee], 1U) == 0U) {
                    host_work.push_back(callee);
                }
            }
        }
        for (std::size_t id = 0U; id < subprograms_.size(); ++id) {
            if (host_reached[id] != 0U && program_binds[id] != 0U) {
                host_binds_containers = true;
            }
            for (const auto object : program_bound[id]) {
                (host_reached[id] != 0U ? host_bound : member_bound)[object] = 1U;
            }
            for (const auto object : program_named[id]) {
                if (host_reached[id] != 0U || object >= object_count) {
                    note_named(object);
                } else {
                    member_named[object] = 1U;
                }
            }
        }
        // The objects a program binds and then runs an operation on that
        // the wide associative layout does not (as the process scan above
        // checks for processes). FSIM_STATIC_KERNEL_PROGRAM_HEAPS owns such
        // heaps as kernel dynamic storage: a method passing its object's heap to a
        // program that allocates in it then trades headers instead of
        // copying the heap at each call (audit r19 F2). On by default (owner
        // Q-R19-1, 12-17); =0 turns it off. A heap a program binds per
        // activation stays a shared value (the kernel's
        // share_slot_bound_program_heaps): UVVM uart's second run was 1.81
        // -> 3.14 s when such heaps were kernel storage too.
        static const bool architecture_programs = [] {
            const char* heaps = std::getenv("FSIM_STATIC_KERNEL_PROGRAM_HEAPS");
            return heaps == nullptr || std::string_view { heaps } != "0";
        }();
        std::vector<std::uint8_t> program_wide_refused(object_count, 0U);
        for (std::size_t id = 0U; architecture_programs && id < subprograms_.size(); ++id) {
            const auto& operations = subprograms_[id].operations;
            std::vector<ContainerObjectId> bound_object;
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                Operation scratch;
                const auto& operation = operations.expanded_ref(op, scratch);
                // An object a program writes through the host's object
                // services (as the process scan's first half) stays the
                // host's.
                const auto refuse = [&](const ContainerObjectId object, const char* why) {
                    if (object >= object_count) {
                        return;
                    }
                    if (plan_profile && program_wide_refused[object] == 0U) {
                        std::cerr << "fsim-kernel-plan: program dynamic object="
                                  << container_objects_[object].name << " refused=" << why
                                  << " program=" << id << " pc=" << op << '\n';
                    }
                    program_wide_refused[object] = 1U;
                };
                const auto direct = [](const ContainerRef& ref) {
                    return ref.is_slot() ? std::numeric_limits<ContainerObjectId>::max()
                                         : ref.id();
                };
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, WriteContainerObject>) {
                        if (value.nonblocking || value.transaction_signal) {
                            refuse(direct(value.object), "object_service");
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                        if (value.nonblocking || value.transaction_signal
                            || value.dynamic_part || !value.members.empty()
                            || !value.levels.empty()) {
                            refuse(value.object, "object_service");
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                        refuse(value.object, "object_service");
                    } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                        if (value.target_kind == FileBinaryTargetKind::container_object) {
                            refuse(value.target, "object_service");
                        }
                    } else if constexpr (std::is_same_v<T, PlaEvaluate>
                        || std::is_same_v<T, WaitPla>) {
                        refuse(value.memory, "object_service");
                    }
                }, operation);
                if (const auto* bind = operation_get_if<ReadContainerObject>(&operation);
                    bind != nullptr && !bind->object.is_slot() && bind->object.id() < object_count) {
                    if (bound_object.size() <= bind->destination) {
                        bound_object.resize(bind->destination + 1U,
                            std::numeric_limits<ContainerObjectId>::max());
                    }
                    bound_object[bind->destination] = bind->object.id();
                }
            }
            for (std::size_t op = 0U; !bound_object.empty() && op < operations.size(); ++op) {
                Operation scratch;
                const auto& operation = operations.expanded_ref(op, scratch);
                bool supported = true;
                bool other = false;
                bool passed = false;
                visit_operation([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, ContainerRead>
                        || std::is_same_v<T, ContainerWrite>) {
                        supported = !value.string_index && !value.linear_index;
                    } else if constexpr (std::is_same_v<T, ContainerExists>
                        || std::is_same_v<T, DeleteContainer>
                        || std::is_same_v<T, ContainerSize>
                        || std::is_same_v<T, TraverseContainer>
                        || std::is_same_v<T, ReadContainerObject>
                        || std::is_same_v<T, WriteContainerObject>) {
                        supported = true;
                    } else if constexpr (std::is_same_v<T, CopyContainerRegister>
                        || std::is_same_v<T, InvokeSubprogram>) {
                        // A copy or a callee's actual is not followed: what
                        // runs on the object through it is not seen here.
                        passed = true;
                    } else {
                        other = true;
                    }
                }, operation);
                if (supported && !other && !passed) {
                    continue;
                }
                runtime::simir::static_kernel_container_operands(operation,
                    [&](const ContainerRegisterId reg) {
                        if (reg >= bound_object.size()
                            || bound_object[reg] == std::numeric_limits<ContainerObjectId>::max()) {
                            return;
                        }
                        const auto object = bound_object[reg];
                        // The wide layout runs only the operations above; a
                        // copied or passed register is refused whatever the
                        // object's layout.
                        if (!passed
                            && !runtime::simir::static_kernel_detail::wide_dynamic_type(
                                container_objects_[object].initial_value.type)) {
                            return;
                        }
                        if (plan_profile && program_wide_refused[object] == 0U) {
                            std::cerr << "fsim-kernel-plan: program dynamic object="
                                      << container_objects_[object].name << " refused="
                                      << (passed ? "copied_or_passed" : "wide_layout_operation")
                                      << " program=" << id << " pc=" << op << '\n';
                        }
                        program_wide_refused[object] = 1U;
                    });
            }
        }
        for (std::size_t object = 0U; object < object_count; ++object) {
            const auto& value = container_objects_[object];
            // An object no operation names and no invocation binds directly
            // is reached only through container slots passed from binding to
            // binding (a protected object's variables reached through an
            // enclosing protected object's method, an access heap declared
            // in a protected body); when no host code binds containers at
            // all, only kernel members reach it (owner 12-14 heap work H1).
            // An object named directly only by programs no host process
            // reaches (a protected type's access heap, named by its methods)
            // is a kernel member's as well. Both widenings take only a
            // dynamic object the host held (an access heap, a string): a
            // fixed array is read through kernel element storage, which a
            // shared value is not, and an object the kernel owns as element
            // storage keeps that; such a named object stays as before.
            const bool widened_candidate = named[object] == 0U
                && host_bound[object] == 0U && owned_container[object] == 0U
                && !value.initial_value.type.fixed;
            if (member_named[object] != 0U && named[object] == 0U
                && host_bound[object] == 0U) {
                program_reached[object] = 1U;
            }
            if (member_named[object] != 0U) {
                if (widened_candidate) {
                    member_bound[object] = 1U;
                } else {
                    named[object] = 1U;
                }
            } else if (member_bound[object] == 0U && widened_candidate
                && !host_binds_containers) {
                member_bound[object] = 1U;
            }
            if (member_bound[object] == 0U || host_bound[object] != 0U
                || named[object] != 0U || host_access_objects[object] != 0U
                || packed_alias[object] || has_element_alias[object] != 0U
                || value.slice_alias || value.change_signal
                || value.initial_value.type.vhdl_shaped) {
                continue;
            }
            // A fixed array of packed or scalar elements the kernel owns
            // stays its element storage (H4(b), owner 12-15): a protected
            // method's tuple member aliases it (apply_program_arena_aliases);
            // a member binding it through a slot reads it as any kernel
            // object (a loan).
            if (const auto& type = value.initial_value.type;
                owned_container[object] != 0U && type.fixed && !type.associative
                && !type.sparse && vhdl_variable_storage[object] != 0U
                && (type.element_kind == runtime::simir::ContainerElementKind::Packed
                    || type.element_kind == runtime::simir::ContainerElementKind::Scalar)) {
                program_reached[object] = 1U;
                continue;
            }
            // (FSIM_STATIC_KERNEL_PROGRAM_HEAPS, default on; first for the
            // programs route, owner D1 12-16): a heap or other dynamic object of a type the kernel
            // holds natively, reached only by kernel members' programs (a
            // protected type's access heap named by its method programs),
            // is the kernel's dynamic storage, which those programs' bound
            // registers alias (hold_dynamic_containers), unless a program
            // runs an operation on it the wide layout does not.
            if (architecture_programs && kernel_dynamic(static_cast<ContainerObjectId>(object))
                && program_wide_refused[object] == 0U) {
                owned_container[object] = 1U;
                program_reached[object] = 1U;
                program_heap[object] = 1U;
                if (plan_profile) {
                    std::cerr << "fsim-kernel-plan: container object=" << value.name
                              << " program_dynamic\n";
                }
                continue;
            }
            owned_container[object] = 0U;
            spec->reference_objects.push_back(static_cast<ContainerObjectId>(object));
            if (plan_profile) {
                std::cerr << "fsim-kernel-plan: container object=" << value.name
                          << " storage=reference\n";
            }
        }
    }
    // Signals that already have a writer region (the wiring and conversion
    // loops below add their targets).
    std::vector<std::uint8_t> has_writer_region(signal_count, 0U);
    for (std::size_t object = 0U; object < object_count; ++object) {
        if (owned_container[object] == 0U) {
            continue;
        }
        StaticKernelContainerSpec container;
        container.object = static_cast<ContainerObjectId>(object);
        if (packed_alias[object]) {
            container.storage = StaticKernelContainerStorage::packed_signal;
            container.packed_signal = *packed_alias[object];
        } else if (has_element_alias[object] != 0U) {
            container.storage = StaticKernelContainerStorage::element_signals;
            container.element_signals = std::move(element_signals[object]);
        } else if (kernel_dynamic(static_cast<ContainerObjectId>(object))) {
            container.storage = StaticKernelContainerStorage::dynamic;
            container.program_heap = program_heap[object] != 0U;
        }
        if (accessors[object].empty() && program_reached[object] == 0U
            && container.storage == StaticKernelContainerStorage::elements && plan_profile) {
            std::cerr << "fsim-kernel-plan: container object="
                      << container_objects_[object].name << " unowned=no_accessor\n";
        }
        if (!accessors[object].empty() || program_reached[object] != 0U
            || container.storage != StaticKernelContainerStorage::elements) {
            if (plan_profile) {
                std::cerr << "fsim-kernel-plan: container object="
                          << container_objects_[object].name << " storage="
                          << (container.storage
                                     == StaticKernelContainerStorage::packed_signal
                                 ? "packed_signal"
                                 : container.storage
                                     == StaticKernelContainerStorage::element_signals
                                 ? "element_signals"
                                 : container.storage
                                     == StaticKernelContainerStorage::dynamic
                                 ? "dynamic" : "elements")
                          << '\n';
            }
            spec->containers.push_back(std::move(container));
        }
        if (owned_family[object] != 0U) {
            const auto& family = *family_of_object[object];
            StaticKernelAliasFamily runtime_family;
            runtime_family.proxy = family.proxy;
            runtime_family.width = family.width;
            for (const auto& leaf : family.leaves) {
                runtime_family.leaves.push_back(
                    { leaf.signal, leaf.offset, leaf.width });
            }
            virtual_owned[family.proxy] = 1U;
            spec->families.push_back(std::move(runtime_family));
        }
    }
    for (SignalId signal = 0U; signal < signal_count; ++signal) {
        if (owned[signal] == 0U) {
            continue;
        }
        spec->owned_signals.push_back(signal);
        // VHDL writers publish under merged writer regions; SystemVerilog
        // members of a mixed kernel keep their declared driver regions.
        if (vhdl_mode && (!mixed || vhdl_written(signal))) {
            const auto width = static_cast<std::uint32_t>(
                signals_[signal].initial_value.width());
            std::map<ProcessId, std::vector<std::pair<std::uint32_t,
                std::uint32_t>>> per_process;
            for (const auto& writer : graph_signals[signal].writers) {
                per_process[writer.process].emplace_back(
                    writer.width == 0U ? 0U : writer.offset,
                    writer.width == 0U ? width : writer.offset + writer.width);
            }
            for (auto& [process, ranges] : per_process) {
                std::ranges::sort(ranges);
                std::pair<std::uint32_t, std::uint32_t> current = ranges.front();
                const auto emit = [&] {
                    spec->writer_regions.push_back({ signal, process,
                        current.first, current.second - current.first });
                    has_writer_region[signal] = 1U;
                };
                for (std::size_t index = 1U; index < ranges.size(); ++index) {
                    if (ranges[index].first <= current.second) {
                        current.second
                            = std::max(current.second, ranges[index].second);
                    } else {
                        emit();
                        current = ranges[index];
                    }
                }
                emit();
            }
        }
        if (publish_all || aggregate_read[signal] != 0U || host_reader(signal)) {
            spec->boundary_outputs.push_back(signal);
        }
    }
    // The host's copy of a split formal is the conversion of its actual's
    // host copy, in the host's update commit: the kernel publishes the
    // actual, not the formal.
    // BD2 E1 R2: the boundary outputs keep their order; an erase becomes a
    // tombstone and a push appends, with a position map of the live entries
    // (each signal is listed once), compacted after the fixpoint.
    {
        auto outputs = std::move(spec->boundary_outputs);
        std::vector<std::uint8_t> alive(outputs.size(), 1U);
        std::unordered_map<SignalId, std::size_t> position_of;
        position_of.reserve(outputs.size());
        for (std::size_t position = 0U; position < outputs.size();
            ++position) {
            position_of.emplace(outputs[position], position);
        }
        for (bool again = true; again;) {
            again = false;
            for (const auto& wiring : wirings) {
                if (!wiring.live || wiring.mirror == no_signal) {
                    continue;
                }
                const auto found = position_of.find(wiring.target);
                if (found == position_of.end()) {
                    continue;
                }
                alive[found->second] = 0U;
                position_of.erase(found);
                if (!position_of.contains(wiring.source)) {
                    position_of.emplace(wiring.source, outputs.size());
                    outputs.push_back(wiring.source);
                    alive.push_back(1U);
                }
                again = true;
            }
        }
        spec->boundary_outputs.clear();
        for (std::size_t position = 0U; position < outputs.size();
            ++position) {
            if (alive[position] != 0U) {
                spec->boundary_outputs.push_back(outputs[position]);
            }
        }
    }
    // The kernel's wiring is the only writer of a wired formal; the program
    // is its driver identity on the host.
    for (const auto& wiring : wirings) {
        if (wiring.live && has_writer_region[wiring.target] == 0U) {
            has_writer_region[wiring.target] = 1U;
            spec->writer_regions.push_back({ wiring.target, wiring.program,
                0U,
                static_cast<std::uint32_t>(
                    signals_[wiring.target].initial_value.width()) });
        }
        // The kernel's resolution of a split formal's drivers is the only
        // writer of its mirror; the wiring's program is its driver identity.
        if (wiring.live && wiring.mirror != no_signal
            && has_writer_region[wiring.mirror] == 0U) {
            has_writer_region[wiring.mirror] = 1U;
            spec->writer_regions.push_back({ wiring.mirror, wiring.program,
                0U,
                static_cast<std::uint32_t>(
                    signals_[wiring.mirror].initial_value.width()) });
        }
    }
    // A conversion member is its formal's only writer.
    for (const auto& conversion : conversions) {
        if (conversion.live && has_writer_region[conversion.target] == 0U) {
            has_writer_region[conversion.target] = 1U;
            spec->writer_regions.push_back({ conversion.target,
                conversion.program, 0U,
                static_cast<std::uint32_t>(
                    signals_[conversion.target].initial_value.width()) });
        }
    }
    std::vector<std::uint8_t> input(signal_count, 0U);
    std::vector<Sensitivity> host_sensitivity;
    const auto host_input = [&](const SignalId signal) {
        if (owned[signal] == 0U && virtual_owned[signal] == 0U
            && input[signal] == 0U) {
            input[signal] = 1U;
            ++plan.boundary_inputs;

            host_sensitivity.push_back({ signal, EdgeKind::any });
        }
    };
    stage("spec_conversions_commit");
    // A member waiting on a host signal's transactions also needs the host
    // to activate the kernel when the signal is active without changing
    // (IEEE 1076-2019 16.2.4).
    for (const auto& entry : spec->members) {
        for (const auto& sensitivity : entry.sensitivity) {
            host_input(sensitivity.signal);
            if (sensitivity.edge == EdgeKind::transaction
                && sensitivity.signal < signal_count
                && input[sensitivity.signal] != 0U
                && std::ranges::none_of(host_sensitivity,
                    [&](const Sensitivity& present) {
                        return present.signal == sensitivity.signal
                            && present.edge == EdgeKind::transaction;
                    })) {
                host_sensitivity.push_back(
                    { sensitivity.signal, EdgeKind::transaction });
            }
        }
    }
    // A behavioral thread's dynamic wait on a host signal also needs the
    // host to activate the kernel when that signal changes.
    for (const auto& candidate : candidates) {
        if (candidate && candidate->kind == behavioral_kind) {
            for (const auto signal : candidate->waited) {
                host_input(signal);
            }
        }
    }
    // A member reading a host signal's history ('EVENT, $last_event...)
    // reads the host's, which records an update when the host commits it.
    std::vector<std::uint8_t> history_read(signal_count, 0U);
    SharedBodyOperationScan history_queries { [](const Operation& operation) {
        return operation_holds<SignalEvent>(operation)
            || operation_holds<SignalActive>(operation)
            || operation_holds<SignalLastValue>(operation)
            || operation_holds<SignalLastEvent>(operation)
            || operation_holds<SignalLastActive>(operation)
            || operation_holds<SignalStrengthText>(operation);
    } };
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (member[index] == 0U || !views[index].valid()) {
            continue;
        }
        history_queries.visit(views[index].operations(),
            [&](std::size_t, const Operation& operation) {
            const auto mark = [&](const auto* query) {
                if (query != nullptr && query->signal.id() < signal_count) {
                    history_read[query->signal.id()] = 1U;
                }
            };
            mark(operation_get_if<SignalEvent>(&operation));
            mark(operation_get_if<SignalActive>(&operation));
            mark(operation_get_if<SignalLastValue>(&operation));
            mark(operation_get_if<SignalLastEvent>(&operation));
            mark(operation_get_if<SignalLastActive>(&operation));
            mark(operation_get_if<SignalStrengthText>(&operation));
        });
    }
    // A signal a member writes both at once (an Active update) and after a
    // delay (a delayed or inertial write) changes more than once in a time
    // step, at the host's commits. A mirrored update would wake the readers
    // for the first change and again for the later one, where the host wakes
    // them once for the changes of the same batch (IEEE 1800-2023 4.4, 4.5).
    std::vector<std::uint8_t> update_written(signal_count, 0U);
    std::vector<std::uint8_t> delayed_written(signal_count, 0U);
    SharedBodyOperationScan mixed_writes { [](const Operation& operation) {
        return operation_holds<WriteUpdate>(operation)
            || operation_holds<WriteUpdateSlice>(operation)
            || operation_holds<WriteUpdateDynamicSlice>(operation)
            || operation_holds<WriteUpdateDynamicPartSlice>(operation)
            || operation_holds<WriteAfter>(operation)
            || operation_holds<WriteAfterSlice>(operation)
            || operation_holds<WriteAfterDynamicSlice>(operation)
            || operation_holds<WriteAfterDynamicPartSlice>(operation)
            || operation_holds<WriteDelayed>(operation)
            || operation_holds<WriteInertial>(operation)
            || operation_holds<WriteInertialSlice>(operation)
            || operation_holds<WriteInertialDynamicSlice>(operation)
            || operation_holds<WriteInertialDynamicPartSlice>(operation);
    } };
    for (std::size_t index = 0U; index < process_count; ++index) {
        if (member[index] == 0U || !views[index].valid()) {
            continue;
        }
        mixed_writes.visit(views[index].operations(),
            [&](std::size_t, const Operation& operation) {
            const auto mark = [&](const auto* write,
                                  std::vector<std::uint8_t>& marks) {
                if (write != nullptr && write->signal.id() < signal_count) {
                    marks[write->signal.id()] = 1U;
                }
            };
            mark(operation_get_if<WriteUpdate>(&operation), update_written);
            mark(operation_get_if<WriteUpdateSlice>(&operation),
                update_written);
            mark(operation_get_if<WriteUpdateDynamicSlice>(&operation),
                update_written);
            mark(operation_get_if<WriteUpdateDynamicPartSlice>(&operation),
                update_written);
            mark(operation_get_if<WriteAfter>(&operation), delayed_written);
            mark(operation_get_if<WriteAfterSlice>(&operation),
                delayed_written);
            mark(operation_get_if<WriteAfterDynamicSlice>(&operation),
                delayed_written);
            mark(operation_get_if<WriteAfterDynamicPartSlice>(&operation),
                delayed_written);
            mark(operation_get_if<WriteDelayed>(&operation), delayed_written);
            mark(operation_get_if<WriteInertial>(&operation),
                delayed_written);
            mark(operation_get_if<WriteInertialSlice>(&operation),
                delayed_written);
            mark(operation_get_if<WriteInertialDynamicSlice>(&operation),
                delayed_written);
            mark(operation_get_if<WriteInertialDynamicPartSlice>(&operation),
                delayed_written);
        });
    }
    for (SignalId signal = 0U; signal < signal_count; ++signal) {
        const auto& node = graph_signals[signal];
        // A foreign library's deposit into such a signal makes it a written
        // input at run time (StaticKernel::note_external_write).
        // A force writes the signal as well (IEEE 1800-2023 10.6.2): a
        // hosted process that forces an input changes it inside the
        // activation, where only the written inputs are rescanned.
        if (!forces && !host_all && owned[signal] == 0U
            && virtual_owned[signal] == 0U
            && node.writers.empty() && alias_written[signal] == 0U
            && host_deposited[signal] == 0U
            && std::ranges::any_of(node.readers, [&](const auto& reader) {
                   return reader.process < process_count && member[reader.process] != 0U;
               })) {
            spec->unwritten_inputs.push_back(signal);
        }
        // A blocking or continuous write is visible to the members that run
        // after it (IEEE 1800-2023 4.7, 10.3.2, 10.4.1). A host signal with
        // one driving member process takes that driver's value, so the
        // kernel can mirror its staged Active updates at once.
        // A module path delays the host's commit of its destination, so the
        // host does not apply a member's update unchanged and at once (nor
        // does it under a foreign library's force or release, which ends the
        // mirroring at run time: StaticKernel::note_external_write). A
        // mirrored update would wake a member whose history query
        // (history_read) does not see it yet. Nor would it change the aliased
        // host object (container_aliased).
        if (!forces && !host_all && path_destination[signal] == 0U
            && container_aliased[signal] == 0U
            && path_source[signal] == 0U && history_read[signal] == 0U
            && (update_written[signal] == 0U || delayed_written[signal] == 0U)
            && owned[signal] == 0U && virtual_owned[signal] == 0U
            && !node.writers.empty()
            // One driver of an unresolved variable or a plain net (no pull,
            // no charge storage) resolves to that driver's value.
            && (signals_[signal].resolution == ResolutionKind::none
                || (signals_[signal].resolution == ResolutionKind::sv_wire
                    && !signals_[signal].implicit_driver
                    && !signals_[signal].charge_strength))
            && std::ranges::all_of(node.writers, [&](const auto& writer) {
                   // A driver with a drive strength resolves to a value
                   // its own may not be (a highz0 driver of 0 is z).
                   return writer.process == node.writers.front().process
                       && writer.process < process_count
                       && member[writer.process] != 0U
                       && views[writer.process].drive_strength()
                           == DriveStrength { };
               })
            && std::ranges::any_of(node.readers, [&](const auto& reader) {
                   return reader.process < process_count && member[reader.process] != 0U;
               })) {
            spec->sole_writer_inputs.push_back(signal);
        }
    }
    // The kernel runs as a host process whose stub replaces the first
    // member's program. A design of hosted processes or commit programs only
    // has no member to replace: the stub then runs as a process of its own,
    // appended after the design's processes (plan.host == process_count;
    // create_interpreter adds it), shaped by host_shape.
    plan.host = spec->members.empty() ? static_cast<ProcessId>(process_count)
                                      : spec->members.front().process;
    plan.host_program = host_stub(
        views[host_shape(*spec, process_count,
            [&](const ProcessId id) { return views[id].valid(); })],
        std::move(host_sensitivity));
    if (spec->members.empty()) {
        plan.host_program = synthetic_host(std::move(plan.host_program));
    }
    stage("member_specs");
    plan.members = spec->members.size();
    plan.owned_signals = spec->owned_signals.size();
    plan.boundary_outputs = spec->boundary_outputs.size();
    plan.owned_containers = spec->containers.size();
    plan.spec = std::move(spec);
    // Commit programs (S25b): the programs of the host's update commit are
    // part of the kernel's plan. They are not scheduled processes and have
    // no wake of their own: the commit runs each at its reference position
    // inside the update phase that follows a kernel delta (IEEE 1076-2019
    // 14.7.3 for effective values, conversion functions and resolution;
    // IEEE 1800-2023 23.3.3 and 28 for port coercion and inout networks).
    std::vector<std::uint8_t> kernel_owned = hosted;
    census_commit_programs(kernel_owned, wired_program);
    take_census(plan, &member, &kernel_owned);
    return plan;
    };
    const auto plan_access = [&](const bool allow_mixed) {
        auto planned = plan_for(allow_mixed);
        while (host_access_grew) {
            host_access_grew = false;
            planned = plan_for(allow_mixed);
        }
        return planned;
    };
    auto plan = plan_access(true);
    if (plan.disabled && mixed_planned) {
        std::ranges::fill(host_access_objects, 0U);
        plan = plan_access(false);
    }
    return plan;
}


namespace detail {
namespace {

constexpr std::string_view plan_magic { "fsim-static-kernel-plan-v11" };

class PlanWriter {
public:
    template <typename T>
        requires std::is_integral_v<T> || std::is_enum_v<T>
    void put(const T value)
    {
        const auto raw = static_cast<std::uint64_t>(value);
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            bytes.push_back(static_cast<char>((raw >> shift) & 0xffU));
        }
    }
    template <typename T, typename F>
    void list(const std::vector<T>& items, F&& each)
    {
        put(items.size());
        for (const auto& item : items) {
            each(item);
        }
    }
    void sensitivities(const std::vector<runtime::simir::Sensitivity>& items)
    {
        list(items, [&](const runtime::simir::Sensitivity& entry) {
            put(entry.signal);
            put(entry.edge);
            put(entry.offset);
            put(entry.width);
        });
    }
    std::string bytes;
};

class PlanReader {
public:
    explicit PlanReader(const std::string_view bytes) : bytes_ { bytes } { }

    template <typename T>
        requires std::is_integral_v<T> || std::is_enum_v<T>
    bool get(T& value)
    {
        if (bytes_.size() - at_ < 8U) {
            return false;
        }
        std::uint64_t raw { };
        for (unsigned index = 0U; index < 8U; ++index) {
            raw |= static_cast<std::uint64_t>(
                       static_cast<unsigned char>(bytes_[at_ + index]))
                << (8U * index);
        }
        at_ += 8U;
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
    /// Each item is at least eight bytes, so a count beyond the remaining
    /// bytes is corrupt (and never allocates).
    template <typename T, typename F>
    bool list(std::vector<T>& items, F&& each)
    {
        std::size_t count { };
        if (!get(count) || count > (bytes_.size() - at_) / 8U) {
            return false;
        }
        items.resize(count);
        for (auto& item : items) {
            if (!each(item)) {
                return false;
            }
        }
        return true;
    }
    bool sensitivities(std::vector<runtime::simir::Sensitivity>& items)
    {
        return list(items, [&](runtime::simir::Sensitivity& entry) {
            return get(entry.signal) && get(entry.edge) && get(entry.offset)
                && get(entry.width);
        });
    }
    [[nodiscard]] bool done() const noexcept { return at_ == bytes_.size(); }

private:
    std::string_view bytes_;
    std::size_t at_ { };
};

} // namespace

std::string static_kernel_plan_identity()
{
    // The planner and the environment knobs that change what it plans.
    std::string identity { plan_magic };
    identity += ";" __DATE__ " " __TIME__;
    for (const char* name : { "FSIM_STATIC_KERNEL_BEHAVIORAL",
             "FSIM_STATIC_KERNEL_MIXED", "FSIM_STATIC_KERNEL_PUBLISH_ALL",
             "FSIM_STATIC_KERNEL_ACCESS_PLAN", "FSIM_STATIC_KERNEL_HOSTED",
             "FSIM_STATIC_KERNEL_HOSTED_REGIONS",
             "FSIM_STATIC_KERNEL_HOSTED_VHDL",
             "FSIM_STATIC_KERNEL_HOSTED_IMPLICIT",
             "FSIM_STATIC_KERNEL_VHDL_BEHAVIORAL",
             "FSIM_STATIC_KERNEL_HOSTED_POSTPONED",
             "FSIM_STATIC_KERNEL_DEAD_LOGIC",
             "FSIM_STATIC_KERNEL_DELTA_COLLAPSE",
             "FSIM_STATIC_KERNEL_PROGRAM_HEAPS" }) {
        const char* value = std::getenv(name);
        identity += ";";
        identity += name;
        identity += "=";
        identity += value != nullptr ? value : "-";
    }
    return identity;
}

std::string serialize_static_kernel_plan(const StaticKernelPlan& plan)
{
    PlanWriter out;
    out.bytes.assign(plan_magic);
    if (plan.disabled || !plan.spec) {
        return { };
    }
    const auto& spec = *plan.spec;
    out.put(plan.host);
    out.sensitivities(plan.host_program.static_sensitivity);
    out.list(spec.members, [&](const runtime::simir::StaticKernelMemberSpec& member) {
        out.put(member.process);
        out.put(member.kind);
        out.put(member.body_begin);
        out.put(member.body_end);
        out.put(member.exit_alt);
        out.put(member.run_at_start);
        out.sensitivities(member.sensitivity);
        out.put(member.partition);
        out.put(member.vhdl);
        out.put(member.start_late);
        out.put(member.start_waiting);
        out.put(member.lazy);
        out.put(member.collapse);
        out.put(member.first_delta);
        out.put(member.conversion_target);
    });
    out.list(spec.hosted, [&](const runtime::simir::StaticKernelMemberSpec& member) {
        out.put(member.process);
    });
    out.list(spec.owned_signals, [&](const auto signal) { out.put(signal); });
    out.list(spec.boundary_outputs, [&](const auto signal) { out.put(signal); });
    out.list(spec.families, [&](const runtime::simir::StaticKernelAliasFamily& family) {
        out.put(family.proxy);
        out.put(family.width);
        out.list(family.leaves, [&](const runtime::simir::StaticKernelAliasLeaf& leaf) {
            out.put(leaf.signal);
            out.put(leaf.offset);
            out.put(leaf.width);
        });
    });
    out.list(spec.containers, [&](const runtime::simir::StaticKernelContainerSpec& container) {
        out.put(container.object);
        out.put(container.storage);
        out.list(container.element_signals, [&](const auto signal) { out.put(signal); });
        out.put(container.packed_signal);
        out.put(container.program_heap);
    });
    out.list(spec.reference_objects, [&](const auto object) { out.put(object); });
    out.put(spec.vhdl);
    out.put(spec.mixed);
    out.put(spec.import_host_writes);
    out.list(spec.writer_regions, [&](const runtime::simir::StaticKernelWriterRegion& region) {
        out.put(region.signal);
        out.put(region.process);
        out.put(region.offset);
        out.put(region.width);
    });
    out.list(spec.unwritten_inputs, [&](const auto signal) { out.put(signal); });
    out.list(spec.sole_writer_inputs, [&](const auto signal) { out.put(signal); });
    out.put(plan.boundary_inputs);
    return std::move(out.bytes);
}

std::optional<StaticKernelPlan> restore_static_kernel_plan(
    const ElaboratedDesign& design, const std::string_view bytes)
{
    using namespace runtime::simir;
    if (!bytes.starts_with(plan_magic)) {
        return std::nullopt;
    }
    PlanReader in { bytes.substr(plan_magic.size()) };
    const auto processes = ElaboratedDesignProcessAccess::process_count(design);
    const auto signals = design.signals().size();
    const auto containers = design.container_objects().size();
    const auto signal_ok = [&](const SignalId signal) { return signal < signals; };
    const auto sensitivity_ok = [&](const std::vector<Sensitivity>& items) {
        return std::ranges::all_of(items, [&](const Sensitivity& entry) {
            return signal_ok(entry.signal);
        });
    };
    StaticKernelPlan plan;
    auto spec = std::make_shared<StaticKernelRuntimeSpec>();
    std::vector<Sensitivity> host_sensitivity;
    const auto signal_list = [&](std::vector<SignalId>& items) {
        return in.list(items, [&](SignalId& signal) {
            return in.get(signal) && signal_ok(signal);
        });
    };
    const bool read = in.get(plan.host) && plan.host <= processes
        && in.sensitivities(host_sensitivity) && sensitivity_ok(host_sensitivity)
        && in.list(spec->members, [&](StaticKernelMemberSpec& member) {
               return in.get(member.process) && member.process < processes
                   && in.get(member.kind)
                   && member.kind <= StaticKernelMemberKind::behavioral
                   && in.get(member.body_begin) && in.get(member.body_end)
                   && in.get(member.exit_alt) && in.get(member.run_at_start)
                   && in.sensitivities(member.sensitivity)
                   && sensitivity_ok(member.sensitivity)
                   && in.get(member.partition) && in.get(member.vhdl)
                   && in.get(member.start_late)
                   && in.get(member.start_waiting) && in.get(member.lazy)
                   && in.get(member.collapse) && in.get(member.first_delta)
                   && in.get(member.conversion_target)
                   && (member.conversion_target
                           == std::numeric_limits<SignalId>::max()
                       || signal_ok(member.conversion_target));
           })
        && in.list(spec->hosted, [&](StaticKernelMemberSpec& member) {
               member.kind = StaticKernelMemberKind::hosted;
               return in.get(member.process) && member.process < processes;
           })
        && signal_list(spec->owned_signals) && signal_list(spec->boundary_outputs)
        && in.list(spec->families, [&](StaticKernelAliasFamily& family) {
               return in.get(family.proxy) && signal_ok(family.proxy)
                   && in.get(family.width)
                   && in.list(family.leaves, [&](StaticKernelAliasLeaf& leaf) {
                          return in.get(leaf.signal) && signal_ok(leaf.signal)
                              && in.get(leaf.offset) && in.get(leaf.width);
                      });
           })
        && in.list(spec->containers, [&](StaticKernelContainerSpec& container) {
               return in.get(container.object) && container.object < containers
                   && in.get(container.storage)
                   && container.storage <= StaticKernelContainerStorage::dynamic
                   && signal_list(container.element_signals)
                   && in.get(container.packed_signal)
                   && in.get(container.program_heap)
                   && (!container.program_heap
                       || container.storage == StaticKernelContainerStorage::dynamic);
           })
        && in.list(spec->reference_objects, [&](ContainerObjectId& object) {
               return in.get(object) && object < containers;
           })
        && in.get(spec->vhdl) && in.get(spec->mixed)
        && in.get(spec->import_host_writes)
        && in.list(spec->writer_regions, [&](StaticKernelWriterRegion& region) {
               return in.get(region.signal) && signal_ok(region.signal)
                   && in.get(region.process) && region.process < processes
                   && in.get(region.offset) && in.get(region.width);
           })
        && signal_list(spec->unwritten_inputs)
        && signal_list(spec->sole_writer_inputs)
        && in.get(plan.boundary_inputs) && in.done();
    // The host is the first member, or a process of its own after the
    // design's processes when there is no member (plan_static_kernel).
    const bool synthetic_host_process = spec->members.empty();
    if (!read
        || (synthetic_host_process
                ? plan.host != processes
                : plan.host == processes
                    || spec->members.front().process != plan.host)) {
        return std::nullopt;
    }
    const auto shape = host_shape(*spec, processes, [&](const ProcessId id) {
        return ElaboratedDesignProcessAccess::process_view(design, id).valid();
    });
    if (shape >= processes) {
        return std::nullopt;
    }
    plan.host_program = host_stub(
        ElaboratedDesignProcessAccess::process_view(design, shape),
        std::move(host_sensitivity));
    if (synthetic_host_process) {
        plan.host_program = synthetic_host(std::move(plan.host_program));
    }
    plan.members = spec->members.size();
    plan.hosted_processes = spec->hosted.size();
    plan.lazy_members = static_cast<std::size_t>(std::ranges::count_if(
        spec->members, &StaticKernelMemberSpec::lazy));
    plan.collapse_members = static_cast<std::size_t>(std::ranges::count_if(
        spec->members, &StaticKernelMemberSpec::collapse));
    plan.owned_signals = spec->owned_signals.size();
    plan.boundary_outputs = spec->boundary_outputs.size();
    plan.owned_containers = spec->containers.size();
    plan.spec = std::move(spec);
    return plan;
}

} // namespace detail

} // namespace fsim::elaboration

