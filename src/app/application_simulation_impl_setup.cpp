// SPDX-License-Identifier: Apache-2.0
#include "application_simulation_internal.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/vpi_control.hpp"
#include "application_phase_profile.hpp"
#include "../elaboration/elaborated_design_process_access.hpp"
#include "../runtime/simir_static_kernel.hpp"
#include "../runtime/simir_static_kernel_native.hpp"
#include "fsim/support/path.hpp"
#include "fsim/semantic/sva_plan.hpp"
#if defined(FSIM_HAS_LLVM)
#include "application_design_artifact_codec_internal.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/compiler/static_kernel_codegen.hpp"
#include "fsim/support/parallel_for.hpp"
#include "../runtime/simir_process_program.hpp"
#include "application_class_execution.hpp"
#include "application_class_hir_execution.hpp"
#include "application_internal.hpp"
#include "application_uvm_registry.hpp"
#include "application_vpi_frames.hpp"
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/coverage_execution.hpp"
#include "fsim/frontend/coverage_observation.hpp"
#include "fsim/frontend/coverage_percentage.hpp"
#include "fsim/frontend/coverage_sampling.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/project/project.hpp"
#include "fsim/runtime/class_heap.hpp"
#include "fsim/runtime/class_static.hpp"
#include "fsim/runtime/constraint_solver.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/simir_operation_storage.hpp"
#include "fsim/runtime/simir_operations_extended.hpp"
#include "fsim/runtime/sva_storage.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/uvm_checkpoint.hpp"
#include "fsim/runtime/uvm_component.hpp"
#include "fsim/runtime/uvm_register_model.hpp"
#include "fsim/runtime/vhdl_psl.hpp"
#include "fsim/runtime/vpi_abi.h"
#include "fsim/runtime/vpi_callback.hpp"
#include "fsim/runtime/vpi_data_read.hpp"
#include "fsim/runtime/vpi_object.hpp"
#include "fsim/runtime/vpi_system.hpp"
#include "fsim/runtime/vpi_time.hpp"
#include "fsim/runtime/vpi_value.hpp"
#include "fsim/runtime/vpi_value_control.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#endif

#include <thread>
#include <algorithm>
#include <exception>
#include <stdexcept>
#include <charconv>
#include <limits>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fsim::app {

namespace {

// `value` assigned to a formal of `type` (IEEE 1800-2023 19.3, 10.7):
// extended by the actual's sign or truncated; a 2-state type reads X and Z
// as 0.
runtime::PackedLogic4 coverage_formal_value(const runtime::PackedLogic4& value,
    const bool actual_signed, const frontend::SystemVerilogCoverageFormalType& type)
{
    runtime::PackedLogic4 result { type.width, runtime::Logic4::zero };
    const auto width = value.width();
    for (std::size_t bit = 0U; bit < type.width; ++bit) {
        auto state = bit < width ? runtime::to_logic4(value.get_logic9(bit))
            : actual_signed && width != 0U
                ? runtime::to_logic4(value.get_logic9(width - 1U))
                : runtime::Logic4::zero;
        if (type.two_state && state != runtime::Logic4::one) {
            state = runtime::Logic4::zero;
        }
        result.set(bit, state);
    }
    return result;
}

// A package object's runtime storage index as its storage id type, when it
// fits.
template <typename Id, typename Index>
[[nodiscard]] std::optional<Id> narrow_runtime_index(
    const std::optional<Index> index)
{
    if (!index || *index > std::numeric_limits<Id>::max()) {
        return std::nullopt;
    }
    return static_cast<Id>(*index);
}

// A class-handle container property as a container of 64-bit handle values
// of `type` (IEEE 1800-2017 7.4, 7.8, 7.10): sequential elements in order,
// associative elements in key order.
[[nodiscard]] runtime::simir::ContainerValue handle_container_value(
    const runtime::SystemVerilogClassHandleContainer& handles,
    const runtime::simir::ContainerType& type)
{
    using Kind = runtime::SystemVerilogClassContainerKind;
    if (handles.kind() == Kind::UnpackedAggregate
        || type.element_kind != runtime::simir::ContainerElementKind::Packed) {
        throw std::invalid_argument {
            "class handle container has no value-container form"
        };
    }
    auto value = runtime::simir::default_container_value(type);
    value.elements.clear();
    value.keys.clear();
    value.string_keys.clear();
    const auto element = [&](const runtime::SystemVerilogClassHandle handle) {
        return runtime::PackedLogic4::from_aval_bval(
            type.element_width, handle, 0);
    };
    if (handles.kind() != Kind::AssociativeArray) {
        for (const auto handle : handles.sequential_values()) {
            value.elements.push_back(element(handle));
        }
        return value;
    }
    std::vector<std::pair<runtime::PackedLogic4,
        runtime::SystemVerilogClassHandle>> integral;
    for (const auto& [key, handle] : handles.keyed_values()) {
        if (type.string_indices) {
            value.string_keys.push_back(key);
            value.elements.push_back(element(handle));
            continue;
        }
        std::uint64_t number { };
        const auto parsed = std::from_chars(
            key.data(), key.data() + key.size(), number);
        if (parsed.ec != std::errc { }
            || parsed.ptr != key.data() + key.size()) {
            throw std::invalid_argument {
                "class handle associative key is not integral"
            };
        }
        integral.emplace_back(runtime::PackedLogic4::from_aval_bval(
                                  type.index_width, number, 0),
            handle);
    }
    std::ranges::sort(integral, [&](const auto& left, const auto& right) {
        return runtime::simir::associative_index_key_less(
            type, left.first, right.first);
    });
    for (auto& [key, handle] : integral) {
        value.keys.push_back(std::move(key));
        value.elements.push_back(element(handle));
    }
    return value;
}

// Replace the handles of a class-handle container property with `value`.
void assign_handle_container(runtime::SystemVerilogClassHeap& heap,
    runtime::SystemVerilogClassHandleContainer& handles,
    const runtime::simir::ContainerValue& value)
{
    using Kind = runtime::SystemVerilogClassContainerKind;
    const auto handle = [&](const std::size_t index) {
        const auto word = value.elements.at(index).low_word();
        if (word.bval != 0) {
            throw std::invalid_argument {
                "class handle container element contains X or Z"
            };
        }
        return static_cast<runtime::SystemVerilogClassHandle>(word.aval);
    };
    if (handles.kind() == Kind::UnpackedAggregate) {
        throw std::invalid_argument {
            "class handle container has no value-container form"
        };
    }
    if (handles.kind() != Kind::AssociativeArray) {
        if (handles.kind() != Kind::FixedArray) {
            handles.resize(value.elements.size());
        }
        for (std::size_t index { };
             index < std::min(value.elements.size(), handles.size());
             ++index) {
            handles.set(heap, index, handle(index));
        }
        return;
    }
    std::vector<std::string> stale;
    for (const auto& [key, _] : handles.keyed_values()) {
        stale.push_back(key);
    }
    for (const auto& key : stale) {
        (void)handles.erase(key);
    }
    for (std::size_t index { }; index < value.elements.size(); ++index) {
        if (value.type.string_indices) {
            handles.set(heap, value.string_keys.at(index), handle(index));
            continue;
        }
        const auto word = value.keys.at(index).low_word();
        handles.set(heap, std::to_string(word.aval), handle(index));
    }
}

#if defined(FSIM_HAS_LLVM)
/// The static-kernel plan persisted for a loaded artifact (elaborate --aot
/// stores it; simulate restores it), keyed by the artifact's content and
/// the planner.
struct PersistedPlanSlot {
    std::optional<compiler::ObjectCache> cache;
    std::string key;
};

// A persisted entry that is present but corrupt (its checksum or blob does
// not read back, or its size is past the ceiling) is erased, so that it
// is not read again, and reported (FSIM-CACHE-0002); an absent entry is a
// miss. The next ahead-of-time build stores it again.
void discard_corrupt_entry(const PersistedPlanSlot& slot,
    const std::string_view kind, const std::error_code& error,
    std::vector<diagnostic::Diagnostic>* const warnings)
{
    if (!slot.cache || (error != std::errc::illegal_byte_sequence
            && error != std::errc::file_too_large)) {
        return;
    }
    std::error_code erase_error;
    static_cast<void>(slot.cache->erase(slot.key, erase_error));
    if (warnings == nullptr) {
        return;
    }
    diagnostic::Diagnostic warning;
    warning.severity = diagnostic::Severity::warning;
    warning.code = "FSIM-CACHE-0002";
    warning.message = "discarded a corrupt static-kernel cache entry ("
        + std::string { kind } + ", "
        + (error == std::errc::file_too_large
                ? "larger than the cache's entry limit"
                : "its contents do not match its checksum")
        + ") in '"
        + support::path_to_utf8(slot.cache->path())
        + "'; the kernel is built without it";
    warnings->push_back(std::move(warning));
}

// The static-kernel cache keeps its most recently used entries up to this
// many payload bytes (Q-C2-4): a run that stored entries drops the least
// recently used past it. One design's kernel takes 18-38 MB (cr_fc, SV
// rs_thru_tb), so the cache holds dozens of designs' kernels.
constexpr std::uintmax_t static_kernel_cache_budget_bytes
    = std::uintmax_t { 1 } << 30U;

void prune_static_kernel_cache(const BuiltProject& built)
{
    if (built.cache_path.empty()) {
        return;
    }
    const compiler::ObjectCache cache {
        built.cache_path / "static-kernel.objects" };
    // The SQLite file an earlier fsim kept the cache in is never read again.
    compiler::remove_legacy_object_cache(built.cache_path / "static-kernel.sqlite3");
    compiler::ObjectCachePruneOptions options;
    options.maximum_bytes = static_kernel_cache_budget_bytes;
    compiler::ObjectCachePruneResult result;
    std::error_code error;
    // A prune that fails leaves the cache as it was; the run needs none.
    static_cast<void>(cache.prune(options, result, error));
}

PersistedPlanSlot persisted_plan_slot(const BuiltProject& built,
    const std::string_view kind = "plan")
{
    PersistedPlanSlot slot;
    // FSIM_STATIC_KERNEL_PLAN_CACHE=0 plans every run.
    const char* enabled = std::getenv("FSIM_STATIC_KERNEL_PLAN_CACHE");
    // FSIM_STATIC_KERNEL_PLAN_CACHE=<kind> skips just that kind.
    if (built.cache_path.empty() || built.artifact_identity.empty()
        || (enabled != nullptr
            && (std::string_view { enabled } == "0"
                || std::string_view { enabled } == kind))) {
        return slot;
    }
    slot.cache.emplace(built.cache_path / "static-kernel.objects");
    compiler::CacheKeyBuilder key;
    key.add("planner", elaboration::detail::static_kernel_plan_identity());
    if (kind == "specializations") {
        key.add("specializer", runtime::simir::static_kernel_specializer_identity());
    } else if (kind == "bodies") {
        key.add("compiler", runtime::simir::static_kernel_compiler_identity());
    } else if (kind == "native") {
        key.add("canonical", runtime::simir::static_kernel_canonical_identity());
    } else if (kind == "image") {
        key.add("image", runtime::simir::static_kernel_image_identity());
    }
    key.add("kind", kind);
    // Every kernel setting the image's identity covers (FSIM_KERNEL_*,
    // FSIM_STATIC_KERNEL_* but the run-only ones), for every kind: a normal
    // run records them under whatever settings it has (REPLAN C2), and
    // e.g. FSIM_KERNEL_VERIFY=1 compiles bodies a plain run's do not match
    // (found 12-10: a verify run restoring a plain run's bodies crashed).
    key.add("settings", runtime::simir::static_kernel_image_identity());
    // A plan made for foreign or observing clients differs from the default.
    if (const auto access = built.kernel_access.identity(); !access.empty()) {
        key.add("access", access);
    }
    key.add("design", built.artifact_identity);
    slot.key = key.finish();
    return slot;
}

/// Persisted VHDL specializations (see StaticKernelSpecializations).
[[nodiscard]] std::string serialize_specializations(
    const runtime::simir::StaticKernelSpecializations& specializations)
{
    codec_detail::Writer writer;
    writer.write(static_cast<std::uint64_t>(specializations.members.size()));
    for (const auto& entry : specializations.members) {
        writer.write(entry.process);
        writer.write(entry.original_size);
        writer.write(entry.specialized);
        writer.write(entry.operations);
        writer.write(entry.origin);
    }
    if (!writer.complete()) {
        return { };
    }
    return std::move(writer).finish();
}

/// The operations a kernel image holds whole
/// (StaticKernelRuntimeSpec::encode_operations), in the design artifact's
/// operation encoding.
[[nodiscard]] bool encode_kernel_operations(
    const std::vector<runtime::simir::Operation>& operations, std::string& out)
{
    codec_detail::Writer writer;
    writer.write(operations);
    if (!writer.complete()) {
        return false;
    }
    out = std::move(writer).finish();
    return true;
}

[[nodiscard]] bool decode_kernel_operations(
    const std::string_view bytes, std::vector<runtime::simir::Operation>& operations)
{
    codec_detail::Reader reader { bytes };
    return reader.read(operations) && reader.remaining() == 0U;
}

[[nodiscard]] std::shared_ptr<runtime::simir::StaticKernelSpecializations>
restore_specializations(const std::string_view bytes)
{
    codec_detail::Reader reader { bytes };
    std::uint64_t count { };
    if (!reader.read(count) || count > bytes.size()) {
        return nullptr;
    }
    auto result = std::make_shared<runtime::simir::StaticKernelSpecializations>();
    result->members.resize(static_cast<std::size_t>(count));
    for (auto& entry : result->members) {
        if (!reader.read(entry.process) || !reader.read(entry.original_size)
            || !reader.read(entry.specialized) || !reader.read(entry.operations)
            || !reader.read(entry.origin)
            || entry.origin.size() != entry.operations.size()) {
            return nullptr;
        }
    }
    if (reader.remaining() != 0U) {
        return nullptr;
    }
    return result;
}
#endif

} // namespace

bool application_detail::static_kernel_requested(
    const SimulationEngine engine) noexcept
{
    // `compiled` is an alias of v4 (Simulation normalizes it).
    if (engine == SimulationEngine::v4 || engine == SimulationEngine::compiled) {
        return true;
    }
    // The debugger runs the kernel, its members stoppable at every debug
    // point; FSIM_DEBUG_KERNEL=0 keeps it on the reference interpreter.
    if (engine == SimulationEngine::debug) {
        const char* debug_kernel = std::getenv("FSIM_DEBUG_KERNEL");
        return debug_kernel == nullptr
            || std::string_view { debug_kernel } != "0";
    }
    const char* requested = std::getenv("FSIM_STATIC_KERNEL");
    return requested != nullptr && std::string_view { requested } == "1";
}

void application_detail::plan_kernel_access(BuiltProject& built,
    const SimulationEngine engine, const bool debug_points)
{
    // The debugger examines, deposits and forces any signal and stops any
    // member at a statement (StaticKernelAccessPlan::debug).
    const char* access_switch = std::getenv("FSIM_STATIC_KERNEL_ACCESS_PLAN");
    const bool access_plans = access_switch == nullptr
        || std::string_view { access_switch } != "0";
    const bool debug_kernel = engine == SimulationEngine::debug
        && access_plans && static_kernel_requested(engine);
    if (built.cone_fusion || !access_plans
        || (engine == SimulationEngine::debug && !debug_kernel)) {
        return;
    }
    built.kernel_access.admit = true;
    built.kernel_access.coverage = built.code_coverage_enabled;
    built.kernel_access.debug = debug_kernel || debug_points;
    // The debugger and a foreign client may write any value.
    built.kernel_access.weak_sources = built.kernel_access.weak_sources
        || built.kernel_access.debug;
}

namespace {

std::uint64_t time_resolution_femtoseconds(const BuiltProject& built);

// The container objects elaboration made for classes' static arrays,
// queues and associative arrays of values, by storage identity.
std::map<std::string, runtime::simir::ContainerObjectId, std::less<>>
class_static_container_objects(const elaboration::ElaboratedDesign& design)
{
    std::map<std::string, runtime::simir::ContainerObjectId, std::less<>>
        result;
    for (const auto& container : design.container_objects()) {
        if (container.origin == support::GeneratedObjectOrigin::class_static) {
            result.emplace(container.name.substr(
                               elaboration::class_static_container_prefix
                                   .size()),
                container.id);
        }
    }
    return result;
}

std::unique_ptr<runtime::simir::Interpreter> create_simulation_interpreter(
    BuiltProject& built, const std::uint64_t max_deltas,
    const SimulationEngine engine,
    std::shared_ptr<runtime::simir::StaticKernelCodegen>* codegen = nullptr,
    [[maybe_unused]] std::vector<diagnostic::Diagnostic>* const
        cache_warnings = nullptr)
{
    const application_detail::ScopedPhaseProfile profile {
        "create_simulation_interpreter"
    };
    const runtime::SchedulerOptions options { max_deltas, 32 };
    // Engine v4 static kernel (docs/simulation-engine-v4-plan.md):
    // `--engine v4` or FSIM_STATIC_KERNEL=1, and always in an AOT
    // elaboration, which builds the kernel's code. It has the same
    // observability limits as cone fusion.
    bool kernel = application_detail::static_kernel_requested(engine);
#if defined(FSIM_HAS_LLVM)
    kernel = kernel || compiler::StaticKernelAheadOfTimeScope::active();
#endif
    // A simulation built without a run's access plan (the library API, an
    // embedding client) may read, write, force or observe any object through
    // the Simulation interface at any time, install execution-point hooks,
    // read process locals and request stops, so the plan is the debugger's:
    // every member a stoppable thread with its debug points and registers
    // retained, and every signal kernel-owned, examined, deposited, forced
    // and watched at run time as under --engine debug
    // (docs/engine-v4-semantics.md S19). Its change hooks hear each signal's
    // changes in order; changes of different signals in one region come in
    // the kernel's order (IEEE 1800-2023 4.7).
    if (kernel && !built.cone_fusion && !built.kernel_access.admit) {
        application_detail::plan_kernel_access(built, engine, true);
    }
    // FSIM_V4_STRICT=1: a kernel run that would leave any process to the
    // reference interpreter fails instead, naming the gate, so the tests
    // list every feature v4 does not yet own (HANDOFF G3).
    const char* strict_switch = std::getenv("FSIM_V4_STRICT");
    const bool strict = kernel && strict_switch != nullptr
        && std::string_view { strict_switch } == "1";
    const auto refuse = [&](const std::string_view reason) {
        if (strict) {
            throw std::runtime_error { "FSIM_V4_STRICT: the v4 kernel "
                "refused the design (" + std::string { reason } + ")" };
        }
    };
    if (kernel && !built.cone_fusion && !built.kernel_access.admit) {
        refuse("access_gate");
    }
    if ((built.cone_fusion || built.kernel_access.admit) && kernel) {
        // An ahead-of-time build plans and builds the kernel on the --jobs
        // threads; a simulation that plans its own kernel uses up to 4
        // (Q-C4-4 (a), owner 12-12: the plan and member build stages run
        // in parallel on a first run as they do ahead of time; more threads
        // raised the SV first run's peak RSS for no further gain).
#if defined(FSIM_HAS_LLVM)
        const support::ParallelJobsScope jobs {
            compiler::StaticKernelAheadOfTimeScope::active()
                ? compiler::StaticKernelAheadOfTimeScope::jobs()
                : std::min(4U, std::max(1U, std::thread::hardware_concurrency())) };
#endif
        auto plan = [&] {
            const application_detail::ScopedPhaseProfile planning {
                "static_kernel_plan"
            };
#if defined(FSIM_HAS_LLVM)
            const auto slot = persisted_plan_slot(built);
            const bool ahead_of_time
                = compiler::StaticKernelAheadOfTimeScope::active();
            if (slot.cache && !ahead_of_time) {
                std::error_code error;
                const auto bytes = slot.cache->load(slot.key, error);
                discard_corrupt_entry(slot, "plan", error, cache_warnings);
                if (bytes) {
                    if (auto restored = elaboration::detail::restore_static_kernel_plan(
                            built.design,
                            std::string_view { reinterpret_cast<const char*>(
                                                   bytes->data()),
                                bytes->size() })) {
                        return std::move(*restored);
                    }
                }
            }
            auto planned = built.design.plan_static_kernel(built.kernel_access);
            // Planned here (ahead of time, or no plan stored yet): a later
            // run restores it (REPLAN C2, normal runs persist too).
            if (slot.cache) {
                const auto bytes
                    = elaboration::detail::serialize_static_kernel_plan(planned);
                if (!bytes.empty()) {
                    std::error_code error;
                    static_cast<void>(slot.cache->store(slot.key,
                        std::as_bytes(std::span { bytes.data(), bytes.size() }),
                        error));
                }
            }
            return planned;
#else
            return built.design.plan_static_kernel(built.kernel_access);
#endif
        }();
        if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
            if (built.kernel_access.admit) {
                std::cerr << "fsim-profile: static-kernel-access coverage="
                          << built.kernel_access.coverage << " debug="
                          << built.kernel_access.debug << '\n';
            }
            std::cerr << "fsim-profile: static-kernel disabled=" << plan.disabled
                      << " reason=" << plan.disabled_reason
                      << " members=" << plan.members
                      << " owned_signals=" << plan.owned_signals
                      << " outputs=" << plan.boundary_outputs
                      << " inputs=" << plan.boundary_inputs
                      << " containers=" << plan.owned_containers
                      << " processes=" << plan.processes
                      << " host=" << plan.host_processes
                      << " hosted=" << plan.hosted_processes
                      << " lazy=" << plan.lazy_members
                      << " collapse=" << plan.collapse_members
                      << '\n';
            for (const auto& row : plan.host_reasons) {
                std::cerr << "fsim-profile: static-kernel-host reason="
                          << row.reason << " count=" << row.count
                          << " example=" << row.example << '\n';
            }
            for (const auto& row : plan.hosted_reasons) {
                std::cerr << "fsim-profile: static-kernel-hosted reason="
                          << row.reason << " count=" << row.count
                          << " example=" << row.example << '\n';
            }
        }
        // A process left to the reference interpreter is refused when it
        // first runs (Impl::note_interpreted_execute).
        if (plan.disabled) {
            refuse(plan.disabled_reason);
        }
        // A trivial plan (no processes, no specification) runs on the
        // ordinary path: there is nothing for the kernel to schedule.
        if (!plan.disabled && plan.spec) {
            // The kernel lowers $time before the interpreter's resolution
            // is set (apply_time_resolution).
            plan.spec->time_resolution_femtoseconds
                = time_resolution_femtoseconds(built);
            // Partition combinational members by module instance.
            const auto& design_ir = built.design_ir;
            std::vector<std::uint32_t> instance_of;
            for (const auto& occurrence : design_ir.processes()) {
                const auto specialization = occurrence.specialization.value();
                if (specialization >= design_ir.specializations().size()) {
                    continue;
                }
                if (occurrence.runtime_index >= instance_of.size()) {
                    instance_of.resize(occurrence.runtime_index + 1U,
                        std::numeric_limits<std::uint32_t>::max());
                }
                instance_of[occurrence.runtime_index] = static_cast<std::uint32_t>(
                    design_ir.specializations()[specialization].instance.value());
            }
            for (auto& member : plan.spec->members) {
                if (member.process < instance_of.size()) {
                    member.partition = instance_of[member.process];
                }
            }
#if defined(FSIM_HAS_LLVM)
            if (const char* native = std::getenv("FSIM_STATIC_KERNEL_NATIVE");
                native == nullptr || std::string_view { native } != "0") {
                plan.spec->codegen = compiler::make_static_kernel_codegen({
                    built.cache_path.empty()
                        ? std::filesystem::path { }
                        : built.cache_path / "static-kernel.objects",
                    compiler::StaticKernelAheadOfTimeScope::active(),
                    compiler::StaticKernelAheadOfTimeScope::jobs(),
                    // The canonical templates' slot names the warm manifest.
                    persisted_plan_slot(built, "native").key,
                });
                if (codegen != nullptr) {
                    *codegen = plan.spec->codegen;
                }
            }
            // The constructor's state (kernel image), specializations,
            // bodies and canonical templates: an ahead-of-time build records
            // each; a normal run restores each that is stored and records
            // the others, which a later run restores (REPLAN C2: normal runs
            // persist as elaborate --aot does). Each kind on its own: a
            // design whose kernel has no image (record_image refuses it)
            // still restores the rest.
            const auto kernel_image = persisted_plan_slot(built, "image");
            const bool ahead_of_time_build
                = compiler::StaticKernelAheadOfTimeScope::active();
            decltype(kernel_image.cache->load_payload(kernel_image.key,
                std::declval<std::error_code&>())) image_bytes;
            if (kernel_image.cache && !ahead_of_time_build) {
                std::error_code error;
                image_bytes = kernel_image.cache->load_payload(
                    kernel_image.key, error);
                discard_corrupt_entry(kernel_image, "image", error,
                    cache_warnings);
            }
            const bool record_image_state = ahead_of_time_build
                || (kernel_image.cache && !image_bytes);
            // VHDL specializations: recorded, or restored.
            const auto specializations = persisted_plan_slot(built, "specializations");
            std::shared_ptr<runtime::simir::StaticKernelSpecializations> recorded;
            if (specializations.cache) {
                std::optional<compiler::ObjectCachePayload> bytes;
                if (!ahead_of_time_build) {
                    std::error_code error;
                    bytes = specializations.cache->load_payload(
                        specializations.key, error);
                    discard_corrupt_entry(specializations, "specializations",
                        error, cache_warnings);
                }
                if (bytes) {
                    plan.spec->specializations = restore_specializations(
                        bytes->text());
                } else if (!image_bytes) {
                    // (A restored kernel image runs no specializer: its
                    // empty record must not be stored.)
                    recorded = std::make_shared<
                        runtime::simir::StaticKernelSpecializations>();
                    plan.spec->record_specializations = recorded;
                }
            }
            // Compiled member bodies, likewise.
            const auto bodies = persisted_plan_slot(built, "bodies");
            // The bodies load lazily (while the kernel builds): their
            // warnings collect here and join the others after it.
            const auto bodies_warnings
                = std::make_shared<std::vector<diagnostic::Diagnostic>>();
            std::shared_ptr<std::string> recorded_bodies;
            if (bodies.cache) {
                // Recorded by the kernel when none load (a normal run).
                recorded_bodies = std::make_shared<std::string>();
                plan.spec->record_compiled_bodies = recorded_bodies;
                if (!ahead_of_time_build) {
                    // Read only when the kernel builds afresh: a restored
                    // kernel image holds the bodies.
                    plan.spec->load_compiled_bodies = [bodies, bodies_warnings]()
                        -> std::shared_ptr<const std::string_view> {
                        std::error_code error;
                        auto bytes = bodies.cache->load_payload(bodies.key, error);
                        discard_corrupt_entry(bodies, "bodies", error,
                            bodies_warnings.get());
                        if (bytes) {
                            return std::move(*bytes).share();
                        }
                        return nullptr;
                    };
                }
            }
            // Canonical templates and bindings, likewise.
            const auto native_image = persisted_plan_slot(built, "native");
            std::shared_ptr<std::string> recorded_native;
            if (native_image.cache) {
                std::optional<compiler::ObjectCachePayload> bytes;
                if (!ahead_of_time_build) {
                    std::error_code error;
                    bytes = native_image.cache->load_payload(
                        native_image.key, error);
                    discard_corrupt_entry(native_image, "native", error,
                        cache_warnings);
                }
                if (bytes) {
                    plan.spec->native_image = std::move(*bytes).share();
                } else {
                    recorded_native = std::make_shared<std::string>();
                    plan.spec->record_native_image = recorded_native;
                }
            }
            // The kernel image (loaded above). Under FSIM_VERIFY_ARTIFACT=1
            // the kernel is built afresh and its image must equal the stored
            // one.
            std::shared_ptr<std::string> recorded_image;
            std::optional<std::string> stored_image;
            if (kernel_image.cache) {
                plan.spec->encode_operations = encode_kernel_operations;
                plan.spec->decode_operations = decode_kernel_operations;
                const bool verify
                    = elaboration::detail::TrustedArtifactLoad::verify_requested();
                if (record_image_state) {
                    recorded_image = std::make_shared<std::string>();
                    plan.spec->record_kernel_image = recorded_image;
                } else if (verify) {
                    stored_image.emplace(image_bytes->text());
                    recorded_image = std::make_shared<std::string>();
                    plan.spec->record_kernel_image = recorded_image;
                } else {
                    plan.spec->kernel_image = std::move(*image_bytes).share();
                }
            }
            plan.spec->debug_points = built.kernel_access.debug;
            plan.spec->weak_sources = built.kernel_access.weak_sources;
            // The kernel takes the plan's spec (and its code generator).
            const auto kernel_codegen = plan.spec->codegen;
            auto interpreter = std::move(built.design).create_interpreter(
                options, built.seed, plan);
            if (cache_warnings != nullptr) {
                cache_warnings->insert(cache_warnings->end(),
                    bodies_warnings->begin(), bodies_warnings->end());
                // Corrupt native entries the code generator erased (their
                // templates are compiled again).
                if (kernel_codegen) {
                    const auto discarded
                        = kernel_codegen->cache_statistics().discarded_entries;
                    if (discarded != 0U) {
                        diagnostic::Diagnostic warning;
                        warning.severity = diagnostic::Severity::warning;
                        warning.code = "FSIM-CACHE-0002";
                        warning.message = "discarded " + std::to_string(discarded)
                            + " corrupt native static-kernel cache entr"
                            + (discarded == 1U ? "y" : "ies") + " in '"
                            + support::path_to_utf8(built.cache_path
                                / "static-kernel.objects")
                            + "'; their code is compiled again";
                        cache_warnings->push_back(std::move(warning));
                    }
                }
            }
            if (stored_image && recorded_image && !recorded_image->empty()
                && *recorded_image != *stored_image) {
                throw std::runtime_error { "FSIM-ART-0014: the persisted "
                    "static-kernel image differs from the kernel this build "
                    "makes for the design" };
            }
            if (!stored_image && recorded_image && !recorded_image->empty()) {
                std::error_code error;
                static_cast<void>(kernel_image.cache->store(kernel_image.key,
                    std::as_bytes(std::span { recorded_image->data(),
                        recorded_image->size() }),
                    error));
            }
            if (recorded_native && !recorded_native->empty()) {
                std::error_code error;
                static_cast<void>(native_image.cache->store(native_image.key,
                    std::as_bytes(std::span { recorded_native->data(),
                        recorded_native->size() }),
                    error));
            }
            if (recorded_bodies && !recorded_bodies->empty()) {
                std::error_code error;
                static_cast<void>(bodies.cache->store(bodies.key,
                    std::as_bytes(std::span { recorded_bodies->data(),
                        recorded_bodies->size() }),
                    error));
            }
            if (recorded) {
                const auto bytes = serialize_specializations(*recorded);
                if (!bytes.empty()) {
                    std::error_code error;
                    static_cast<void>(specializations.cache->store(specializations.key,
                        std::as_bytes(std::span { bytes.data(), bytes.size() }), error));
                }
            }
            // Only a run that stored entries can have grown the cache past
            // its budget; a warm run reads it alone.
            if ((!stored_image && recorded_image && !recorded_image->empty())
                || (recorded_native && !recorded_native->empty())
                || (recorded_bodies && !recorded_bodies->empty()) || recorded
                || (kernel_codegen
                    && kernel_codegen->cache_statistics().stores != 0U)) {
                prune_static_kernel_cache(built);
            }
            return interpreter;
#else
            plan.spec->debug_points = built.kernel_access.debug;
            plan.spec->weak_sources = built.kernel_access.weak_sources;
            return std::move(built.design).create_interpreter(
                options, built.seed, plan);
#endif
        }
    }
    if (built.cone_fusion
        && std::getenv("FSIM_DISABLE_CONE_FUSION") == nullptr) {
        const auto plan = built.design.plan_cone_fusion();
        if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
            std::cerr << "fsim-profile: cone-fusion disabled=" << plan.disabled
                      << " reason=" << plan.disabled_reason
                      << " candidates=" << plan.candidate_processes
                      << " cones=" << plan.cones.size()
                      << " dormant=" << plan.dormant.size()
                      << " internal_nets=" << plan.internal_nets << '\n';
        }
        if (!plan.disabled && !plan.cones.empty()) {
            return std::move(built.design).create_interpreter(
                options, built.seed, plan);
        }
    }
    return std::move(built.design).create_interpreter(options, built.seed);
}

// Restore an object's random number generator from a get_randstate
// string; a string of another form leaves the state unchanged (IEEE
// 1800-2017 18.13.5).
void restore_random_state(runtime::SystemVerilogClassObject& object,
    const std::string_view state)
{
    constexpr std::string_view prefix { "fsim-randstate:" };
    if (!state.starts_with(prefix)) {
        return;
    }
    auto rest = state.substr(prefix.size());
    const auto parse_number = [](const std::string_view text)
        -> std::optional<std::uint64_t> {
        std::uint64_t value { };
        const auto parsed = std::from_chars(
            text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc { }
            || parsed.ptr != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    };
    const auto seed_end = rest.find(';');
    if (seed_end == std::string_view::npos) {
        return;
    }
    const auto seed = parse_number(rest.substr(0, seed_end));
    if (!seed) {
        return;
    }
    rest.remove_prefix(seed_end + 1U);
    std::map<std::string, std::uint64_t, std::less<>> ordinals;
    while (!rest.empty()) {
        const auto colon = rest.find(':');
        if (colon == std::string_view::npos) {
            return;
        }
        const auto length = parse_number(rest.substr(0, colon));
        if (!length || *length > rest.size() - colon - 1U) {
            return;
        }
        const auto name = rest.substr(colon + 1U,
            static_cast<std::size_t>(*length));
        rest.remove_prefix(colon + 1U + static_cast<std::size_t>(*length));
        if (!rest.starts_with('=')) {
            return;
        }
        const auto end = rest.find(';');
        if (end == std::string_view::npos) {
            return;
        }
        const auto ordinal = parse_number(rest.substr(1U, end - 1U));
        if (!ordinal) {
            return;
        }
        ordinals.emplace(std::string { name }, *ordinal);
        rest.remove_prefix(end + 1U);
    }
    object.random_object_seed = *seed;
    object.random_call_ordinals = std::move(ordinals);
}

// The design's time resolution (IEEE 1800-2023 3.14.3): it scales $time and
// is run state ("time_format"), so a reset twin needs it as the run has it.
std::uint64_t time_resolution_femtoseconds(const BuiltProject& built)
{
    const auto resolution = application_detail::magnitude_and_unit(
        built.time_resolution);
    const auto factor = resolution
        ? application_detail::unit_femtoseconds(resolution->unit)
        : std::nullopt;
    if (!resolution || !factor || resolution->magnitude == 0
        || resolution->magnitude
            > std::numeric_limits<std::uint64_t>::max() / *factor) {
        throw std::logic_error {
            "built project has an invalid time resolution"
        };
    }
    return resolution->magnitude * *factor;
}

void apply_time_resolution(
    runtime::simir::Interpreter& interpreter, const BuiltProject& built)
{
    interpreter.set_time_resolution_femtoseconds(
        time_resolution_femtoseconds(built));
}

} // namespace

std::unique_ptr<runtime::simir::Interpreter> Simulation::Impl::make_reset_twin(
    BuiltProject fresh, const std::uint64_t max_deltas,
    const SimulationEngine engine)
{
    // Everything the run decided before it started (seed, access plan, cone
    // fusion, cache and file roots) is copied from the running design, so
    // the twin is the same program at time zero. A kernel plan changed after
    // start (a lazily made-live gate) makes the restore refuse, and the
    // reset fails with it.
    fresh.seed = built.seed;
    fresh.entropy_seed = built.entropy_seed;
    fresh.optimization = built.optimization;
    fresh.cache_path = built.cache_path;
    fresh.file_root = built.file_root;
    fresh.cone_fusion = built.cone_fusion;
    fresh.kernel_access = built.kernel_access;
    fresh.code_coverage_enabled = built.code_coverage_enabled;
    // The twin runs the package and class static initializers that are not
    // literals once (Interpreter::start), as the design's time-zero state;
    // the run takes the result. It has no output, DPI, VPI or system-command
    // hooks, so what those initializers print or call out to is discarded and
    // never reaches the user or a library (owner decision 2026-11-07).
    auto twin = create_simulation_interpreter(fresh, max_deltas, engine);
    if (twin) {
        // The run's constructor sets the resolution on its interpreter; the
        // twin's time_format is restored over the run's.
        apply_time_resolution(*twin, fresh);
        register_foreign_net_delays(*twin);
    }
    return twin;
}

Simulation::Impl::Impl(
    BuiltProject project,
    const std::uint64_t max_deltas,
    const SimulationEngine engine,
    const SystemVerilogVpiRuntimeUpdates vpi_runtime_updates)
    : built(std::move(project))
    , vpi_runtime_updates_enabled(
          vpi_runtime_updates == SystemVerilogVpiRuntimeUpdates::enabled)
    , class_heap(
          { }, built.seed)
    , class_methods(class_heap, { }, &class_static_store)
    , uvm_objects(
          class_heap,
          [this](const std::string_view specialization,
              const std::string_view declared,
              const std::string_view) {
              return construct_class(
                  specialization,
                  service_construction(specialization),
                  declared,
                  std::span<const runtime::PackedLogic4> { },
                  std::span<const std::string> { },
                  std::span<const std::string> { },
                  "$uvm-clone");
          })
    , uvm_components(class_heap, uvm_objects)
    , uvm_activity()
    , uvm_phases(uvm_components)
    , uvm_objections(uvm_objects, uvm_components, uvm_phases)
    , uvm_tlm1(class_heap, uvm_components)
    , uvm_tlm2(uvm_components)
    , uvm_sequences(
          class_heap, uvm_objects, uvm_components, uvm_phases,
          uvm_objections)
    , uvm_callbacks(uvm_objects, uvm_components)
    , uvm_transactions(uvm_objects, uvm_components, uvm_callbacks)
    , uvm_register_model(uvm_components)
    , uvm_foreign(
          uvm_phases, uvm_objections, uvm_tlm1, uvm_tlm2, uvm_activity)
    , uvm_registry(
          class_heap,
          uvm_objects,
          uvm_components,
          [this](const std::string_view specialization,
              const std::string_view name) {
              const auto handle = construct_class(
                  specialization,
                  service_construction(specialization),
                  class_specialization(specialization).declaration_identity,
                  std::span<const runtime::PackedLogic4> { },
                  std::span<const std::string> { },
                  std::span<const std::string> { },
                  "$uvm-registry");
              uvm_objects.set_name(handle, std::string { name });
              return handle;
          },
          [this](const std::string_view specialization,
              const std::string_view name,
              const runtime::SystemVerilogClassHandle parent,
              const runtime::SystemVerilogUvmRootHandle root) {
              std::array actuals {
                  runtime::PackedLogic4(64),
                  runtime::PackedLogic4::from_aval_bval(64, parent, 0)
              };
              std::array string_actuals {
                  std::string { name }, std::string { }
              };
              return construct_class(
                  specialization,
                  service_construction(specialization),
                  class_specialization(specialization).declaration_identity,
                  actuals,
                  string_actuals,
                  std::span<const std::string> { },
                  "$uvm-registry",
                  root);
          })
    , uvm_factory(uvm_registry)
    , uvm_resources(&class_heap)
    , uvm_synchronization(uvm_objects)
    , uvm_config_db(uvm_resources)
    , uvm_command_line(uvm_factory, uvm_resources, uvm_config_db)
    , uvm_test_runner(
          uvm_objects, uvm_components, uvm_factory, uvm_command_line)
    , uvm_reports(uvm_objects, uvm_components)
    , class_execution(
          class_heap,
          uvm_components,
          uvm_phases,
          uvm_roots_by_scope)
    , class_hir_execution(
          built.compiled_systemverilog_class_specializations,
          built.systemverilog_hir,
          class_heap,
          &built.semantics)
    , design_process_count(built.design.process_count())
    , simulation_control_tasks(built.design.uses_simulation_control())
    , class_static_containers(class_static_container_objects(built.design))
    , interpreter(create_simulation_interpreter(
          built, max_deltas, engine, &static_kernel_codegen,
          &setup_diagnostics))
{
    if (interpreter) {
        interpreter->retain_state_until_exit();
        register_foreign_net_delays(*interpreter);
        install_retimed_net_delays();
        register_save_sections();
    }
    // The interactive scope is one setting of the tool (IEEE 1800-2023
    // 38.4 vpiSetInteractiveScope, D.11 $scope): every front end that
    // changes it announces the new scope, and $showscopes and $showvars read
    // it from here. First in the hook list, so the foreign callbacks that
    // hear of the change already find it set.
    lifecycle_hooks.push_back(
        [this](const Simulation::LifecycleEvent event,
            const std::string_view location) {
            if (event == Simulation::LifecycleEvent::scope_change) {
                interactive_scope = std::string { location };
            }
        });
    uvm_components.set_post_destroy_hook(
        [this](const runtime::SystemVerilogUvmComponentSnapshot& object) {
            class_owner_parameter_values.erase(object.object);
        });
    class_hir_execution.set_generated_specialization_service(
        [this](const std::string_view identity) {
            return generated_class_specialization(identity);
        });
    class_hir_execution.set_construct_service(
        [this](const std::string_view class_identity,
            const std::span<const runtime::PackedLogic4> actuals,
            const std::span<const std::string> string_actuals,
            const std::span<const std::string> actual_names,
            const runtime::SystemVerilogClassHandle owner_handle) {
            // The executor names a specialization, or a class by its
            // declaration; the object's declared type is the class.
            const auto& selected = class_specialization(class_identity);
            return construct_class(class_identity,
                runtime::simir::ClassConstruction::run_constructor,
                selected.declaration_identity, actuals, string_actuals,
                actual_names, "$class", 0U, std::nullopt, owner_handle);
        });
    class_hir_execution.set_owner_parameter_service(
        [this](const runtime::SystemVerilogClassHandle handle,
            const semantic::DeclarationId declaration,
            const std::string_view static_specialization) {
            application_detail::SystemVerilogClassHirExecution::
                OwnerParameterBinding result;
            // A class value parameter read inside a method takes the value
            // of the object's specialization or of the base specialization
            // that declares it (IEEE 1800-2017 8.25); in a static method,
            // the value of the specialization the method runs in (IEEE
            // 1800-2023 8.25.1).
            if (class_heap.contains(handle)
                || !static_specialization.empty()) {
                std::string identity = class_heap.contains(handle)
                    ? class_heap.object(handle).specialization_identity
                    : std::string { static_specialization };
                std::vector<std::string> followed;
                while (!identity.empty()) {
                    // A specialization chain that returns to one already
                    // followed ends the walk.
                    if (std::ranges::find(followed, identity)
                        != followed.end()) {
                        break;
                    }
                    followed.push_back(identity);
                    // A specialization the run made is found with the
                    // classes of generated scopes.
                    const auto compiled = std::ranges::find(
                        built.compiled_systemverilog_class_specializations,
                        identity,
                        &semantic::sv::ClassSpecialization::
                            specialization_identity);
                    const auto* found = compiled
                            != built.compiled_systemverilog_class_specializations
                                .end()
                        ? &*compiled
                        : generated_class_specialization(identity);
                    if (found == nullptr) {
                        break;
                    }
                    const auto parameter = std::ranges::find(
                        found->parameters, declaration,
                        &semantic::sv::SpecializedClassParameter::
                            declaration);
                            if (parameter != found->parameters.end()) {
                        constexpr std::string_view prefix {
                            "value{integer:" };
                        const std::string_view text {
                            parameter->canonical_identity };
                        if (!parameter->type_parameter
                            && text.starts_with(prefix)
                            && text.ends_with('}')) {
                            std::int64_t value { };
                            const auto digits = text.substr(prefix.size(),
                                text.size() - prefix.size() - 1U);
                            const auto parsed = std::from_chars(
                                digits.data(), digits.data() + digits.size(),
                                value);
                            if (parsed.ec == std::errc { }
                                && parsed.ptr
                                    == digits.data() + digits.size()) {
                                const bool narrow = value
                                        >= std::numeric_limits<
                                            std::int32_t>::min()
                                    && value
                                        <= std::numeric_limits<
                                            std::int32_t>::max();
                                result.context_available = true;
                                result.found = true;
                                result.value
                                    = runtime::PackedLogic4::from_aval_bval(
                                        narrow ? 32U : 64U,
                                        static_cast<std::uint64_t>(value),
                                        0U);
                                return result;
                            }
                        }
                        break;
                    }
                    identity = found->base
                        ? found->base->specialization_identity
                        : std::string { };
                }
            }
            const auto owner = class_owner_parameter_values.find(handle);
            if (owner == class_owner_parameter_values.end()) {
                return result;
            }
            result.context_available = true;
            if (owner->second.owner_design_process) {
                const semantic::design::ProcessOccurrence*
                    owner_occurrence = nullptr;
                if (const auto listed
                    = run_lookup().processes_by_runtime_index.find(
                        *owner->second.owner_design_process);
                    listed != run_lookup().processes_by_runtime_index.end()) {
                    if (listed->second.size() > 1U) {
                        throw std::logic_error {
                            "class owner process context is ambiguous"
                        };
                    }
                    owner_occurrence = listed->second.front();
                }
                if (owner_occurrence == nullptr) {
                    throw std::logic_error {
                        "class owner process context is stale"
                    };
                }
                const auto* exact = exact_specialization(
                    built.design_ir, owner_occurrence->specialization);
                if (exact == nullptr) {
                    throw std::logic_error {
                        "class owner process has no exact specialization"
                    };
                }
                const auto& owner_specialization = *exact;
                if (owner_specialization.language
                        == semantic::Language::system_verilog
                    && owner_specialization.unit.valid()
                    && owner_specialization.instance.valid()) {
                    const semantic::design::InstanceOccurrence*
                        owner_instance = nullptr;
                    if (const auto listed = run_lookup().instances_by_id.find(
                            owner_specialization.instance.value());
                        listed != run_lookup().instances_by_id.end()) {
                        if (listed->second.size() > 1U) {
                            throw std::logic_error {
                                "class owner instance context is ambiguous"
                            };
                        }
                        owner_instance = listed->second.front();
                    }
                    if (owner_instance != nullptr && owner_instance->path.valid()) {
                        result.owner_unit = owner_specialization.unit;
                        result.owner_path = std::string {
                            built.design_ir.path(owner_instance->path)
                        };
                    }
                }
            }
            const auto binding = owner->second.parameters.find(declaration);
            if (binding == owner->second.parameters.end()) {
                return result;
            }
            result.found = true;
            result.value = binding->second;
            return result;
        });
    class_hir_execution.set_output_services(
        [this](const std::string_view text, const bool newline) {
            if (output_hook) {
                output_hook(0U, text, newline,
                    interpreter->scheduler().now(),
                    interpreter->scheduler().delta());
            }
        },
        [this] {
            return static_cast<std::uint64_t>(interpreter->scheduler().now());
        });
    // A displayed UVM report prints on the simulation output (IEEE
    // 1800.2-2020 6.4.2); the composed record ends in its newline.
    uvm_reports.server().set_display_sink([this](const std::string_view text) {
        if (output_hook) {
            output_hook(0U,
                text.ends_with('\n') ? text.substr(0, text.size() - 1U) : text,
                true, interpreter->scheduler().now(),
                interpreter->scheduler().delta());
        }
    });
    // A report whose action holds UVM_EXIT ends the run: uvm_root::die runs
    // no more phase method, prints the report summary and finishes (IEEE
    // 1800.2-2020 F.2.2.2, F.7.3.2); the run's process sees it at its next
    // phase step, and one waiting for the run phase to end wakes now.
    uvm_reports.server().set_control_sink(
        [this](const runtime::SystemVerilogUvmReportExecution& execution) {
            if (execution.exit_requested && !uvm_run_test.aborted) {
                uvm_run_test.aborted = true;
                toggle_class_heap_change();
            }
        });
    class_hir_execution.set_string_property_services(
        [this](const runtime::SystemVerilogClassHandle handle,
            const std::string_view property) -> std::optional<std::string> {
            try {
                const auto& value = class_heap.property(handle, property);
                if (value.kind == runtime::SystemVerilogClassPropertyKind::String) {
                    return value.string;
                }
            } catch (const std::exception&) {
            }
            return std::nullopt;
        },
        [this](const runtime::SystemVerilogClassHandle handle,
            const std::string_view property, const std::string_view text) {
            try {
                auto& value = class_heap.property(handle, property);
                if (value.kind == runtime::SystemVerilogClassPropertyKind::String) {
                    value.string = std::string { text };
                    return true;
                }
            } catch (const std::exception&) {
            }
            return false;
        });
    class_hir_execution.set_class_property_container_read_service(
        [this](const runtime::SystemVerilogClassHandle handle,
            const std::string_view property)
            -> std::optional<runtime::simir::ContainerValue> {
            if (!class_heap.contains(handle)) {
                return std::nullopt;
            }
            return class_heap.property(handle, property).container;
        });
    const auto invoke_source_with_notifications = [this](auto&& invoke) {
        const bool outermost = source_function_dispatch_depth == 0U;
        ClassChangeWatch changes { *this, outermost };
        ++source_function_dispatch_depth;
        runtime::PackedLogic4 result;
        try {
            result = invoke();
        } catch (...) {
            --source_function_dispatch_depth;
            // HIR property writes are direct store updates. If a nested
            // invocation failed after changing state, publish the final
            // diff once at the outer dispatch boundary while preserving
            // the original invocation exception.
            changes.publish_quietly();
            throw;
        }
        --source_function_dispatch_depth;
        changes.publish();
        return result;
    };
    class_hir_execution.set_runtime_services(
        [this, invoke_source_with_notifications](
            const auto handle, const auto identity, const auto builtin,
            auto& actuals, auto& string_actuals, const auto names,
            const auto roles, const auto directions,
            const bool virtual_dispatch,
            const bool randomize_no_properties,
            const auto actual_references) {
            return invoke_source_with_notifications([&] {
                return invoke_source_function(handle, identity, builtin,
                    actuals,
                    string_actuals, names, roles, directions, virtual_dispatch,
                    randomize_no_properties, actual_references);
            });
        },
        [this, invoke_source_with_notifications](
            const auto identity, auto& actuals, auto& string_actuals,
            const auto names, const auto roles, const auto directions,
            const auto actual_references, const auto static_specialization) {
            return invoke_source_with_notifications([&] {
                return invoke_source_static_function(identity,
                    static_specialization, actuals, string_actuals, names,
                    roles, directions, actual_references);
            });
        },
        [this](const auto handle, const auto property) {
            return packed_property_value(class_heap.property(handle, property));
        },
        [this](const auto handle, const auto property, const auto& value) {
            assign_property_value(
                class_heap.property(handle, property), property, value,
                class_heap.object(handle).specialization_identity);
        },
        [this](const auto property, const auto handle,
            const auto specialization) {
            const auto [owner, name] = static_property_parts(property);
            seed_uvm_coreservice(owner, name);
            return packed_property_value(class_static_store.property(
                static_property_specialization(owner, handle, specialization),
                name));
        },
        [this](const auto property, const auto& value, const auto handle,
            const auto specialization) {
            const auto [owner, name] = static_property_parts(property);
            assign_property_value(class_static_store.property(
                static_property_specialization(owner, handle, specialization),
                name),
                property, value);
        });
    // A static string property a class method reads or writes, in the
    // specialization the method selected (IEEE 1800-2023 8.25.1).
    class_hir_execution.set_static_string_property_write_service(
        [this](const std::string_view property,
            const std::string_view specialization,
            const std::string_view text) {
            const auto [owner, name] = static_property_parts(property);
            auto& stored = class_static_store.property(
                static_property_specialization(owner, 0U, specialization),
                name);
            if (stored.kind != runtime::SystemVerilogClassPropertyKind::String) {
                return false;
            }
            stored.string = std::string { text };
            return true;
        });
    // The specialization a class type names in a class method, its actuals
    // seen in the running specialization (IEEE 1800-2023 8.25).
    class_hir_execution.set_class_type_specialization_service(
        [this](const semantic::sv::TypeReference& type,
            const std::string_view context) {
            return class_type_specialization(type, context);
        });
    class_hir_execution.set_class_handle_container_write_service(
        [this](const auto owner, const auto property, const auto key,
            const auto value) {
            auto& storage = class_heap.property(owner, property);
            if (!storage.handle_container
                || storage.handle_container->kind()
                    != runtime::SystemVerilogClassContainerKind::AssociativeArray) {
                throw std::invalid_argument {
                    "class property is not an associative handle container"
                };
            }
            storage.handle_container->set(
                class_heap, std::string { key }, value);
        });
    class_hir_execution.set_class_handle_queue_write_service(
        [this](const auto owner, const auto property, const auto values) {
            auto& storage = class_heap.property(owner, property);
            if (!storage.handle_container
                || storage.handle_container->kind()
                    != runtime::SystemVerilogClassContainerKind::Queue) {
                throw std::invalid_argument {
                    "class property is not a class-handle queue"
                };
            }
            // The library's find_all and get_children push_back onto the
            // queue (uvm_root.svh m_find_all_recurse, uvm_component.svh
            // get_children): the matches follow what the queue holds.
            for (const auto component : values) {
                storage.handle_container->push_back(class_heap, component);
            }
        });
    // `uvm_top.find_all` and `uvm_top.get_children` answer from the native
    // hierarchy and write the class property queue the call names.
    class_hir_execution.set_root_container_method_service(
        [this](const auto handle) { return is_uvm_root_handle(handle); },
        [this](const auto receiver, const support::UvmRole method,
            const std::string_view pattern, const auto start)
            -> std::optional<std::vector<runtime::SystemVerilogClassHandle>> {
            if (!is_uvm_root_handle(receiver)) {
                return std::nullopt;
            }
            if (method == support::UvmRole::component_get_children) {
                return uvm_root_top_components();
            }
            return uvm_find_all(pattern, start);
        });
    // An array of class handles a class method changes in place: an
    // object's, or a static one of the specialization the method selected
    // (IEEE 1800-2023 7.8, 7.10, 8.25.1).
    class_hir_execution.set_class_handle_container_update_service(
        [this](const runtime::SystemVerilogClassHandle owner,
            const std::string_view property,
            const std::string_view specialization,
            const application_detail::SystemVerilogClassHirExecution::
                ClassHandleContainerChange& change) {
            auto& storage = owner != 0U
                ? class_heap.property(owner, property)
                : [&]() -> runtime::SystemVerilogClassPropertyValue& {
                      const auto [declaring, name]
                          = static_property_parts(property);
                      return class_static_store.property(
                          static_property_specialization(
                              declaring, 0U, specialization),
                          name);
                  }();
            if (!storage.handle_container) {
                throw std::invalid_argument {
                    "class property is not an array of class handles"
                };
            }
            change(*storage.handle_container, class_heap);
        });
    class_hir_execution.set_class_handle_fixed_array_write_service(
        [this](const auto owner, const auto property, const auto index,
            const auto value) {
            auto& storage = class_heap.property(owner, property);
            if (!storage.handle_container
                || storage.handle_container->kind()
                    != runtime::SystemVerilogClassContainerKind::FixedArray) {
                throw std::invalid_argument {
                    "class property is not a fixed class-handle array"
                };
            }
            storage.handle_container->set(class_heap, index, value);
        });
    // A class's static array, queue or associative array of values that a
    // process of the design names is the container object elaboration made
    // for it, which class methods share with those processes (IEEE
    // 1800-2023 8.9, 8.25.1); one no process names lives in the static
    // store.
    const auto static_value_container = [this](
        const std::string_view identity,
        const std::string_view specialization) {
        return class_static_container_object(identity, specialization);
    };
    class_hir_execution.set_static_property_value_read_service(
        [this, static_value_container](const std::string_view identity,
            const std::string_view specialization)
            -> std::optional<runtime::SystemVerilogClassPropertyValue> {
            try {
                const auto [owner, name] = static_property_parts(identity);
                seed_uvm_coreservice(owner, name);
                auto stored = class_static_store.property(
                    static_property_specialization(owner, 0U, specialization),
                    name);
                if (stored.kind
                        == runtime::SystemVerilogClassPropertyKind::Container
                    && !stored.handle_container && !stored.nested_handles) {
                    if (const auto object = static_value_container(
                            identity, specialization)) {
                        stored.container
                            = interpreter->container_object_value_snapshot(
                                *object);
                    }
                }
                return stored;
            } catch (const std::exception&) {
                return std::nullopt;
            }
        });
    class_hir_execution.set_static_property_container_write_service(
        [this, static_value_container](const std::string_view identity,
            const std::string_view specialization,
            runtime::simir::ContainerValue value) {
            const auto [owner, name] = static_property_parts(identity);
            auto& stored = class_static_store.property(
                static_property_specialization(owner, 0U, specialization),
                name);
            if (stored.kind
                    != runtime::SystemVerilogClassPropertyKind::Container
                || stored.handle_container || stored.nested_handles) {
                return false;
            }
            if (const auto object
                = static_value_container(identity, specialization)) {
                interpreter->deposit_container_object(
                    *object, std::move(value));
            } else {
                stored.container = std::move(value);
            }
            return true;
        });
    const auto package_variable
        = [this](const semantic::DeclarationId declaration_id)
        -> const semantic::sv::Declaration* {
        const auto* found
            = built.systemverilog_hir.find_declaration(declaration_id);
        if (found == nullptr
            || (found->form != semantic::sv::DeclarationForm::variable
                && found->form != semantic::sv::DeclarationForm::net)) {
            return nullptr;
        }
        const bool package_member = run_lookup().package_declarations.contains(
            (static_cast<std::uint64_t>(found->scope.value()) << 32U)
            | declaration_id.value());
        return package_member ? &*found : nullptr;
    };
    const auto package_runtime_object = [this, package_variable](
        const semantic::DeclarationId declaration_id,
        const semantic::design::ObjectKind kind)
        -> std::optional<std::uint64_t> {
        const auto* declaration = package_variable(declaration_id);
        if (declaration == nullptr || !declaration->declared_value) {
            return std::nullopt;
        }
        std::optional<std::uint64_t> runtime_index;
        for (const auto& object : built.design_ir.objects()) {
            if (object.kind != kind
                || object.declaration_value != declaration->declared_value) {
                continue;
            }
            if (runtime_index && *runtime_index != object.runtime_index) {
                throw std::logic_error {
                    "package declaration has multiple runtime storage identities"
                };
            }
            runtime_index = object.runtime_index;
        }
        return runtime_index;
    };
    class_hir_execution.set_package_global_services(
        [this, package_runtime_object](const semantic::DeclarationId id)
            -> std::optional<runtime::PackedLogic4> {
            const auto index = narrow_runtime_index<runtime::simir::SignalId>(
                package_runtime_object(
                    id, semantic::design::ObjectKind::signal));
            if (!index) {
                return std::nullopt;
            }
            return interpreter->signal_value_snapshot(*index);
        },
        [this, package_runtime_object](const semantic::DeclarationId id,
            const runtime::PackedLogic4& value) {
            const auto index = narrow_runtime_index<runtime::simir::SignalId>(
                package_runtime_object(
                    id, semantic::design::ObjectKind::signal));
            if (!index) {
                return false;
            }
            const auto current = interpreter->signal_value_snapshot(*index);
            interpreter->deposit_signal(*index,
                application_detail::SystemVerilogClassExecution::resize_packed(
                    value, current.width()));
            return true;
        },
        [this, package_runtime_object](
            const semantic::DeclarationId id) -> std::optional<std::string> {
            const auto index
                = narrow_runtime_index<runtime::simir::StringObjectId>(
                    package_runtime_object(
                        id, semantic::design::ObjectKind::string));
            if (!index) {
                return std::nullopt;
            }
            return interpreter->string_object_value(*index);
        },
        [this, package_runtime_object](
            const semantic::DeclarationId id, const std::string_view value) {
            const auto index
                = narrow_runtime_index<runtime::simir::StringObjectId>(
                    package_runtime_object(
                        id, semantic::design::ObjectKind::string));
            if (!index) {
                return false;
            }
            interpreter->deposit_string_object(*index, value);
            return true;
        },
        [this, package_runtime_object](const semantic::DeclarationId id)
            -> std::optional<runtime::simir::ContainerValue> {
            const auto index
                = narrow_runtime_index<runtime::simir::ContainerObjectId>(
                    package_runtime_object(
                        id, semantic::design::ObjectKind::container));
            if (!index) {
                return std::nullopt;
            }
            return interpreter->container_object_value_snapshot(*index);
        },
        [this, package_runtime_object](const semantic::DeclarationId id,
            runtime::simir::ContainerValue value) {
            const auto index
                = narrow_runtime_index<runtime::simir::ContainerObjectId>(
                    package_runtime_object(
                        id, semantic::design::ObjectKind::container));
            if (!index) {
                return false;
            }
            interpreter->deposit_container_object(*index, std::move(value));
            return true;
        });
    apply_time_resolution(*interpreter, built);
    interpreter->set_system_command_hook(
        [](const std::optional<std::string_view> command) {
            if (!command) {
                return static_cast<std::int32_t>(std::system(nullptr));
            }
            const auto owned = std::string { *command };
            return static_cast<std::int32_t>(
                std::system(owned.c_str()));
        });
    if (built.code_coverage_enabled) {
        const auto& inventory = built.design.code_coverage_inventory();
        std::size_t counter_count
            = inventory ? inventory->total_points : 0U;
        if (!inventory) {
            for (const auto& process_info : built.design_ir.processes()) {
                const auto process =
                    runtime::simir::InterpreterProgramAccess::view(
                        *interpreter, process_info.runtime_index);
                for (std::size_t instruction = 0U;
                    instruction < process.operations().size(); ++instruction) {
                    const auto* hit = runtime::simir::operation_get_if<
                        runtime::simir::CodeCoverageHit>(
                        &process.operations()[instruction]);
                    if (hit == nullptr) {
                        continue;
                    }
                    const auto counter
                        = process.operations().code_coverage_counter(
                            instruction, hit->counter);
                    counter_count = std::max(
                        counter_count,
                        static_cast<std::size_t>(counter.value) + 1U);
                }
            }
        }
        interpreter->set_code_coverage_counters(
            std::vector<std::uint64_t>(counter_count));
    }
    // The executor a covergroup sample names in its callback events: the
    // compiled engine's optimization level, else the reference evaluator.
    // Code coverage counts in whichever executor runs the process (the v4
    // kernel's KOp::coverage).
    coverage_execution_mode = engine != SimulationEngine::compiled
        ? frontend::SystemVerilogCoverageExecutionMode::Interpreter
        : built.optimization == fsim::project::Optimization::o0
        ? frontend::SystemVerilogCoverageExecutionMode::LlvmO0
        : frontend::SystemVerilogCoverageExecutionMode::LlvmO2;
    uvm_phases.set_scheduler(interpreter->scheduler());
    uvm_synchronization.set_scheduler(interpreter->scheduler());
    uvm_activity.set_scheduler(interpreter->scheduler());
    uvm_phases.set_activity_service(uvm_activity);
    uvm_objections.set_scheduler(interpreter->scheduler());
    uvm_objections.set_activity_service(uvm_activity);
    uvm_phases.set_objection_service(uvm_objections);
    uvm_tlm1.set_scheduler(interpreter->scheduler());
    uvm_tlm1.set_activity_service(uvm_activity);
    uvm_tlm1.set_phase_service(uvm_phases);
    uvm_tlm2.set_scheduler(interpreter->scheduler());
    uvm_tlm2.set_activity_service(uvm_activity);
    uvm_sequences.set_activity_service(uvm_activity);
    uvm_sequences.set_role_services(uvm_tlm1, uvm_config_db);
    uvm_register_model.set_frontdoor_services(uvm_sequences, uvm_tlm1,
        uvm_phases);
    uvm_register_model.set_activity_service(uvm_activity);
    uvm_register_model.set_backdoor_transport({ [this](const auto, const std::string_view path)
                                                    -> std::optional<std::size_t> {
                                                   const auto signal = backdoor_signal(path);
                                                   return signal ? std::optional<std::size_t> {
                                                       interpreter->signal_value_snapshot(*signal).width()
                                                   }
                                                                 : std::nullopt;
                                               },
        [this](const auto, const std::string_view path) {
            const auto signal = backdoor_signal(path);
            if (!signal)
                throw std::invalid_argument { "UVM HDL path does not resolve" };
            return interpreter->signal_value_snapshot(*signal);
        },
        [this](const auto, const std::string_view path, const auto kind,
            const runtime::PackedLogic4& value) {
            const auto signal = backdoor_signal(path);
            if (!signal)
                throw std::invalid_argument { "UVM HDL path does not resolve" };
            switch (kind) {
            case runtime::SystemVerilogUvmRegisterBackdoorKind::Deposit:
                interpreter->deposit_signal(*signal, value);
                return;
            case runtime::SystemVerilogUvmRegisterBackdoorKind::Force:
                interpreter->force_signal(*signal, value);
                return;
            case runtime::SystemVerilogUvmRegisterBackdoorKind::Release:
                interpreter->release_signal(*signal);
                return;
            case runtime::SystemVerilogUvmRegisterBackdoorKind::Read:
                break;
            }
            throw std::invalid_argument { "invalid UVM HDL write operation" };
        } });
    uvm_callbacks.set_activity_service(uvm_activity);
    uvm_transactions.set_scheduler(interpreter->scheduler());
    uvm_transactions.set_activity_service(uvm_activity);
    uvm_foreign.set_scheduler(interpreter->scheduler());
    uvm_foreign.set_integrated_services(
        uvm_sequences, uvm_callbacks, uvm_transactions, uvm_register_model);
    (void)uvm_phases.create_standard_schedule();
    if (built.systemverilog_uvm_checkpoint) {
        const auto& saved = *built.systemverilog_uvm_checkpoint;
        const auto error = runtime::verify_systemverilog_uvm_checkpoint(
            saved, uvm_foreign, saved.provenance);
        if (error != runtime::SystemVerilogUvmCheckpointError::None) {
            throw std::logic_error {
                "portable SystemVerilog UVM bootstrap state does not match "
                "the fresh simulation"
            };
        }
    }
    register_systemverilog_uvm_object_types(
        run_lookup().uvm, uvm_objects);
    register_systemverilog_uvm_registry_types(
        run_lookup().uvm, uvm_registry);
    interpreter->set_class_allocate_context_hook(
        [this](const runtime::simir::ProcessId report_process,
            const runtime::simir::ProcessId owner_design_process,
            const std::string_view scope,
            const std::string_view specialization,
            const std::string_view declared_type,
            const runtime::simir::ClassConstruction construction,
            const std::span<const runtime::PackedLogic4> actuals,
            const std::span<const std::string> string_actuals,
            const std::span<const std::string> actual_names) {
            return construct_class(
                specialization, construction, declared_type, actuals, string_actuals,
                actual_names, scope, 0U, owner_design_process, 0U,
                report_process);
        });
    // A string class property read or written from a process travels as
    // the single string actual of a call with the hook
    // `string_property_read` or `string_property_write`; its method
    // identity is the property.
    const auto access_string_property
        = [](runtime::SystemVerilogClassPropertyValue& property,
              const runtime::simir::ClassMethodHook hook,
              std::vector<std::string>& string_actuals) {
              if (property.kind
                      != runtime::SystemVerilogClassPropertyKind::String
                  || string_actuals.size() != 1U) {
                  throw std::invalid_argument {
                      "class string property access has no string "
                      "property or actual"
                  };
              }
              if (hook
                  == runtime::simir::ClassMethodHook::string_property_write) {
                  property.string = string_actuals.front();
              } else {
                  string_actuals.front() = property.string;
              }
              return runtime::PackedLogic4(1U, runtime::Logic4::zero);
          };
    const auto access_container_property
        = [this](const std::uint64_t handle, const std::string_view property,
              runtime::simir::ContainerValue& value, const bool write) {
            if (!class_heap.contains(handle)) {
                throw std::invalid_argument {
                    "class container property access through a null or "
                    "released handle"
                };
            }
            auto& held = class_heap.property(handle, property);
            // A class-handle container keeps its handle storage; the value
            // container is a copy of it (IEEE 1800-2017 7.4, 8.4).
            if (held.handle_container) {
                if (write) {
                    assign_handle_container(
                        class_heap, *held.handle_container, value);
                } else {
                    value = handle_container_value(
                        *held.handle_container, value.type);
                }
                return;
            }
            auto& stored = held.container;
            if (write) {
                stored = value;
                if (class_property_container_change_hook) {
                    class_property_container_change_hook(handle, property);
                }
            } else if (stored) {
                // Elements a randomize call created keep the declared type
                // the reading process gives them.
                if (stored->type != value.type
                    && stored->type.element_kind == value.type.element_kind
                    && stored->type.element_width == value.type.element_width
                    && stored->type.element_kind
                        == runtime::simir::ContainerElementKind::Packed) {
                    stored->type = value.type;
                }
                value = *stored;
            }
        };
    interpreter->set_class_property_container_hook(
        [this, access_container_property](const std::uint64_t handle,
            const std::string_view property,
            runtime::simir::ContainerValue& value, const bool write) {
            // Outside a class method, the write itself tells the waits on
            // class properties when it changes the array.
            if (!write || !class_heap_change_signal || class_change_watch != nullptr
                || interpreter->package_static_initialization_active()) {
                access_container_property(handle, property, value, write);
                return;
            }
            class_heap.begin_value_watch();
            try {
                access_container_property(handle, property, value, write);
            } catch (...) {
                static_cast<void>(class_heap.end_value_watch());
                throw;
            }
            if (class_heap.end_value_watch()) {
                toggle_class_heap_change();
            }
        });
    interpreter->set_class_property_read_hook(
        [this](const std::uint64_t handle, const std::string_view property) {
            return packed_property_value(class_heap.property(handle, property));
        });
    class_heap_change_signal = built.design.find_signal(
        "$sv_class_heap_change");
    if (class_heap_change_signal) {
        // A wait on several event objects, or on an expression with one's
        // triggered state, waits on the same signal.
        interpreter->set_event_object_hook([this] {
            toggle_class_heap_change();
        });
    }
    interpreter->set_class_property_write_hook(
        [this](const std::uint64_t handle,
            const std::string_view property,
            const runtime::PackedLogic4& value) {
            auto& held = class_heap.property(handle, property);
            const auto before = observed_property_value(held);
            assign_property_value(held, property, value,
                class_heap.object(handle).specialization_identity);
            const auto after = observed_property_value(held);
            if (before == after
                || interpreter->package_static_initialization_active()) {
                return;
            }
            if (class_property_change_hook
                && held.kind
                    != runtime::SystemVerilogClassPropertyKind::ClassHandle) {
                class_property_change_hook(handle, property, *after,
                    interpreter->scheduler().now(),
                    interpreter->scheduler().delta());
            }
            if (class_change_watch == nullptr) {
                toggle_class_heap_change();
            }
        });
    interpreter->set_class_method_call_context_hook(
        [this, access_string_property, invoke_source_with_notifications](
            const runtime::simir::ProcessId report_process,
            const std::uint64_t handle,
            const std::string_view method,
            const runtime::simir::ClassMethodHook hook,
            std::vector<runtime::PackedLogic4>& actuals,
            std::vector<std::string>& string_actuals,
            const std::span<const std::string> names,
            const std::span<const runtime::simir::CallActualRole> roles,
            const std::span<const std::uint8_t> directions,
            const std::span<const runtime::SystemVerilogConstraintTemplate>
                inline_constraints,
            const bool virtual_dispatch,
            const bool randomize_no_properties) {
            if (hook == runtime::simir::ClassMethodHook::string_property_read) {
                // A read changes nothing a wait or a change hook could see.
                return access_string_property(
                    class_heap.property(handle, method), hook, string_actuals);
            }
            return invoke_source_with_notifications([&] {
                // A lowered randomize() step (18.6.1).
                if (hook == runtime::simir::ClassMethodHook::randomize_callback) {
                    run_randomize_callback(handle, method, report_process);
                    return runtime::PackedLogic4::from_aval_bval(1U, 0U, 0U);
                }
                if (runtime::simir::randomize_step_hook(hook)
                    || hook == runtime::simir::ClassMethodHook::process_kill_begin
                    || hook == runtime::simir::ClassMethodHook::process_kill_end) {
                    return invoke_lowered_randomize_step(
                        report_process, handle, hook, method, actuals);
                }
                // `new handle` copies the object's properties into a new object
                // of the same class (IEEE 1800-2017 8.12).
                if (hook == runtime::simir::ClassMethodHook::shallow_copy) {
                    if (handle == 0U) {
                        throw std::invalid_argument {
                            "shallow copy of a null class handle"
                        };
                    }
                    const auto source = class_heap.object(handle);
                    const auto copy = allocate_class(
                        source.specialization_identity, source.declared_type,
                        source.random_root_identity);
                    try {
                        class_heap.copy_properties(copy, handle);
                        const auto owner = class_owner_parameter_values.find(handle);
                        if (owner != class_owner_parameter_values.end()) {
                            const bool inserted = class_owner_parameter_values
                                .emplace(copy, owner->second).second;
                            if (!inserted) {
                                throw std::logic_error {
                                    "shallow copy reused a live owner context handle"
                                };
                            }
                        }
                    } catch (...) {
                        class_owner_parameter_values.erase(copy);
                        (void)class_heap.release(copy);
                        throw;
                    }
                    // The copy is a new object (IEEE 1800-2023 38.36.1
                    // cbCreateObj): no constructor runs, so it is announced
                    // here.
                    if (foreign_probes && class_created_hook) {
                        class_created_hook(copy);
                    }
                    return runtime::PackedLogic4::from_aval_bval(64U, copy, 0U);
                }
                // `obj.srandom(seed)` (IEEE 1800-2017 18.13.3).
                if (hook == runtime::simir::ClassMethodHook::object_srandom) {
                    if (handle == 0U) {
                        throw std::invalid_argument {
                            "srandom of a null class handle"
                        };
                    }
                    const auto seed = actuals.empty()
                        ? std::uint64_t { }
                        : actuals.front().low_word().aval;
                    class_heap.reseed_random(handle, seed);
                    return runtime::PackedLogic4::from_aval_bval(1U, 0U, 0U);
                }
                // The object's random number generator state (IEEE
                // 1800-2017 18.13.4, 18.13.5).
                if (hook == runtime::simir::ClassMethodHook::builtin_get_randstate
                    || hook
                        == runtime::simir::ClassMethodHook::object_set_randstate) {
                    if (handle == 0U || string_actuals.empty()) {
                        throw std::invalid_argument {
                            "random state access requires an object and a "
                            "string"
                        };
                    }
                    auto& object = class_heap.object(handle);
                    if (hook
                        == runtime::simir::ClassMethodHook::builtin_get_randstate) {
                        auto state = "fsim-randstate:"
                            + std::to_string(object.random_object_seed) + ";";
                        for (const auto& [call, ordinal] :
                            object.random_call_ordinals) {
                            state += std::to_string(call.size()) + ":" + call
                                + "=" + std::to_string(ordinal) + ";";
                        }
                        string_actuals.back() = std::move(state);
                    } else {
                        restore_random_state(object, string_actuals.front());
                    }
                    return runtime::PackedLogic4(1U, runtime::Logic4::zero);
                }
                if (hook
                    == runtime::simir::ClassMethodHook::string_property_write) {
                    auto result = access_string_property(
                        class_heap.property(handle, method),
                        hook, string_actuals);
                    return result;
                }
                auto result = runtime::simir::class_container_hook(hook)
                    ? invoke_class_container(handle, method, hook, actuals)
                    : hook == runtime::simir::ClassMethodHook::checked_cast
                    ? invoke_checked_class_cast(handle, method)
                    : hook == runtime::simir::ClassMethodHook::builtin_randomize
                    ? invoke_source_randomize(handle, names,
                          inline_constraints, randomize_no_properties,
                          report_process)
                    : hook
                        == runtime::simir::ClassMethodHook::builtin_randomize_solve
                    ? invoke_source_randomize(handle, names,
                          inline_constraints, randomize_no_properties,
                          report_process, true)
                    : hook == runtime::simir::ClassMethodHook::builtin_rand_mode
                        || hook
                            == runtime::simir::ClassMethodHook::
                                builtin_constraint_mode
                    ? invoke_source_randomization_mode(handle,
                          hook
                              == runtime::simir::ClassMethodHook::
                                  builtin_rand_mode,
                          method, actuals)
                    : invoke_source_function(
                          handle, method, runtime::simir::ClassMethodHook::none,
                          actuals, string_actuals,
                          names, roles, directions, virtual_dispatch,
                          randomize_no_properties, {}, report_process);
                return result;
            });
        });
    interpreter->set_class_static_property_read_hook(
        [this](const std::string_view property) {
            const auto [owner, name] = static_property_parts(property);
            seed_uvm_coreservice(owner, name);
            return packed_property_value(
                class_static_store.property(owner, name));
        });
    interpreter->set_class_static_property_write_hook(
        [this](const std::string_view property,
            const runtime::PackedLogic4& value) {
            const auto [owner, name] = static_property_parts(property);
            // The hook names the specialization that holds the property,
            // which only the store's whole view tells.
            const auto snapshot = class_static_property_change_hook
                ? packed_static_snapshot() : StaticPackedSnapshot { };
            auto& held = class_static_store.property(owner, name);
            const auto before = observed_property_value(held);
            assign_property_value(held, property, value);
            if (before == observed_property_value(held)
                || interpreter->package_static_initialization_active()) {
                return;
            }
            if (class_static_property_change_hook) {
                notify_static_changes(snapshot);
            }
            if (class_change_watch == nullptr) {
                toggle_class_heap_change();
            }
        });
    interpreter->set_class_static_method_call_context_hook(
        [this, access_string_property, invoke_source_with_notifications](
            const runtime::simir::ProcessId report_process,
            const std::string_view method,
            const runtime::simir::ClassMethodHook hook,
            std::vector<runtime::PackedLogic4>& actuals,
            std::vector<std::string>& string_actuals,
            const std::span<const std::string> names,
            const std::span<const runtime::simir::CallActualRole> roles,
            const std::span<const std::uint8_t> directions,
            const std::string_view static_specialization) {
            if (hook == runtime::simir::ClassMethodHook::string_property_read) {
                const auto [owner, name] = static_property_parts(method);
                return access_string_property(
                    class_static_store.property(owner, name), hook,
                    string_actuals);
            }
            return invoke_source_with_notifications([&] {
                if (hook
                    == runtime::simir::ClassMethodHook::string_property_write) {
                    const auto [owner, name] = static_property_parts(method);
                    auto result = access_string_property(
                        class_static_store.property(owner, name),
                        hook, string_actuals);
                    return result;
                }
                return invoke_source_static_function(method,
                    static_specialization, actuals, string_actuals, names,
                    roles, directions, {}, report_process);
            });
        });
    interpreter->set_coverage_sample_hook(
        [this](const std::string_view identity,
            const std::span<const runtime::PackedLogic4> actuals,
            const std::span<const std::uint8_t> signed_actuals,
            const std::span<const frontend::SystemVerilogScalarKind> scalar_kinds,
            const std::span<const std::vector<std::uint64_t>> enum_values,
            const runtime::simir::CoverageSampleTrigger trigger,
            const runtime::SimulationTick time, const std::uint64_t delta) {
            auto& coverage = built.systemverilog_coverage;
            // The instance of the design's coverage state: one per
            // occurrence of a module's covergroup variable (IEEE 1800-2023
            // 19.4), which the compiled HIR lists once.
            const auto* const hir_instance = coverage_instance(identity);
            if (hir_instance == nullptr) {
                throw std::out_of_range {
                    "SystemVerilog covergroup instance '"
                    + std::string { identity } + "' is unavailable"
                };
            }
            if (stopped_covergroups.contains(std::string { identity })) {
                return;
            }
            const auto* const hir_declaration
                = hir_covergroup_declaration(
                    hir_instance->declaration_identity);
            if (hir_declaration == nullptr) {
                throw std::out_of_range {
                    "SystemVerilog covergroup declaration '"
                    + hir_instance->declaration_identity + "' is unavailable"
                };
            }
            const auto procedural = trigger
                == runtime::simir::CoverageSampleTrigger::procedural;
            if (procedural
                && (!hir_declaration->sampling
                    || hir_declaration->sampling->kind
                        != semantic::sv::CovergroupSamplingKind::
                            with_function_sample)) {
                throw std::invalid_argument {
                    "procedural covergroup sampling requires a resolved sample profile"
                };
            }
            const auto expected_actuals = procedural
                ? hir_declaration->sampling->formals.size()
                : static_cast<std::size_t>(std::ranges::count_if(
                      hir_declaration->items,
                      [](const auto& item) {
                          return item.kind
                              == semantic::sv::CoverageItemKind::coverpoint;
                      }));
            if (actuals.size() != expected_actuals
                || signed_actuals.size() != actuals.size()
                || scalar_kinds.size() != actuals.size()) {
                throw std::invalid_argument {
                    "covergroup sample actuals do not match the resolved "
                    "sample profile"
                };
            }
            std::vector<frontend::SystemVerilogCovergroupSampleInput> inputs;
            inputs.reserve(hir_declaration->items.size());
            std::size_t coverpoint_index { };
            for (const auto& item : hir_declaration->items) {
                if (item.kind
                    != semantic::sv::CoverageItemKind::coverpoint) {
                    continue;
                }
                if (procedural
                    && (item.expression_tokens.size() != 1U
                        || item.expression_tokens.front().kind
                            != static_cast<std::uint16_t>(
                                frontend::TokenKind::Identifier))) {
                    throw std::invalid_argument {
                        "executable covergroup sampling currently requires "
                        "each coverpoint to be one direct sample formal"
                    };
                }
                std::size_t actual_index { coverpoint_index++ };
                if (procedural) {
                    const auto formal = std::ranges::find(
                        hir_declaration->sampling->formals,
                        item.expression_tokens.front().text,
                        &semantic::sv::CovergroupFormal::name);
                    if (formal
                        == hir_declaration->sampling->formals.end()) {
                        throw std::invalid_argument {
                            "coverpoint expression does not resolve to a sample formal"
                        };
                    }
                    actual_index = static_cast<std::size_t>(std::distance(
                        hir_declaration->sampling->formals.begin(), formal));
                }
                // A sample formal's coverpoint has the formal's type: the
                // actual is assigned to it (19.3; xsim: an int formal given
                // a 2-bit actual has 64 automatic bins).
                const auto formal_type = procedural
                        && scalar_kinds[actual_index]
                            == frontend::SystemVerilogScalarKind::None
                    ? [&] {
                          const auto& tokens = hir_declaration->sampling
                              ->formals[actual_index].type_tokens;
                          std::vector<frontend::SystemVerilogTypeToken> words;
                          words.reserve(tokens.size());
                          for (const auto& token : tokens) {
                              words.push_back({ token.text, token.builtin });
                          }
                          return frontend::systemverilog_coverage_formal_integral_type(words);
                      }()
                    : std::nullopt;
                const auto converted = formal_type
                    ? std::optional<runtime::PackedLogic4> { coverage_formal_value(
                          actuals[actual_index], signed_actuals[actual_index] != 0U,
                          *formal_type) }
                    : std::nullopt;
                const auto& value = converted ? *converted : actuals[actual_index];
                frontend::SystemVerilogCoverageSampleValue sample;
                sample.width = static_cast<std::uint32_t>(value.width());
                sample.signed_value = formal_type
                    ? formal_type->signed_value
                    : signed_actuals[actual_index] != 0U;
                sample.scalar_kind = scalar_kinds[actual_index];
                if (!formal_type && actual_index < enum_values.size()) {
                    sample.enum_values = enum_values[actual_index];
                }
                if (sample.is_real()) {
                    if (value.is_logic9()
                        || (sample.scalar_kind
                                    == frontend::SystemVerilogScalarKind::ShortReal
                                ? value.width() != 32U
                                : value.width() != 64U)) {
                        throw std::invalid_argument {
                            "real covergroup sample actual has an invalid payload"
                        };
                    }
                    sample.scalar_bits = value.low_word().aval;
                }
                if (value.width() <= 64U && !value.is_logic9()) {
                    const auto scalar = value.low_word();
                    sample.value = static_cast<std::int64_t>(scalar.aval);
                    sample.unknown_mask = scalar.bval;
                }
                sample.value_bits.reserve(value.width());
                sample.unknown_bits.reserve(value.width());
                for (std::size_t bit = value.width(); bit > 0U; --bit) {
                    const auto state = runtime::to_logic4(
                        value.get_logic9(bit - 1U));
                    sample.value_bits.push_back(
                        state == runtime::Logic4::one
                                || state == runtime::Logic4::x
                            ? '1'
                            : '0');
                    sample.unknown_bits.push_back(
                        state == runtime::Logic4::x
                                || state == runtime::Logic4::z
                            ? '1'
                            : '0');
                }
                inputs.push_back({
                    static_cast<std::size_t>(item.declaration_index),
                    std::move(sample) });
            }
            auto* const instance = coverage_instance(identity);
            if (instance == nullptr) {
                throw std::logic_error {
                    "SystemVerilog coverage runtime adapter is inconsistent "
                    "with compiled HIR"
                };
            }
            auto instance_adapter
                = project_systemverilog_covergroup_instance(
                    *instance, built.semantics);
            if (const auto* options = coverage_options(identity)) {
                instance_adapter.options = *options;
            }
            const auto declaration_adapter
                = project_systemverilog_covergroup_declaration(
                    *hir_declaration, built.semantics);
            const auto diagnostics_before = coverage_diagnostics.size();
            const auto result
                = frontend::execute_systemverilog_covergroup_sample(
                    instance_adapter, declaration_adapter,
                    trigger == runtime::simir::CoverageSampleTrigger::procedural
                        ? frontend::SystemVerilogCoverageSampleTrigger::Procedural
                        : trigger == runtime::simir::CoverageSampleTrigger::event
                        ? frontend::SystemVerilogCoverageSampleTrigger::Event
                        : frontend::SystemVerilogCoverageSampleTrigger::Explicit,
                    coverage_execution_mode, inputs,
                    std::span<const frontend::SystemVerilogCoverageCallback> { },
                    coverage_execution_state, coverage_diagnostics);
            // A bin is covered at the instance's at_least (19.7).
            frontend::apply_systemverilog_coverage_at_least(
                instance_adapter, declaration_adapter);
            synchronize_systemverilog_covergroup_runtime_state(
                *instance, instance_adapter, built.semantics);
            coverage.callback_events.insert(
                coverage.callback_events.end(),
                result.events.begin(), result.events.end());
            auto trace_events
                = frontend::build_systemverilog_coverage_trace_events(
                    result, time, delta, coverage.aliases);
            coverage.trace_events.insert(
                coverage.trace_events.end(),
                std::make_move_iterator(trace_events.begin()),
                std::make_move_iterator(trace_events.end()));
            refresh_systemverilog_coverage_reports(
                coverage, built.systemverilog_hir, built.semantics);
            if (!result.accepted) {
                throw std::runtime_error {
                    coverage_diagnostics.empty()
                        ? "SystemVerilog covergroup sample was rejected"
                        : coverage_diagnostics.back().message
                };
            }
            // A resource limit an accepted sample reached (the coverage
            // state budget, a hit count at its maximum) stops the run: the
            // coverage it would report is incomplete. (Illegal bins report
            // through illegal_bin_reports.)
            for (auto index = diagnostics_before; index < coverage_diagnostics.size();
                 ++index) {
                const auto& diagnostic = coverage_diagnostics[index];
                if (diagnostic.code == "FSIM-SV-COV-005"
                    || diagnostic.code == "FSIM-SV-COV-002") {
                    throw std::runtime_error { diagnostic.code + ": " + diagnostic.message };
                }
            }
        });
    // A read or procedural assignment of a covergroup instance option
    // (IEEE 1800-2023 19.7), on the instance's option state, or of a type
    // option (19.7.1), on the covergroup type's. A new at_least decides
    // which bins are covered from then on.
    interpreter->set_coverage_option_hook(
        [this](const runtime::simir::CoverageOption& operation,
            runtime::PackedLogic4& value, std::string& text) {
            auto& coverage = built.systemverilog_coverage;
            const bool string
                = support::coverage_option_string(operation.option);
            const auto known_value = [&]() {
                const auto known = value.width() == 32U
                    ? value.known_unsigned_value()
                    : std::nullopt;
                if (!known) {
                    throw std::runtime_error {
                        "covergroup option '"
                        + std::string { frontend::systemverilog_coverage_option_name(
                            operation.option) }
                        + "' is assigned an unknown value"
                    };
                }
                return static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(*known));
            };
            const auto read_value = [&](const std::int64_t option_value) {
                value = runtime::PackedLogic4::from_aval_bval(32U,
                    static_cast<std::uint32_t>(option_value), 0U);
            };
            if (operation.type_scope) {
                const auto found = std::ranges::find(coverage.type_options,
                    operation.identity,
                    &runtime::SystemVerilogCovergroupTypeOptionState::
                        declaration_identity);
                if (found == coverage.type_options.end()
                    || operation.item > found->options.items.size()) {
                    throw std::runtime_error {
                        "covergroup type option references unavailable "
                        "covergroup '" + operation.identity + "'"
                    };
                }
                auto& options = found->options;
                if (!operation.write) {
                    if (string) {
                        text = frontend::systemverilog_coverage_type_option_text(
                            options, operation.item, operation.option);
                    } else {
                        read_value(frontend::systemverilog_coverage_type_option_value(
                            options, operation.item, operation.option));
                    }
                    return;
                }
                if (string) {
                    frontend::assign_systemverilog_coverage_type_option_text(
                        options, operation.item, operation.option,
                        std::move(text));
                } else if (const auto error
                    = frontend::assign_systemverilog_coverage_type_option(
                        options, operation.item, operation.option,
                        known_value())) {
                    throw std::runtime_error { *error };
                }
                refresh_systemverilog_coverage_reports(
                    coverage, built.systemverilog_hir, built.semantics);
                return;
            }
            auto* const options = coverage_options(operation.identity);
            auto* const instance = coverage_instance(operation.identity);
            const auto* const declaration = instance == nullptr
                ? nullptr
                : hir_covergroup_declaration(instance->declaration_identity);
            if (options == nullptr || declaration == nullptr
                || operation.item > options->items.size()) {
                throw std::runtime_error {
                    "covergroup option references unavailable instance '"
                    + operation.identity + "'"
                };
            }
            if (!operation.write) {
                if (string) {
                    text = frontend::systemverilog_coverage_option_text(
                        *options, operation.item, operation.option);
                } else {
                    read_value(frontend::systemverilog_coverage_option_value(
                        *options, operation.item, operation.option));
                }
                return;
            }
            if (string) {
                frontend::assign_systemverilog_coverage_option_text(
                    *options, operation.item, operation.option, std::move(text));
            } else if (const auto error
                = frontend::assign_systemverilog_coverage_option(*options,
                    operation.item, operation.option, known_value())) {
                throw std::runtime_error { *error };
            }
            if (operation.option == support::CoverageOption::at_least) {
                auto adapter = project_systemverilog_covergroup_instance(
                    *instance, built.semantics);
                adapter.options = *options;
                frontend::apply_systemverilog_coverage_at_least(adapter,
                    project_systemverilog_covergroup_declaration(
                        *declaration, built.semantics));
                synchronize_systemverilog_covergroup_runtime_state(
                    *instance, adapter, built.semantics);
            }
            refresh_systemverilog_coverage_reports(
                coverage, built.systemverilog_hir, built.semantics);
        });
    interpreter->set_coverage_query_hook(
        [this](const runtime::simir::CoverageQuery& query) {
        using runtime::simir::CoverageQueryKind;
        const auto& coverage = built.systemverilog_coverage;
        const auto adapter = project_systemverilog_coverage_state(
            coverage, built.systemverilog_hir, built.semantics);
        const auto declaration_index = [&](const std::string& name) {
            const auto found = std::ranges::find(
                adapter.declarations, name,
                &frontend::SystemVerilogCovergroupDeclaration::
                    canonical_identity);
            if (found == adapter.declarations.end()) {
                throw std::runtime_error {
                    "SystemVerilog coverage query names no covergroup '"
                    + name + "'"
                };
            }
            const auto index = static_cast<std::size_t>(
                std::distance(adapter.declarations.begin(), found));
            if (query.item > found->coverage_declarations.size()) {
                throw std::runtime_error {
                    "SystemVerilog coverage query names no coverage item "
                    + std::to_string(query.item) + " of covergroup '" + name
                    + "'"
                };
            }
            return index;
        };
        // IEEE 1800-2023 19.8, 19.9: get_inst_coverage() is the coverage of
        // one instance, or of one of its coverpoints or crosses, and
        // get_coverage() that of the covergroup type or of the type's
        // coverpoint or cross; both, like the overall queries, are
        // unrounded reals (19.11).
        frontend::SystemVerilogCoveragePercentage percentage;
        if (query.kind == CoverageQueryKind::covergroup_instance) {
            const auto instance = std::ranges::find(
                adapter.instances, query.identity,
                &frontend::SystemVerilogCovergroupInstance::runtime_identity);
            if (instance == adapter.instances.end()) {
                throw std::runtime_error {
                    "SystemVerilog coverage query names no covergroup "
                    "instance '" + query.identity + "'"
                };
            }
            const auto result = frontend::
                calculate_systemverilog_covergroup_instance_percentage(
                    adapter.declarations[declaration_index(
                        instance->declaration_identity)],
                    *instance);
            percentage = query.item == 0U
                ? result.coverage
                : result.declarations.at(query.item - 1U).coverage;
        } else if (query.kind == CoverageQueryKind::covergroup_type) {
            const auto index = declaration_index(query.identity);
            const auto& declaration = adapter.declarations[index];
            const auto* const type_options = &adapter.type_options.at(index);
            percentage = query.item == 0U
                ? frontend::calculate_systemverilog_covergroup_type_percentage(
                      declaration, adapter.instances, type_options)
                      .coverage
                : frontend::calculate_systemverilog_coverage_item_type_percentage(
                      declaration, adapter.instances, query.item - 1U,
                      type_options);
        } else {
            percentage = frontend::
                calculate_systemverilog_overall_coverage_percentage(
                    adapter.declarations, adapter.instances,
                    adapter.type_options);
        }
        const auto encoded = runtime::encode_systemverilog_scalar_payload(
            runtime::SystemVerilogScalarValue::real(percentage.percent()));
        if (!encoded) {
            throw std::logic_error {
                "SystemVerilog overall coverage cannot be encoded as real"
            };
        }
        return encoded.value;
    });
    interpreter->set_coverage_database_control_hook(
        [this](const auto& event) {
            control_coverage_database(event);
        });
    interpreter->set_coverage_access_hook(
        [this](const auto& event) {
            return access_standard_coverage(event);
        });
    interpreter->set_coverage_control_hook(
        [this](const auto& event) {
            return control_standard_coverage(event);
        });
    std::map<std::string, std::size_t> declaration_counts;
    for (const auto& specialization :
        built.compiled_systemverilog_class_specializations) {
        ++declaration_counts[specialization.declaration_identity];
    }
    for (const auto& declared : built.systemverilog_hir.classes()) {
        note_static_property_names(declared.properties);
    }
    // The storage identities the kernel names, with the parts the
    // elaborated design printed them from.
    for (const auto& storage : built.design.class_static_storage_names()) {
        static_property_names.try_emplace(
            storage.identity, storage.specialization, storage.name);
    }
    const auto static_descriptor
        = [this](const semantic::sv::ClassSpecialization& specialization) {
              note_static_property_names(specialization.properties,
                  specialization.specialization_identity);
              runtime::SystemVerilogClassStaticDescriptor descriptor;
              descriptor.specialization_identity
                  = specialization.specialization_identity;
              descriptor.base_specialization_identity = specialization.base
                  ? specialization.base->specialization_identity
                  : std::string { };
              for (const auto& property : specialization.properties) {
                  if (property.static_storage) {
                      descriptor.properties.push_back(
                          class_property_descriptor(
                              property, built.systemverilog_hir));
                  }
              }
              return descriptor;
          };
    for (const auto& specialization :
        built.compiled_systemverilog_class_specializations) {
        auto descriptor = static_descriptor(specialization);
        if (declaration_counts[specialization.declaration_identity] == 1
            && specialization.declaration_identity
                != specialization.specialization_identity) {
            descriptor.aliases.push_back(specialization.declaration_identity);
        }
        class_static_store.register_specialization(std::move(descriptor));
    }
    // The class of a generated scope or design element instance has static
    // properties of its own (IEEE 1800-2023 6.22, 27.4), stored once the
    // design first names it.
    class_static_store.set_missing_specialization_resolver(
        [this, static_descriptor](const std::string_view identity)
            -> std::optional<runtime::SystemVerilogClassStaticDescriptor> {
            const auto* specialization
                = generated_class_specialization(identity);
            if (specialization == nullptr) {
                return std::nullopt;
            }
            return static_descriptor(*specialization);
        });
    class_static_store.initialize_all();
    // Static class property initializers other than literals run as
    // class_static_initializer processes in the startup order.
    interpreter->set_file_root(built.file_root);
    if (vpi_runtime_updates
        == SystemVerilogVpiRuntimeUpdates::omitted) {
        vpi_registry = make_empty_systemverilog_vpi_registry();
    } else {
        auto published_vpi
            = make_systemverilog_vpi_design(built, *interpreter);
        vpi_registry = std::move(published_vpi.registry);
        vpi_signal_handles = std::move(published_vpi.signals);
        vpi_ports = std::move(published_vpi.ports);
        vpi_handle_signals = std::move(published_vpi.handles);
        vpi_driver_bindings = std::move(published_vpi.drivers);
        vpi_event_handles = std::move(published_vpi.events);
        for (const auto& [signal, handles] : vpi_event_handles) {
            for (const auto handle : handles) {
                vpi_event_signals.emplace(handle, signal);
            }
        }
        vpi_assertion_occurrences
            = std::move(published_vpi.assertion_occurrences);
        vpi_scalar_kinds = std::move(published_vpi.scalar_kinds);
        vpi_categories = std::move(published_vpi.categories);
        vpi_container_words = std::move(published_vpi.container_words);
        vpi_read_only_container_words
            = std::move(published_vpi.read_only_container_words);
        vpi_word_handles = std::move(published_vpi.word_handles);
        vpi_string_handles = std::move(published_vpi.string_handles);
        vpi_declaration_objects
            = std::move(published_vpi.declaration_objects);
        vpi_live_memories = std::move(published_vpi.live_memories);
        vpi_container_scalar_kinds
            = std::move(published_vpi.container_scalar_kinds);
        vpi_container_categories
            = std::move(published_vpi.container_categories);
        vpi_deferred_children = std::move(published_vpi.deferred);
        for (const auto& [parent, children] : vpi_deferred_children) {
            if (children.memory) {
                vpi_fixed_word_counts.emplace(
                    children.memory->container, children.memory->word_count);
                vpi_on_demand_memories.emplace(parent,
                    VpiOnDemandMemory { children.memory->container,
                        children.memory->type, children.memory->word_count });
            }
        }
        for (const auto& [signal, drivers] : vpi_driver_bindings) {
            for (const auto& driver : drivers) {
                vpi_driver_handles.emplace(
                    driver.handle, std::pair { driver.process, signal });
            }
        }
        vpi_registry->set_child_materializer(
            [this](const fsim_vpi_handle_v1 parent) {
                materialize_vpi_children(parent);
            });
        vpi_registry->set_named_child_materializer(
            [this](const fsim_vpi_handle_v1 parent,
                const std::string_view name) {
                return materialize_vpi_word(parent, name);
            });
        if (vpi_runtime_updates_enabled) {
            vpi_registry->set_live_value_source(
                [this](const fsim_vpi_handle_v1 handle, const bool stored) {
                    return vpi_live_value(handle, stored);
                });
        } else {
            // A dormant registry keeps showing the time-zero values.
            std::map<std::pair<fsim_vpi_handle_v1, bool>,
                std::optional<runtime::SystemVerilogVpiStoredValue>>
                dormant;
            const auto capture = [&](const fsim_vpi_handle_v1 handle) {
                for (const bool stored : { false, true }) {
                    dormant.emplace(std::pair { handle, stored },
                        vpi_live_value(handle, stored));
                }
            };
            for (const auto& entry : vpi_handle_signals) {
                capture(entry.first);
            }
            for (const auto& entry : vpi_word_handles) {
                capture(entry.first);
            }
            for (const auto& entry : vpi_string_handles) {
                capture(entry.first);
            }
            for (const auto& entry : vpi_driver_handles) {
                capture(entry.first);
            }
            vpi_registry->set_live_value_source(
                [values = std::move(dormant)](
                    const fsim_vpi_handle_v1 handle, const bool stored)
                    -> std::optional<runtime::SystemVerilogVpiStoredValue> {
                    const auto found = values.find(std::pair { handle, stored });
                    return found != values.end() ? found->second : std::nullopt;
                });
        }
        vpi_registry->set_value_watch_hook(
            [this](const fsim_vpi_handle_v1 handle) {
                watch_vpi_object(handle == 0U
                    ? std::nullopt
                    : std::optional<fsim_vpi_handle_v1> { handle });
            });
    }
    // Each assertion object owns the processes of its specialization that
    // were built from its concurrent assertion statement (37.49).
    {
        const auto& occurrences = built.design_ir.processes();
        std::map<std::pair<std::uint32_t, std::uint32_t>,
            std::vector<std::uint32_t>>
            built_from;
        for (const auto& process : occurrences) {
            if (process.assertion) {
                built_from[{ process.specialization.value(),
                               process.assertion->value() }]
                    .push_back(process.runtime_index);
            }
        }
        for (const auto& [assertion, index] : vpi_assertion_occurrences) {
            const auto& published = occurrences.at(index);
            std::vector<std::uint32_t> own { published.runtime_index };
            const auto& processes = published.assertion
                ? built_from.at({ published.specialization.value(),
                      published.assertion->value() })
                : own;
            for (const auto process : processes) {
                vpi_assertion_processes[assertion].insert(
                    static_cast<runtime::simir::ProcessId>(process));
                vpi_process_assertions[static_cast<runtime::simir::ProcessId>(
                    process)]
                    = assertion;
            }
        }
    }
    vpi_time = std::make_unique<runtime::SystemVerilogVpiTimeService>(
        interpreter->scheduler(),
        systemverilog_vpi_time_profile(built.time_resolution));
    vpi_data_read
        = std::make_unique<runtime::SystemVerilogVpiDataReadService>(
            *vpi_registry,
            runtime::SystemVerilogVpiDataReadAccess::LimitedInteractive,
            std::string { },
            [this] {
                return runtime::SystemVerilogVpiDataReadPosition {
                    interpreter->scheduler().now(),
                    interpreter->scheduler().delta()
                };
            });
    constexpr runtime::StableOrder vpi_callback_order
        = runtime::StableOrder { 1 } << 60U;
    constexpr runtime::StableOrder vpi_value_order
        = runtime::StableOrder { 2 } << 60U;
    constexpr runtime::StableOrder vpi_control_order
        = runtime::StableOrder { 3 } << 60U;
    vpi_callbacks
        = std::make_unique<runtime::SystemVerilogVpiCallbackManager>(
            *vpi_registry,
            interpreter->scheduler(),
            *vpi_time,
            vpi_callback_order,
            [this](const runtime::SystemVerilogVpiCallbackKind kind,
                std::optional<fsim_vpi_handle_v1> object) {
                using Kind = runtime::SystemVerilogVpiCallbackKind;
                const bool value_change = kind == Kind::ValueChange;
                // A callback at a region or time step sees every kernel
                // round as a scheduler delta; a value change callback hears
                // every change of its signal.
                if (kind != Kind::StartOfSimulation && kind != Kind::EndOfSimulation) {
                    interpreter->open_external_observation();
                }
                if (value_change) {
                    // What the running activation wrote before the
                    // registration reaches the host first, so the callback
                    // does not take it for a later change.
                    interpreter->publish_static_kernel_outputs();
                    watch_vpi_object(object);
                }
                if (object) {
                    auto signal = vpi_handle_signals.find(*object);
                    const auto driver = vpi_driver_handles.find(*object);
                    if (signal != vpi_handle_signals.end()
                        || driver != vpi_driver_handles.end()) {
                        const auto bound = signal != vpi_handle_signals.end()
                            ? signal->second
                            : driver->second.second;
                        interpreter->prepare_signal_observation(bound);
                        if (value_change) {
                            interpreter->watch_signal_changes(
                                std::span { &bound, 1U });
                        }
                        return;
                    }
                }
                if (!object) {
                    // A time or region callback observes no object: its
                    // routine reads values through live-bound handles.
                    return;
                }
                // An object without an exact signal binding may cover a scope
                // or aggregate. Retain a conservative barrier for all exposed
                // signal, original-driver, and named-event state.
                std::vector<SignalId> exposed;
                for (const auto& [signal, handles] : vpi_signal_handles) {
                    (void)handles;
                    interpreter->prepare_signal_observation(signal);
                    exposed.push_back(signal);
                }
                if (value_change) {
                    interpreter->watch_signal_changes(exposed);
                }
                for (const auto& [signal, drivers] : vpi_driver_bindings) {
                    (void)drivers;
                    interpreter->prepare_signal_observation(signal);
                }
                for (const auto& [signal, handles] : vpi_event_handles) {
                    (void)handles;
                    interpreter->prepare_signal_observation(signal);
                }
            });
    vpi_values = std::make_unique<runtime::SystemVerilogVpiValueControl>(
        *vpi_registry, interpreter->scheduler(), vpi_value_order);
    vpi_control
        = std::make_unique<runtime::SystemVerilogVpiControlService>(
            *vpi_registry,
            interpreter->scheduler(),
            *vpi_callbacks,
            vpi_control_order,
            false,
            false);
    vpi_assertions
        = std::make_unique<runtime::SystemVerilogVpiAssertionApi>(
            *vpi_registry,
            *vpi_callbacks,
            [this](
                const runtime::SystemVerilogVpiAssertionControlOperation operation,
                const std::optional<fsim_vpi_handle_v1> object) {
                // One assertion's controls, or the assertion system's: every
                // assertion, and for the action controls every expect
                // statement too (IEEE 1800-2023 39.5.2, 20.11), not the
                // violation reports. A lock set by $assertcontrol does not
                // apply to vpi_control.
                std::vector<std::size_t> selected;
                if (object) {
                    const auto processes = vpi_assertion_processes.find(*object);
                    if (processes == vpi_assertion_processes.end()) {
                        return false;
                    }
                    for (const auto process : processes->second) {
                        if (const auto found
                            = concurrent_assertion_controls.find(process);
                            found != concurrent_assertion_controls.end()) {
                            selected.push_back(found->second);
                        }
                    }
                } else {
                    for (std::size_t index = 0U;
                         index < assertion_controls.size(); ++index) {
                        if (assertion_controls[index].type
                            <= semantic::sva::control_expect) {
                            selected.push_back(index);
                        }
                    }
                }
                using Operation
                    = runtime::SystemVerilogVpiAssertionControlOperation;
                const auto checking = [&](const int control) {
                    for (const auto index : selected) {
                        if (assertion_controls[index].type
                            != semantic::sva::control_expect) {
                            set_assertion_checking(index, control);
                        }
                    }
                    interpreter->refresh_sva_actions();
                    return true;
                };
                switch (operation) {
                case Operation::Reset:
                    return true;
                case Operation::Enable:
                    return checking(3);
                case Operation::Disable:
                    return checking(4);
                // Killing one assertion's attempts leaves it enabled; the
                // system kill also stops new attempts (IEEE 1800-2023
                // 39.5).
                case Operation::Kill:
                    if (!object) {
                        return checking(5);
                    }
                    for (const auto index : selected) {
                        const auto on = assertion_controls[index].on;
                        set_assertion_checking(index, 5);
                        if (on) {
                            set_assertion_checking(index, 3);
                        }
                    }
                    return true;
                default:
                    break;
                }
                // The action controls: a pass action covers vacuous and
                // nonvacuous successes (IEEE 1800-2023 39.5).
                std::optional<bool> pass;
                std::optional<bool> vacuous;
                std::optional<bool> failure;
                switch (operation) {
                case Operation::EnablePassAction:
                    pass = vacuous = true;
                    break;
                case Operation::DisablePassAction:
                    pass = vacuous = false;
                    break;
                case Operation::EnableFailAction:
                    failure = true;
                    break;
                case Operation::DisableFailAction:
                    failure = false;
                    break;
                case Operation::EnableNonvacuousAction:
                    pass = true;
                    break;
                case Operation::DisableVacuousAction:
                    vacuous = false;
                    break;
                default:
                    return false;
                }
                for (const auto index : selected) {
                    auto& control = assertion_controls[index];
                    control.pass = pass.value_or(control.pass);
                    control.vacuous = vacuous.value_or(control.vacuous);
                    control.fail = failure.value_or(control.fail);
                    publish_assertion_control(index);
                }
                interpreter->refresh_sva_actions();
                return true;
            });
    configure_standard_vpi_coverage();
    vpi_systems
        = std::make_unique<runtime::SystemVerilogVpiSystemRegistry>(
            *vpi_registry);
    if (vpi_runtime_updates
        != SystemVerilogVpiRuntimeUpdates::omitted) {
        vpi_value_state_observer = vpi_registry->add_value_state_observer(
            [this](const runtime::SystemVerilogVpiValueStateUpdate& update) {
                return apply_vpi_value_state(update);
            });
        if (!vpi_value_state_observer) {
            throw std::logic_error {
                "failed to connect the live VPI value bridge"
            };
        }
    }
    // A design whose DesignIR records no PSL sampling process has nothing
    // for VhdlPslExecution to find in its HIR, which then stays undecoded
    // (REPLAN C2: VhdlRunFacts).
    static const semantic::vhdl::Hir no_psl_hir;
    const auto& facts = built.design_ir.vhdl_run_facts();
    vhdl_psl = std::make_unique<VhdlPslExecution>(
        facts.recorded != 0U && facts.psl_sampling == 0U
            ? no_psl_hir : built.vhdl_hir.get(),
        built.semantics, built.design_ir);
    vhdl_psl->set_completion_hook(
        [this](const runtime::VhdlPslAttemptSnapshot& attempt) {
            if (vhdl_psl_attempt_hook) {
                try {
                    vhdl_psl_attempt_hook(attempt);
                } catch (...) {
                }
            }
            ConcurrentAssertionEvent event;
            event.name = attempt.monitor;
            event.process = attempt.instance_identity;
            event.instance_identity = attempt.instance_identity;
            event.source_span = attempt.source_span;
            event.slot = attempt.slot;
            event.time = attempt.end_time;
            event.delta = attempt.end_delta;
            switch (attempt.directive_kind) {
            case runtime::VhdlPslDirectiveKind::assumption:
                event.kind = ConcurrentAssertionCoverageKind::assumption;
                break;
            case runtime::VhdlPslDirectiveKind::restriction:
                event.kind = ConcurrentAssertionCoverageKind::restriction;
                break;
            case runtime::VhdlPslDirectiveKind::cover:
                event.kind = ConcurrentAssertionCoverageKind::cover;
                break;
            case runtime::VhdlPslDirectiveKind::assertion:
                event.kind = ConcurrentAssertionCoverageKind::assertion;
                break;
            }
            switch (attempt.outcome) {
            case runtime::VhdlPslAttemptOutcome::pass:
                event.outcome = ConcurrentAssertionOutcome::pass;
                break;
            case runtime::VhdlPslAttemptOutcome::failure:
                event.outcome = ConcurrentAssertionOutcome::failure;
                break;
            case runtime::VhdlPslAttemptOutcome::vacuous:
                event.outcome = ConcurrentAssertionOutcome::vacuous;
                break;
            case runtime::VhdlPslAttemptOutcome::aborted:
                event.outcome = ConcurrentAssertionOutcome::aborted;
                break;
            case runtime::VhdlPslAttemptOutcome::pending:
                return;
            }
            publish_vpi_assertion(event);
            if (concurrent_assertion_hook) {
                try {
                    concurrent_assertion_hook(event);
                } catch (...) {
                }
            }
            if (attempt.outcome != runtime::VhdlPslAttemptOutcome::failure
                || attempt.directive_kind
                    == runtime::VhdlPslDirectiveKind::cover
                || !report_hook) {
                return;
            }
            auto kind = std::string_view { "assert" };
            auto severity = runtime::simir::AssertionSeverity::error;
            if (attempt.directive_kind
                == runtime::VhdlPslDirectiveKind::assumption) {
                kind = "assume";
            } else if (attempt.directive_kind
                == runtime::VhdlPslDirectiveKind::restriction) {
                kind = "restrict";
                severity = runtime::simir::AssertionSeverity::warning;
            }
            // The report String of the directive's report clause is the
            // whole message, at severity error (IEEE 1850-2010 7.1.1; owner
            // V124).
            if (attempt.report) {
                severity = runtime::simir::AssertionSeverity::error;
            }
            // Reported at the directive (IEEE 1850-2010 7.1.1).
            runtime::simir::SourceLocation location;
            const auto& spans = built.semantics.source_spans();
            if (const auto source = vhdl_psl->directive_source(attempt.source_span);
                source && source->value() < spans.size()) {
                const auto& span = spans[source->value()];
                std::string path = span.logical_name.str();
                const auto& files = built.semantics.source_files();
                if (path.empty() && span.file.value() < files.size()) {
                    path = files[span.file.value()].physical_name;
                }
                location = runtime::simir::SourceLocation {
                    std::move(path), span.begin.line, span.begin.column };
            }
            try {
                report_hook(std::numeric_limits<runtime::simir::ProcessId>::max(),
                    attempt.report ? *attempt.report
                                   : "VHDL PSL " + std::string { kind } + " '"
                            + attempt.monitor + "' failed",
                    severity, location,
                    attempt.end_time, attempt.end_delta);
            } catch (...) {
            }
        });
    interpreter->set_vhdl_psl_api_hook(
        [this](const runtime::simir::VhdlPslApiKind kind,
            const std::optional<bool> enable) {
            return vhdl_psl->apply_api(kind, enable);
        });
    interpreter->set_vhdl_psl_sample_hook(
        [this](const runtime::simir::ProcessId process,
            const runtime::simir::VhdlPslSample& operation,
            const std::span<const bool> leaves,
            const std::span<const std::string> reports) {
            vhdl_psl->sample(process, operation, leaves, reports,
                interpreter->current_time(), interpreter->current_delta());
        });
    setup_execution(engine);
    refresh_observation_hooks();
    build_assertion_controls();
    // The filter reads only the assertion control state, no signal: an
    // assertion that is off starts no new attempts (20.11).
    interpreter->set_fork_spawn_filter(
        [this](const runtime::simir::ProcessId process) {
            const auto* const control = concurrent_assertion_control(process);
            return control == nullptr || control->on;
        },
        false);
    register_concurrent_assertions();
    interpreter->set_sva_attempt_hook(
        [this](const runtime::simir::ProcessId process,
            const std::int64_t start) {
            publish_assertion_attempt_start(process, start);
        });
    // An attempt the disable condition ends between the clock ticks reaches
    // the disabled state at once (IEEE 1800-2023 16.12, 39.4.2).
    interpreter->set_sva_disabled_hook(
        [this](const runtime::simir::ProcessId process,
            const std::int64_t start) {
            const auto identity
                = concurrent_assertion_design_processes.find(process);
            if (identity == concurrent_assertion_design_processes.end()) {
                return;
            }
            publish_assertion_disabled(process, identity->second.first,
                identity->second.second, start,
                interpreter->scheduler().now(),
                interpreter->scheduler().delta());
        });
    interpreter->set_sva_step_hook(
        [this](const runtime::simir::ProcessId process,
            const runtime::sva::StepRecord& step) {
            publish_assertion_step(process, step);
        });
    interpreter->set_sva_instance_hook(
        [this](const runtime::simir::ProcessId process,
            const runtime::sva::InstanceReport& report) {
            publish_assertion_instance(process, report);
        });
    // The action controls reach each monitor's block: the outcome pop, in
    // generated code too, then skips the pass or fail statement itself, not
    // only its output (IEEE 1800-2023 20.11, 39.5.2).
    interpreter->set_sva_action_filter(
        [this](const runtime::simir::ProcessId process) {
            std::uint32_t off { };
            if (!concurrent_assertion_action_enabled(process, support::SvaOutcome::pass)) {
                off |= 1U << 1U;
            }
            if (!concurrent_assertion_action_enabled(process, support::SvaOutcome::failure)) {
                off |= 1U << 2U;
            }
            if (!concurrent_assertion_action_enabled(process, support::SvaOutcome::vacuous)) {
                off |= 1U << 3U;
            }
            return off;
        });
    interpreter->set_host_request_hook(
        [this](const runtime::simir::HostRequestEvent& event) {
            run_host_request(event);
        });
    interpreter_output_hook =
        [this](
            const runtime::simir::ProcessId process,
            const std::string_view text,
            const bool newline,
            const SimulationTick time,
            const std::uint64_t delta) {
            // The action statements of an outcome the assertion controls
            // turned off (IEEE 1800-2023 20.11) print nothing.
            if (const auto suppressed
                = concurrent_assertion_actions_suppressed.find(process);
                suppressed != concurrent_assertion_actions_suppressed.end()
                && suppressed->second) {
                return;
            }
            if (output_hook) {
                output_hook(process, text, newline, time, delta);
            }
        };
    interpreter->set_output_hook(interpreter_output_hook);
    // The interpreter-level hook filters on app-owned state only, so it is a
    // trusted text sink; it prepares observation itself before any user hook
    // that may inspect simulation state.
    const auto dispatch_report = [this](
        const std::optional<runtime::simir::ProcessId> invoking_process,
        const std::string_view message,
        const runtime::simir::AssertionSeverity severity,
        const runtime::simir::SourceLocation& source,
        const SimulationTick time,
        const std::uint64_t delta) {
        const auto process = invoking_process.value_or(
            std::numeric_limits<runtime::simir::ProcessId>::max());
        if (invoking_process) {
            const auto suppressed
                = concurrent_assertion_actions_suppressed.find(process);
            if (suppressed != concurrent_assertion_actions_suppressed.end()
                && suppressed->second) {
                return;
            }
        }
        if (report_hook) {
            if (!trusted_text_report_hook) {
                interpreter->prepare_output_callback_observation();
            }
            report_hook(
                process, message, severity, source, time, delta);
        }
    };
    runtime::simir::InterpreterProgramAccess::set_trusted_text_report_hook(
        *interpreter,
        [dispatch_report](
            const runtime::simir::ProcessId process,
            const std::string_view message,
            const runtime::simir::AssertionSeverity severity,
            const runtime::simir::SourceLocation& source,
            const SimulationTick time,
            const std::uint64_t delta) {
            dispatch_report(process, message, severity, source, time, delta);
        });
    class_hir_execution.set_report_service(
        [this, dispatch_report](
            const std::optional<runtime::simir::ProcessId> process,
            const std::string_view message,
            const runtime::simir::AssertionSeverity severity,
            const semantic::SourceSpanId source_span) {
            runtime::simir::SourceLocation source;
            const auto& spans = built.semantics.source_spans();
            if (source_span.value() < spans.size()) {
                const auto& span = spans[source_span.value()];
                std::string path = span.logical_name.str();
                const auto& files = built.semantics.source_files();
                if (path.empty() && span.file.value() < files.size()) {
                    path = files[span.file.value()].physical_name;
                }
                source = runtime::simir::SourceLocation {
                    std::move(path), span.begin.line, span.begin.column
                };
            }
            dispatch_report(
                process,
                message,
                severity,
                source,
                interpreter->scheduler().now(),
                interpreter->scheduler().delta());
        });
    class_hir_execution.set_assertion_services(
        [this](const semantic::StatementId statement) {
            const auto found
                = executor_assertion_controls.find(statement.value());
            return found == executor_assertion_controls.end()
                ? semantic::sva::control_default
                : assertion_word(assertion_controls[found->second]);
        },
        [this](const std::optional<runtime::simir::ProcessId> process,
            const runtime::simir::ExecutionPointKind kind,
            const semantic::SourceSpanId source_span) {
            // The execution probes reach the foreign interfaces only
            // (simulate --foreign-probes), as generated code's do.
            if (!foreign_probes || execution_point_observers.empty()) {
                return;
            }
            runtime::simir::SourceLocation source;
            const auto& spans = built.semantics.source_spans();
            if (source_span.value() < spans.size()) {
                const auto& span = spans[source_span.value()];
                std::string path = span.logical_name.str();
                const auto& files = built.semantics.source_files();
                if (path.empty() && span.file.value() < files.size()) {
                    path = files[span.file.value()].physical_name;
                }
                source = runtime::simir::SourceLocation {
                    std::move(path), span.begin.line, span.begin.column
                };
            }
            const auto id = process.value_or(runtime::simir::ProcessId { });
            const runtime::simir::ExecutionPoint point {
                id, id, 0U, kind, std::move(source)
            };
            auto observers = execution_point_observers;
            for (const auto& [_, observer] : observers) {
                observer(interpreter->scheduler(), point);
            }
        });
    // The frames of the methods the host class executor runs, carrying the
    // executor's frame serial the VPI reads their automatic variables by
    // (IEEE 1800-2023 37.43).
    class_hir_execution.set_frame_probe(
        [this](const std::optional<runtime::simir::ProcessId> process,
            const runtime::simir::ExecutionPointKind kind,
            const semantic::SourceSpanId source_span,
            const std::uint64_t frame, const std::string_view callee,
            const semantic::DeclarationId declaration) {
            if (!foreign_probes || execution_point_observers.empty()) {
                return false;
            }
            runtime::simir::SourceLocation source;
            const auto& spans = built.semantics.source_spans();
            if (source_span.value() < spans.size()) {
                const auto& span = spans[source_span.value()];
                std::string path = span.logical_name.str();
                const auto& files = built.semantics.source_files();
                if (path.empty() && span.file.value() < files.size()) {
                    path = files[span.file.value()].physical_name;
                }
                source = runtime::simir::SourceLocation {
                    std::move(path), span.begin.line, span.begin.column
                };
            }
            const auto id = process.value_or(runtime::simir::ProcessId { });
            runtime::simir::ExecutionPoint point {
                id, id, 0U, kind, std::move(source)
            };
            point.callee = std::string { callee };
            point.host_frame_serial = frame;
            point.callee_declaration = declaration.value() + 1U;
            auto observers = execution_point_observers;
            for (const auto& [_, observer] : observers) {
                observer(interpreter->scheduler(), point);
            }
            return true;
        });
    interpreter->scheduler().set_safe_point_hook(
        [this](
            runtime::Scheduler& scheduler,
            const runtime::SchedulerPhase phase) {
            if (observation_hooks_refresh_pending
                && signal_observer_hook_depth == 0U
                && scalar_signal_observer_hook_depth == 0U) {
                refresh_observation_hooks();
            }
            if (safe_point_hook) {
                safe_point_hook(scheduler, phase);
            }
            if (safe_point_observers.empty()) {
                return;
            }
            // Observers may synchronously remove themselves.
            std::vector<SafePointHook> callbacks;
            callbacks.reserve(safe_point_observers.size());
            for (const auto& [token, callback] : safe_point_observers) {
                (void)token;
                callbacks.push_back(callback);
            }
            for (const auto& callback : callbacks) {
                callback(scheduler, phase);
            }
        });
}

void Simulation::Impl::refresh_observation_hooks()
{
    if (signal_observer_hook_depth != 0U
        || scalar_signal_observer_hook_depth != 0U) {
        observation_hooks_refresh_pending = true;
        return;
    }
    observation_hooks_refresh_pending = false;

    const bool has_public_signal_observer
        = static_cast<bool>(signal_change_hook)
        || !signal_observers.empty();
    const bool needs_signal_bridge = has_public_signal_observer
        || (vpi_runtime_updates_enabled && vpi_any_signal_watched());

    if (signal_observation_bridge_installed != needs_signal_bridge) {
        if (needs_signal_bridge) {
            interpreter->set_signal_change_hook(
                [this](const SignalId signal,
                    const PackedLogic4& value,
                    const SimulationTick time) {
                    ++signal_observer_hook_depth;
                    try {
                        publish_vpi_signal(signal, value);
                        if (signal_change_hook) {
                            signal_change_hook(
                                signal, value, time,
                                interpreter->scheduler().delta());
                        }
                        {
                            const auto callbacks = signal_observer_snapshot;
                            const auto generation
                                = signal_observer_generation.next();
                            signal_observer_generation = generation;
                            for (const auto& observer : *callbacks) {
                                if (observer->visible_at(generation)) {
                                    observer->callback(signal, value, time,
                                        interpreter->scheduler().delta());
                                }
                            }
                        }
                    } catch (...) {
                        --signal_observer_hook_depth;
                        compact_signal_observer_snapshot();
                        throw;
                    }
                    --signal_observer_hook_depth;
                    compact_signal_observer_snapshot();
                });
        } else {
            interpreter->set_signal_change_hook({});
        }
        signal_observation_bridge_installed = needs_signal_bridge;
    }

    const bool has_public_scalar_observer
        = static_cast<bool>(scalar_signal_change_hook)
        || !scalar_signal_observers.empty();
    if (scalar_signal_observation_bridge_installed
        != has_public_scalar_observer) {
        if (has_public_scalar_observer) {
            interpreter->set_scalar_signal_change_hook(
                [this](const SignalId signal,
                    const runtime::SystemVerilogScalarValue& value,
                    const SimulationTick time) {
                    ++scalar_signal_observer_hook_depth;
                    try {
                        if (scalar_signal_change_hook) {
                            scalar_signal_change_hook(
                                signal, value, time,
                                interpreter->scheduler().delta());
                        }
                        {
                            const auto callbacks
                                = scalar_signal_observer_snapshot;
                            const auto generation
                                = scalar_signal_observer_generation.next();
                            scalar_signal_observer_generation = generation;
                            for (const auto& observer : *callbacks) {
                                if (observer->visible_at(generation)) {
                                    observer->callback(
                                        signal, value, time,
                                        interpreter->scheduler().delta());
                                }
                            }
                        }
                    } catch (...) {
                        --scalar_signal_observer_hook_depth;
                        compact_scalar_signal_observer_snapshot();
                        throw;
                    }
                    --scalar_signal_observer_hook_depth;
                    compact_scalar_signal_observer_snapshot();
                });
        } else {
            interpreter->set_scalar_signal_change_hook({});
        }
        scalar_signal_observation_bridge_installed
            = has_public_scalar_observer;
    }

    const bool has_vpi_observation = vpi_runtime_updates_enabled
        && vpi_callbacks->has_registrations()
        && (vpi_any_signal_watched() || !vpi_event_handles.empty());
    const bool needs_native_observation_hooks
        = needs_signal_bridge || has_vpi_observation;
    if (native_signal_observation_hooks_installed
        != needs_native_observation_hooks) {
        if (needs_native_observation_hooks) {
            interpreter->set_native_signal_observation_required_hook(
                [this](const SignalId signal) {
                    return signal_change_hook || !signal_observers.empty()
                        || (vpi_runtime_updates_enabled
                            && vpi_callbacks->has_registrations()
                            && (vpi_signal_watched(signal)
                                || vpi_event_handles.contains(signal)));
                });
            interpreter->set_native_signal_observation_any_hook(
                [this] {
                    return signal_change_hook || !signal_observers.empty()
                        || (vpi_runtime_updates_enabled
                            && vpi_callbacks->has_registrations()
                            && (vpi_any_signal_watched()
                                || !vpi_event_handles.empty()));
                });
        } else {
            interpreter->set_native_signal_observation_required_hook({});
            interpreter->set_native_signal_observation_any_hook({});
        }
        native_signal_observation_hooks_installed
            = needs_native_observation_hooks;
    }

    // A loaded library hears only of the objects it watches; with nothing
    // watched the kernel runs unobserved.
    const bool needs_vpi_value_hooks
        = vpi_runtime_updates_enabled && vpi_any_signal_watched();
    if (vpi_observation_hooks_installed != needs_vpi_value_hooks) {
        if (needs_vpi_value_hooks) {
            interpreter->set_stored_signal_change_hook(
                [this](const SignalId signal, const SimulationTick) {
                    publish_vpi_stored_signal(signal);
                });
            interpreter->set_driver_change_hook(
                [this](const runtime::simir::ProcessId process,
                    const SignalId signal, const SimulationTick) {
                    publish_vpi_driver(process, signal);
                });
            interpreter->set_event_trigger_hook(
                [this](const SignalId event, const SimulationTick) {
                    publish_vpi_event(event);
                });
        } else {
            interpreter->set_stored_signal_change_hook({});
            interpreter->set_driver_change_hook({});
            interpreter->set_event_trigger_hook({});
        }
        vpi_observation_hooks_installed = needs_vpi_value_hooks;
    }
    // A dynamic memory's words follow its size; a watched memory's words
    // announce their changes.
    const bool needs_vpi_container_hook = vpi_runtime_updates_enabled
        && (!vpi_live_memories.empty() || !vpi_watched_containers.empty()
            || vpi_watch_all_values
            || !class_static_container_watches.empty());
    if (vpi_container_hook_installed != needs_vpi_container_hook) {
        if (needs_vpi_container_hook) {
            interpreter->set_container_object_change_hook(
                [this](const runtime::simir::ContainerObjectId object,
                    const SimulationTick) {
                    publish_vpi_container(object);
                });
            // A dynamic memory's words follow each write the v4 kernel
            // makes to it (IEEE 1800-2023 37.17 detail 14).
            for (const auto& [object, memory] : vpi_live_memories) {
                (void)memory;
                interpreter->watch_container_object_changes(object);
            }
        } else {
            interpreter->set_container_object_change_hook({});
        }
        vpi_container_hook_installed = needs_vpi_container_hook;
    }

}

[[nodiscard]] std::size_t Simulation::Impl::ensure_concurrent_assertion_coverage(
    const runtime::simir::ProcessId process,
    const std::uint32_t slot,
    const ConcurrentAssertionCoverageKind kind,
    const std::string_view name)
{
    if (const auto found = concurrent_assertion_indices.find(process);
        found != concurrent_assertion_indices.end()) {
        return found->second;
    }
    ConcurrentAssertionCoverage coverage;
    coverage.slot = slot;
    coverage.kind = kind;
    coverage.name = name;
    const semantic::design::ProcessOccurrence* occurrence { };
    if (const auto listed = run_lookup().processes_by_runtime_index.find(process);
        listed != run_lookup().processes_by_runtime_index.end()) {
        occurrence = listed->second.front();
    }
    coverage.process = occurrence != nullptr
        ? occurrence->name
        : coverage.name;
    if (occurrence != nullptr) {
        coverage.source_span
            = occurrence->source ? occurrence->source->value() : 0U;
        const auto specialization_index
            = occurrence->specialization.value();
        const auto& specializations = built.design_ir.specializations();
        const auto& instances = built.design_ir.instances();
        if (specialization_index < specializations.size()) {
            const auto instance_index
                = specializations[specialization_index].instance.value();
            if (instance_index < instances.size()) {
                coverage.instance_identity = std::string {
                    built.design_ir.path(
                        instances[instance_index].path) };
            }
        }
    }
    concurrent_assertion_coverage.push_back(std::move(coverage));
    const auto inserted = concurrent_assertion_coverage.size() - 1U;
    concurrent_assertion_indices.emplace(process, inserted);
    return inserted;
}

namespace {

    [[nodiscard]] ConcurrentAssertionCoverageKind coverage_kind(
        const support::SvaDirective directive) noexcept
    {
        switch (directive) {
        case support::SvaDirective::assumption:
            return ConcurrentAssertionCoverageKind::assumption;
        case support::SvaDirective::cover:
            return ConcurrentAssertionCoverageKind::cover;
        case support::SvaDirective::restriction:
            return ConcurrentAssertionCoverageKind::restriction;
        case support::SvaDirective::assertion:
            break;
        }
        return ConcurrentAssertionCoverageKind::assertion;
    }

} // namespace

void Simulation::Impl::run_host_request(
    const runtime::simir::HostRequestEvent& event)
{
    using namespace runtime::simir;
    const auto& request = event.request->request;
    if (const auto* const control
        = std::get_if<SimulationControlRequest>(&request)) {
        run_simulation_control(*control, event.arguments);
    } else if (const auto* const scope
        = std::get_if<ScopeTaskRequest>(&request)) {
        run_scope_task(event.process, *scope, event.time, event.delta);
    } else if (const auto* const timescale
        = std::get_if<PrintTimescaleRequest>(&request)) {
        run_print_timescale(
            event.process, timescale->target, event.time, event.delta);
    } else if (const auto* const assertion_control
        = std::get_if<AssertionControlRequest>(&request)) {
        for (const auto& argument : event.request->arguments) {
            // An integer argument with an unknown value (x or z) has no
            // value to act on (20.11).
            if (!event.arguments.at(argument.position)) {
                throw std::runtime_error {
                    "an assertion control argument has an unknown value"
                };
            }
        }
        run_assertion_control(event.process, event.design_process,
            *assertion_control,
            event.arguments, event.time, event.delta);
    } else if (const auto* const coverage_control
        = std::get_if<CoverageControlRequest>(&request)) {
        if (coverage_instance(coverage_control->identity) == nullptr) {
            throw std::runtime_error {
                "covergroup control references unavailable instance '"
                + coverage_control->identity + "'"
            };
        }
        if (coverage_control->start) {
            stopped_covergroups.erase(coverage_control->identity);
        } else {
            stopped_covergroups.insert(coverage_control->identity);
        }
    } else if (const auto* const pending_request
        = std::get_if<SvaPendingRequest>(&request)) {
        PendingConcurrentAssertion pending;
        pending.process = event.dynamic_root;
        pending.design_process = event.design_process;
        pending.slot = pending_request->slot;
        pending.kind = coverage_kind(pending_request->directive);
        pending.name = pending_request->name;
        pending.vacuous
            = pending_request->outcome == support::SvaOutcome::vacuous
            || pending_request->outcome
                == support::SvaOutcome::obligation_vacuous;
        for (const auto& action : pending_request->actions) {
            PendingConcurrentAssertionAction replayed;
            replayed.report = action.report;
            replayed.newline = action.newline;
            replayed.severity = action.severity;
            replayed.text = action.text;
            replayed.source = action.source;
            pending.actions.push_back(std::move(replayed));
        }
        switch (pending_request->outcome) {
        case support::SvaOutcome::obligation:
            // The actions of a monitor attempt that is still obligated when
            // simulation ends.
            sva_obligations[pending.design_process] = std::move(pending);
            break;
        case support::SvaOutcome::obligation_vacuous:
            sva_vacuous_obligations[pending.design_process]
                = std::move(pending);
            break;
        default: {
            const auto attempt = pending.process;
            pending_concurrent_assertions[attempt] = std::move(pending);
            break;
        }
        }
    } else if (const auto* const outcome
        = std::get_if<SvaOutcomeRequest>(&request)) {
        run_sva_outcome(event, *outcome);
    }
}

void Simulation::Impl::register_concurrent_assertions()
{
    // Each directive's monitor names itself in its program (an
    // SvaOutcomeRequest registration): its directive kind and name, keyed by
    // the monitor's design process. The directives exist from elaboration
    // (IEEE 1800-2023 39.3), before any process runs.
    for (const auto& process_info : built.design_ir.processes()) {
        const auto process = runtime::simir::InterpreterProgramAccess::view(
            *interpreter, process_info.runtime_index);
        for (std::size_t instruction = 0U;
             instruction < process.operations().size(); ++instruction) {
            // (unbound: a request is never a position a pending binding
            // record renames, and reading it never applies the record.)
            const auto* const request
                = runtime::simir::operation_get_if<runtime::simir::HostRequest>(
                    &process.operations().unbound(instruction));
            if (request == nullptr) {
                continue;
            }
            const auto* const outcome
                = std::get_if<runtime::simir::SvaOutcomeRequest>(&request->request);
            if (outcome == nullptr
                || outcome->outcome != support::SvaOutcome::registration) {
                continue;
            }
            concurrent_assertion_design_processes.insert_or_assign(
                static_cast<runtime::simir::ProcessId>(process_info.runtime_index),
                std::pair { coverage_kind(outcome->directive), outcome->name });
        }
    }
}

void Simulation::Impl::run_sva_outcome(
    const runtime::simir::HostRequestEvent& event,
    const runtime::simir::SvaOutcomeRequest& request)
{
    const auto coverage_key = event.design_process;
    const auto kind = coverage_kind(request.directive);
    const auto attempt_start = event.attempt_start.value_or(
        static_cast<std::int64_t>(event.time));
    switch (request.outcome) {
    case support::SvaOutcome::registration:
        // Read from the program before the run (register_concurrent_assertions).
        throw std::logic_error { "a concurrent assertion registration reached the host at run time" };
    case support::SvaOutcome::start:
        // An attempt of an evaluator that is not the monitor starts;
        // assertion controls stop new attempts (39.5.2), as for the
        // monitor.
        if (const auto* const control
            = concurrent_assertion_control(coverage_key);
            control != nullptr && !control->on) {
            return;
        }
        publish_assertion_attempt_start(
            coverage_key, static_cast<std::int64_t>(event.time));
        return;
    case support::SvaOutcome::abort: {
        const std::array processes { coverage_key };
        interpreter->kill_dynamic_processes(processes);
        std::erase_if(pending_concurrent_assertions, [&](const auto& item) {
            return item.second.design_process == coverage_key;
        });
        // The attempt ends in the disabled state (IEEE 1800-2023 16.12,
        // 39.4.2).
        publish_assertion_disabled(coverage_key, kind, request.name,
            attempt_start, event.time, event.delta);
        return;
    }
    case support::SvaOutcome::pass:
    case support::SvaOutcome::failure:
    case support::SvaOutcome::vacuous:
        break;
    case support::SvaOutcome::obligation:
    case support::SvaOutcome::obligation_vacuous:
        throw std::runtime_error {
            "a concurrent assertion outcome request carries a pending outcome"
        };
    }
    pending_concurrent_assertions.erase(event.dynamic_root);
    concurrent_assertion_actions_suppressed[event.process]
        = !concurrent_assertion_action_enabled(coverage_key, request.outcome);
    const auto coverage_index = ensure_concurrent_assertion_coverage(
        coverage_key, request.slot, kind, request.name);
    auto& coverage = concurrent_assertion_coverage[coverage_index];
    ConcurrentAssertionEvent published;
    published.name = coverage.name;
    published.process = coverage.process;
    published.kind = coverage.kind;
    published.slot = coverage.slot;
    published.instance_identity = coverage.instance_identity;
    published.source_span = coverage.source_span;
    published.time = event.time;
    published.delta = event.delta;
    published.attempt_start
        = static_cast<runtime::SimulationTick>(attempt_start);
    published.action_suppressed
        = concurrent_assertion_actions_suppressed[event.process];
    ++coverage.attempts;
    if (request.outcome == support::SvaOutcome::pass) {
        published.outcome = ConcurrentAssertionOutcome::pass;
        ++coverage.passes;
    } else if (request.outcome == support::SvaOutcome::vacuous) {
        published.outcome = ConcurrentAssertionOutcome::vacuous;
        ++coverage.vacuous;
    } else {
        published.outcome = ConcurrentAssertionOutcome::failure;
        ++coverage.failures;
        // The expression that rejected the attempt.
        if (event.fail) {
            published.fail_line = event.fail->first;
            published.fail_column = event.fail->second;
        }
    }
    // Not retained: a long run would grow without bound.
    publish_vpi_assertion(published, coverage_key);
    if (concurrent_assertion_hook) {
        concurrent_assertion_hook(published);
    }
}

void Simulation::Impl::run_print_timescale(
    const runtime::simir::ProcessId process, const std::string_view requested,
    const SimulationTick time, const std::uint64_t delta)
{
    const auto runtime_process = interpreter->design_process(process);
    const semantic::design::ProcessOccurrence* process_occurrence { };
    if (const auto listed
        = run_lookup().processes_by_runtime_index.find(runtime_process);
        listed != run_lookup().processes_by_runtime_index.end()) {
        process_occurrence = listed->second.front();
    }
    if (process_occurrence == nullptr) {
        throw std::runtime_error {
            "$printtimescale process has no DesignIR occurrence"
        };
    }
    const auto& current_specialization
        = built.design_ir.specializations().at(
            process_occurrence->specialization.value());
    const auto& current_instance = built.design_ir.instances().at(
        current_specialization.instance.value());
    const auto find_instance
        = [&](const std::string_view path)
        -> const semantic::design::InstanceOccurrence* {
        const auto& by_path = run_lookup().instances_by_path;
        const auto listed = by_path.find(path);
        const auto* const result
            = listed == by_path.end() ? nullptr : listed->second.front();
        return result;
    };
    const semantic::design::InstanceOccurrence* selected = nullptr;
    if (requested.empty()) {
        selected = &built.design_ir.instances().at(
            current_specialization.instance.value());
    } else {
        auto target = requested;
        constexpr std::string_view root_prefix { "$root." };
        if (target.starts_with(root_prefix)) {
            target.remove_prefix(root_prefix.size());
        }
        selected = find_instance(target);
        auto prefix = std::string {
            built.design_ir.path(current_instance.path) };
        while (selected == nullptr && !prefix.empty()) {
            selected = find_instance(prefix + "." + std::string { target });
            const auto separator = prefix.rfind('.');
            if (separator == std::string::npos) {
                prefix.clear();
            } else {
                prefix.erase(separator);
            }
        }
    }
    if (selected == nullptr) {
        throw std::runtime_error {
            "$printtimescale references unavailable instance '"
            + std::string { requested } + "'"
        };
    }
    const auto& specialization = built.design_ir.specializations().at(
        selected->specialization.value());
    if (!specialization.unit.valid()
        || specialization.unit.value() >= built.semantics.units().size()) {
        throw std::runtime_error {
            "$printtimescale instance has no semantic unit"
        };
    }
    const auto& semantic_unit
        = built.semantics.units().at(specialization.unit.value());
    const auto& units_by_name = run_lookup().units_by_library_name;
    const auto unit_found = units_by_name.find(
        std::pair<std::string_view, std::string_view> {
            semantic_unit.library, semantic_unit.name });
    if (unit_found == units_by_name.end()) {
        throw std::runtime_error {
            "$printtimescale instance has no SystemVerilog HIR unit"
        };
    }
    const auto* const unit = unit_found->second;
    const auto time_unit = unit->compilation.time_unit.empty()
        ? std::string_view { "1s" }
        : std::string_view { unit->compilation.time_unit };
    const auto time_precision = unit->compilation.time_precision.empty()
        ? std::string_view { "1s" }
        : std::string_view { unit->compilation.time_precision };
    if (output_hook) {
        output_hook(process,
            "Time scale of (" + std::string { built.design_ir.path(selected->path) }
                + ") is " + std::string { time_unit } + " / "
                + std::string { time_precision },
            true, time, delta);
    }
}

void Simulation::Impl::finish_concurrent_assertions(
    const SimulationTick time,
    const std::uint64_t delta)
{
    // The rows of a region the end of the run cut short.
    if (interpreter) {
        interpreter->drain_host_requests();
    }
    // Each entry carries the tick its attempt started at when the monitor
    // knows it (attemptStartTime of an attempt the end of simulation ends,
    // IEEE 1800-2023 39.4.2).
    struct FinishedAttempt {
        runtime::simir::ProcessId process { };
        const PendingConcurrentAssertion* pending { };
        std::optional<std::int64_t> start;
    };
    std::vector<FinishedAttempt> finished;
    for (const auto& [process, pending] : pending_concurrent_assertions) {
        finished.push_back({ process, &pending, std::nullopt });
    }
    for (const auto& obligation : interpreter
             ? interpreter->finish_sva_monitors()
             : std::vector<runtime::simir::Interpreter::SvaObligation> { }) {
        if (const auto found = sva_obligations.find(obligation.process);
            found != sva_obligations.end()) {
            for (std::size_t count = 0; count < obligation.failures;
                ++count) {
                finished.push_back({ obligation.process, &found->second,
                    count < obligation.failure_starts.size()
                        ? std::optional<std::int64_t> {
                              obligation.failure_starts[count] }
                        : std::nullopt });
            }
        }
        if (const auto found
            = sva_vacuous_obligations.find(obligation.process);
            found != sva_vacuous_obligations.end()) {
            for (std::size_t count = 0; count < obligation.holds; ++count) {
                finished.push_back({ obligation.process, &found->second,
                    count < obligation.hold_starts.size()
                        ? std::optional<std::int64_t> {
                              obligation.hold_starts[count] }
                        : std::nullopt });
            }
        }
    }
    for (const auto& [process, pending_entry, attempt_start] : finished) {
        const auto& pending = *pending_entry;
        const auto index = ensure_concurrent_assertion_coverage(
            pending.design_process, pending.slot, pending.kind, pending.name);
        auto& coverage = concurrent_assertion_coverage[index];
        ++coverage.attempts;
        if (pending.vacuous)
            ++coverage.vacuous;
        else
            ++coverage.failures;
        ConcurrentAssertionEvent event;
        event.name = coverage.name;
        event.process = coverage.process;
        event.kind = coverage.kind;
        event.slot = coverage.slot;
        event.instance_identity = coverage.instance_identity;
        event.source_span = coverage.source_span;
        event.time = time;
        event.delta = delta;
        if (attempt_start) {
            event.attempt_start
                = static_cast<runtime::SimulationTick>(*attempt_start);
        }
        event.outcome = pending.vacuous
            ? ConcurrentAssertionOutcome::vacuous
            : ConcurrentAssertionOutcome::failure;
        event.action_suppressed = !concurrent_assertion_action_enabled(
            pending.design_process,
            pending.vacuous ? support::SvaOutcome::vacuous
                            : support::SvaOutcome::failure);
        publish_vpi_assertion(event, pending.design_process);
        if (concurrent_assertion_hook) {
            concurrent_assertion_hook(event);
        }
        if (event.action_suppressed)
            continue;
        for (const auto& action : pending.actions) {
            if (action.report) {
                if (report_hook) {
                    report_hook(
                        process, action.text, action.severity,
                        action.source, time, delta);
                }
            } else if (output_hook) {
                output_hook(
                    process, action.text, action.newline, time, delta);
            }
        }
    }
    pending_concurrent_assertions.clear();
}
bool Simulation::Impl::concurrent_assertion_action_enabled(
    const runtime::simir::ProcessId design_process,
    const support::SvaOutcome outcome) const
{
    const auto* const control = concurrent_assertion_control(design_process);
    if (control == nullptr) {
        return true;
    }
    return outcome == support::SvaOutcome::pass ? control->pass
        : outcome == support::SvaOutcome::vacuous ? control->vacuous
                                                  : control->fail;
}

const Simulation::Impl::AssertionControl*
Simulation::Impl::concurrent_assertion_control(
    const runtime::simir::ProcessId design_process) const
{
    const auto found = concurrent_assertion_controls.find(design_process);
    return found == concurrent_assertion_controls.end()
        ? nullptr
        : &assertion_controls[found->second];
}

void Simulation::Impl::build_assertion_controls()
{
    assertion_controls.clear();
    concurrent_assertion_controls.clear();
    executor_assertion_controls.clear();
    assertion_control_names.clear();
    assertion_control_blocks.clear();
    assertion_control_tables.clear();
    // The scopes below each scope and the design instances from the top to
    // each one (21.7.1.2); a scope's parent comes before it.
    const auto& scopes = built.design_ir.scopes();
    assertion_control_children.assign(scopes.size(), { });
    assertion_control_depths.assign(scopes.size(), 0);
    for (const auto& scope : scopes) {
        const auto index = scope.id.value();
        auto depth = scope.instance ? std::int64_t { 1 } : std::int64_t { 0 };
        if (scope.parent) {
            assertion_control_children[scope.parent->value()].push_back(index);
            depth += assertion_control_depths[scope.parent->value()];
        }
        assertion_control_depths[index] = depth;
    }
    const auto& processes = built.design_ir.processes();
    const auto& tables = built.design_ir.assertion_controls();
    for (std::size_t index = 0U; index < tables.size(); ++index) {
        assertion_control_tables.emplace(
            processes[tables[index].process.value()].runtime_index, index);
    }
    std::unordered_map<std::uint32_t, std::size_t> process_rows;
    for (std::size_t index = 0U; index < processes.size(); ++index) {
        process_rows.emplace(processes[index].runtime_index, index);
    }
    // A concurrent assertion is its whole process, named by the process's
    // own name in its scope; an immediate or deferred assertion or expect
    // statement is one site of its process, named by the site's blocks and
    // label (gate BE R5: the names are DesignIR data).
    std::map<std::pair<runtime::simir::ProcessId, std::uint32_t>, std::size_t>
        immediate;
    const auto& sites = interpreter->assertion_control_sites();
    for (std::size_t site = 0U; site < sites.size(); ++site) {
        const auto process = sites[site].process;
        const auto table = assertion_control_tables.find(process);
        const auto row = process_rows.find(process);
        if (table == assertion_control_tables.end()
            || row == process_rows.end()
            || sites[site].site >= tables[table->second].sites.size()) {
            throw std::logic_error {
                "an assertion control site has no DesignIR assertion control"
            };
        }
        const auto& controls = tables[table->second];
        const auto& names = controls.sites[sites[site].site];
        const auto& scope = processes[row->second].scope;
        std::size_t index { };
        bool inserted { };
        if (names.type == semantic::sva::control_concurrent) {
            const auto found = concurrent_assertion_controls.emplace(
                process, assertion_controls.size());
            index = found.first->second;
            inserted = found.second;
        } else {
            const auto found = immediate.emplace(
                std::pair { process, sites[site].site },
                assertion_controls.size());
            index = found.first->second;
            inserted = found.second;
        }
        if (inserted) {
            AssertionControl control;
            control.type = names.type;
            control.directive = names.directive;
            if (scope) {
                control.scope = scope->value();
                control.depth = assertion_control_depths[scope->value()];
            }
            if (names.type == semantic::sva::control_concurrent) {
                control.label = controls.process_name;
            } else {
                control.blocks = names.blocks;
                control.label = names.label;
            }
            assertion_controls.push_back(std::move(control));
        }
        assertion_controls[index].sites.push_back(site);
    }
    // The immediate assertions of the HIR, as the class executor runs
    // them: no hierarchical scope or name, so only a control task call
    // without list items selects them (20.11).
    for (const auto& statement : built.systemverilog_hir.statements()) {
        if (statement.kind != semantic::sv::StatementKind::assertion
            || statement.assertion_message.starts_with(
                "concurrent assertion '")) {
            continue;
        }
        using Directive = semantic::sv::Statement::ImmediateDirective;
        AssertionControl control;
        control.type = !statement.delay && !statement.output_postponed
            ? semantic::sva::control_simple_immediate
            : statement.output_postponed
            ? semantic::sva::control_final_deferred
            : semantic::sva::control_observed_deferred;
        control.directive
            = statement.immediate_directive == Directive::assumption
            ? semantic::sva::control_assume
            : statement.immediate_directive == Directive::cover
            ? semantic::sva::control_cover
            : semantic::sva::control_assert;
        executor_assertion_controls.emplace(
            statement.id.value(), assertion_controls.size());
        assertion_controls.push_back(std::move(control));
    }
    // The names list items select them by (20.11).
    for (std::size_t index = 0U; index < assertion_controls.size(); ++index) {
        const auto& control = assertion_controls[index];
        if (!control.scope) {
            continue;
        }
        AssertionControlKey key { *control.scope, { } };
        assertion_control_blocks[key].push_back(index);
        for (const auto& block : control.blocks) {
            key.second.push_back(block);
            assertion_control_blocks[key].push_back(index);
        }
        if (!control.label.empty()) {
            key.second.push_back(control.label);
            assertion_control_names[std::move(key)].push_back(index);
        }
    }
}

std::int64_t Simulation::Impl::assertion_word(
    const AssertionControl& control) noexcept
{
    const auto generation_mask
        = (std::uint32_t { 1U }
              << (32U - semantic::sva::control_generation_shift))
        - 1U;
    return static_cast<std::int64_t>(
        (control.on ? semantic::sva::control_on : 0U)
        | (control.pass ? semantic::sva::control_pass : 0U)
        | (control.fail ? semantic::sva::control_fail : 0U)
        | (control.vacuous ? semantic::sva::control_vacuous : 0U)
        | ((control.kills & generation_mask)
            << semantic::sva::control_generation_shift));
}

void Simulation::Impl::publish_assertion_control(const std::size_t index)
{
    const auto& control = assertion_controls[index];
    const auto word = assertion_word(control);
    for (const auto site : control.sites) {
        interpreter->set_assertion_control(site, word);
    }
}

void Simulation::Impl::set_assertion_checking(
    const std::size_t index, const int control_type)
{
    auto& control = assertion_controls[index];
    control.on = control_type == 3;
    if (control_type == 5) {
        // Kill (20.11): abort the attempts in progress and flush the queued
        // deferred reports, which then do not mature.
        ++control.kills;
        if (control.type == semantic::sva::control_concurrent) {
            for (const auto& [process, owned] : concurrent_assertion_controls) {
                if (owned != index) {
                    continue;
                }
                const std::array processes { process };
                interpreter->kill_dynamic_processes(processes);
                interpreter->kill_sva_monitors(processes);
                std::erase_if(pending_concurrent_assertions,
                    [&](const auto& item) {
                        return item.second.design_process == process;
                    });
            }
        }
    }
    publish_assertion_control(index);
}

void Simulation::Impl::run_assertion_control(
    const runtime::simir::ProcessId process,
    const runtime::simir::ProcessId design_process,
    const runtime::simir::AssertionControlRequest& request,
    const std::array<std::optional<std::int64_t>, 4>& arguments,
    const SimulationTick time, const std::uint64_t delta)
{
    using runtime::simir::AssertionControlTask;
    const auto& source = request.call;
    // The convenience tasks as $assertcontrol calls (20.11): On, Off and
    // Kill of assertion types 15, the action controls of types 31, every
    // directive type.
    struct Convenience {
        AssertionControlTask task;
        std::string_view name;
        int control;
        std::int64_t types;
    };
    constexpr std::array conveniences {
        Convenience { AssertionControlTask::asserton, "asserton", 3, 15 },
        Convenience { AssertionControlTask::assertoff, "assertoff", 4, 15 },
        Convenience { AssertionControlTask::assertkill, "assertkill", 5, 15 },
        Convenience {
            AssertionControlTask::assertpasson, "assertpasson", 6, 31 },
        Convenience {
            AssertionControlTask::assertpassoff, "assertpassoff", 7, 31 },
        Convenience {
            AssertionControlTask::assertfailon, "assertfailon", 8, 31 },
        Convenience {
            AssertionControlTask::assertfailoff, "assertfailoff", 9, 31 },
        Convenience { AssertionControlTask::assertnonvacuouson,
            "assertnonvacuouson", 10, 31 },
        Convenience { AssertionControlTask::assertvacuousoff,
            "assertvacuousoff", 11, 31 },
    };
    std::int64_t control_type { };
    std::int64_t assertion_types { 255 };
    std::string_view task { "assertcontrol" };
    if (request.task == AssertionControlTask::assertcontrol) {
        control_type = arguments[0].value_or(0);
        assertion_types = arguments[1].value_or(255);
    } else {
        const auto found = std::ranges::find(
            conveniences, request.task, &Convenience::task);
        if (found == conveniences.end()) {
            throw std::runtime_error { "malformed assertion control request" };
        }
        control_type = found->control;
        assertion_types = found->types;
        task = found->name;
    }
    const auto directive_types = arguments[2].value_or(7);
    const auto levels = arguments[3].value_or(0);
    if (control_type < 1 || control_type > 11) {
        // 20.11 gives the valid values of control_type (Table 20-5) and no
        // effect for any other: the call is reported and does nothing.
        if (report_hook) {
            report_hook(process,
                "$assertcontrol control_type " + std::to_string(control_type)
                    + " is not one of the values 1 to 11 of IEEE 1800-2023 "
                      "Table 20-5, so the call has no effect",
                runtime::simir::AssertionSeverity::warning, source, time,
                delta);
        }
        return;
    }
    if (levels < 0) {
        // levels counts hierarchy levels as for $dumpvars (20.11, 21.7.1.2),
        // which give no effect for a negative value: the call is reported
        // and does nothing.
        if (report_hook) {
            report_hook(process,
                "$" + std::string { task } + " levels "
                    + std::to_string(levels)
                    + " is negative, and IEEE 1800-2023 20.11 and 21.7.1.2 "
                      "count only levels of 0 or more, so the call has no "
                      "effect",
                runtime::simir::AssertionSeverity::warning, source, time,
                delta);
        }
        return;
    }
    // The levels below a scope, as for $dumpvars (21.7.1.2): 0 selects
    // every assertion in the scope and the instances below it, n those in
    // the scope's instance and n - 1 levels of instances below it. Without
    // a list the scopes are the top-level instances.
    std::vector<bool> selected(assertion_controls.size(), false);
    const auto select = [&](const std::vector<std::size_t>& indices) {
        for (const auto index : indices) {
            selected[index] = true;
        }
    };
    if (!request.list) {
        for (std::size_t index = 0U; index < assertion_controls.size();
             ++index) {
            selected[index] = levels == 0
                || assertion_controls[index].depth <= levels;
        }
    } else {
        // The list as elaboration resolved it (gate BE R5): each item's
        // scopes, nearest first, and the blocks, task or label below one.
        const auto table = assertion_control_tables.find(design_process);
        const auto& tables = built.design_ir.assertion_controls();
        if (table == assertion_control_tables.end()
            || *request.list >= tables[table->second].lists.size()) {
            throw std::logic_error {
                "an assertion control request names no DesignIR list"
            };
        }
        for (const auto& item : tables[table->second].lists[*request.list]) {
            bool resolved { };
            for (const auto base : item.bases) {
                AssertionControlKey key { base.value(), item.names };
                if (!item.names.empty()) {
                    // An assertion, else a named block or task holding
                    // assertions.
                    if (const auto named = assertion_control_names.find(key);
                        named != assertion_control_names.end()) {
                        select(named->second);
                        resolved = true;
                        break;
                    }
                    if (const auto block = assertion_control_blocks.find(key);
                        block != assertion_control_blocks.end()) {
                        select(block->second);
                        resolved = true;
                        break;
                    }
                    continue;
                }
                // A scope: the assertions of the processes of it and of the
                // scopes below it, within `levels` design instances.
                resolved = true;
                const auto top = assertion_control_depths[base.value()];
                std::vector<std::uint32_t> pending { base.value() };
                while (!pending.empty()) {
                    const auto scope = pending.back();
                    pending.pop_back();
                    if (levels != 0
                        && 1 + assertion_control_depths[scope] - top > levels) {
                        continue;
                    }
                    if (const auto found = assertion_control_blocks.find(
                            AssertionControlKey { scope, { } });
                        found != assertion_control_blocks.end()) {
                        select(found->second);
                    }
                    const auto& children = assertion_control_children[scope];
                    pending.insert(pending.end(), children.begin(),
                        children.end());
                }
                break;
            }
            if (!resolved) {
                throw std::runtime_error {
                    "$" + std::string { task } + " list item '" + item.text
                    + "' names no scope or assertion of the design (IEEE "
                      "1800-2023 20.11)"
                };
            }
        }
    }
    // The assertions the call changed, for the assertion callbacks of
    // Table 20-8.
    std::vector<std::size_t> changed;
    for (std::size_t index = 0U; index < assertion_controls.size(); ++index) {
        auto& control = assertion_controls[index];
        // The assertion types (Table 20-6) and, for assertions (not expect
        // statements or violation reports), the directive types (Table
        // 20-7) the call selects.
        const bool assertion = control.type < semantic::sva::control_expect;
        const bool violation = control.type > semantic::sva::control_expect;
        if (!selected[index]
            || (static_cast<std::uint64_t>(assertion_types) & control.type)
                == 0U
            || (assertion
                && (static_cast<std::uint64_t>(directive_types)
                       & control.directive)
                    == 0U)) {
            continue;
        }
        if (control_type == 1) {
            control.locked = true;
            changed.push_back(index);
            continue;
        }
        if (control_type == 2) {
            control.locked = false;
            changed.push_back(index);
            continue;
        }
        if (control.locked) {
            continue;
        }
        // On, Off and Kill do not affect expect statements; the action
        // controls do not affect violation reports.
        if (control_type <= 5) {
            if (control.type != semantic::sva::control_expect) {
                set_assertion_checking(index, static_cast<int>(control_type));
                changed.push_back(index);
            }
            continue;
        }
        if (violation) {
            continue;
        }
        changed.push_back(index);
        switch (control_type) {
        case 6:
            control.pass = control.vacuous = true;
            break;
        case 7:
            control.pass = control.vacuous = false;
            break;
        case 8:
            control.fail = true;
            break;
        case 9:
            control.fail = false;
            break;
        case 10:
            control.pass = true;
            break;
        default:
            control.vacuous = false;
            break;
        }
        publish_assertion_control(index);
    }
    interpreter->refresh_sva_actions();
    if (!assertion_control_task_hook || !vpi_runtime_updates_enabled) {
        return;
    }
    // The VPI callbacks of the call (IEEE 1800-2023 20.11 Table 20-8): a
    // call without arguments (only the control_type of $assertcontrol) is
    // an assertion system callback (39.4.1); any other is an assertion
    // callback of each assertion object it changed (39.4.2).
    const bool system = !request.list
        && std::ranges::all_of(
            std::span { arguments }.subspan(
                request.task == AssertionControlTask::assertcontrol ? 1U : 3U),
            [](const std::optional<std::int64_t>& argument) {
                return !argument.has_value();
            });
    std::vector<std::uint64_t> objects;
    if (!system) {
        for (const auto& [owner, index] : concurrent_assertion_controls) {
            const auto object = vpi_process_assertions.find(owner);
            if (object != vpi_process_assertions.end()
                && std::ranges::find(changed, index) != changed.end()
                && std::ranges::find(objects, object->second)
                    == objects.end()) {
                objects.push_back(object->second);
            }
        }
        if (objects.empty()) {
            return;
        }
    }
    // The callbacks may read values of the design.
    interpreter->prepare_output_callback_observation();
    assertion_control_task_hook(static_cast<int>(control_type), system,
        objects);
}

} // namespace fsim::app
