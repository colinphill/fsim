// SPDX-License-Identifier: Apache-2.0
//
// Engine v4 static kernel runtime (see simir_static_kernel.hpp).
//
// One scheduler activation of the host evaluates a complete kernel step:
//
// 1. Changed boundary inputs mark their combinational readers dirty and select
//    edge-triggered members.
// 2. Combinational members settle in level order. IEEE 1800 permits any order
//    of Active events (§4.7), and there is no normative delta per net hop.
// 3. Triggered sequential members run against the settled pre-edge state.
//    Their nonblocking writes commit together afterwards, as in the NBA
//    region, followed by another settle and derived-edge detection.
// 4. Changed boundary outputs are published to the scheduler under their
//    original driver identity. After any nonblocking commit they use the NBA
//    domain, so observers never see combinational results ahead of the
//    registers they derive from.
//
// Members whose registers have statically known widths of at most 64 bits run
// in the compiled narrow tier (simir_static_kernel_compiled.cpp); the others
// use the generic evaluator below, built on the reference value functions.
#include "fsim/runtime/scheduler_events.hpp"
#include "simir_static_kernel_state.hpp"
#include "simir_static_kernel_compiled_internal.hpp"
#include "simir_container_helpers.hpp"
#include "fsim/runtime/simir_coverage.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/simir_shared_body_scan.hpp"
#include "fsim/runtime/vhdl_resolution_error.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/support/teardown.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/frontend/design_core.hpp"

#include <cxxabi.h>
#include <typeinfo>
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstring>
#include <unordered_set>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <unordered_map>
#include <stdexcept>
#include <string>
#include <tuple>

namespace fsim::runtime::simir {

using namespace static_kernel_detail;

namespace {

[[nodiscard]] std::uint32_t words_for(const std::uint32_t width) noexcept
{
    return width == 0U ? 1U : (width + 63U) / 64U;
}

/// Whether any plane of a slot differs between `before` and `after` (each
/// `planes * words` words) in the bit range, or anywhere when width is 0.
[[nodiscard]] bool word_range_changed(const std::uint64_t* before,
    const std::uint64_t* after, const std::uint32_t words,
    const std::uint32_t planes, const std::uint32_t offset,
    const std::uint32_t width)
{
    if (width == 0U) {
        return !std::equal(before, before + planes * words, after);
    }
    for (std::uint32_t bit = offset; bit < offset + width; ++bit) {
        const auto word = bit / 64U;
        if (word >= words) {
            break;
        }
        const auto one = std::uint64_t { 1 } << (bit % 64U);
        for (std::uint32_t plane = 0U; plane < planes; ++plane) {
            if ((before[plane * words + word] ^ after[plane * words + word])
                & one) {
                return true;
            }
        }
    }
    return false;
}

/// Whether bits [offset, offset + width) of two equal-width values differ in
/// the model's element view (Logic9 under VHDL, else Logic4). Two Logic4-kind
/// values differ at a bit exactly when their aval or bval bit does (the
/// element views are injective in those planes), so those compare by mask,
/// word at a time; any Logic9-kind value compares per element.
[[nodiscard]] bool packed_range_differs(const PackedLogic4& before,
    const PackedLogic4& after, const std::uint32_t offset,
    const std::uint32_t width, const bool vhdl)
{
    const auto end = offset + width;
    if (!before.is_logic9() && !after.is_logic9()) {
        const auto ba = before.aval_words();
        const auto bb = before.bval_words();
        const auto aa = after.aval_words();
        const auto ab = after.bval_words();
        const auto last = width == 0U ? 0U : (end - 1U) / 64U + 1U;
        if (ba.size() >= last && bb.size() >= last && aa.size() >= last
            && ab.size() >= last) {
            for (auto word = offset / 64U; word < last; ++word) {
                const auto low = std::max(offset, word * 64U);
                const auto high = std::min(end, word * 64U + 64U);
                const auto m = kernel_word::mask(high - low) << (low % 64U);
                if (((ba[word] ^ aa[word]) | (bb[word] ^ ab[word])) & m) {
                    return true;
                }
            }
            return false;
        }
    }
    for (auto bit = offset; bit < end; ++bit) {
        if (vhdl ? before.get_logic9(bit) != after.get_logic9(bit)
                 : before.get(bit) != after.get(bit)) {
            return true;
        }
    }
    return false;
}

/// Plane `plane` of a value: aval, bval, then the upper Logic9 code planes.
[[nodiscard]] std::span<const std::uint64_t> value_plane(
    const PackedLogic4& value, const std::uint32_t plane)
{
    if (plane == 0U) {
        return value.aval_words();
    }
    if (plane == 1U) {
        return value.bval_words();
    }
    return value.logic9_plane_words(plane);
}

/// Copies `width` bits of `source` (from bit 0) into `target` at `offset`.
void copy_bits(std::uint64_t* target, const std::uint32_t offset,
    const std::span<const std::uint64_t> source, const std::uint32_t width)
{
    for (std::uint32_t done = 0U; done < width;) {
        const auto bit = offset + done;
        const auto shift = bit % 64U;
        const auto chunk = std::min({ 64U - shift, width - done,
            64U - done % 64U });
        const auto word = done / 64U;
        const auto bits = word < source.size()
            ? source[word] >> (done % 64U) : std::uint64_t { 0 };
        const auto m = kernel_word::mask(chunk);
        auto& out = target[bit / 64U];
        out = (out & ~(m << shift)) | ((bits & m) << shift);
        done += chunk;
    }
}

/// `width` (at most 64) bits of a plane at bit `bit`.
[[nodiscard]] std::uint64_t read_plane_bits(const std::uint64_t* plane,
    const std::uint32_t words, const std::uint32_t bit, const std::uint32_t width)
{
    const auto word = bit / 64U;
    const auto shift = bit % 64U;
    auto value = plane[word] >> shift;
    if (shift != 0U && shift + width > 64U && word + 1U < words) {
        value |= plane[word + 1U] << (64U - shift);
    }
    return value & kernel_word::mask(width);
}

[[nodiscard]] Logic4 edge_bit(const PackedLogic4& value)
{
    return value.width() == 0U ? Logic4::x : value.get(0U);
}

/// The C width of a scalar DPI C type (IEEE 1800-2023 H.7.4), 0 for a
/// string (a pointer) and nothing for a type that is not a planned scalar.
[[nodiscard]] std::optional<std::uint32_t> dpi_scalar_bits(
    const support::DpiCTypeCode code)
{
    using Code = support::DpiCTypeCode;
    switch (code) {
    case Code::byte_signed:
    case Code::byte_unsigned:
        return 8U;
    case Code::short_signed:
    case Code::short_unsigned:
        return 16U;
    case Code::int_signed:
    case Code::int_unsigned:
    case Code::shortreal:
        return 32U;
    case Code::long_signed:
    case Code::long_unsigned:
    case Code::real:
    case Code::chandle:
        return 64U;
    case Code::bit:
    case Code::logic:
        return 1U;
    case Code::string:
        return 0U;
    case Code::none:
    case Code::void_result:
    case Code::task_status:
    case Code::bit_vector:
    case Code::logic_vector:
    case Code::structure:
        return std::nullopt;
    }
    return std::nullopt;
}

/// The imported DPI call `operation` (its `dpi` identity: the C name, the
/// formals and the result, the context flag, and the phase that marks the
/// start and finish of a context import that serves exports) as a call site:
/// its identity, directions and kinds, and, when every formal and the result
/// are of the IEEE 1800-2023 H.7.4 scalar, string and packed vector types, a
/// marshalling plan per formal. Anything else leaves the site generic.
[[nodiscard]] DpiSitePlan plan_dpi_site(const ClassStaticMethodCall& operation)
{
    DpiSitePlan plan;
    const auto& identity = operation.dpi;
    plan.call_kind = operation.call_kind;
    plan.identity = identity;
    plan.directions = operation.actual_directions;
    plan.kinds = operation.actual_kinds;
    plan.result_width = operation.result_width;
    // The start, the finish and the hidden imports of an export service are
    // not plain import calls, and a call of another kind is no import.
    if (operation.call_kind != StaticCallKind::dpi_import
        || identity.phase != DpiCallPhase::call
        || identity.role != support::DpiHiddenImportRole::none
        || identity.result == support::DpiCTypeCode::none) {
        return plan;
    }
    using Code = support::DpiCTypeCode;
    const auto result_code = identity.result;
    plan.result = identity.result;
    const bool string_result = result_code == Code::string;
    const bool result_scalar = result_code == Code::void_result
        || result_code == Code::task_status
        || dpi_scalar_bits(result_code).has_value();
    if (!result_scalar) {
        return plan;
    }
    std::vector<DpiArgumentPlan> arguments;
    std::uint32_t offset { };
    for (const auto& formal : identity.arguments) {
        // Open and sized arrays and structures leave the site generic.
        if (formal.array != DpiArrayKind::none) {
            return plan;
        }
        const auto code = formal.element.code;
        DpiArgumentPlan argument;
        argument.reference = formal.reference;
        argument.code = code;
        if (const auto bits = dpi_scalar_bits(code)) {
            argument.width = *bits;
            argument.words = 1U;
        } else if (code == Code::bit_vector || code == Code::logic_vector) {
            const auto width = formal.element.width;
            if (width == 0U) {
                return plan;
            }
            argument.width = width;
            // Eight-byte words: svBitVecVal takes four bytes per 32 bits,
            // svLogicVecVal eight.
            argument.words = code == Code::bit_vector ? (width + 63U) / 64U
                                                      : (width + 31U) / 32U;
        } else {
            return plan;
        }
        argument.offset = offset;
        offset += argument.words;
        arguments.push_back(argument);
    }
    // The formals and a string result's extra actual; every one a plain
    // register, or a string register for `z`.
    const auto expected = arguments.size() + (string_result ? 1U : 0U);
    if (operation.actuals.size() != expected || arguments.size() > dpi_planned_argument_limit
        || offset > dpi_planned_buffer_words
        || (!operation.actual_kinds.empty()
            && operation.actual_kinds.size() != operation.actuals.size())) {
        return plan;
    }
    for (std::size_t index = 0U; index < arguments.size(); ++index) {
        const auto kind = operation.actual_kinds.empty()
            ? std::uint8_t { 0U } : operation.actual_kinds[index];
        if (kind != (arguments[index].code == Code::string ? 1U : 0U)) {
            return plan;
        }
        arguments[index].reg = operation.actuals[index];
        const auto code = arguments[index].code;
        arguments[index].copy_out = arguments[index].reference
            || ((code == Code::bit_vector || code == Code::logic_vector)
                && index < operation.actual_directions.size()
                && operation.actual_directions[index]
                    != static_cast<std::uint8_t>(
                        frontend::PortDirection::Input));
    }
    if (string_result) {
        if (operation.actual_kinds.empty() || operation.actual_kinds.back() != 1U) {
            return plan;
        }
        plan.result_text = operation.actuals.back();
    }
    plan.buffer_words = offset;
    plan.arguments = std::move(arguments);
    plan.generic = false;
    return plan;
}

} // namespace

std::string static_kernel_detail::static_kernel_constructor_identity()
{
    // build_fresh lives here, and the state it makes is the kernel image's.
    return "fsim-static-kernel-constructor;" __DATE__ " " __TIME__;
}

Interpreter::Impl::StaticKernel::StaticKernel(
    Impl& impl, StaticKernelRuntimeSpec spec)
    : impl_(impl)
    , vhdl_(spec.vhdl)
    , profile_(std::getenv("FSIM_PROFILE_KERNEL") != nullptr)
    , trace_(std::getenv("FSIM_KERNEL_TRACE") != nullptr)
{
    verify_ = std::getenv("FSIM_KERNEL_VERIFY") != nullptr;
    if (const char* sample = std::getenv("FSIM_KERNEL_VERIFY_SAMPLE")) {
        verify_sample_ = std::strtoull(sample, nullptr, 10);
    }
    batch_profile_.enabled = profile_
        && std::getenv("FSIM_PROFILE_KERNEL_BATCHES") != nullptr;
    if (const char* barrier = std::getenv("FSIM_PROFILE_KERNEL_BARRIER_NS")) {
        batch_profile_.barrier_pair_ns = std::strtod(barrier, nullptr);
    }
    check_inputs_ = std::getenv("FSIM_KERNEL_CHECK_INPUTS") != nullptr;
    if (const char* threshold = std::getenv("FSIM_KERNEL_TIER_THRESHOLD")) {
        operation_tier_threshold_ = static_cast<std::uint32_t>(
            std::clamp(std::strtol(threshold, nullptr, 10), 0L, 1L << 30));
    }
    if (const char* census = std::getenv("FSIM_KERNEL_UNKNOWN_CENSUS")) {
        unknown_census_.stride = std::max<std::uint64_t>(
            1U, std::strtoull(census, nullptr, 10));
    }
    if (const char* threads = std::getenv("FSIM_KERNEL_THREADS")) {
        mt_threads_ = static_cast<std::uint32_t>(
            std::clamp(std::strtol(threads, nullptr, 10), 1L, 256L));
    }
    host_process_ = spec.host;
    mixed_ = spec.mixed;
    debug_points_ = spec.debug_points;
    weak_sources_ = spec.weak_sources || spec.debug_points;
    time_resolution_ = spec.time_resolution_femtoseconds;
    if (debug_points_
        && std::ranges::any_of(spec.members, [&](const auto& member) {
               return member.process == spec.host;
           })) {
        host_original_ = spec.host_original;
    }
    if (std::ranges::any_of(spec.members, [&](const auto& member) {
            return member.process == spec.host;
        })) {
        host_program_ = spec.host_original;
    }
    const bool stage_profile = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    auto stage_started = std::chrono::steady_clock::now();
    const std::function<void(const char*)> stage = [&](const char* name) {
        if (stage_profile) {
            const auto now = std::chrono::steady_clock::now();
            std::cerr << "fsim-profile: static-kernel-stage " << name << "_ms="
                      << std::chrono::duration<double, std::milli>(now - stage_started).count();
            std::cerr << '\n';
            stage_started = now;
        }
    };
    // A kernel image restores what build_fresh would make.
    if (restore_image(spec)) {
        // The image holds the compiled bodies, not the SVA block table or
        // the flag their lowering set (compile_members).
        plan_sva_table();
        for (std::size_t index = 0U; index < members_.size(); ++index) {
            note_sva_code(index);
        }
        // Nor whether the design can hold weak elements, which build_fresh
        // decides while its members compile and the run reads as decided
        // (weak_possible_): without it a restored kernel dropped 'H', 'L',
        // 'W' and '-' to their strong values (found 12-10 when normal runs
        // started restoring images, REPLAN C2; elaborate --aot did since the
        // image existed).
        static_cast<void>(design_may_hold_weak());
        stage("image");
        // Everything restored is the kernel's own now: the image bytes
        // (SV rs_thru_tb: 19 MB) go before the native units are built.
        spec.kernel_image.reset();
    } else {
        build_fresh(spec, stage);
        if (spec.record_kernel_image) {
            if (record_image(spec, *spec.record_kernel_image)) {
                recording_image_ = spec.record_kernel_image;
            } else {
                spec.record_kernel_image->clear();
            }
        }
    }
    // The build's scratch and the restored images are freed: give them back
    // before the native stage (REPLAN C2 startup peak).
    support::release_freed_heap();
    // The design's outputs; a watch during the run adds its own after them.
    published_design_ = published_.size();
    // The DPI call sites bind to the loaded C symbols once, here.
    bind_dpi_sites();
    // FSIM_STATIC_KERNEL_DISPATCH_GROUPS=0 schedules every sequential member
    // on its own. Fused groups (FSIM_CYCLE_DRIVER) are native units.
    if (const char* groups = std::getenv("FSIM_STATIC_KERNEL_DISPATCH_GROUPS");
        groups == nullptr || std::string_view { groups } != "0") {
        build_dispatch_groups();
        build_fused_groups();
    }
    if (std::getenv("FSIM_STATIC_KERNEL_GENERIC") == nullptr) {
        restored_native_ = std::move(spec.native_image);
        recorded_native_ = std::move(spec.record_native_image);
        if (spec.codegen) {
            codegen_ = spec.codegen;
            build_native(*codegen_);
        }
        // Only build_native reads the restored image.
        restored_native_.reset();
        // Calls of programs with code run it from the caller's code from the
        // first call (REPLAN C1 B1).
        plan_program_sites();
        support::release_freed_heap();
        stage("native");
    }
    if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
        body_touch_probe_.resize(members_.size());
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            auto& probe = body_touch_probe_[index];
            const auto& member = members_[index];
            probe.subprogram = member.subprogram != no_slot;
            probe.compiled = member.compiled.has_value();
            probe.hash = member_register_hash(index);
            if (member.compiled) {
                const auto& body = *member.compiled;
                const auto of = [](const auto& values) {
                    return static_cast<std::uint64_t>(values.capacity())
                        * sizeof(typename std::decay_t<decltype(values)>::value_type);
                };
                probe.bytes = of(body.code) + of(body.registers) + of(body.register_widths)
                    + of(body.wide_registers) + of(body.wide_base) + of(body.wide_constants)
                    + of(body.live_at_entry) + of(body.tracked) + of(body.u_mode);
                probe.parts[1] = of(body.code);
                probe.parts[2] = of(body.registers) + of(body.wide_registers);
                probe.parts[3] = of(body.register_widths);
                probe.tables[0] = of(body.wide_base);
                probe.tables[1] = sizeof(std::uint32_t)
                    * static_cast<std::uint64_t>(std::ranges::count(body.wide_base, 0U));
                probe.tables[2] = of(body.wide_constants);
                probe.tables[3] = sizeof(kernel_word::Word)
                    * static_cast<std::uint64_t>(std::ranges::count_if(body.wide_constants,
                        [](const kernel_word::Word& word) { return (word.a | word.b) == 0U; }));
                probe.tables[4] = of(body.containers) + of(body.string_operands)
                    + of(body.coverage_counters) + of(body.return_targets) + of(body.bound_fields);
                probe.tables[5] = of(body.live_at_entry) + of(body.string_formats)
                    + of(body.predicate_words) + of(body.indices) + of(body.parts) + of(body.concat);
            }
            probe.program = member.subprogram;
            if (member.compiled && probe.subprogram) {
                std::vector<std::uint8_t> named(member.compiled->register_widths.size(), 0U);
                std::vector<RegisterId> reads;
                std::optional<RegisterId> write;
                for (const auto& operation : member.operations()) {
                    reads.clear();
                    write.reset();
                    static_kernel_compiled_detail::complete_operation_registers(
                        operation, reads, write);
                    for (const auto reg : reads) {
                        if (reg < named.size()) {
                            named[reg] = 1U;
                        }
                    }
                    if (write && *write < named.size()) {
                        named[*write] = 1U;
                    }
                }
                probe.registers = named.size();
                probe.referenced = static_cast<std::uint64_t>(std::ranges::count(named, 1U));
            }
            probe.parts[0] = member.operations().capacity() * sizeof(Operation);
            probe.bytes += probe.parts[0];
        }
    }
    bind_sampled_state(std::getenv("FSIM_STATIC_KERNEL_GENERIC") == nullptr
            ? codegen_.get() : nullptr);
    build_schedule_targets();
    // FSIM_KERNEL_WRITE_SKIP=0 queues every VHDL assignment.
    if (const char* skip = std::getenv("FSIM_KERNEL_WRITE_SKIP");
        vhdl_ && (skip == nullptr || std::string_view { skip } != "0")) {
        write_marks_.assign(slots_.size(), 0U);
        mark_transaction_slots();
    }
    stage("schedule");
    for (const auto signal : spec.unwritten_inputs) {
        if (signal < input_of_signal_.size() && input_of_signal_[signal] != no_slot) {
            inputs_[input_of_signal_[signal]].unwritten = true;
        }
    }
    for (const auto signal : spec.sole_writer_inputs) {
        if (signal < input_of_signal_.size() && input_of_signal_[signal] != no_slot) {
            inputs_[input_of_signal_[signal]].sole_writer = !vhdl_;
        }
    }
    for (std::uint32_t index = 0U; index < inputs_.size(); ++index) {
        if (!inputs_[index].unwritten) {
            written_inputs_.push_back(index);
        }
    }
    // Hosted processes (simir_static_kernel_hosted.cpp): SystemVerilog ones
    // in a SystemVerilog kernel, VHDL ones in a VHDL or mixed kernel, where
    // they run in the delta rounds (S25a).
    if (!spec.hosted.empty()) {
        adopt_hosted(spec.hosted);
    }
    // A member's write to a signal the kernel does not own (a real variable,
    // say) is staged on the host and matures in the host's regions of its
    // time step: the kernel is not closed.
    bool host_written = false;
    // The objects the kernel holds: its containers and its shared values
    // (build_references, share_slot_bound_program_heaps; I6-2-B2: a
    // protected type's access heap; owner 12-19, the kernel owns them). A
    // shared value an observer follows later goes back to the host
    // (watch_dynamic_object), with external observation, which keeps the
    // warps off (application_simulation).
    const auto host_object = [&](const ContainerObjectId object) {
        return (object >= container_of_object_.size()
                   || container_of_object_[object] == no_container)
            && reference_of(object) == no_container;
    };
    // A program member that binds its slots per activation reads and writes
    // the objects its invocations pass: those decide, not the slot.
    const auto activation_slot = [](const Member& member, const ContainerRef ref) {
        return ref.is_slot() && member.subprogram != no_slot && !member.fixed_containers;
    };
    bool slot_access = false;
    bool host_passed = false;
    if (restored_host_scan_) {
        host_written = restored_host_scan_->host_written;
        host_delayed_writes_ = restored_host_scan_->host_delayed_writes;
        vhdl_host_cycles_ = restored_host_scan_->vhdl_host_cycles;
        restored_host_scan_.reset();
        update_writers_ = std::move(restored_update_writers_).value_or(
            std::vector<std::uint32_t> { });
        restored_update_writers_.reset();
    } else {
        for (std::uint32_t member_index = 0U; member_index < members_.size();
             ++member_index) {
            const auto& member = members_[member_index];
            bool update_writer = false;
            for (const auto& operation : member.operations()) {
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, WriteUpdate>
                        || std::is_same_v<T, WriteUpdateSlice>
                        || std::is_same_v<T, WriteUpdateDynamicSlice>
                        || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                        update_writer = update_writer
                            || op.domain == SignalUpdateDomain::systemverilog_active;
                    }
                    if constexpr (std::is_same_v<T, WriteBlocking>
                        || std::is_same_v<T, WriteBlockingSlice>
                        || std::is_same_v<T, WriteBlockingDynamicSlice>
                        || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                        || std::is_same_v<T, WriteUpdate>
                        || std::is_same_v<T, WriteUpdateSlice>
                        || std::is_same_v<T, WriteUpdateDynamicSlice>
                        || std::is_same_v<T, WriteUpdateDynamicPartSlice>
                        || std::is_same_v<T, WriteAfter>
                        || std::is_same_v<T, WriteAfterSlice>
                        || std::is_same_v<T, WriteAfterDynamicSlice>
                        || std::is_same_v<T, WriteAfterDynamicPartSlice>
                        || std::is_same_v<T, WriteDelayed>
                        || std::is_same_v<T, WriteInertial>
                        || std::is_same_v<T, WriteInertialSlice>
                        || std::is_same_v<T, WriteNetDelay>
                        || std::is_same_v<T, WriteProjected>
                        || std::is_same_v<T, WriteProjectedSlice>
                        || std::is_same_v<T, WriteProjectedDynamicSlice>
                        || std::is_same_v<T, WriteProjectedWaveform>
                        || std::is_same_v<T, WriteProjectedWaveformSlice>
                        || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                        host_written = host_written || !owned(op.signal.id());
                        if constexpr (std::is_same_v<T, WriteAfter>
                            || std::is_same_v<T, WriteAfterSlice>
                            || std::is_same_v<T, WriteAfterDynamicSlice>
                            || std::is_same_v<T, WriteAfterDynamicPartSlice>
                            || std::is_same_v<T, WriteDelayed>
                            || std::is_same_v<T, WriteInertial>
                            || std::is_same_v<T, WriteInertialSlice>) {
                            // The host matures the update at its writer's
                            // stable order (run_merged_active).
                            host_delayed_writes_ = host_delayed_writes_ || !member.vhdl;
                        }
                        if constexpr (!std::is_same_v<T, WriteBlocking>
                            && !std::is_same_v<T, WriteBlockingSlice>
                            && !std::is_same_v<T, WriteBlockingDynamicSlice>
                            && !std::is_same_v<T, WriteBlockingDynamicPartSlice>) {
                            vhdl_host_cycles_ = vhdl_host_cycles_
                                || (member.vhdl && !owned(op.signal.id()));
                        }
                    } else if constexpr (std::is_same_v<T, ForceSignalSlice>
                        || std::is_same_v<T, ReleaseSignalSlice>) {
                        // A VHDL force applies in the host's update phase.
                        host_written = host_written || !owned(op.signal.id());
                        vhdl_host_cycles_ = vhdl_host_cycles_
                            || (member.vhdl && !owned(op.signal.id()));
                    } else if constexpr (std::is_same_v<T, SignalEvent>
                        || std::is_same_v<T, SignalActive>
                        || std::is_same_v<T, SignalLastValue>
                        || std::is_same_v<T, SignalLastEvent>
                        || std::is_same_v<T, SignalLastActive>) {
                        // The host's history of the cycles it ran, which
                        // counts the host's time: no time warp.
                        vhdl_host_cycles_ = vhdl_host_cycles_
                            || (member.vhdl && !owned(op.signal.id()));
                        host_written = host_written || !owned(op.signal.id());
                    } else if constexpr (std::is_same_v<T, SvaOperation>) {
                        // A monitor's wake bit, which the host toggles at the
                        // start of its time steps (IEEE 1800-2023 16.12.14;
                        // SvaOperation::wake_signal): no time warp.
                        host_written = host_written || op.wake_signal.has_value();
                    } else if constexpr (std::is_same_v<T, MonitorInstall>
                        || std::is_same_v<T, MonitorControl>
                        || std::is_same_v<T, EventTriggered>
                        || std::is_same_v<T, EventArrayElement>) {
                        // The host's monitor prints in the host's time steps
                        // (IEEE 1800-2023 21.2.3), and an event's triggered
                        // state is of the host's time step (15.5.3): no time
                        // warp.
                        host_written = true;
                    } else if constexpr (std::is_same_v<T, WriteStringObject>) {
                        // `s <= v` matures in the host's NBA region of the
                        // host's time step, and a watched string's change
                        // signal is the host's: no time warp.
                        host_written = host_written || op.nonblocking
                            || impl_.string_object_watched(op.object);
                    } else if constexpr (std::is_same_v<T, Yield>) {
                        // A yield resumes in the host's next delta: no time
                        // warp.
                        host_written = true;
                    } else if constexpr (std::is_same_v<T, DynamicEvent>) {
                        // `->>` triggers the event in the host's NBA region of
                        // the host's time step (IEEE 1800-2023 15.5.1), and an
                        // object may stand for a named event of the host or
                        // be one the host reports to the waits that count its
                        // triggers (trigger_event_object): no time warp.
                        host_written = host_written
                            || op.operation == DynamicEventOperation::trigger;
                    } else if constexpr (std::is_same_v<T, ClassAllocate>
                        || std::is_same_v<T, ClassPropertyWrite>
                        || std::is_same_v<T, ClassStaticPropertyWrite>
                        || std::is_same_v<T, ClassPropertyContainerWrite>
                        || std::is_same_v<T, ClassMethodCall>
                        || std::is_same_v<T, ClassStaticMethodCall>) {
                        // The class services toggle the host's
                        // $sv_class_heap_change, whose waiters wake in the
                        // host's next delta (IEEE 1800-2023 9.4.2;
                        // Simulation::Impl::notify_class_changes), and a class
                        // body may write any host signal.
                        host_written = true;
                    } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
                        // A host object read into a reference-format register.
                        if (member.dynamic_container(op.destination)) {
                            if (activation_slot(member, op.object)) {
                                slot_access = true;
                            } else {
                                host_written = host_written
                                    || host_object(member_object(member, op.object));
                            }
                        }
                    } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                        for (const auto ref : op.containers) {
                            host_passed = host_passed
                                || (!activation_slot(member, ref)
                                    && host_object(member_object(member, ref)));
                        }
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                        // An element write of a host object.
                        host_written = host_written
                            || (!member.vhdl && host_object(op.object));
                    } else if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                        // A string element write of a host object.
                        host_written = host_written || !member.vhdl;
                    } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
                        // A host object written from a reference-format register.
                        if (member.dynamic_container(op.source)) {
                            if (activation_slot(member, op.object)) {
                                slot_access = true;
                            } else {
                                host_written = host_written
                                    || host_object(member_object(member, op.object));
                            }
                        }
                    } else if constexpr (std::is_same_v<T, FileReadLine>
                        || std::is_same_v<T, FileErrorStatus>) {
                        // A text read into a signal (commit_driver).
                        host_written = host_written
                            || (op.target_kind == FileTextTargetKind::packed_signal
                                && !owned(static_cast<SignalId>(op.target)));
                    } else if constexpr (std::is_same_v<T, FileScan>) {
                        for (const auto& conversion : op.conversions) {
                            host_written = host_written
                                || (conversion.target.kind
                                        == InputScanTargetKind::packed_signal
                                    && !owned(static_cast<SignalId>(
                                        conversion.target.id)));
                        }
                    }
                }, operation);
            }
            if (update_writer) {
                update_writers_.push_back(member_index);
            }
        }
        host_written = host_written || (slot_access && host_passed);
        record_host_scan({ host_written, host_delayed_writes_, vhdl_host_cycles_ },
            update_writers_);
    }
    self_waking_.assign(members_.size(), 0U);
    for (const auto member : update_writers_) {
        if (member < self_waking_.size()) {
            self_waking_[member] = 1U;
        }
    }
    stage("host_scan");
    // A hosted VHDL process writes through the host's update phase, so every
    // round is a host delta.
    host_boundary_ = has_hosted_
        || std::ranges::any_of(inputs_,
            [](const Input& input) { return !input.unwritten; })
        || std::ranges::any_of(slots_, [](const Slot& slot) { return slot.output; });
    // Every process is a member and nothing crosses the host boundary. The
    // sampled state the members read is the kernel's (plan_sampled_state),
    // which follows the kernel's time; but a member whose threads run in
    // another region (a concurrent assertion's Observed region, an action
    // block's Reactive region, IEEE 1800-2023 4.4.2, 16.14.1) runs from the
    // host's region doorbells, which follow the host's time.
    // (A member restored from the kernel image is scanned in its program's
    // stored operations: materializing them only to scan them copied every
    // instance's operations, C4: ~128 MB on the SV rs_thru_tb run.)
    const auto waits_region = [&](const Member& member) {
        if (member.operations_source == nullptr) {
            return std::ranges::any_of(member.operations(),
                [](const Operation& operation) {
                    return operation_holds<WaitRegion>(operation);
                });
        }
        const auto program
            = member.operations_source->processes.program_view(member.process);
        const auto& operations = program.operations();
        // (An instance field never changes an operation's kind.)
        for (std::size_t at = 0U; at < operations.size(); ++at) {
            if (operation_holds<WaitRegion>(operations.unbound(at))) {
                return true;
            }
        }
        return false;
    };
    const bool regions = std::ranges::any_of(members_,
        [&](const Member& member) {
            return !member.vhdl
                && (member.phase != SchedulerPhase::active || waits_region(member));
        });
    // Every process of the design is a member (program members, which run
    // in their callers' activations, are not processes: I6-2-B1, a package
    // function's program member left every such design unclosed).
    const auto process_members = static_cast<std::size_t>(std::ranges::count_if(members_,
        [](const Member& member) { return member.subprogram == no_slot; }));
    closed_ = !host_boundary_ && !has_hosted_ && !host_written && !regions
        && !vhdl_host_cycles_ && impl_.processes.size() == process_members;
    region_members_ = std::ranges::any_of(members_, [](const Member& member) {
        return member.phase != SchedulerPhase::active;
    });
    // A user-resolved signal starts at the resolution of its drivers'
    // initial values (IEEE 1076-2019 14.7.5.2): one pass of its resolver,
    // in both blocks.
    // A net of a user-defined nettype instead holds its data type's
    // default; its function's time-zero call is an update of the net
    // (IEEE 1800-2023 6.7.3), which initialize queues.
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        if (slots_[index].user && !nettype_slot(index)) {
            resolve_user_slot(index);
            const auto& slot = slots_[index];
            std::copy_n(arena_.data() + slot.offset,
                std::size_t { slot.planes } * slot.words,
                arena_.data() + slot.offset + net_block_words(slot));
            slots_[index].edge_seen = slot_edge_bit(index);
        }
    }
    if (has_source_wires_ || !split_programs_.empty() || has_convert_wires_
        || has_native_splits_) {
        settle_splits();
    }
    if (!conversion_members_.empty()) {
        settle_conversions();
    }
    plan_delta_collapse();
    if (boundary_opened_) {
        // A foreign library asked before the run (a startup routine's
        // callback) to see every round: the plan above is the image's,
        // the boundary is this run's.
        boundary_requested_ = true;
        apply_watches();
    }
    if (std::getenv("FSIM_PROFILE_KERNEL_DOMAINS") != nullptr) {
        report_domains();
    }
    stage("finish");
    if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
        report_interpreted_sites();
    }
}

void Interpreter::Impl::StaticKernel::build_fresh(StaticKernelRuntimeSpec& spec,
    const std::function<void(const char*)>& stage)
{
    const auto signal_count = impl_.signals.size();
    slot_of_signal_.assign(signal_count, no_slot);
    slots_.reserve(spec.owned_signals.size());
    // The signals a SystemVerilog member writes with an interconnect delay
    // (WriteNetDelay).
    std::vector<std::uint8_t> net_delayed(signal_count, 0U);
    {
        SharedBodyOperationScan scan { [](const Operation& operation) {
            return operation_holds<WriteNetDelay>(operation);
        } };
        for (const auto& member_spec : spec.members) {
            if (member_spec.vhdl || member_spec.process == spec.host) {
                continue;
            }
            const auto program = impl_.processes.program_view(member_spec.process);
            scan.visit(program.operations(),
                [&](const std::size_t, const Operation& operation) {
                if (const auto* write = operation_get_if<WriteNetDelay>(&operation);
                    write != nullptr && write->signal.id() < signal_count) {
                    net_delayed[write->signal.id()] = 1U;
                }
            });
        }
    }
    // The signals a VHDL member gives null transactions (IEEE 1076-2019
    // 10.5.2.2): guarded signals, whose drivers a null transaction turns off.
    // A std_logic one is resolved over its drivers even with one driver, so
    // each driver keeps its off state (set_net_null) apart from its value.
    std::vector<std::uint8_t> null_written(signal_count, 0U);
    if (spec.vhdl) {
        const auto has_null = [](const std::vector<ProjectedWaveformElement>& elements) {
            return std::ranges::any_of(elements,
                [](const ProjectedWaveformElement& element) { return element.null != 0U; });
        };
        SharedBodyOperationScan scan { [](const Operation& operation) {
            return operation_holds<WriteProjectedWaveform>(operation)
                || operation_holds<WriteProjectedWaveformSlice>(operation)
                || operation_holds<WriteProjectedWaveformDynamicSlice>(operation);
        } };
        for (const auto& member_spec : spec.members) {
            if (!member_spec.vhdl || member_spec.process == spec.host) {
                continue;
            }
            const auto program = impl_.processes.program_view(member_spec.process);
            scan.visit(program.operations(),
                [&](const std::size_t, const Operation& operation) {
                const auto mark = [&](const SignalId signal,
                                      const std::vector<ProjectedWaveformElement>& elements) {
                    if (signal < signal_count && has_null(elements)) {
                        null_written[signal] = 1U;
                    }
                };
                if (const auto* write = operation_get_if<WriteProjectedWaveform>(&operation)) {
                    mark(write->signal.id(), write->elements);
                } else if (const auto* slice
                           = operation_get_if<WriteProjectedWaveformSlice>(&operation)) {
                    mark(slice->signal.id(), slice->elements);
                } else if (const auto* dynamic
                           = operation_get_if<WriteProjectedWaveformDynamicSlice>(&operation)) {
                    mark(dynamic->signal.id(), dynamic->elements);
                }
            });
        }
    }
    // The std_logic signals several VHDL processes drive over common
    // elements (IEEE 1076-2019 14.7.3.2): the kernel resolves them over
    // their drivers (Slot::resolved). plan_static_kernel owns such a signal
    // only when every writer is a member; the writers' merged regions are
    // the plan's (StaticKernelRuntimeSpec::writer_regions).
    std::vector<std::uint8_t> driven_over(signal_count, 0U);
    if (spec.vhdl) {
        std::vector<const StaticKernelWriterRegion*> ordered;
        for (const auto& region : spec.writer_regions) {
            if (region.signal < signal_count) {
                ordered.push_back(&region);
            }
        }
        std::ranges::sort(ordered, [](const auto* left, const auto* right) {
            return std::tie(left->signal, left->offset)
                < std::tie(right->signal, right->offset);
        });
        for (std::size_t at = 0U; at < ordered.size();) {
            const auto signal = ordered[at]->signal;
            const auto width = static_cast<std::uint64_t>(
                impl_.get_signal(signal).initial_value.width());
            std::uint64_t reach = 0U;
            ProcessId reach_process = 0U;
            bool first = true;
            for (; at < ordered.size() && ordered[at]->signal == signal; ++at) {
                const auto& region = *ordered[at];
                const std::uint64_t begin = region.offset;
                const std::uint64_t end
                    = region.width == 0U ? width : begin + region.width;
                if (!first && begin < reach && region.process != reach_process) {
                    driven_over[signal] = 1U;
                }
                if (first || end > reach) {
                    reach = end;
                    reach_process = region.process;
                }
                first = false;
            }
        }
    }
    for (const auto signal : spec.owned_signals) {
        if (signal >= signal_count || slot_of_signal_[signal] != no_slot) {
            throw std::invalid_argument("static kernel owns an invalid signal");
        }
        // A nine-value SystemVerilog net (on a VHDL inout) is owned only
        // with overlapping sources (plan_static_kernel); its resolved value
        // has four states. So is a four-state net that several interconnect
        // delays drive (the load copy of an SDF net with one driver for each
        // group of sources, IEEE 1364-2005 16.2.4): the kernel holds each
        // driver's delayed value and resolves them as the host does.
        bool resolved = spec.vhdl
            && impl_.get_signal(signal).value_kind == ValueKind::logic9
            && impl_.get_signal(signal).resolution == ResolutionKind::sv_wire;
        if (!resolved && net_delayed[signal] != 0U
            && impl_.get_signal(signal).resolution == ResolutionKind::sv_wire
            && impl_.get_signal(signal).value_kind == ValueKind::logic4) {
            std::size_t sources = 0U;
            impl_.driver_values.at(signal).for_each_in_process_order(
                [&](const DriverRecord&) { ++sources; });
            for (const auto& [process, dormant] : impl_.dormant_driver_regions) {
                sources += dormant == signal ? 1U : 0U;
            }
            resolved = sources > 1U;
        }
        // A std_logic signal with several drivers over common elements keeps
        // nine states (Slot::nine): the std_logic_1164 resolution.
        const bool nine = spec.vhdl && !resolved
            && (driven_over[signal] != 0U || null_written[signal] != 0U)
            && impl_.get_signal(signal).value_kind == ValueKind::logic9
            && impl_.get_signal(signal).resolution == ResolutionKind::std_logic;
        // A signal with a resolution function of the design's own
        // (plan_static_kernel owns one of two planes or nine states whose
        // drivers are all members): a source for each driver (Slot::user).
        // So does a net of a user-defined nettype, whose drivers are
        // SystemVerilog members (IEEE 1800-2023 6.6.7).
        const VhdlSignalResolver* user = nullptr;
        const auto nettype_resolver = impl_.vhdl_resolvers.find(signal);
        const bool nettype = nettype_resolver != impl_.vhdl_resolvers.end()
            && nettype_resolver->second.systemverilog_nettype;
        if ((spec.vhdl || nettype) && !resolved && !nine
            && impl_.get_signal(signal).resolution
                == ResolutionKind::user_function) {
            const auto found = impl_.vhdl_resolvers.find(signal);
            const auto kind = impl_.get_signal(signal).value_kind;
            // An inout formal that takes its effective value from its actual
            // (driving_mirror): the function resolves its own drivers into
            // the mirror (resolve_user_slot); with none it has no sources.
            const bool split = found != impl_.vhdl_resolvers.end()
                && found->second.driving_mirror;
            // A nettype net nothing drives has no sources: its function
            // runs for no drivers (IEEE 1800-2023 6.6.7).
            if (found == impl_.vhdl_resolvers.end()
                || (found->second.drivers.empty() && !split && !nettype)
                || (kind != ValueKind::logic4 && kind != ValueKind::logic9)) {
                throw std::invalid_argument(
                    "static kernel owns a user-resolved signal it cannot resolve");
            }
            if (!split || !found->second.driving_drivers.empty()) {
                user = &found->second;
            }
        }
        resolved = resolved || nine || user != nullptr;
        // A user-resolved signal of nine states keeps them: its function
        // reads the drivers' STD_ULOGIC values (IEEE 1076-2019 14.7.3.2).
        const bool logic9 = spec.vhdl && (nine || user != nullptr || !resolved)
            && impl_.get_signal(signal).value_kind == ValueKind::logic9;
        const auto initial = Impl::coerce_value_kind(
            impl_.get_signal(signal).initial_value,
            logic9 ? ValueKind::logic9 : ValueKind::logic4);
        slot_of_signal_[signal] = static_cast<std::uint32_t>(slots_.size());
        Slot slot;
        slot.signal = signal;
        slot.resolved = resolved;
        slot.width = static_cast<std::uint32_t>(initial.width());
        slot.words = words_for(slot.width);
        slot.planes = logic9 ? 4U : 2U;
        slot.offset = static_cast<std::uint32_t>(arena_.size());
        arena_.resize(arena_.size() + slot.planes * slot.words, 0U);
        for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
            const auto words = value_plane(initial, plane);
            for (std::uint32_t word = 0U; word < slot.words; ++word) {
                arena_[slot.offset + plane * slot.words + word]
                    = word < words.size() ? words[word] : 0U;
            }
        }
        slot.edge_seen = edge_bit(initial);
        slot.user = user != nullptr;
        if (user != nullptr) {
            // Each driver's source starts at the drivers' initial value
            // (IEEE 1076-2019 14.7.5.2), in the resolver's order.
            const auto found = impl_.vhdl_driver_initial_values.find(signal);
            const auto codes = Impl::coerce_value_kind(
                found != impl_.vhdl_driver_initial_values.end()
                    ? found->second
                    : impl_.get_signal(signal).initial_value,
                ValueKind::logic9);
            for (const auto process : user->driving_mirror
                    ? user->driving_drivers : user->drivers) {
                slot.net_processes.push_back(process);
                const auto base = arena_.size();
                arena_.resize(base + 4U * slot.words, 0U);
                // A nettype's driver starts at the value the host holds for
                // it.
                const auto* host_record
                    = impl_.driver_values.at(signal).find(process);
                const auto* record = nettype ? host_record : nullptr;
                // A driver of a formal that shares the signal's storage
                // starts at the formal's default (IEEE 1076-2019 14.7.2).
                const auto own = record == nullptr
                    ? impl_.vhdl_driver_initials.find(
                          Impl::vhdl_driver_initial_key(signal, process))
                    : impl_.vhdl_driver_initials.end();
                const auto driver_codes = record != nullptr
                    ? Impl::coerce_value_kind(record->value, ValueKind::logic9)
                    : own != impl_.vhdl_driver_initials.end()
                    ? Impl::coerce_value_kind(own->second, ValueKind::logic9)
                    : codes;
                for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                    copy_bits(arena_.data() + base + plane * slot.words, 0U,
                        driver_codes.logic9_plane_words(plane), slot.width);
                }
                // A driver of some scalar subelements of a split formal of
                // std_logic or unresolved elements is no source of the
                // others (IEEE 1076-2019 14.7.3.2): code 1111 there, as a
                // nine-state slot's (resolve_nine_word); a two-plane
                // formal takes each element from the source that drives
                // it (resolve_user_slot). A formal with a resolution
                // function passes its drivers' values to the function's
                // program (resolve_user_slot), which never reads that code.
                if (user->driving_mirror && !user->driving_resolver
                    && host_record != nullptr
                    && host_record->scalar_regions) {
                    for (std::uint32_t bit = 0U; bit < slot.width; ++bit) {
                        if (std::ranges::any_of(*host_record->scalar_regions,
                                [bit](const Process::DriverRegion& region) {
                                    return region.whole
                                        || (bit >= region.offset
                                            && bit - region.offset
                                                < region.width);
                                })) {
                            continue;
                        }
                        for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                            arena_[base + plane * slot.words + bit / 64U]
                                |= std::uint64_t { 1 } << (bit % 64U);
                        }
                    }
                }
                if (support::trace_enabled(support::TraceChannel::kernel_plan)) {
                    support::trace(support::TraceChannel::kernel_plan,
                        "user row signal " + std::to_string(signal) + " driver "
                            + std::to_string(process) + " starts at "
                            + (record != nullptr ? "its host driver record"
                                : own != impl_.vhdl_driver_initials.end()
                                ? "its formal's default"
                                : "the drivers' initial value"));
                }
            }
            const auto block = arena_.size() - slot.offset;
            arena_.resize(slot.offset + 2U * block + 1U, 0U);
            std::copy_n(arena_.data() + slot.offset, block,
                arena_.data() + slot.offset + block);
        } else if (resolved) {
            // The sources follow the slot's planes (Slot::net_processes), at
            // the host's driver values: a VHDL port's driver at the port's
            // default, the net's own drivers at z.
            impl_.driver_values.at(signal).for_each_in_process_order(
                [&](const DriverRecord& record) {
                    if (support::trace_enabled(support::TraceChannel::kernel_plan)) {
                        // Whether the host record carries the per-driver
                        // initial value of a formal's driver (14.7.2).
                        const auto own = impl_.vhdl_driver_initials.find(
                            Impl::vhdl_driver_initial_key(signal, record.process));
                        support::trace(support::TraceChannel::kernel_plan,
                            "resolved row signal " + std::to_string(signal)
                                + " driver " + std::to_string(record.process)
                                + (own == impl_.vhdl_driver_initials.end()
                                    ? std::string { " starts at its host driver record" }
                                    : Impl::coerce_value_kind(own->second,
                                          impl_.get_signal(signal).value_kind)
                                            == record.value
                                    ? std::string { " starts at its host driver record, its formal's default" }
                                    : std::string { " starts at its host driver record, NOT its formal's default" }));
                    }
                    slot.net_processes.push_back(record.process);
                    const auto base = arena_.size();
                    arena_.resize(base + 4U * slot.words, 0U);
                    const auto codes
                        = Impl::coerce_value_kind(record.value, ValueKind::logic9);
                    for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                        copy_bits(arena_.data() + base + plane * slot.words, 0U,
                            codes.logic9_plane_words(plane), slot.width);
                    }
                    if (nine && record.scalar_regions) {
                        // The elements the driver's regions leave out have
                        // no source from it (the host resolves only the
                        // drivers of an element): code 1111.
                        const auto driven = [&](const std::uint32_t bit) {
                            return std::ranges::any_of(*record.scalar_regions,
                                [bit](const Process::DriverRegion& region) {
                                    return region.whole
                                        || (bit >= region.offset
                                            && bit - region.offset < region.width);
                                });
                        };
                        for (std::uint32_t bit = 0U; bit < slot.width; ++bit) {
                            if (driven(bit)) {
                                continue;
                            }
                            for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                                arena_[base + plane * slot.words + bit / 64U]
                                    |= std::uint64_t { 1 } << (bit % 64U);
                            }
                        }
                    }
                });
            // A dormant driver (a foreign architecture's placeholder before
            // a program created the driver, IEEE 1076-2019 20.4.2) is a
            // source of the plan's writer regions with no driver record: it
            // has no driver for any element (code 1111) until the host
            // registers it, whose write then reaches these planes.
            for (const auto& [process, dormant] : impl_.dormant_driver_regions) {
                if (dormant != signal) {
                    continue;
                }
                slot.net_processes.push_back(process);
                const auto base = arena_.size();
                arena_.resize(base + 4U * slot.words, 0U);
                for (std::uint32_t bit = 0U; bit < slot.width; ++bit) {
                    for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                        arena_[base + plane * slot.words + bit / 64U]
                            |= std::uint64_t { 1 } << (bit % 64U);
                    }
                }
            }
            // The next block starts as the current one, and the pending
            // flag after it is clear (Slot::net_processes).
            const auto block = arena_.size() - slot.offset;
            arena_.resize(slot.offset + 2U * block + 1U, 0U);
            std::copy_n(arena_.data() + slot.offset, block,
                arena_.data() + slot.offset + block);
        }
        slots_.push_back(std::move(slot));
        if (nine) {
            // The initial value is the resolution of the drivers' initial
            // values (IEEE 1076-2019 14.7.5.2), in both blocks.
            const auto index = static_cast<std::uint32_t>(slots_.size() - 1U);
            resolve_net_words(index, 0U, slots_[index].words - 1U);
            resolve_net_words(index, 0U, slots_[index].words - 1U, true);
            slots_[index].edge_seen = slot_edge_bit(index);
        }
    }
    for (const auto signal : spec.boundary_outputs) {
        if (signal >= signal_count || slot_of_signal_[signal] == no_slot) {
            throw std::invalid_argument(
                "static kernel output is not kernel-owned");
        }
        auto& slot = slots_[slot_of_signal_[signal]];
        slot.output = true;
        slot.published = static_cast<std::uint32_t>(published_.size());
        published_.insert(published_.end(), arena_.begin() + slot.offset,
            arena_.begin() + slot.offset + slot.planes * slot.words);
    }
    const auto owned_slot = [&](const SignalId signal) {
        if (signal >= signal_count || slot_of_signal_[signal] == no_slot) {
            throw std::invalid_argument(
                "static kernel alias storage is not kernel-owned");
        }
        return slot_of_signal_[signal];
    };
    family_of_signal_.assign(signal_count, no_slot);
    for (const auto& family_spec : spec.families) {
        if (family_spec.proxy >= signal_count
            || slot_of_signal_[family_spec.proxy] != no_slot
            || family_of_signal_[family_spec.proxy] != no_slot) {
            throw std::invalid_argument("static kernel proxy is invalid");
        }
        family_of_signal_[family_spec.proxy]
            = static_cast<std::uint32_t>(families_.size());
        Family family;
        family.proxy = family_spec.proxy;
        family.width = family_spec.width;
        for (const auto& leaf : family_spec.leaves) {
            family.leaves.push_back(
                { owned_slot(leaf.signal), leaf.offset, leaf.width });
        }
        families_.push_back(std::move(family));
    }
    container_of_object_.assign(impl_.container_objects.size(), no_container);
    for (const auto& container_spec : spec.containers) {
        const auto object = container_spec.object;
        if (object >= container_of_object_.size()
            || container_of_object_[object] != no_container) {
            throw std::invalid_argument(
                "static kernel owns an invalid container");
        }
        container_of_object_[object]
            = static_cast<std::uint32_t>(containers_.size());
        const auto& initial = impl_.get_container_object(object).initial_value;
        Container container;
        container.object = object;
        container.type = initial.type;
        container.count = static_cast<std::uint32_t>(initial.elements.size());
        container.storage = container_spec.storage;
        container.element_words = words_for(
            static_cast<std::uint32_t>(initial.type.element_width));
        if (container.storage == StaticKernelContainerStorage::element_signals) {
            if (container_spec.element_signals.size() != container.count) {
                throw std::invalid_argument(
                    "static kernel element aliases are incomplete");
            }
            for (const auto signal : container_spec.element_signals) {
                container.element_slots.push_back(owned_slot(signal));
            }
        } else if (container.storage == StaticKernelContainerStorage::dynamic) {
            // A queue, dynamic, associative or sparse array of the design
            // (IEEE 1800-2023 7.5-7.10) the planner gave the kernel.
            if (!static_kernel_detail::native_dynamic_type(initial.type)) {
                throw std::invalid_argument(
                    "static kernel dynamic container has another type");
            }
            container.count = 0U;
            container.element_words = 1U;
            container.dynamic_header = dynamic_headers_.add(
                static_kernel_detail::make_dynamic_header(initial.type));
            static_kernel_detail::assign_dynamic_value(
                dynamic_headers_[container.dynamic_header], initial);
        } else if (container.storage
            == StaticKernelContainerStorage::packed_signal) {
            container.packed_slot = owned_slot(container_spec.packed_signal);
            if (initial.type.element_kind == ContainerElementKind::Aggregate) {
                // A flat aggregate's leaves are the slot's fields
                // (DynOp::aggregate_unpack): every element's, in order, of
                // a variable's two-plane slot.
                if (slots_[container.packed_slot].planes != 2U
                    || slots_[container.packed_slot].resolved) {
                    throw std::invalid_argument(
                        "static kernel bridged aggregate slot is not a variable slot");
                }
                const auto widths = static_kernel_detail::aggregate_leaf_widths(initial.type);
                container.count = static_cast<std::uint32_t>(
                    static_kernel_detail::aggregate_element_count(initial.type));
                container.element_bits = std::accumulate(widths.begin(), widths.end(), 0U);
            }
            if (initial.type.element_kind != ContainerElementKind::Aggregate) {
                container.element_bits = static_cast<std::uint32_t>(container.type.element_width);
            }
            const auto element_width = container.element_bits;
            if (slots_[container.packed_slot].width != container.count * element_width) {
                throw std::invalid_argument(
                    "static kernel packed memory width is inconsistent");
            }
        } else {
            place_elements(container, initial);
        }
        containers_.push_back(std::move(container));
    }
    // Behavioral members own the fixed arrays they use directly (ContainerRead
    // and ContainerWrite without a design-memory binding; see the planner),
    // and the copies of design memories they write elements of: a binding
    // copies its memory into such storage, as the reference's does.
    std::vector<std::vector<std::pair<ContainerRegisterId, std::uint32_t>>>
        private_containers(spec.members.size());
    std::vector<std::vector<ContainerRegisterId>> copied_containers(
        spec.members.size());
    // Registers that alias the one object they load and store (no copy).
    std::vector<std::vector<ContainerRegisterId>> aliased_containers(
        spec.members.size());
    // Behavioral members hold other registers in reference format
    // (static_kernel_dynamic_container_registers): their initial values.
    std::vector<std::vector<std::pair<ContainerRegisterId, SharedContainerValue>>>
        dynamic_containers(spec.members.size());
    const bool profile_reasons = std::getenv("FSIM_PROFILE_KERNEL") != nullptr;
    std::vector<std::vector<std::uint8_t>> reference_reasons(
        profile_reasons ? spec.members.size() : 0U);
    std::vector<std::uint8_t> host_objects(container_of_object_.size(), 0U);
    for (std::size_t object = 0U; object < host_objects.size(); ++object) {
        host_objects[object] = container_of_object_[object] == no_container;
    }
    for (std::size_t index = 0U; index < spec.members.size(); ++index) {
        const auto& member_spec = spec.members[index];
        // The host stub takes the slot of the process it is shaped from;
        // that member runs the original program.
        const ProcessProgramView program = member_spec.process == spec.host
            ? ProcessProgramView { spec.host_original }
            : impl_.processes.program_view(member_spec.process);
        // A delta-mode VHDL member's container registers are kernel rank-1
        // arrays (the planner's static_kernel_shaped_containers_only, REPLAN
        // R7 S1c), held as a behavioral member's are.
        if (member_spec.kind != StaticKernelMemberKind::behavioral
            && (program.scheduling_domain() == ProcessSchedulingDomain::systemverilog
                || program.container_register_count() == 0U)) {
            continue;
        }
        const auto& operations = program.operations();
        std::vector<std::uint8_t> bound(program.container_register_count(), 0U);
        std::vector<std::uint8_t> used(program.container_register_count(), 0U);
        std::vector<std::uint8_t> written(program.container_register_count(), 0U);
        // The one object a register is read from and written back to (a
        // VHDL variable the member loads and stores whole: a protected
        // object's, a shared variable's, a heap's tables); kept_object
        // clears for a register read from or written to more than one, or
        // written back otherwise than blocking.
        std::vector<std::optional<ContainerRef>> bound_object(
            program.container_register_count());
        std::vector<std::uint8_t> written_back(program.container_register_count(), 0U);
        std::vector<std::uint8_t> kept_object(program.container_register_count(), 1U);
        // Register operands are body fields: no instance expansion needed.
        for (std::size_t op = 0U; op < operations.size(); ++op) {
            const auto& operation = operations[op];
            if (const auto* read = operation_get_if<ReadContainerObject>(&operation)) {
                if (read->destination < bound.size()) {
                    bound[read->destination] = 1U;
                    auto& object = bound_object[read->destination];
                    if (object && *object != read->object) {
                        kept_object[read->destination] = 0U;
                    }
                    object = read->object;
                }
            } else if (const auto* store_back
                = operation_get_if<WriteContainerObject>(&operation)) {
                if (store_back->source < bound.size()) {
                    written_back[store_back->source] = 1U;
                    const auto& object = bound_object[store_back->source];
                    if (store_back->nonblocking || store_back->transaction_signal
                        || (object && *object != store_back->object)) {
                        kept_object[store_back->source] = 0U;
                    }
                    if (!object) {
                        // Written back before (in operation order) any read:
                        // decided against the read below.
                        bound_object[store_back->source] = store_back->object;
                    }
                }
            } else if (const auto* load = operation_get_if<ContainerRead>(&operation)) {
                if (load->source < used.size()) {
                    used[load->source] = 1U;
                }
            } else if (const auto* store = operation_get_if<ContainerWrite>(&operation)) {
                if (store->target < used.size()) {
                    used[store->target] = 1U;
                    written[store->target] = 1U;
                }
            } else if (const auto* memory_load = operation_get_if<LoadMemory>(&operation)) {
                if (memory_load->target < used.size()) {
                    used[memory_load->target] = 1U;
                }
            } else if (const auto* binary = operation_get_if<FileBinaryRead>(&operation);
                       binary != nullptr
                       && binary->target_kind == FileBinaryTargetKind::container_register) {
                if (binary->target < used.size()) {
                    used[binary->target] = 1U;
                    written[binary->target] = 1U;
                }
            } else if (const auto* copy
                = operation_get_if<CopyContainerRegister>(&operation)) {
                if (copy->destination < used.size()) {
                    used[copy->destination] = 1U;
                }
                if (copy->source < used.size()) {
                    used[copy->source] = 1U;
                }
            }
        }
        const auto types = process_layout_detail::ProcessLayoutAccess::view(
            program.container_register_types());
        // A SystemVerilog member reaches a design object the kernel does not
        // hold through the host (the planner's host-access objects).
        const bool systemverilog
            = program.scheduling_domain() == ProcessSchedulingDomain::systemverilog;
        const auto dynamic = static_kernel_dynamic_container_registers(
            operations.size(),
            [&](const std::size_t op) -> const Operation& {
                return operations[op];
            },
            types, systemverilog ? &host_objects : nullptr,
            [&](const RegisterId reg) {
                return !systemverilog
                    && process_layout_detail::ProcessLayoutAccess::copy_at_or(
                           program.register_value_kinds(), reg, ValueKind::logic4)
                        != ValueKind::logic4;
            });
        if (profile_reasons) {
            // FSIM_PROFILE_KERNEL: the marking rule of each register.
            reference_reasons[index] = dynamic;
        }
        for (std::size_t id = 0U; id < dynamic.size(); ++id) {
            if (dynamic[id] != 0U) {
                dynamic_containers[index].emplace_back(
                    static_cast<ContainerRegisterId>(id),
                    impl_.default_container_register(types[id]));
            }
        }
        // A VHDL member's register read from one object and written back
        // only to it, blocking, is that object (IEEE 1076-2008 4.2.2.1,
        // 6.4.2.4: a variable is one object; a protected method's and a
        // heap's updates are the object's): it aliases the object's kernel
        // container, as a register only read from it does, rather than a
        // private copy written back whole (a copy per method call of a
        // growing heap table is quadratic). A SystemVerilog member keeps the
        // copy (an output argument copies out at return, IEEE 1800-2023
        // 13.5).
        // Only a design object's own arena or dynamic storage (no signal
        // readers to notify per element) named directly.
        const auto aliases_object = [&](const std::size_t id) {
            if (systemverilog || bound[id] == 0U || written_back[id] == 0U
                || kept_object[id] == 0U || !bound_object[id]
                || bound_object[id]->is_slot()) {
                return false;
            }
            const auto object = bound_object[id]->id();
            if (object >= container_of_object_.size()
                || container_of_object_[object] == no_container) {
                return false;
            }
            const auto storage = containers_[container_of_object_[object]].storage;
            return storage == StaticKernelContainerStorage::elements
                || storage == StaticKernelContainerStorage::dynamic;
        };
        for (std::size_t id = 0U; id < used.size(); ++id) {
            if (used[id] != 0U && written[id] != 0U && aliases_object(id)
                && id < types.size() && !(id < dynamic.size() && dynamic[id] != 0U)) {
                aliased_containers[index].push_back(static_cast<ContainerRegisterId>(id));
            }
            if (used[id] == 0U || (bound[id] != 0U && written[id] == 0U)
                || aliases_object(id)
                || id >= types.size()
                || (id < dynamic.size() && dynamic[id] != 0U)) {
                continue;
            }
            if (bound[id] != 0U) {
                copied_containers[index].push_back(static_cast<ContainerRegisterId>(id));
            }
            const auto initial = impl_.default_container_register(types[id]);
            Container container;
            container.object = no_container_object;
            container.type = initial->type;
            container.count = static_cast<std::uint32_t>(initial->elements.size());
            container.element_words = words_for(
                static_cast<std::uint32_t>(initial->type.element_width));
            place_elements(container, *initial);
            private_containers[index].emplace_back(
                static_cast<ContainerRegisterId>(id),
                static_cast<std::uint32_t>(containers_.size()));
            containers_.push_back(std::move(container));
        }
    }
    if (profile_) {
        // Kernel storage sizes (the arena's words, element storage by
        // container, the largest containers).
        std::size_t element_words = 0U;
        std::size_t object_words = 0U;
        std::vector<std::pair<std::size_t, std::uint32_t>> largest;
        for (std::uint32_t index = 0U; index < containers_.size(); ++index) {
            const auto& held = containers_[index];
            if (held.storage != StaticKernelContainerStorage::elements) {
                continue;
            }
            const auto words = std::size_t { held.element_stride() } * held.count;
            element_words += words;
            if (held.object != no_container_object) {
                object_words += words;
            }
            largest.emplace_back(words, index);
        }
        std::ranges::sort(largest, std::greater { });
        std::cerr << "fsim-kernel: storage arena_words=" << arena_.size()
                  << " element_words=" << element_words << " object_element_words="
                  << object_words << " containers=" << containers_.size() << '\n';
        for (std::size_t at = 0U; at < largest.size() && at < 5U; ++at) {
            const auto& held = containers_[largest[at].second];
            std::cerr << "fsim-kernel: storage container words=" << largest[at].first
                      << " count=" << held.count << " planes=" << held.element_planes
                      << " element_words=" << held.element_words << " object="
                      << (held.object != no_container_object
                                 ? impl_.get_container_object(held.object).name
                                 : std::string { "(register)" })
                      << '\n';
        }
    }
    build_container_info();
    build_references(spec);

    input_of_signal_.assign(signal_count, no_slot);
    const auto input_for = [&](const SignalId signal) -> Input& {
        if (input_of_signal_[signal] == no_slot) {
            input_of_signal_[signal] = static_cast<std::uint32_t>(inputs_.size());
            Input input;
            input.signal = signal;
            inputs_.push_back(std::move(input));
        }
        return inputs_[input_of_signal_[signal]];
    };
    // A behavioral wait's signal: kernel slots stay observable (never
    // silent), host signals become inputs.
    const auto waitable = [&](const SignalId signal, const EdgeKind edge) {
        if (signal >= signal_count) {
            throw std::invalid_argument(
                "static kernel behavioral wait targets an unsupported signal");
        }
        if (const auto family = family_of_signal_[signal];
            family != no_slot) {
            // An alias proxy has no edge; an any-change wait waits
            // on its leaves (wait_on).
            if (edge != EdgeKind::any) {
                throw std::invalid_argument(
                    "static kernel proxy edge wait is unsupported");
            }
            slot_waitable_.resize(slots_.size(), 0U);
            for (const auto& leaf : families_[family].leaves) {
                slot_waitable_[leaf.slot] = 1U;
            }
        } else if (const auto slot = slot_of_signal_[signal]; slot != no_slot) {
            // A transaction wait is woken by the slot's history
            // (build_histories, history_transaction).
            slot_waitable_.resize(slots_.size(), 0U);
            slot_waitable_[slot] = 1U;
        } else {
            (void)input_for(signal);
            const auto input = input_of_signal_[signal];
            if (edge == EdgeKind::transaction
                && std::ranges::find(transaction_inputs_, input)
                    == transaction_inputs_.end()) {
                transaction_inputs_.push_back(input);
            }
        }
    };

    const bool stage_profile = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    stage("slots");
    double expand_seconds = 0.0;
    std::size_t expanded_ops = 0U;
    std::unordered_set<const void*> distinct_bodies;
    members_.reserve(spec.members.size());
    // The programs of the update commit (Impl::vhdl_resolvers and
    // Impl::vhdl_conversion_drivers): a behavioral member among them is a
    // resolver member (run_resolver).
    std::unordered_set<ProcessId> resolver_processes;
    for (const auto& [signal, resolver] : impl_.vhdl_resolvers) {
        static_cast<void>(signal);
        resolver_processes.insert(resolver.process);
        resolver_outputs_.emplace(resolver.process, resolver.output);
        for (const auto& variant : resolver.variants) {
            resolver_processes.insert(variant.process);
            resolver_outputs_.emplace(variant.process, variant.output);
        }
        if (resolver.driving_resolver) {
            resolver_processes.insert(resolver.driving_resolver->process);
            resolver_outputs_.emplace(resolver.driving_resolver->process,
                resolver.driving_resolver->output);
        }
    }
    for (const auto& [signal, drivers] : impl_.vhdl_conversion_drivers) {
        static_cast<void>(signal);
        for (const auto& driver : drivers) {
            resolver_processes.insert(driver.program);
            resolver_outputs_.emplace(driver.program, driver.output);
        }
    }
    const bool keep_names = profile_ || trace_
        || std::getenv("FSIM_KERNEL_DUMP") != nullptr;
    // Each member's own state is built on the --jobs threads (phase A); what
    // members share (indices, slots, inputs, the host's region) is recorded
    // after, in member order (phase B). A phase-A failure is raised where the
    // serial loop raised it, after the shared records made before it.
    struct BuiltMember {
        Member member;
        std::exception_ptr failure;
        // 1: before the conversion check passed, 2: after it.
        std::uint8_t failure_stage { 1U };
        bool named_disable { };
        double expand_seconds { };
    };
    const auto member_count = spec.members.size();
    std::vector<BuiltMember> built_members(member_count);
    const auto program_of = [&](const StaticKernelMemberSpec& member_spec) {
        return member_spec.process == spec.host
            ? ProcessProgramView { spec.host_original }
            : impl_.processes.program_view(member_spec.process);
    };
    std::vector<Operation> expand_scratch(
        support::parallel_workers(member_count, 16U));
    support::parallel_for(member_count,
        [&](const std::size_t worker, const std::size_t position) {
        const auto& member_spec = spec.members[position];
        const ProcessProgramView program = program_of(member_spec);
        auto& built = built_members[position];
        auto& member = built.member;
        auto& scratch = expand_scratch[worker];
        member.process = member_spec.process;
        member.kind = member_spec.kind;
        member.lazy = member_spec.lazy;
        member.collapse = member_spec.collapse;
        member.first_delta = member_spec.first_delta;
        try {
            if (member.collapse) {
                // Plain kernel slots; no_slot for anything else, which makes
                // plan_delta_collapse drop the member, except an input on the
                // host (a signal nothing writes, which the planner allows).
                const auto plain_slot = [&](const SignalId signal) {
                    return signal < signal_count && family_of_signal_[signal] == no_slot
                        ? slot_of_signal_[signal] : no_slot;
                };
                for (const auto& sensitivity : member_spec.sensitivity) {
                    const auto slot = plain_slot(sensitivity.signal);
                    if (slot != no_slot || sensitivity.signal >= signal_count
                        || family_of_signal_[sensitivity.signal] != no_slot) {
                        member.collapse_inputs.push_back(slot);
                    }
                }
                for (const auto& region : program.driver_regions()) {
                    member.collapse_outputs.push_back(plain_slot(region.signal));
                }
            }
            // A lazy member never starts and joins no partition: only
            // materialize runs it.
            member.run_at_start = member_spec.run_at_start && !member.lazy;
            member.start_late = member_spec.start_late;
            member.after_procedures = program.startup_phase()
                == ProcessStartupPhase::after_procedures;
            member.final_block = program.final();
            member.start_waiting = member.kind == StaticKernelMemberKind::behavioral
                && member_spec.start_waiting;
            // A postponed VHDL process resumes in the postponed region list,
            // the end of the time step (IEEE 1076-2019 11.3, 14.7.5.3).
            member.phase = process_execution_phase(
                program.observed(), program.reactive(), program.postponed());
            member.package_startup
                = startup_initializer_phase(program.startup_phase());
            member.partition_key = member.lazy ? no_slot : member_spec.partition;
            member.body_begin = member_spec.body_begin;
            member.prologue_end = member_spec.body_begin;
            member.body_end = member_spec.body_end;
            member.exit_alt = member_spec.exit_alt;
            member.vhdl = vhdl_ && (!mixed_ || member_spec.vhdl);
            member.vhdl_2019 = member.vhdl && program.language_standard() == "2019";
            member.fresh = member.vhdl && member_spec.run_at_start;
            // Registers of another kind than Logic4 (VHDL values, and a
            // SystemVerilog process's that hold them across a mixed-language
            // port) take each value in their kind, as the reference's do
            // (Impl::register_value_kind).
            if (const auto& kinds = program.register_value_kinds();
                member.vhdl
                || std::ranges::any_of(kinds, [](const ValueKind kind) {
                       return kind != ValueKind::logic4;
                   })) {
                member.register_kinds.assign(kinds.begin(), kinds.end());
                member.register_kinds.resize(program.register_count(),
                    ValueKind::logic4);
            }
            const auto& operations = program.operations();
            const auto expand_started = stage_profile ? std::chrono::steady_clock::now()
                                                      : std::chrono::steady_clock::time_point { };
            // A body operation that needs no instance fields copies once,
            // straight from the shared body (expanded_ref returns it). The
            // points only the execution probes use stay out of a kernel
            // that does not run them, whose code is then that of a program
            // without them.
            const auto stripped = copy_member_operations(
                operations, spec.debug_points, member.edit_operations(), scratch,
                member.stripped_origin);
            if (!stripped.empty()) {
                member.body_begin = stripped_pc(stripped, member.body_begin);
                member.prologue_end = member.body_begin;
                member.body_end = stripped_pc(stripped, member.body_end);
                member.exit_alt = stripped_pc(stripped, member.exit_alt);
            }
            member.body_identity = operations.body_identity();
            if (const auto target = member_spec.conversion_target;
                target != std::numeric_limits<SignalId>::max()) {
                // A port-association conversion's resolver program (IEEE
                // 1076-2008 14.7.3.3): each halt ends a pass with the output
                // register as the formal's effective value
                // (Interpreter::Impl::run_vhdl_resolver), so it becomes a jump
                // to the formal's write, followed by a wait and the loop jump: a
                // combinational member's shape. The host no longer runs it.
                const auto resolver = impl_.vhdl_resolvers.find(target);
                if (resolver == impl_.vhdl_resolvers.end()
                    || resolver->second.process != member.process
                    || target >= signal_count || slot_of_signal_[target] == no_slot
                    || member.body_begin != 0U
                    || member.body_end != member.operations().size() + 1U) {
                    throw std::invalid_argument(
                        "static kernel conversion does not fit its signal");
                }
                rewrite_conversion(member, target, resolver->second.output);
                member.conversion = true;
            }
            built.failure_stage = 2U;
            if (!member.vhdl && member.kind == StaticKernelMemberKind::behavioral) {
                bool fork = false;
                bool push = false;
                for (const auto& operation : member.operations()) {
                    fork = fork || operation_holds<Fork>(operation);
                    push = push || operation_holds<CallableFramePush>(operation);
                }
                member.thread_contexts = fork && push
                    && static_kernel_fork_holds_suspended_frame(
                        operations, operations.size());
                member.isolated_forks = std::ranges::any_of(member.operations(),
                    [](const Operation& operation) {
                        const auto* fork = operation_get_if<Fork>(&operation);
                        return fork != nullptr && fork->isolate_register_frame;
                    });
                built.named_disable = std::ranges::any_of(member.operations(),
                    [](const Operation& operation) {
                        const auto* disable = operation_get_if<DisableBlock>(&operation);
                        return disable != nullptr && !disable->scopes.empty();
                    });
                member.assertion = (!member.vhdl && member.phase != SchedulerPhase::active)
                    || std::ranges::any_of(member.operations(),
                        [](const Operation& operation) {
                            return static_kernel_assertion_operation(operation);
                        });
            }
            if (stage_profile) {
                built.expand_seconds = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - expand_started).count();
            }
            if (member.body_end > member.operations().size()
                || member.body_begin > (member.vhdl ? member.operations().size()
                                                    : member.body_end)) {
                throw std::invalid_argument("static kernel member body is invalid");
            }
            // A SystemVerilog member's calls run expanded in its body, as the
            // planner admitted them (static_kernel_inline_calls).
            if (!member.vhdl
                && (member.kind == StaticKernelMemberKind::combinational
                    || member.kind == StaticKernelMemberKind::sequential)
                && std::any_of(member.operations().begin() + member.body_begin,
                    member.operations().begin() + member.body_end,
                    [](const Operation& operation) {
                        return operation_holds<Call>(operation);
                    })) {
                const bool wait_first = member.exit_alt == 0U;
                auto inlined = static_kernel_inline_calls(member.operations(),
                    wait_first ? 0U : member.body_end,
                    wait_first ? member.body_end : member.exit_alt);
                if (!inlined) {
                    throw std::invalid_argument(
                        "static kernel member calls cannot be expanded");
                }
                member.replace_operations(std::move(inlined->operations));
                member.inlined_calls = true;
                member.body_begin = inlined->body_begin;
                member.prologue_end = inlined->body_begin;
                member.body_end = inlined->body_end;
                member.exit_alt = inlined->exit_alt;
            }
            member.registers.assign(program.register_count(), PackedLogic4 { });
            member.container_registers.assign(
                program.container_register_count(), no_container);
            for (const auto& [id, container] : private_containers[position]) {
                member.container_registers[id] = container;
            }
            if (profile_reasons && position < reference_reasons.size()) {
                profile_reference_reasons_.resize(members_.size() + 1U);
                profile_reference_reasons_[members_.size()] = reference_reasons[position];
            }
            if (!dynamic_containers[position].empty()) {
                member.dynamic_containers.assign(
                    program.container_register_count(), nullptr);
                for (auto& [id, value] : dynamic_containers[position]) {
                    member.dynamic_containers[id] = std::move(value);
                }
            }
            if (!copied_containers[position].empty()) {
                member.copy_storage.assign(
                    program.container_register_count(), no_container);
                for (const auto id : copied_containers[position]) {
                    member.copy_storage[id] = member.container_registers[id];
                }
            }
            if (!aliased_containers[position].empty()) {
                member.object_aliases.assign(program.container_register_count(), 0U);
                for (const auto id : aliased_containers[position]) {
                    member.object_aliases[id] = 1U;
                }
            }
            for (const auto& operation : member.operations()) {
                const auto* push = operation_get_if<CallableFramePush>(&operation);
                if (push != nullptr
                    && std::ranges::any_of(push->containers,
                        [&](const ContainerRegisterId id) {
                            return id < member.container_registers.size()
                                && member.container_registers[id] != no_container;
                        })) {
                    member.private_frame_identities.push_back(push->identity);
                }
            }
            std::ranges::sort(member.private_frame_identities);
            member.private_frame_identities.erase(
                std::ranges::unique(member.private_frame_identities).begin(),
                member.private_frame_identities.end());
        } catch (...) {
            built.failure = std::current_exception();
        }
    }, 16U);
    for (std::size_t position = 0U; position < member_count; ++position) {
        const auto& member_spec = spec.members[position];
        const ProcessProgramView program = program_of(member_spec);
        auto& built = built_members[position];
        auto& member = built.member;
        if (member.process == spec.host
            && !(vhdl_ && (!mixed_ || member_spec.vhdl))
            && member.phase != SchedulerPhase::active) {
            impl_.static_kernel_region_host = member.process;
            impl_.static_kernel_region_host_phase = member.phase;
        }
        if (program.program_owner() && !program.final()) {
            member.program_owner = program.program_owner();
            program_members_[*member.program_owner].push_back(
                static_cast<std::uint32_t>(members_.size()));
        }
        if (member.package_startup) {
            startup_members_.push_back({ member.process,
                static_cast<std::uint32_t>(members_.size()),
                program.startup_order() });
        }
        member.resolver = member.kind == StaticKernelMemberKind::behavioral
            && resolver_processes.contains(member.process);
        if (member.resolver) {
            resolver_members_.emplace(member.process,
                static_cast<std::uint32_t>(members_.size()));
        }
        if (member.kind == StaticKernelMemberKind::behavioral
            && program.switch_source() && !program.switch_bidirectional()) {
            switch_members_.emplace(member.process,
                static_cast<std::uint32_t>(members_.size()));
        }
        if (built.failure && built.failure_stage == 1U) {
            std::rethrow_exception(built.failure);
        }
        if (member.conversion) {
            conversion_members_.push_back(static_cast<std::uint32_t>(members_.size()));
        }
        named_disable_ = named_disable_ || built.named_disable;
        if (stage_profile) {
            const auto& operations = program.operations();
            expand_seconds += built.expand_seconds;
            distinct_bodies.insert(operations.body_identity());
            expanded_ops += operations.size();
        }
        if (built.failure) {
            std::rethrow_exception(built.failure);
        }
        if (keep_names) {
            profile_names_.push_back(program.name());
        }
        const auto index = static_cast<std::uint32_t>(members_.size());
        const bool behavioral
            = member.kind == StaticKernelMemberKind::behavioral;
        if (behavioral) {
            // Threads wait on these signals dynamically: kernel slots stay
            // observable (never silent), host signals become inputs.
            behavioral_ = true;
            vhdl_threads_ = vhdl_threads_ || member.vhdl;
            member.strings.assign(program.string_register_count(), KernelString { });
            member.wait_sensitivity = member_spec.sensitivity;
            for (const auto& entry : member.wait_sensitivity) {
                waitable(entry.signal, entry.edge);
            }
            for (const auto& operation : member.operations()) {
                if (const auto* wait = operation_get_if<WaitOn>(&operation)) {
                    for (std::size_t entry = 0U; entry < wait->signals.size(); ++entry) {
                        waitable(wait->signals[entry].id(), wait->edges.empty()
                            ? EdgeKind::any : wait->edges[entry]);
                    }
                } else if (const auto* element
                           = operation_get_if<EventArrayElement>(&operation);
                           element != nullptr
                           && element->operation == EventArrayOperation::wait) {
                    for (const auto signal : signal_ids(element->elements)) {
                        waitable(signal, EdgeKind::any);
                    }
                }
            }
        }
        if (member.lazy) {
            // Nothing wakes it; its sensitivity names every slot it reads.
            for (const auto& sensitivity : member_spec.sensitivity) {
                if (sensitivity.signal >= signal_count) {
                    throw std::invalid_argument(
                        "static kernel sensitivity is invalid");
                }
                if (const auto family = family_of_signal_[sensitivity.signal];
                    family != no_slot) {
                    for (const auto& leaf : families_[family].leaves) {
                        member.lazy_inputs.push_back(leaf.slot);
                    }
                } else if (const auto slot = slot_of_signal_[sensitivity.signal];
                           slot != no_slot) {
                    member.lazy_inputs.push_back(slot);
                }
            }
        }
        for (const auto& sensitivity : behavioral || member.lazy
                 ? std::span<const Sensitivity> { }
                 : std::span<const Sensitivity> { member_spec.sensitivity }) {
            if (sensitivity.signal >= signal_count) {
                throw std::invalid_argument(
                    "static kernel sensitivity is invalid");
            }
            const auto slot = slot_of_signal_[sensitivity.signal];
            if (const auto family = family_of_signal_[sensitivity.signal];
                family != no_slot) {
                if (sensitivity.edge != EdgeKind::any) {
                    throw std::invalid_argument(
                        "static kernel proxy edge sensitivity is unsupported");
                }
                const auto begin = sensitivity.offset;
                const auto end = sensitivity.width == 0U
                    ? families_[family].width
                    : sensitivity.offset + sensitivity.width;
                for (const auto& leaf : families_[family].leaves) {
                    const auto low = std::max(begin, leaf.offset);
                    const auto high = std::min(end, leaf.offset + leaf.width);
                    if (low < high) {
                        slots_[leaf.slot].readers.push_back({ index,
                            low - leaf.offset,
                            low == leaf.offset && high == leaf.offset + leaf.width
                                ? 0U : high - low });
                    }
                }
                continue;
            }
            if (sensitivity.edge == EdgeKind::posedge
                || sensitivity.edge == EdgeKind::negedge
                || sensitivity.edge == EdgeKind::rising
                || sensitivity.edge == EdgeKind::falling) {
                const EdgeReader reader { index, sensitivity.edge };
                if (slot != no_slot) {
                    slots_[slot].edges.push_back(reader);
                } else {
                    input_for(sensitivity.signal).edges.push_back(reader);
                }
            } else if (sensitivity.edge == EdgeKind::any) {
                const Reader reader { index, sensitivity.offset,
                    sensitivity.width };
                if (slot != no_slot) {
                    slots_[slot].readers.push_back(reader);
                } else {
                    input_for(sensitivity.signal).readers.push_back(reader);
                }
            } else {
                throw std::invalid_argument(
                    "static kernel sensitivity edge is unsupported");
            }
        }
        for (const auto& region : program.driver_regions()) {
            if (member.vhdl || region.signal >= signal_count) {
                continue;
            }
            if (member.lazy) {
                if (const auto family = family_of_signal_[region.signal];
                    family != no_slot) {
                    for (const auto& leaf : families_[family].leaves) {
                        slots_[leaf.slot].lazy_writers.push_back(index);
                    }
                } else if (const auto slot = slot_of_signal_[region.signal];
                           slot != no_slot) {
                    slots_[slot].lazy_writers.push_back(index);
                }
            }
            const auto slot = slot_of_signal_[region.signal];
            if (slot == no_slot) {
                continue;
            }
            const auto width = slots_[slot].width;
            slots_[slot].writers.push_back({ member.process,
                region.whole ? 0U : static_cast<std::uint32_t>(region.offset),
                region.whole ? width : static_cast<std::uint32_t>(region.width) });
        }
        members_.push_back(std::move(member));
    }
    const auto scheduled_members = static_cast<std::uint32_t>(members_.size());
    add_subprogram_members(keep_names);
    share_slot_bound_program_heaps(spec);
    // A program's wait (gate BF P1) waits on its signals as a thread of
    // the invoking member does.
    // A wait on a contextual program's slot waits on every actual the slot
    // may bind (REPLAN R3 step 4c).
    for (auto index = scheduled_members; index < members_.size(); ++index) {
        const auto& member = members_[index];
        const auto& operations = member.operations();
        for (std::uint32_t at = 0U; at < operations.size(); ++at) {
            const auto* wait = operation_get_if<WaitOn>(&operations[at]);
            if (wait == nullptr) {
                continue;
            }
            const auto slots = member.wait_slots.find(at);
            for (std::size_t entry = 0U; entry < wait->signals.size(); ++entry) {
                const auto edge = wait->edges.empty() ? EdgeKind::any : wait->edges[entry];
                waitable(wait->signals[entry].id(), edge);
                const auto slot = slots != member.wait_slots.end()
                    ? slots->second[entry] : no_slot;
                if (slot != no_slot && slot < member.slot_actuals.size()) {
                    for (const auto actual : member.slot_actuals[slot]) {
                        waitable(actual, edge);
                    }
                }
            }
        }
    }
    stage("member_loop");
    member_process_.reserve(members_.size());
    for (const auto& member : members_) {
        member_process_.push_back(member.process);
    }
    {
        // A partition runs all of its members on any trigger of the
        // partition. That is unobservable only for a member that is the sole
        // writer of what it writes: running it again writes its own values
        // again. A member sharing written bits with another process (two
        // always_comb blocks assigning one variable, a host signal with
        // several drivers) would overwrite the other's later value although
        // none of its own events occurred (IEEE 1800-2023 9.4.2), so it runs
        // alone. Processes writing disjoint bit ranges of one vector (one
        // continuous assignment per bit) each rewrite only their own bits.
        struct Region {
            std::uint64_t begin { };
            std::uint64_t end { };
            ProcessId process { };
        };
        std::vector<std::vector<Region>> regions(signal_count);
        const auto note = [&](const ProcessProgramView& program,
                              const ProcessId process) {
            if (!program.valid()) {
                return;
            }
            for (const auto& region : program.driver_regions()) {
                if (region.signal >= signal_count) {
                    continue;
                }
                regions[region.signal].push_back(region.whole
                        ? Region { 0U, std::numeric_limits<std::uint64_t>::max(),
                              process }
                        : Region { region.offset,
                              std::uint64_t { region.offset } + region.width,
                              process });
            }
        };
        for (ProcessId process = 0U; process < impl_.processes.size(); ++process) {
            note(process == spec.host ? ProcessProgramView { spec.host_original }
                                      : impl_.processes.program_view(process),
                process);
        }
        // A sweep in offset order: a region starting below the furthest end
        // reached so far overlaps an earlier region, shared when the region
        // reaching furthest belongs to another process (one that overlaps
        // only a same-process region was already compared to the others).
        std::vector<std::uint8_t> shared(signal_count, 0U);
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            auto& list = regions[signal];
            if (list.size() < 2U) {
                continue;
            }
            std::ranges::sort(list, { }, &Region::begin);
            auto reach = list.front().end;
            auto reach_process = list.front().process;
            for (std::size_t at = 1U; at < list.size(); ++at) {
                const auto& region = list[at];
                if (region.begin < reach && region.process != reach_process) {
                    shared[signal] = 1U;
                    break;
                }
                if (region.end > reach) {
                    reach = region.end;
                    reach_process = region.process;
                }
            }
        }
        for (auto& member : members_) {
            if (member.partition_key == no_slot) {
                continue;
            }
            const ProcessProgramView program = member.process == spec.host
                ? ProcessProgramView { spec.host_original }
                : impl_.processes.program_view(member.process);
            if (std::ranges::any_of(program.driver_regions(),
                    [&](const auto& region) {
                        return region.signal < signal_count
                            && shared[region.signal] != 0U;
                    })) {
                member.partition_key = no_slot;
            }
        }
    }
    stage("sharing");
    fast_runs_.assign(members_.size(), FastRun { });
    for (const auto& region : spec.writer_regions) {
        if (region.signal < signal_count
            && slot_of_signal_[region.signal] != no_slot) {
            auto& slot = slots_[slot_of_signal_[region.signal]];
            slot.writers.push_back({ region.process, region.offset,
                region.width == 0U ? slot.width : region.width });
        }
    }
    {
        // A slot written by VHDL members publishes in the generic domain.
        std::vector<std::uint8_t> vhdl_process(impl_.processes.size(), 0U);
        for (const auto& member : members_) {
            if (member.vhdl && member.process < vhdl_process.size()) {
                vhdl_process[member.process] = 1U;
            }
        }
        for (auto& slot : slots_) {
            slot.vhdl_written = vhdl_ && !mixed_;
            for (const auto& writer : slot.writers) {
                if (writer.process < vhdl_process.size()
                    && vhdl_process[writer.process] != 0U) {
                    slot.vhdl_written = true;
                }
            }
        }
    }
    // Scratch for the offset-ordered copy of each slot's writers.
    decltype(Slot::writers) ordered_writers;
    for (auto& slot : slots_) {
        classify_writers(slot, ordered_writers);
    }
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        // Every writer of a resolved slot has its source.
        if (slots_[index].resolved) {
            for (const auto& writer : slots_[index].writers) {
                (void)net_source_index(index, writer.process);
            }
        }
    }

    stage("writers");
    // Mirrors: narrow host signals members read become arena slots that
    // scan_inputs refreshes, so compiled reads are plain loads. A signal a
    // member writes immediately on the host is not mirrored.
    mirror_of_signal_.assign(signal_count, no_slot);
    if (std::getenv("FSIM_KERNEL_NO_MIRRORS") == nullptr) {
        std::vector<std::uint8_t> read(signal_count, 0U);
        std::vector<std::uint8_t> blocking(signal_count, 0U);
        for (const auto& member : members_) {
            for (const auto& operation : member.operations()) {
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, ReadSignal>) {
                        if (op.signal.id() < signal_count) {
                            read[op.signal.id()] = 1U;
                        }
                    } else if constexpr (std::is_same_v<T, WriteBlocking>
                        || std::is_same_v<T, WriteBlockingSlice>
                        || std::is_same_v<T, WriteBlockingDynamicSlice>
                        || std::is_same_v<T, WriteBlockingDynamicPartSlice>) {
                        if (op.signal.id() < signal_count) {
                            blocking[op.signal.id()] = 1U;
                        }
                    }
                }, operation);
            }
        }
        for (SignalId signal = 0U; signal < signal_count; ++signal) {
            if (read[signal] == 0U || blocking[signal] != 0U || owned(signal)) {
                continue;
            }
            const auto& info = impl_.get_signal(signal);
            const auto width = static_cast<std::uint32_t>(info.initial_value.width());
            // Real, shortreal, realtime and time payloads mirror as their
            // plain bits; a chandle is a host handle.
            if (width == 0U || info.systemverilog_scalar == SystemVerilogScalarKind::Chandle) {
                continue;
            }
            // Wide mirrors are read in place by narrow selections.
            Slot slot;
            slot.signal = signal;
            slot.width = width;
            slot.words = (width + 63U) / 64U;
            slot.planes = vhdl_ && info.value_kind == ValueKind::logic9 ? 4U : 2U;
            slot.offset = static_cast<std::uint32_t>(arena_.size());
            slot.mirror = true;
            arena_.resize(arena_.size() + slot.planes * slot.words, 0U);
            mirror_of_signal_[signal] = static_cast<std::uint32_t>(slots_.size());
            input_for(signal).mirror = mirror_of_signal_[signal];
            slots_.push_back(std::move(slot));
        }
    }

    stage("mirrors");
    plan_conversions_and_wires(spec);

    stage("wiring");
    // Level combinational members: writer before reader, cycles last.
    const auto count = members_.size();
    std::vector<std::vector<std::uint32_t>> successors(count);
    std::unordered_map<SignalId, std::vector<std::uint32_t>> signal_writers;
    // A combinational member may read more than it is sensitive to (`@(d iff
    // enable)`, an incomplete event list): only its sensitivity wakes it, but
    // it runs after the members that settle everything it reads.
    std::vector<std::vector<std::uint32_t>> slot_readers(slots_.size());
    for (std::uint32_t index = 0U; index < count; ++index) {
        if (members_[index].kind != StaticKernelMemberKind::combinational) {
            continue;
        }
        for (const auto& operation : members_[index].operations()) {
            const auto* read = operation_get_if<ReadSignal>(&operation);
            if (read == nullptr || read->signal.id() >= signal_count) {
                continue;
            }
            const auto add = [&](const std::uint32_t slot) {
                auto& readers = slot_readers[slot];
                if (readers.empty() || readers.back() != index) {
                    readers.push_back(index);
                }
            };
            if (slot_of_signal_[read->signal.id()] != no_slot) {
                add(slot_of_signal_[read->signal.id()]);
            } else if (family_of_signal_[read->signal.id()] != no_slot) {
                for (const auto& leaf :
                    families_[family_of_signal_[read->signal.id()]].leaves) {
                    add(leaf.slot);
                }
            }
        }
    }
    for (std::uint32_t index = 0U; index < count; ++index) {
        const auto& member = members_[index];
        if (member.kind != StaticKernelMemberKind::combinational) {
            continue;
        }
        std::vector<std::uint32_t> written;
        std::vector<std::uint32_t> updated;
        std::vector<SignalId> assigned;
        for (const auto& operation : member.operations()) {
            // A write in the NBA region lands after the Active region has
            // drained, so it orders nothing within a pass: its readers wake
            // when the commit changes the slot.
            bool deferred = false;
            bool update = false;
            const auto signal = visit_operation([&deferred, &update](const auto& op)
                -> std::optional<SignalId> {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteBlockingDynamicPartSlice>) {
                    return op.signal.id();
                } else if constexpr (std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteUpdateDynamicSlice>
                    || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                    deferred = op.domain == SignalUpdateDomain::systemverilog_nba;
                    update = op.domain == SignalUpdateDomain::systemverilog_active;
                    return op.signal.id();
                } else {
                    return std::nullopt;
                }
            }, operation);
            if (signal && *signal < signal_count) {
                if (!deferred) {
                    assigned.push_back(*signal);
                    auto& writers = signal_writers[*signal];
                    if (writers.empty() || writers.back() != index) {
                        writers.push_back(index);
                    }
                }
                if (slot_of_signal_[*signal] != no_slot) {
                    if (deferred) {
                        slots_[slot_of_signal_[*signal]].deferred_write = true;
                    } else {
                        written.push_back(slot_of_signal_[*signal]);
                        if (update) {
                            updated.push_back(slot_of_signal_[*signal]);
                        }
                    }
                } else if (family_of_signal_[*signal] != no_slot) {
                    for (const auto& leaf :
                        families_[family_of_signal_[*signal]].leaves) {
                        if (deferred) {
                            slots_[leaf.slot].deferred_write = true;
                        } else {
                            written.push_back(leaf.slot);
                            if (update) {
                                updated.push_back(leaf.slot);
                            }
                        }
                    }
                }
            }
        }
        std::ranges::sort(assigned);
        members_[index].rewrites_signal
            = std::ranges::adjacent_find(assigned) != assigned.end();
        std::ranges::sort(written);
        written.erase(std::unique(written.begin(), written.end()),
            written.end());
        // An Active-region update to a slot the member reads wakes the member
        // again once it suspends (IEEE 1800-2023 10.3.2, 4.4.2.2): assign
        // a = ~a. The successor edges leave such self-edges out.
        members_[index].wakes_itself = std::ranges::any_of(updated,
            [&](const std::uint32_t slot) {
                return std::ranges::any_of(slots_[slot].readers,
                           [&](const auto& reader) {
                               return reader.member == index;
                           })
                    || std::ranges::find(slot_readers[slot], index)
                        != slot_readers[slot].end();
            });
        for (const auto slot : written) {
            for (const auto& reader : slots_[slot].readers) {
                if (reader.member != index
                    && members_[reader.member].kind
                        == StaticKernelMemberKind::combinational) {
                    successors[index].push_back(reader.member);
                }
            }
            for (const auto reader : slot_readers[slot]) {
                if (reader != index) {
                    successors[index].push_back(reader);
                }
            }
        }
    }
    // Members assigning the same variable run in process order, the order
    // the host scheduler gives processes woken together, so the last writer
    // is the reference's (IEEE 1800-2023 4.7 leaves it unspecified).
    // Host signals the kernel writes and reads back: writer before reader.
    std::unordered_map<SignalId, std::vector<std::uint32_t>> host_readers;
    for (std::uint32_t index = 0U; index < count; ++index) {
        if (members_[index].kind != StaticKernelMemberKind::combinational) {
            continue;
        }
        for (const auto& operation : members_[index].operations()) {
            const auto* read = operation_get_if<ReadSignal>(&operation);
            if (read != nullptr && read->signal.id() < signal_count
                && slot_of_signal_[read->signal.id()] == no_slot
                && family_of_signal_[read->signal.id()] == no_slot
                && signal_writers.contains(read->signal.id())) {
                auto& readers = host_readers[read->signal.id()];
                if (readers.empty() || readers.back() != index) {
                    readers.push_back(index);
                }
            }
        }
    }
    for (const auto& [signal, readers] : host_readers) {
        for (const auto writer : signal_writers[signal]) {
            for (const auto reader : readers) {
                if (reader != writer) {
                    successors[writer].push_back(reader);
                }
            }
        }
    }
    for (auto& [signal, writers] : signal_writers) {
        std::ranges::sort(writers, { }, [&](const std::uint32_t member) {
            return members_[member].process;
        });
        for (std::size_t position = 1U; position < writers.size(); ++position) {
            successors[writers[position - 1U]].push_back(writers[position]);
        }
    }
    {
        // One edge per (member, successor), first occurrence kept: the
        // component search, level and partition passes all ignore edge
        // multiplicity, and the edge order they walk is unchanged.
        std::vector<std::uint32_t> seen_from(count, no_slot);
        for (std::uint32_t index = 0U; index < count; ++index) {
            auto& list = successors[index];
            std::size_t kept = 0U;
            for (const auto successor : list) {
                if (seen_from[successor] != index) {
                    seen_from[successor] = index;
                    list[kept++] = successor;
                }
            }
            list.resize(kept);
        }
        const auto levels = condensed_levels(successors);
        for (std::uint32_t index = 0U; index < count; ++index) {
            members_[index].level = levels.level[index];
        }
        if (profile_) {
            std::cerr << "fsim-kernel: levels=" << levels.count
                      << " cyclic_members=" << levels.cyclic << '\n';
        }
    }
    if (stage_profile) {
        std::cerr << "fsim-profile: static-kernel-members expand_ms=" << expand_seconds * 1000.0
                  << " ops=" << expanded_ops << " distinct_bodies=" << distinct_bodies.size()
                  << " members=" << spec.members.size() << '\n';
    }
    stage("levels");
    // The histories, and 'LAST_VALUE as a read, before the members compile.
    build_histories();
    // The sampled state the members' inline loads address (16.5.1).
    plan_sampled_state();
    if (std::getenv("FSIM_STATIC_KERNEL_GENERIC") == nullptr) {
        restored_specializations_ = std::move(spec.specializations);
        recorded_specializations_ = std::move(spec.record_specializations);
        restored_bodies_ = std::move(spec.compiled_bodies);
        if (!restored_bodies_ && spec.load_compiled_bodies) {
            restored_bodies_ = spec.load_compiled_bodies();
        }
        // Recorded only when none were restored (a normal run records what
        // it builds: REPLAN C2).
        if (!restored_bodies_) {
            recorded_bodies_ = std::move(spec.record_compiled_bodies);
        }
        // A kernel with a member the run's first activation compiles (a
        // combinational or sequential member's template is due at its first
        // run under the default FSIM_STATIC_KERNEL_LAZY_RUNS) expects the
        // generator: it loads while the members compile (Q-C4-4 step 2).
        // Behavioral templates wait for enough interpreted work, which a
        // short testbench never does: those alone load nothing early.
        if (spec.codegen && std::getenv("FSIM_STATIC_KERNEL_GENERIC") == nullptr) {
            const char* runs = std::getenv("FSIM_STATIC_KERNEL_LAZY_RUNS");
            const bool first_run_compiles = runs == nullptr
                || std::strtoul(runs, nullptr, 10) <= 1U;
            if (first_run_compiles
                && std::ranges::any_of(members_, [](const Member& member) {
                       return member.kind == StaticKernelMemberKind::combinational
                           || member.kind == StaticKernelMemberKind::sequential;
                   })) {
                spec.codegen->preload();
            }
        }
        compile_members();
        // Members now hold their queues and dynamic arrays as kernel
        // containers (storage dynamic).
        build_container_info();
        // Only compile_members reads these; the images are payload-sized.
        restored_specializations_.reset();
        restored_bodies_.reset();
        stage("compile");
        // VHDL members defer their writes and are not partitioned.
        if ((!vhdl_ || mixed_)
            && std::getenv("FSIM_STATIC_KERNEL_NO_PARTITIONS") == nullptr) {
            build_partitions(successors);
        }
        stage("partitions");
    }
    plan_dpi_sites();
}

void Interpreter::Impl::StaticKernel::classify_writers(Slot& slot,
    std::vector<WriterRegion>& ordered_writers)
{
    if (slot.writers.size() == 1U) {
        slot.last_writer = slot.writers.front().process;
        slot.tracks_writer = false;
        return;
    }
    ordered_writers.assign(slot.writers.begin(), slot.writers.end());
    std::ranges::sort(ordered_writers, [](const auto& left, const auto& right) {
        return left.offset < right.offset;
    });
    for (std::size_t index = 1U; index < ordered_writers.size(); ++index) {
        if (ordered_writers[index - 1U].offset
                + ordered_writers[index - 1U].width
            > ordered_writers[index].offset) {
            slot.disjoint_writers = false;
        }
    }
    // Writers the plan does not know (procedural writes to a variable)
    // are tracked as they write.
    slot.tracks_writer = true;
    if (!slot.writers.empty()) {
        slot.last_writer = slot.writers.front().process;
        slot.tracks_writer = !slot.disjoint_writers
            && !std::ranges::all_of(slot.writers, [&](const auto& writer) {
                   return writer.process == slot.last_writer;
               });
    }
}

void Interpreter::Impl::StaticKernel::plan_dpi_sites()
{
    // Operation positions are final here: the image restores them, and a
    // call's position is its site's index in the member's table.
    for (auto& member : members_) {
        const auto& operations = std::as_const(member).operations();
        for (std::size_t pc = 0U; pc < operations.size(); ++pc) {
            const auto* call = operation_get_if<ClassStaticMethodCall>(&operations[pc]);
            if (call == nullptr
                || call->call_kind == StaticCallKind::class_method) {
                continue;
            }
            if (member.dpi_site_at.empty()) {
                member.dpi_site_at.assign(operations.size(), no_slot);
            }
            member.dpi_site_at[pc] = static_cast<std::uint32_t>(dpi_sites_.size());
            dpi_sites_.push_back(plan_dpi_site(*call));
        }
    }
}

void Interpreter::Impl::StaticKernel::bind_dpi_sites()
{
    dpi_bound_.assign(dpi_sites_.size(), DpiBinding { });
    if (!impl_.dpi_site_hooks.bind_plan) {
        return;
    }
    for (std::uint32_t site = 0U; site < dpi_sites_.size(); ++site) {
        (void)dpi_binding(site);
    }
}

Interpreter::Impl::StaticKernel::DpiBinding&
Interpreter::Impl::StaticKernel::dpi_binding(const std::uint32_t site)
{
    if (dpi_bound_.size() != dpi_sites_.size()) {
        dpi_bound_.resize(dpi_sites_.size());
    }
    auto& binding = dpi_bound_[site];
    if (!binding.resolved && impl_.dpi_site_hooks.bind_plan) {
        binding.resolved = true;
        try {
            binding.site = dpi_sites_[site].call_kind
                    == StaticCallKind::dpi_import
                ? impl_.dpi_site_hooks.bind_plan(dpi_sites_[site])
                : nullptr;
            binding.planned = binding.site != nullptr
                && impl_.dpi_site_hooks.planned
                && impl_.dpi_site_hooks.planned(binding.site);
        } catch (const std::exception&) {
            // No implementation: the generic call reports it when it runs.
            binding.site = nullptr;
        }
    }
    return binding;
}

void Interpreter::Impl::StaticKernel::build_container_info()
{
    // Native memory access (SystemVerilog): element slots or one packed
    // slot, one-word Logic4 elements. compile_members runs it again once
    // members hold their queues and dynamic arrays as kernel containers.
    container_info_.clear();
    container_elements_.clear();
    container_info_.reserve(containers_.size());
    std::vector<std::size_t> element_begin;
    for (const auto& container : containers_) {
        const auto& type = container.type;
        StaticKernelContainerInfo info;
        if (container.storage == StaticKernelContainerStorage::dynamic) {
            // A restored kernel image recreates the headers in order: each
            // queue or dynamic array starts empty (IEEE 1800-2023 7.5, 7.10).
            if (container.dynamic_header == dynamic_headers_.size()) {
                static_cast<void>(dynamic_headers_.add(
                    static_kernel_detail::make_dynamic_header(type)));
            }
            if (container.dynamic_header >= dynamic_headers_.size()) {
                throw std::logic_error {
                    "static kernel dynamic container has no header" };
            }
            info.storage = 4U;
            info.elements = reinterpret_cast<const std::uint32_t*>(
                &dynamic_headers_[container.dynamic_header]);
            info.element_width = static_cast<std::uint32_t>(type.element_width);
            element_begin.push_back(container_elements_.size());
            container_info_.push_back(info);
            continue;
        }
        if (container.storage == StaticKernelContainerStorage::strings) {
            // Member::strings keeps its elements in place from the member's
            // build on (strings are assigned, never added or removed); each
            // is a StaticKernelString header (KernelString).
            if (container.string_member >= members_.size()) {
                throw std::logic_error { "static kernel string file has no member" };
            }
            info.storage = 5U;
            info.elements = reinterpret_cast<const std::uint32_t*>(
                members_[container.string_member].strings.data());
            element_begin.push_back(container_elements_.size());
            container_info_.push_back(info);
            continue;
        }
        // Arrays of packed or scalar elements, VHDL members' too (as in a
        // mixed design; owner 12-15: generated code reaches elements in
        // place, a runtime helper is a slow path). Elements of one word may
        // be signals or a packed slot; kernel-held elements may be wider
        // (two planes of element_words words each).
        const bool element_shape = type.fixed && !type.associative
            && (type.element_kind == ContainerElementKind::Packed
                || type.element_kind == ContainerElementKind::Scalar);
        const bool shape = element_shape && container.element_words == 1U;
        element_begin.push_back(container_elements_.size());
        if (shape
            && container.storage == StaticKernelContainerStorage::element_signals
            && std::ranges::all_of(container.element_slots,
                [&](const std::uint32_t slot) {
                    return slots_[slot].words == 1U && slots_[slot].planes == 2U;
                })) {
            info.storage = 1U;
            for (const auto slot : container.element_slots) {
                container_elements_.push_back(slots_[slot].offset);
                container_elements_.push_back(slot);
            }
        } else if (shape
            && container.storage == StaticKernelContainerStorage::packed_signal
            && slots_[container.packed_slot].planes == 2U) {
            const auto& slot = slots_[container.packed_slot];
            info.storage = 2U;
            info.slot = container.packed_slot;
            info.packed_offset = slot.offset;
            info.packed_words = slot.words;
            info.packed_width = slot.width;
        } else if (type.element_kind == ContainerElementKind::Aggregate
            && container.storage == StaticKernelContainerStorage::packed_signal
            && slots_[container.packed_slot].planes == 2U) {
            // A flat aggregate the host bridges to the slot: its leaves are
            // the slot's fields (DynOp::aggregate_unpack, aggregate_pack).
            const auto& slot = slots_[container.packed_slot];
            info.storage = 2U;
            info.slot = container.packed_slot;
            info.packed_offset = slot.offset;
            info.packed_words = slot.words;
            info.packed_width = slot.width;
        } else if (element_shape && container.element_words >= 1U
            && container.storage == StaticKernelContainerStorage::elements) {
            // Kernel-held elements: nothing observes them, so native code
            // also writes them in place (packed_words words per plane).
            info.storage = 3U;
            info.packed_offset = container.element_offset;
            info.packed_words = container.element_words;
            // An element's words (planes x packed_words), and flag bit 4:
            // nine-valued elements with their 'U' and weak planes.
            info.reserved = container.element_stride();
        }
        info.count = container.count;
        info.left = type.index_left;
        info.low = std::min(type.index_left, type.index_right);
        info.high = std::max(type.index_left, type.index_right);
        info.element_width = type.element_kind == ContainerElementKind::Aggregate
                && container.storage == StaticKernelContainerStorage::packed_signal
            ? container.element_bits
            : static_cast<std::uint32_t>(type.element_width);
        const Word unknown = type.two_state
            ? Word { }
            : kernel_word::all_x(info.element_width);
        info.unknown_a = unknown.a;
        info.unknown_b = unknown.b;
        info.flags = (type.two_state ? 1U : 0U)
            | (type.index_left >= type.index_right ? 2U : 0U)
            | (container.storage == StaticKernelContainerStorage::elements
                    && container.element_planes == 4U
                ? 16U : 0U);
        container_info_.push_back(info);
    }
    for (std::size_t index = 0U; index < container_info_.size(); ++index) {
        if (container_info_[index].storage == 1U) {
            container_info_[index].elements
                = container_elements_.data() + element_begin[index];
        }
    }
}

void Interpreter::Impl::StaticKernel::rewrite_conversion(Member& member,
    const SignalId target, const RegisterId output)
{
    auto& operations = member.edit_operations();
    const auto write = static_cast<InstructionIndex>(operations.size());
    for (auto& operation : operations) {
        if (operation_holds<Halt>(operation)) {
            operation = Operation { Jump { write } };
        }
    }
    operations.emplace_back(WriteUpdate { SignalRef::direct(target), output,
        SignalUpdateDomain::generic });
    operations.emplace_back(WaitSensitivity { });
    operations.emplace_back(Jump { 0U });
    member.body_identity = nullptr;
}

void Interpreter::Impl::StaticKernel::plan_conversions_and_wires(
    const StaticKernelRuntimeSpec& spec)
{
    const auto signal_count = impl_.signals.size();
    // A conversion driver program that is the kernel's first member is its
    // host: the scheduler runs the host stub in its place
    // (ElaboratedDesign::create_interpreter), and its own program is the
    // host's original.
    const auto program_view = [&](const ProcessId process) {
        return is_host(process) && host_program_
            ? ProcessProgramView { *host_program_ }
            : impl_.processes.program_view(process);
    };
    // Conversions: each source slot runs its conversion members in the
    // order the host queues the formals it converts (its dependents list);
    // the host resolves none of them again.
    if (!conversion_members_.empty()) {
        slot_conversions_.assign(slots_.size(), { });
        conversion_queued_.assign(members_.size(), 0U);
        std::unordered_map<SignalId, std::uint32_t> member_of_target;
        for (const auto index : conversion_members_) {
            const auto& write = operation_get<WriteUpdate>(
                members_[index].operations()[members_[index].body_end - 1U]);
            member_of_target.emplace(write.signal.id(), index);
        }
        std::vector<SignalId> sources;
        for (const auto& [target, index] : member_of_target) {
            const auto& resolver = impl_.vhdl_resolvers.at(target);
            sources.insert(sources.end(), resolver.sources.begin(),
                resolver.sources.end());
        }
        std::ranges::sort(sources);
        sources.erase(std::ranges::unique(sources).begin(), sources.end());
        for (const auto source : sources) {
            if (source >= signal_count || slot_of_signal_[source] == no_slot) {
                throw std::invalid_argument(
                    "static kernel conversion source is not a kernel slot");
            }
            auto& dependents = impl_.vhdl_conversion_dependents[source];
            for (const auto target : dependents) {
                if (const auto found = member_of_target.find(target);
                    found != member_of_target.end()) {
                    slot_conversions_[slot_of_signal_[source]].push_back(found->second);
                }
            }
            std::erase_if(dependents, [&](const SignalId target) {
                return member_of_target.contains(target);
            });
        }
        for (const auto& [target, index] : member_of_target) {
            impl_.vhdl_resolvers.erase(target);
        }
    }
    // The driving-value mirrors of the split inout formals (their resolvers
    // lose the link as they are wired below).
    std::unordered_set<SignalId> mirrors;
    for (const auto& [formal, resolver] : impl_.vhdl_resolvers) {
        static_cast<void>(formal);
        if (resolver.driving_mirror) {
            mirrors.insert(*resolver.driving_mirror);
        }
    }
    // Wired formals: an owned signal whose host resolver is a pure-routing
    // program over an owned source (static_kernel_wiring) is driven by the
    // kernel from now on; the host does not resolve it again.
    for (const auto signal : spec.owned_signals) {
        const auto resolver = impl_.vhdl_resolvers.find(signal);
        if (resolver == impl_.vhdl_resolvers.end()
            || resolver->second.sources.size() != 1U
            || !resolver->second.drivers.empty()
            || (!resolver->second.driving_mirror
                && !resolver->second.variants.empty())
            || (resolver->second.driving_mirror
                && (*resolver->second.driving_mirror >= signal_count
                    || slot_of_signal_[*resolver->second.driving_mirror]
                        == no_slot))
            || resolver->second.process >= impl_.processes.size()) {
            continue;
        }
        const auto source = resolver->second.sources.front();
        // A program that is not pure routing, run by the kernel as a
        // resolver member, is a conversion function or type conversion of
        // the source (IEEE 1076-2019 6.5.7.1): the wire carries its result.
        // A resolver member that is the kernel's first member is its host:
        // its program is the host's original, not the scheduler's stub.
        const auto wire = static_kernel_wiring(
            program_view(resolver->second.process).operations(),
            resolver->second.output, [&](const SignalId id) {
                return static_cast<std::uint64_t>(
                    impl_.get_signal(id).initial_value.width());
            });
        const bool convert = !wire && resolver_members_.contains(resolver->second.process)
            && (resolver->second.driving_mirror || mirrors.contains(source));
        if ((!convert && (!wire || wire->source != source))
            || source >= signal_count || slot_of_signal_[source] == no_slot) {
            continue;
        }
        const auto& from = slots_[slot_of_signal_[source]];
        const auto& to = slots_[slot_of_signal_[signal]];
        if (convert ? false
                    : (from.planes != to.planes || to.width != wire->width
                          || wire->offset + wire->width > from.width)) {
            throw std::invalid_argument(
                "static kernel wiring does not fit its signals (a resolved "
                "formal's wire: planes " + std::to_string(from.planes) + "/"
                + std::to_string(to.planes) + ", width "
                + std::to_string(wire->width) + "/"
                + std::to_string(to.width) + ")");
        }
        if (support::trace_enabled(support::TraceChannel::kernel_plan)) {
            support::trace(support::TraceChannel::kernel_plan,
                "wired formal signal " + std::to_string(signal) + " from "
                    + std::to_string(source) + " by "
                    + (convert ? "its conversion member " : "a wire of resolver ")
                    + std::to_string(resolver->second.process)
                    + (is_host(resolver->second.process)
                            ? " (the host: its original program)" : ""));
        }
        if (convert) {
            wires_.push_back({ slot_of_signal_[source], slot_of_signal_[signal],
                0U, to.width, 0U, std::numeric_limits<std::uint32_t>::max(),
                resolver->second.process, resolver->second.output });
        } else {
            wires_.push_back({ slot_of_signal_[source], slot_of_signal_[signal],
                wire->offset, wire->width, 0U });
        }
        auto& dependents = impl_.vhdl_conversion_dependents[source];
        if (!resolver->second.driving_mirror) {
            std::erase(dependents, signal);
        }
        if (const auto mirror = resolver->second.driving_mirror) {
            // An inout formal split into its effective value (this wire)
            // and its driving value, which its own drivers give the mirror
            // (IEEE 1076-2019 14.7.3.2, 14.7.3.3).
            auto& formal = slots_[slot_of_signal_[signal]];
            formal.driving_slot = slot_of_signal_[*mirror];
            slots_[formal.driving_slot].split_mirror = true;
            // The update phase resolves a split formal's drivers into its
            // mirror and follows what the mirror feeds (commit_round).
            has_source_wires_ = true;
            // The host's copy of the formal has the wiring's program as its
            // one driver (its effective value is the actual's).
            formal.writers.assign(1U,
                WriterRegion { resolver->second.process, 0U, formal.width });
            formal.disjoint_writers = true;
            if (resolver->second.driving_resolver
                && !resolver->second.driving_drivers.empty()) {
                split_programs_.emplace(slot_of_signal_[signal],
                    *resolver->second.driving_resolver);
            } else if (!resolver->second.driving_drivers.empty()) {
                // A std_logic formal: the kernel resolves its sources
                // natively (resolve_user_slot).
                has_native_splits_ = true;
            } else {
                // No driver: the driving value is the formal's default
                // (IEEE 1076-2019 6.5.2, 14.7.3.2).
                const auto found = impl_.vhdl_driver_initial_values.find(signal);
                store_slot_bits(formal.driving_slot,
                    Impl::coerce_value_kind(
                        found != impl_.vhdl_driver_initial_values.end()
                            ? found->second
                            : impl_.get_signal(signal).initial_value,
                        slots_[formal.driving_slot].planes == 4U
                            ? ValueKind::logic9 : ValueKind::logic4),
                    0U);
            }
        }
        if (resolver->second.driving_mirror) {
            // The host's copy of the formal holds its effective value only,
            // the conversion of its actual's host copy in the host's update
            // commit (the kernel publishes the actual, not the formal); the
            // kernel's resolution of its drivers is the mirror's.
            impl_.signals[signal].resolution = ResolutionKind::none;
            // (driving_resolver stays: its program is a kernel resolver
            // member, and the formal's mirror is the kernel's.)
            resolver->second.driving_mirror.reset();
            continue;
        }
        impl_.vhdl_resolvers.erase(resolver);
    }
    // Wired actual parts: an owned signal whose conversion drivers are
    // pure-routing programs over owned output formals (the planner owns it
    // only then) is driven part by part by the kernel; the host runs none of
    // them again.
    for (const auto signal : spec.owned_signals) {
        const auto found = impl_.vhdl_conversion_drivers.find(signal);
        if (found == impl_.vhdl_conversion_drivers.end()) {
            continue;
        }
        for (const auto& driver : found->second) {
            // A driver program the kernel runs as a resolver member is a
            // conversion of its one source (IEEE 1076-2019 6.5.7.1): the
            // part of the actual it drives is its stub's driver region.
            std::optional<StaticKernelWiring> wire = driver.sources.size() == 1U
                    && driver.program < impl_.processes.size()
                ? static_kernel_wiring(
                      program_view(driver.program).operations(),
                      driver.output, [&](const SignalId id) {
                          return static_cast<std::uint64_t>(
                              impl_.get_signal(id).initial_value.width());
                      })
                : std::nullopt;
            // The target takes the converted value as the source of the
            // conversion driver's process: a user-resolved actual, or a
            // std_logic one the kernel resolves over several sources.
            const bool row_target = slot_of_signal_[signal] != no_slot
                && ((slots_[slot_of_signal_[signal]].user
                        && impl_.vhdl_resolvers.contains(signal))
                    || (slots_[slot_of_signal_[signal]].resolved
                        && slots_[slot_of_signal_[signal]].nine()
                        && !impl_.vhdl_resolvers.contains(signal)));
            // A std_logic actual the kernel resolves natively takes the
            // conversion's result whatever its number of sources, as the
            // planner owns it (native_feed): with this one source alone its
            // slot keeps no rows, and the result is its value.
            const auto& target_signal = impl_.get_signal(signal);
            const bool native_target = slot_of_signal_[signal] != no_slot
                && !impl_.vhdl_resolvers.contains(signal)
                && target_signal.resolution == ResolutionKind::std_logic
                && target_signal.value_kind == ValueKind::logic9;
            const bool convert = !wire && driver.sources.size() == 1U
                && driver.program < impl_.processes.size()
                && resolver_members_.contains(driver.program)
                && (row_target || native_target
                    || mirrors.contains(driver.sources.front()));
            if (convert) {
                std::uint32_t width = static_cast<std::uint32_t>(
                    impl_.get_signal(signal).initial_value.width());
                if (driver.offset && driver.stub < impl_.processes.size()) {
                    for (const auto& region : impl_.processes
                             .program_view(driver.stub).driver_regions()) {
                        if (region.signal == signal && !region.whole
                            && region.offset == *driver.offset) {
                            width = region.width;
                        }
                    }
                }
                wire = StaticKernelWiring { driver.sources.front(), 0U, width };
            }
            const auto source = wire ? wire->source : SignalId { };
            const auto target_offset = driver.offset.value_or(0U);
            // A user-resolved actual takes the converted value as the source
            // of the conversion driver's process (Wire::target_source); so
            // does a std_logic actual the kernel resolves over several
            // sources.
            const bool source_row = row_target;
            const char* const unfit = !wire ? "its program is not a wiring"
                : source != driver.sources.front()
                    ? "its program reads another signal"
                : source >= signal_count || slot_of_signal_[source] == no_slot
                    ? "its source is not a kernel signal"
                : impl_.vhdl_resolvers.contains(signal) && !source_row
                    ? "the actual's resolution is the host's"
                    : nullptr;
            if (unfit != nullptr) {
                throw std::invalid_argument(
                    std::string { "static kernel wiring does not fit its "
                                  "signals (an actual part's driver: " }
                    + unfit + ")");
            }
            const auto& from = slots_[slot_of_signal_[source]];
            const auto& to = slots_[slot_of_signal_[signal]];
            if ((!convert && (from.planes != to.planes
                                 || wire->offset + wire->width > from.width))
                || target_offset + wire->width > to.width
                || (!driver.offset && wire->width != to.width)) {
                throw std::invalid_argument(
                    "static kernel wiring does not fit its signals (an actual "
                    "part: planes " + std::to_string(from.planes) + "/"
                    + std::to_string(to.planes) + ", width "
                    + std::to_string(wire->width) + " at "
                    + std::to_string(target_offset) + "/"
                    + std::to_string(to.width) + ", converted "
                    + std::to_string(convert ? 1 : 0) + ")");
            }
            wires_.push_back({ slot_of_signal_[source], slot_of_signal_[signal],
                wire->offset, wire->width,
                static_cast<std::uint32_t>(target_offset),
                source_row
                    ? net_source_index(slot_of_signal_[signal], driver.stub)
                    : std::numeric_limits<std::uint32_t>::max(),
                convert ? driver.program : std::numeric_limits<ProcessId>::max(),
                convert ? driver.output : RegisterId { } });
            has_source_wires_ = has_source_wires_ || source_row;
            std::erase(impl_.vhdl_conversion_dependents[source], signal);
        }
        impl_.vhdl_conversion_drivers.erase(found);
    }
    std::ranges::stable_sort(wires_, {}, &Wire::source);
    slot_wires_.assign(slots_.size(), { 0U, 0U });
    for (std::uint32_t index = 0U; index < wires_.size();) {
        auto end = index;
        while (end < wires_.size() && wires_[end].source == wires_[index].source) {
            ++end;
        }
        slot_wires_[wires_[index].source] = { index, end };
        index = end;
    }
    // The depth of each split formal below the slot of the actual that is
    // resolved (a formal's actual may itself be a split formal), by its
    // effective-value wire: the update phase resolves the deeper first.
    for (bool again = true; again;) {
        again = false;
        for (const auto& wire : wires_) {
            if (wire.target_source == std::numeric_limits<std::uint32_t>::max()
                && slots_[wire.target].driving_slot != no_slot
                && slots_[wire.target].level != slots_[wire.source].level + 1U) {
                slots_[wire.target].level = slots_[wire.source].level + 1U;
                again = true;
            }
        }
    }
    // A mirror takes the level of its formal (the order its changes reach
    // the host in).
    for (const auto& slot : slots_) {
        if (slot.driving_slot != no_slot) {
            slots_[slot.driving_slot].level = slot.level;
        }
    }
    // A wired formal starts at its source's initial value (IEEE 1076-2008
    // 14.7.5.2); wires chain, so repeat until the values settle. This runs
    // before any activation, so a value deposited on the formal before the
    // first cycle (a VHPI start-of-simulation callback) is kept.
    // A conversion wire runs its program, which the kernel's own start
    // (settle_splits) does once the members are built.
    for (const auto& wire : wires_) {
        has_convert_wires_ = has_convert_wires_
            || wire.convert != std::numeric_limits<ProcessId>::max();
    }
    for (std::size_t pass = 0U; pass <= wires_.size(); ++pass) {
        bool changed = false;
        for (const auto& wire : wires_) {
            if (wire.convert == std::numeric_limits<ProcessId>::max()) {
                changed = copy_wire(wire) || changed;
            }
        }
        if (!changed) {
            break;
        }
    }
}

void Interpreter::Impl::StaticKernel::sample_unknown_census()
{
    auto& census = unknown_census_;
    const auto now = kernel_now();
    if (census.last_time == now) {
        return;
    }
    census.last_time = now;
    if (census.steps++ % census.stride != 0U) {
        return;
    }
    const auto slot_count = slots_.size();
    if (census.memory_slot.empty()) {
        census.memory_slot.assign(slot_count, 0U);
        for (std::uint32_t index = 0U; index < containers_.size(); ++index) {
            const auto& container = containers_[index];
            for (const auto slot : container.element_slots) {
                census.memory_slot[slot] = 1U;
            }
            if (container.packed_slot != no_slot) {
                census.memory_slot[container.packed_slot] = 1U;
            }
            if (container.storage == StaticKernelContainerStorage::elements) {
                census.element_container.insert(
                    census.element_container.end(), container.count, index);
            }
        }
        census.unknown.assign(slot_count + census.element_container.size(), 0U);
        census.last_unknown.assign(census.unknown.size(), 0U);
    }
    ++census.samples;
    bool scalar_known = true;
    bool memory_known = true;
    const auto mark = [&](const std::size_t entry, const bool memory) {
        ++census.unknown[entry];
        census.last_unknown[entry] = census.samples;
        (memory ? memory_known : scalar_known) = false;
    };
    for (std::size_t index = 0U; index < slot_count; ++index) {
        const auto& slot = slots_[index];
        const auto* words = arena_.data() + slot.offset;
        bool unknown = false;
        for (std::uint32_t word = 0U; word < slot.words && !unknown; ++word) {
            const auto bits = slot.width - 64U * word;
            const auto mask = bits >= 64U ? ~std::uint64_t { 0 }
                                          : (std::uint64_t { 1 } << bits) - 1U;
            if (slot.planes == 4U) {
                // Strong '0' and '1' are codes 2 and 3: plane 1 set, planes
                // 2 and 3 clear.
                unknown = ((~words[slot.words + word] | words[2U * slot.words + word]
                               | words[3U * slot.words + word])
                              & mask)
                    != 0U;
            } else {
                unknown = (words[slot.words + word] & mask) != 0U;
            }
        }
        if (unknown) {
            mark(index, census.memory_slot[index] != 0U);
            census.unknown_scalar_sum += census.memory_slot[index] == 0U ? 1U : 0U;
        }
    }
    std::size_t entry = slot_count;
    for (const auto& container : containers_) {
        if (container.storage != StaticKernelContainerStorage::elements) {
            continue;
        }
        for (std::uint32_t element = 0U; element < container.count; ++element, ++entry) {
            const auto base = container.element_offset + container.element_stride() * element;
            for (std::uint32_t word = 0U; word < container.element_words; ++word) {
                if (arena_[base + container.element_words + word] != 0U) {
                    mark(entry, true);
                    break;
                }
            }
        }
    }
    census.zero_scalar += scalar_known ? 1U : 0U;
    census.zero_memory += memory_known ? 1U : 0U;
    census.zero_all += scalar_known && memory_known ? 1U : 0U;
}

void Interpreter::Impl::StaticKernel::report_unknown_census() const
{
    const auto& census = unknown_census_;
    if (census.samples == 0U) {
        return;
    }
    // Persistent entries are unknown in the last sample. The design has
    // settled once every other entry is known for good: the samples after
    // that see only persistent entries unknown.
    const auto slot_count = slots_.size();
    std::uint64_t settled_scalar = 0U;
    std::uint64_t settled_all = 0U;
    std::uint64_t persistent_scalar = 0U;
    std::uint64_t persistent_memory_slots = 0U;
    std::uint64_t persistent_elements = 0U;
    std::uint64_t unknown_ever = 0U;
    std::vector<std::pair<std::uint64_t, std::size_t>> persistent;
    for (std::size_t entry = 0U; entry < census.unknown.size(); ++entry) {
        if (census.unknown[entry] == 0U) {
            continue;
        }
        ++unknown_ever;
        const bool memory = entry >= slot_count || census.memory_slot[entry] != 0U;
        if (census.last_unknown[entry] == census.samples) {
            if (entry >= slot_count) {
                ++persistent_elements;
            } else if (memory) {
                ++persistent_memory_slots;
            } else {
                ++persistent_scalar;
                persistent.emplace_back(census.unknown[entry], entry);
            }
            continue;
        }
        settled_all = std::max(settled_all, census.last_unknown[entry]);
        if (!memory) {
            settled_scalar = std::max(settled_scalar, census.last_unknown[entry]);
        }
    }
    std::cerr << "fsim-kernel: unknown-census steps=" << census.steps
              << " samples=" << census.samples << " slots=" << slot_count
              << " kernel_elements=" << census.element_container.size()
              << " unknown_ever=" << unknown_ever
              << " zero_scalar=" << census.zero_scalar
              << " zero_memory=" << census.zero_memory
              << " zero_all=" << census.zero_all
              << " persistent_scalar=" << persistent_scalar
              << " persistent_memory_slots=" << persistent_memory_slots
              << " persistent_elements=" << persistent_elements
              << " settled_scalar_sample=" << settled_scalar
              << " settled_all_sample=" << settled_all << '\n';
    // Non-container slots by the share of samples they were unknown in, and
    // the transient ones unknown latest.
    std::array<std::uint64_t, 6> share { };
    std::vector<std::pair<std::uint64_t, std::size_t>> transient;
    for (std::size_t slot = 0U; slot < slot_count; ++slot) {
        if (census.memory_slot[slot] != 0U) {
            continue;
        }
        const auto count = census.unknown[slot];
        const auto bucket = count == 0U ? 0U
            : count == census.samples ? 5U
            : count * 100U <= census.samples ? 1U
            : count * 10U <= census.samples ? 2U
            : count * 2U <= census.samples ? 3U
            : 4U;
        ++share[bucket];
        if (count != 0U && census.last_unknown[slot] != census.samples) {
            transient.emplace_back(census.last_unknown[slot], slot);
        }
    }
    std::cerr << "fsim-kernel: unknown-census scalar mean_unknown="
              << census.unknown_scalar_sum / census.samples << " never=" << share[0]
              << " le1pct=" << share[1] << " le10pct=" << share[2]
              << " le50pct=" << share[3] << " gt50pct=" << share[4]
              << " always=" << share[5] << '\n';
    std::ranges::sort(transient, std::greater<> { });
    for (std::size_t rank = 0U; rank < transient.size() && rank < 20U; ++rank) {
        const auto slot = transient[rank].second;
        std::cerr << "fsim-kernel: unknown-census transient last=" << transient[rank].first
                  << " samples=" << census.unknown[slot] << " width=" << slots_[slot].width
                  << ' ' << impl_.get_signal_cold(slots_[slot].signal).name << '\n';
    }
    std::ranges::sort(persistent, std::greater<> { });
    for (std::size_t rank = 0U; rank < persistent.size() && rank < 40U; ++rank) {
        const auto slot = persistent[rank].second;
        std::cerr << "fsim-kernel: unknown-census persistent samples="
                  << persistent[rank].first << " width=" << slots_[slot].width
                  << " planes=" << slots_[slot].planes << ' '
                  << impl_.get_signal_cold(slots_[slot].signal).name << '\n';
    }
}

std::size_t Interpreter::Impl::StaticKernel::member_register_hash(
    const std::uint32_t index) const
{
    const auto& member = members_[index];
    std::size_t hash = std::hash<std::string_view> { }(std::string_view {
        reinterpret_cast<const char*>(member.registers.data()),
        member.registers.size() * sizeof(PackedLogic4) });
    if (member.compiled) {
        const auto& registers = member.compiled->registers;
        hash ^= std::hash<std::string_view> { }(std::string_view {
                    reinterpret_cast<const char*>(registers.data()),
                    registers.size() * sizeof(registers.front()) })
            * 31U;
    }
    return hash;
}

void Interpreter::Impl::StaticKernel::report_body_touch() const
{
    // Members (processes / subprogram programs) whose register files changed
    // since the kernel was built, and the body + operation bytes of the
    // others (an estimate: a member that ran may leave its registers as
    // they were).
    std::array<std::uint64_t, 4> count { };
    std::array<std::uint64_t, 4> bytes { };
    for (std::uint32_t index = 0U;
         index < body_touch_probe_.size() && index < members_.size(); ++index) {
        const auto& probe = body_touch_probe_[index];
        const bool touched = member_register_hash(index) != probe.hash;
        const auto at = (probe.subprogram ? 2U : 0U) + (touched ? 1U : 0U);
        ++count[at];
        bytes[at] += probe.bytes;
    }
    std::cerr << "fsim-profile: static-kernel-body-touch processes untouched=" << count[0]
              << " bytes=" << bytes[0] << " touched=" << count[1] << " bytes=" << bytes[1]
              << " programs untouched=" << count[2] << " bytes=" << bytes[2]
              << " touched=" << count[3] << " bytes=" << bytes[3] << '\n';
    // Program members by program: the members beyond a program's first
    // (one per invoking process for a driving program) and their parts.
    std::unordered_map<std::uint32_t, std::uint32_t> per_program;
    std::array<std::uint64_t, 4> all_parts { };
    std::array<std::uint64_t, 4> extra_parts { };
    std::uint64_t extra_members { };
    std::uint64_t registers { };
    std::uint64_t referenced { };
    for (std::uint32_t index = 0U;
         index < body_touch_probe_.size() && index < members_.size(); ++index) {
        const auto& probe = body_touch_probe_[index];
        if (!probe.subprogram) {
            continue;
        }
        const bool extra = per_program[probe.program]++ != 0U;
        registers += probe.registers;
        referenced += probe.referenced;
        extra_members += extra ? 1U : 0U;
        for (std::size_t part = 0U; part < 4U; ++part) {
            all_parts[part] += probe.parts[part];
            extra_parts[part] += extra ? probe.parts[part] : 0U;
        }
    }
    std::cerr << "fsim-profile: static-kernel-program-members programs=" << per_program.size()
              << " extra_members=" << extra_members << " operations=" << all_parts[0]
              << " code=" << all_parts[1] << " registers=" << all_parts[2]
              << " widths=" << all_parts[3] << " extra_operations=" << extra_parts[0]
              << " extra_code=" << extra_parts[1] << " extra_registers=" << extra_parts[2]
              << " extra_widths=" << extra_parts[3] << " packed_registers=" << registers
              << " referenced=" << referenced << '\n';
    std::array<std::uint64_t, 6> tables { };
    for (std::uint32_t index = 0U;
         index < body_touch_probe_.size() && index < members_.size(); ++index) {
        for (std::size_t part = 0U; part < tables.size(); ++part) {
            tables[part] += body_touch_probe_[index].tables[part];
        }
    }
    std::cerr << "fsim-profile: static-kernel-body-tables wide_base=" << tables[0]
              << " zero=" << tables[1] << " wide_constants=" << tables[2]
              << " zero=" << tables[3] << " uint_tables=" << tables[4]
              << " other_tables=" << tables[5] << '\n';
}

Interpreter::Impl::StaticKernel::~StaticKernel()
{
    // Before the template programs its requests point into go.
    stop_lazy_compiler();
    if (!body_touch_probe_.empty()) {
        report_body_touch();
    }
    if (unknown_census_.stride != 0U) {
        report_unknown_census();
    }
    if (mt_stats_.enabled) {
        report_mt_stats();
    }
    if (!profile_) {
        return;
    }
    for (const auto& lazy : lazy_templates_) {
        if (lazy.code.body != nullptr && !lazy.code.body->resume_entries.empty()) {
            std::cerr << "fsim-kernel: lazy-behavioral size="
                      << lazy.code.body->code.size() << " work=" << lazy.work
                      << " compiled=" << (lazy.units.empty()
                                 || lazy.units.front()->entry != nullptr)
                      << '\n';
        }
    }
    std::cerr << "fsim-kernel: contextual_activations="
              << profile_contextual_activations_ << " contextual_generic="
              << profile_contextual_generic_
              << " container_slot_activations="
              << profile_container_slot_activations_
              << " delta_warps=" << profile_delta_warps_
              << " window_activations=" << [&] {
                     // Windowed programs' activations on every kernel path:
                     // the general and lean paths count as they run, generated
                     // code's direct calls by site.
                     auto count = profile_window_activations_;
                     for (const auto& row : program_site_storage_) {
                         for (const auto& site : row) {
                             const auto callee = site.member < members_.size()
                                 ? members_[site.member].subprogram : no_slot;
                             if (callee != no_slot && callee < impl_.subprograms.size()
                                 && impl_.subprograms[callee]
                                 && !impl_.subprograms[callee]->windows.empty()) {
                                 count += site.direct_calls;
                             }
                         }
                     }
                     return count;
                 }() << '\n';
    std::cerr << "fsim-kernel: two_state_runs=" << profile_two_state_runs_
              << " full_registers_unknown=" << profile_full_registers_unknown_
              << " full_two_state_off=" << profile_full_two_state_off_
              << " full_inputs_unknown=" << profile_full_inputs_unknown_ << '\n';
    std::cerr << "fsim-kernel: deopts=" << profile_deopts_
              << " generic_runs=" << profile_generic_runs_
              << " container_loans=" << profile_container_loans_
              << " loaned_containers=" << profile_loaned_containers_
              << " container_stores=" << profile_container_stores_[0] << '/'
              << profile_container_stores_[1] << '/' << profile_container_stores_[2] << '/'
              << profile_container_stores_[3]
              << " fused_group_runs=" << profile_fused_runs_ << '\n';
    if (verify_) {
        std::cerr << "fsim-kernel: verified_thread_runs=" << verified_thread_runs_
                  << " verified_member_runs=" << verified_member_runs_
                  << " sampled_out_thread_runs=" << verify_sampled_out_
                  << " verified_container_copies=" << verified_container_copies_ << '\n';
        for (const auto& [reason, count] : verify_skipped_members_) {
            std::cerr << "fsim-kernel: verify_skipped reason=" << reason
                      << " members=" << count << '\n';
        }
        if (verify_skipped_deopted_activations_ != 0U) {
            std::cerr << "fsim-kernel: verify_skipped reason=deopted_activation"
                      << " activations=" << verify_skipped_deopted_activations_ << '\n';
        }
    }
    {
        // Two-state code: units that have it, runs that took it, members
        // that turned it off or wait for known registers.
        std::uint64_t two_state_runs = 0U;
        std::size_t two_state_members = 0U;
        std::size_t turned_off = 0U;
        std::size_t unknown_registers = 0U;
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            two_state_runs += fast_runs_[index].two_state_runs;
            if (members_[index].native.two_state) {
                ++two_state_members;
                turned_off += members_[index].two_state_off ? 1U : 0U;
                unknown_registers += members_[index].registers_known ? 0U : 1U;
            }
        }
        std::size_t two_state_partitions = 0U;
        for (const auto& partition : partitions_) {
            two_state_partitions += partition.native.two_state ? 1U : 0U;
        }
        std::cerr << "fsim-kernel: two-state members=" << two_state_members
                  << " partitions=" << two_state_partitions << " runs=" << two_state_runs
                  << " off=" << turned_off << " registers_unknown=" << unknown_registers
                  << '\n';
    }
    if (!profile_domain_status_.empty()) {
        report_domain_runs();
    }
    if (std::getenv("FSIM_PROFILE_KERNEL_MT") != nullptr) {
        report_mt_plan();
    }
    if (vhdl_) {
        // Members that deoptimize or run generically most often.
        std::vector<std::pair<std::uint64_t, std::string>> generic;
        std::map<std::string, std::uint64_t> grouped;
        for (std::size_t index = 0U; index < members_.size()
             && index < profile_member_deopts_.size(); ++index) {
            if (profile_member_deopts_[index] == 0U
                || index >= profile_names_.size()) {
                continue;
            }
            std::string name;
            for (const auto character : profile_names_[index]) {
                if (std::isdigit(static_cast<unsigned char>(character)) == 0) {
                    name += character;
                } else if (name.empty() || name.back() != 'N') {
                    name += 'N';
                }
            }
            grouped[name] += profile_member_deopts_[index];
        }
        for (const auto& [name, count] : grouped) {
            generic.emplace_back(count, name);
        }
        std::ranges::sort(generic, std::greater<> { });
        for (std::size_t rank = 0U; rank < generic.size() && rank < 12U; ++rank) {
            std::cerr << "fsim-kernel: deopt group count=" << generic[rank].first
                      << ' ' << generic[rank].second << '\n';
        }
    }
    std::cerr << "fsim-kernel: operation-tier runs=" << profile_operation_tier_runs_
              << " helper_steps=" << profile_operation_tier_steps_ << '\n';
    {
        // Shared-program calls by how they ran (REPLAN C1 B1): direct from
        // generated code, through the native helper (fsim_sk_program_call;
        // `finished` of the direct ones ended through
        // fsim_sk_program_finish), or from the kernel's bytecode.
        std::uint64_t direct = 0U;
        for (const auto& row : program_site_storage_) {
            for (const auto& site : row) {
                direct += site.direct_calls;
            }
        }
        const auto finished = profile_counts_.find("native program call finished by the helper");
        std::cerr << "fsim-kernel: program_calls_direct=" << direct
                  << " program_calls_helper=" << profile_program_calls_
                  << " program_calls_bytecode=" << profile_program_calls_bytecode_
                  << " program_calls_finished=" << (finished != profile_counts_.end()
                         ? finished->second : 0U)
                  // Every kernel program call, whichever tier ran it.
                  << " program_calls_kernel="
                  << direct + profile_program_calls_ + profile_program_calls_bytecode_
                  << " tuple_members=" << tuple_members_
                  << " elided_round_trips=" << elided_round_trips_
                  << " in_place_parts=" << in_place_parts_
                  << " fused_field_reads=" << fused_field_reads_
                  << " windowed_reads=" << windowed_reads_ << '\n';
        {
            std::vector<std::pair<std::uint64_t, std::uint64_t>> wide(
                profile_wide_ops_.begin(), profile_wide_ops_.end());
            std::ranges::sort(wide, [](const auto& left, const auto& right) {
                return left.second > right.second;
            });
            for (std::size_t at = 0U; at < wide.size() && at < 20U; ++at) {
                const auto op = static_cast<std::size_t>(wide[at].first >> 40U);
                std::cerr << "fsim-kernel: wide-op "
                          << (op < static_kernel_detail::kop_names.size()
                                     ? std::string { static_kernel_detail::kop_names[op] }
                                     : std::to_string(op))
                          << " sub=" << ((wide[at].first >> 32U) & 0xFFU)
                          << " width<=" << (wide[at].first & 0xFFFFFFFFU)
                          << " runs=" << wide[at].second << '\n';
            }
        }
        {
            std::vector<std::pair<std::uint64_t, std::uint64_t>> used(
                profile_wide_containers_.begin(), profile_wide_containers_.end());
            std::ranges::sort(used, [](const auto& left, const auto& right) {
                return left.second > right.second;
            });
            for (std::size_t at = 0U; at < used.size() && at < 12U; ++at) {
                const auto container = static_cast<std::uint32_t>(used[at].first >> 32U);
                const auto member = static_cast<std::uint32_t>(used[at].first & 0xFFFFFFFFU);
                const auto& held = containers_[container];
                std::cerr << "fsim-kernel: wide-container runs=" << used[at].second
                          << " count=" << held.count << " element_width="
                          << held.type.element_width << " object="
                          << (held.object != no_container_object
                                     ? impl_.get_container_object(held.object).name
                                     : std::string { "(register)" })
                          << " member="
                          << (member < profile_names_.size() ? profile_names_[member]
                                                             : std::to_string(member))
                          << '\n';
            }
        }
        for (const auto& [reason, count] : tuple_refused_) {
            std::cerr << "fsim-kernel: tuple refused " << reason << " invocations=" << count
                      << '\n';
        }
        for (const auto& [site, counts] : program_site_indirect_) {
            std::cerr << "fsim-kernel: program call not direct member=" << site.first << " ("
                      << (site.first < profile_names_.size() ? profile_names_[site.first]
                                                             : std::string { })
                      << ") call=" << site.second << " helper=" << counts.first
                      << " bytecode=" << counts.second;
            const auto prefix = "site refused " + std::to_string(site.first) + ' '
                + std::to_string(site.second) + ' ';
            if (const auto why = profile_counts_.lower_bound(prefix);
                why != profile_counts_.end() && why->first.starts_with(prefix)) {
                std::cerr << " refused=" << why->first.substr(prefix.size());
            }
            std::cerr << '\n';
        }
    }
    std::cerr << "fsim-kernel: activation_ms="
              << static_cast<double>(profile_activation_ns_) / 1e6
              << " native_runs=" << profile_native_calls_[4]
              << " evaluate=" << profile_native_calls_[0]
              << " effect=" << profile_native_calls_[1]
              << " notify=" << profile_native_calls_[2]
              << " generic=" << profile_native_calls_[3]
              << " program_calls=" << profile_program_calls_
              << " slot_changes=" << profile_slot_changes_
              << " schedules=" << profile_schedules_
              << " partition_later=" << profile_schedule_outcomes_[0]
              << " partition_queued=" << profile_schedule_outcomes_[1]
              << " partition_enqueued=" << profile_schedule_outcomes_[2]
              << " member_schedules=" << profile_schedule_outcomes_[3]
              << " fast_notify_changes=" << profile_schedule_outcomes_[4]
              << " dispatch_groups=" << dispatch_groups_.size()
              << " collapsed=" << profile_collapsed_runs_
              << " collapse_phases=" << profile_cones_[0]
              << " cone_pass_runs=" << profile_cones_[1]
              << " first_level_runs=" << profile_cones_[2]
              << " collapse_levels=" << profile_cones_[3]
              << " guards_open=" << profile_guards_[0]
              << " guards_closed=" << profile_guards_[1]
              << " commit_writes=" << profile_commit_writes_[0]
              << " commit_unchanged=" << profile_commit_writes_[1]
              << " commits=" << profile_commit_writes_[2]
              << " commit_touched=" << profile_commit_writes_[3] << '\n';
    if (batch_profile_.enabled) {
        const auto& batches = batch_profile_;
        for (std::size_t bucket = 0U; bucket < BatchProfile::classes; ++bucket) {
            if (batches.batches[bucket] == 0U) {
                continue;
            }
            std::cerr << "fsim-kernel: batch size>=" << (std::uint64_t { 1 } << bucket)
                      << " batches=" << batches.batches[bucket]
                      << " units=" << batches.units[bucket]
                      << " ms=" << static_cast<double>(batches.ns[bucket]) / 1e6 << '\n';
        }
        const auto in_batches = batches.settle_ns + batches.triggered_ns;
        const auto residue = profile_activation_ns_ > in_batches
            ? profile_activation_ns_ - in_batches : 0U;
        std::cerr << "fsim-kernel: batch settle_ms="
                  << static_cast<double>(batches.settle_ns) / 1e6
                  << " triggered_ms=" << static_cast<double>(batches.triggered_ns) / 1e6
                  << " residue_ms=" << static_cast<double>(residue) / 1e6
                  << " barrier_pair_ns=" << batches.barrier_pair_ns;
        for (std::size_t index = 0U; index < BatchProfile::threads.size(); ++index) {
            const auto modeled = static_cast<double>(residue) + batches.modeled_ns[index];
            std::cerr << " t" << BatchProfile::threads[index] << "_ms=" << modeled / 1e6
                      << " (x" << (modeled > 0.0
                                 ? static_cast<double>(profile_activation_ns_) / modeled
                                 : 0.0)
                      << ')';
        }
        std::cerr << '\n';
        std::vector<std::tuple<std::uint64_t, std::uint64_t, std::string>> singles;
        for (const auto& [name, single] : batches.singles) {
            singles.emplace_back(single.second, single.first, name);
        }
        std::ranges::sort(singles, std::greater<> { });
        for (std::size_t rank = 0U; rank < singles.size() && rank < 12U; ++rank) {
            const auto& [ns, count, name] = singles[rank];
            std::cerr << "fsim-kernel: batch single ms="
                      << static_cast<double>(ns) / 1e6 << " count=" << count << ' '
                      << name << '\n';
        }
    }
    if (!profile_slot_change_counts_.empty()) {
        std::vector<std::pair<std::uint64_t, std::uint32_t>> ranked;
        for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
            if (profile_slot_change_counts_[index] != 0U) {
                ranked.emplace_back(profile_slot_change_counts_[index], index);
            }
        }
        std::ranges::sort(ranked, std::greater<> { });
        // Changes by what makes their slot general (a slot counts under
        // each of its reasons) and those of plain slots.
        std::array<std::uint64_t, 7U> reasons { };
        for (const auto& [changes, index] : ranked) {
            const auto& slot = slots_[index];
            const bool waitable
                = index < slot_waitable_.size() && slot_waitable_[index] != 0U;
            reasons[0] += slot_notify_[index].general ? 0U : changes;
            reasons[1] += slot.ranged.empty() ? 0U : changes;
            reasons[2] += slot.output ? changes : 0U;
            reasons[3] += slot.edges.empty() ? 0U : changes;
            reasons[4] += slot.tracks_writer ? changes : 0U;
            reasons[5] += waitable ? changes : 0U;
            reasons[6] += slot.writers.empty() ? changes : 0U;
        }
        std::cerr << "fsim-kernel: slot change reasons plain=" << reasons[0]
                  << " ranged=" << reasons[1] << " output=" << reasons[2]
                  << " edges=" << reasons[3] << " writers=" << reasons[4]
                  << " waitable=" << reasons[5] << " no_writer=" << reasons[6] << '\n';
        for (std::size_t rank = 0U; rank < ranked.size() && rank < 16U; ++rank) {
            const auto& slot = slots_[ranked[rank].second];
            std::cerr << "fsim-kernel: slot changes=" << ranked[rank].first
                      << " signal=" << slot.signal << " width=" << slot.width
                      << " general=" << (slot_notify_[ranked[rank].second].general ? 1 : 0)
                      << " silent=" << (slot.silent ? 1 : 0)
                      << " readers=" << slot.readers.size()
                      << " targets=" << slot.targets.size()
                      << " ranged=" << slot.ranged.size()
                      << " output=" << (slot.output ? 1 : 0)
                      << " edges=" << slot.edges.size()
                      << " tracks_writer=" << (slot.tracks_writer ? 1 : 0)
                      << " writers=" << slot.writers.size();
            for (std::size_t writer = 0U; writer < slot.writers.size() && writer < 3U;
                 ++writer) {
                const auto process = slot.writers[writer].process;
                const auto member = std::ranges::find(member_process_, process);
                const auto at = static_cast<std::size_t>(member - member_process_.begin());
                std::cerr << ' '
                          << (at < profile_names_.size() ? profile_names_[at]
                                                         : "process" + std::to_string(process))
                          << '[' << slot.writers[writer].offset << ':'
                          << slot.writers[writer].width << ']';
            }
            std::cerr << '\n';
        }
    }
    std::cerr << "fsim-kernel: activations=" << profile_activations_
              << " combinational_runs=" << profile_runs_[0]
              << " sequential_runs=" << profile_runs_[1]
              << " once_runs=" << profile_runs_[2]
              << " compiled_runs=" << profile_compiled_runs_
              << " partitions=" << partitions_.size()
              << " partition_runs=" << profile_partition_runs_
              << " native_units=" << native_units_
              << " templates=" << templates_.size()
              << " compiled_members=" << compiled_members_ << '/'
              << members_.size()
              << " specialized=" << specialized_members_
              << " body_copies=" << body_copies_
              << " body_copy_refusals=" << body_copy_refusals_
              << " warps=" << profile_warps_
              << " specialize_ms=" << specialize_seconds_ * 1000.0
              << " specialize_hits=" << specialize_cache_hits_
              << " operations=" << profile_operations_
              << " inputs=" << inputs_.size()
              << " input_changes=" << profile_input_changes_
              << " publishes=" << profile_publishes_ << '\n';
    if (!profile_partition_pass_ops_.empty()) {
        // Partition passes run every member from the start; the members
        // before the earliest woken one had no input change.
        std::cerr << "fsim-kernel: partition-passes ops=" << profile_partition_pass_ops_[0]
                  << " before_first_woken=" << profile_partition_pass_ops_[1]
                  << " unknown_wake=" << profile_partition_pass_ops_[2] << '\n';
    }
    {
        // Stores executed (static counts weighted by runs) to silent and to
        // notifying slots.
        std::uint64_t silent = 0U;
        std::uint64_t notifying = 0U;
        const auto count_stores = [&](const CompiledBody& body, const std::uint64_t runs) {
            for (const auto& inst : body.code) {
                if (inst.op == KOp::store_slot && inst.d < slots_.size()) {
                    (slots_[inst.d].silent ? silent : notifying) += runs;
                }
            }
        };
        for (std::uint32_t partition = 0U; partition < profile_partition_counts_.size();
             ++partition) {
            count_stores(partitions_[partition].program, profile_partition_counts_[partition]);
        }
        for (std::uint32_t member = 0U; member < profile_member_runs_.size(); ++member) {
            if (members_[member].compiled) {
                count_stores(*members_[member].compiled, profile_member_runs_[member]);
            }
        }
        std::cerr << "fsim-kernel: stores silent=" << silent << " notifying=" << notifying
                  << '\n';
    }
    {
        // The kernel's sampled state (plan_sampled_state).
        std::size_t owned = 0U;
        for (const auto& entry : sampled_.values) {
            owned += entry.slot != no_slot ? 1U : 0U;
        }
        std::cerr << "fsim-kernel: sampled values=" << sampled_.values.size()
                  << " kernel=" << owned << " rings=" << sampled_.rings.size()
                  << " snapshot=" << (sampled_snapshot_entry_ != nullptr ? "native"
                                                                       : "bytecode")
                  << " closed=" << (closed_ ? 1 : 0) << '\n';
    }
    {
        // Executed instruction mix: each template's instructions by kind,
        // weighted by its runs (static counts, so branches over-count).
        std::map<int, std::uint64_t> mix;
        std::uint64_t total = 0U;
        for (const auto& program : templates_) {
            const auto found = profile_template_runs_.find(program.get());
            if (found == profile_template_runs_.end()) {
                continue;
            }
            for (const auto& inst : program->code) {
                mix[static_cast<int>(inst.op)] += found->second;
                total += found->second;
            }
        }
        std::vector<std::pair<std::uint64_t, int>> ranked;
        for (const auto& [op, count] : mix) {
            ranked.emplace_back(count, op);
        }
        std::ranges::sort(ranked, std::greater<> { });
        if (profile_pcs_ && !profile_pc_counts_.empty()) {
            // Bytecode runs by source statement and by position.
            std::map<std::string, std::uint64_t> by_source;
            std::vector<std::pair<std::uint64_t, std::uint64_t>> by_pc;
            std::uint64_t runs = 0U;
            for (const auto& [key, count] : profile_pc_counts_) {
                runs += count;
                const auto member = static_cast<std::uint32_t>(key >> 32U);
                const auto pc = static_cast<std::uint32_t>(key);
                by_pc.emplace_back(count, key);
                std::string where = "?";
                if (member < members_.size()) {
                    const auto& operations = std::as_const(members_[member]).operations();
                    if (pc < operations.size()) {
                        if (const auto source = statement_source(operations, pc)) {
                            where = source->path.str() + ":" + std::to_string(source->line);
                        }
                    }
                }
                by_source[where] += count;
            }
            std::vector<std::pair<std::uint64_t, std::string>> ranked_sources;
            for (const auto& [where, count] : by_source) {
                ranked_sources.emplace_back(count, where);
            }
            std::ranges::sort(ranked_sources, std::greater<> { });
            std::cerr << "fsim-kernel: bytecode-runs total=" << runs << '\n';
            for (std::size_t rank = 0U; rank < ranked_sources.size() && rank < 30U; ++rank) {
                std::cerr << "fsim-kernel: bytecode-source " << ranked_sources[rank].first << ' '
                          << ranked_sources[rank].second << '\n';
            }
            std::ranges::sort(by_pc, std::greater<> { });
            for (std::size_t rank = 0U; rank < by_pc.size() && rank < 30U; ++rank) {
                const auto member = static_cast<std::uint32_t>(by_pc[rank].second >> 32U);
                const auto pc = static_cast<std::uint32_t>(by_pc[rank].second);
                std::cerr << "fsim-kernel: bytecode-pc " << by_pc[rank].first << " member="
                          << member << " pc=" << pc << " op="
                          << (member < members_.size() && members_[member].compiled
                                     && pc < members_[member].compiled->code.size()
                                 ? static_cast<int>(members_[member].compiled->code[pc].op)
                                 : -1)
                          << '\n';
            }
        }
        std::cerr << "fsim-kernel: op-mix total=" << total;
        for (std::size_t rank = 0U; rank < ranked.size() && rank < 24U; ++rank) {
            std::cerr << ' ' << ranked[rank].second << '=' << ranked[rank].first;
        }
        std::cerr << '\n';
    }
    {
        // Reference steps by member, then by source statement (the
        // DebugPoint before each pc) and by the lexical scope it names.
        std::vector<std::pair<std::uint64_t, std::size_t>> by_member;
        std::map<std::string, std::uint64_t> by_line;
        std::map<std::string, std::uint64_t> by_scope;
        std::uint64_t steps_total { };
        for (std::size_t member { }; member < profile_pc_steps_.size(); ++member) {
            const auto& steps = profile_pc_steps_[member];
            if (steps.empty() || member >= members_.size()) {
                continue;
            }
            const auto& operations = members_[member].operations();
            std::uint64_t sum { };
            std::string line { "(prologue)" };
            std::string scope { "(prologue)" };
            for (std::size_t pc { }; pc < steps.size() && pc < operations.size(); ++pc) {
                if (const auto* point = operation_get_if<DebugPoint>(&operations[pc])) {
                    line = point->source.path.str() + ':'
                        + std::to_string(point->source.line);
                    scope = point->scope.str();
                }
                if (steps[pc] != 0U) {
                    sum += steps[pc];
                    by_line[line] += steps[pc];
                    by_scope[scope] += steps[pc];
                }
            }
            steps_total += sum;
            by_member.emplace_back(sum, member);
        }
        const auto print_top = [&](const char* label, auto& table) {
            std::vector<std::pair<std::uint64_t, std::string>> ranked;
            for (const auto& [key, count] : table) {
                ranked.emplace_back(count, key);
            }
            std::ranges::sort(ranked, std::greater<> { });
            for (std::size_t rank { }; rank < ranked.size() && rank < 40U; ++rank) {
                std::cerr << "fsim-kernel: steps-" << label << ' '
                          << ranked[rank].first << ' ' << ranked[rank].second << '\n';
            }
        };
        std::ranges::sort(by_member, std::greater<> { });
        std::cerr << "fsim-kernel: reference steps total=" << steps_total << '\n';
        for (std::size_t rank { }; rank < by_member.size() && rank < 16U; ++rank) {
            const auto member = by_member[rank].second;
            std::cerr << "fsim-kernel: steps-member " << by_member[rank].first << ' '
                      << (member < profile_names_.size() ? profile_names_[member]
                                                         : std::string { "?" })
                      << '\n';
        }
        print_top("line", by_line);
        print_top("scope", by_scope);
        // By operation kind, and the hottest pcs of the busiest member with
        // their kinds and statements.
        const auto kind_name = [](const Operation& operation) {
            return visit_operation([](const auto& op) {
                int status = 0;
                char* name = abi::__cxa_demangle(typeid(op).name(), nullptr, nullptr, &status);
                std::string text = name != nullptr ? name : "?";
                std::free(name);
                return text.substr(text.rfind(':') + 1U);
            }, operation);
        };
        std::map<std::string, std::uint64_t> by_kind;
        for (std::size_t member { }; member < profile_pc_steps_.size() && member < members_.size();
             ++member) {
            const auto& steps = profile_pc_steps_[member];
            const auto& operations = members_[member].operations();
            for (std::size_t pc { }; pc < steps.size() && pc < operations.size(); ++pc) {
                if (steps[pc] != 0U) {
                    by_kind[kind_name(operations[pc])] += steps[pc];
                }
            }
        }
        print_top("kind", by_kind);
        if (!by_member.empty() && by_member.front().second < members_.size()) {
            const auto member = by_member.front().second;
            const auto& steps = profile_pc_steps_[member];
            const auto& operations = members_[member].operations();
            std::vector<std::pair<std::uint64_t, std::size_t>> hot;
            for (std::size_t pc { }; pc < steps.size() && pc < operations.size(); ++pc) {
                if (steps[pc] != 0U) {
                    hot.emplace_back(steps[pc], pc);
                }
            }
            std::ranges::sort(hot, std::greater<> { });
            if (hot.size() > 80U) {
                hot.resize(80U);
            }
            std::ranges::sort(hot, { }, &std::pair<std::uint64_t, std::size_t>::second);
            for (const auto& [count, pc] : hot) {
                std::cerr << "fsim-kernel: steps-pc " << pc << ' ' << count << ' '
                          << kind_name(operations[pc]) << '\n';
            }
        }
    }
    {
        // Run distribution over templates: the code generation each
        // threshold of runs would need.
        std::vector<std::pair<std::uint64_t, std::size_t>> runs;
        for (const auto& program : templates_) {
            const auto found = profile_template_runs_.find(program.get());
            runs.emplace_back(found == profile_template_runs_.end() ? 0U : found->second,
                program->code.size());
        }
        for (const std::uint64_t threshold : { 1ULL, 100ULL, 1000ULL, 10000ULL, 100000ULL }) {
            std::size_t count = 0U;
            std::size_t size = 0U;
            for (const auto& [count_runs, code] : runs) {
                if (count_runs >= threshold) {
                    ++count;
                    size += code;
                }
            }
            std::cerr << "fsim-kernel: templates_run_at_least_" << threshold << "="
                      << count << " insts=" << size << '\n';
        }
    }
    {
        std::vector<std::pair<std::uint64_t, std::string>> generic;
        for (const auto& [key, count] : profile_generic_ops_) {
            generic.emplace_back(count, key);
        }
        std::ranges::sort(generic, std::greater<> { });
        for (std::size_t rank = 0U; rank < generic.size() && rank < 40U; ++rank) {
            std::cerr << "fsim-kernel: generic " << generic[rank].first << ' '
                      << generic[rank].second << '\n';
        }
        // Every site's count by operation kind (the key's first word) and
        // why its first container register is reference-format (the census
        // tag: prog, prop, fmt, shared), so the rows above are seen against
        // all of them.
        std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> kinds;
        for (const auto& [count, key] : generic) {
            auto kind = key.substr(0U, key.find(' '));
            for (const char* why : { "/prog/", "/prop/", "/fmt/", "/shared/" }) {
                if (key.find(why) != std::string::npos) {
                    kind += std::string { " " } + (why + 1);
                    kind.pop_back();
                    break;
                }
            }
            auto& entry = kinds[kind];
            entry.first += count;
            ++entry.second;
        }
        for (const auto& [kind, entry] : kinds) {
            std::cerr << "fsim-kernel: generic-kind " << kind << " count=" << entry.first
                      << " sites=" << entry.second << '\n';
        }
        // The prog sites by program (their pg= tag), the most first.
        std::map<std::string, std::uint64_t> programs;
        for (const auto& [count, key] : generic) {
            if (const auto at = key.find(" pg="); at != std::string::npos) {
                programs[key.substr(at + 4U, key.find(' ', at + 4U) - at - 4U)] += count;
            }
        }
        std::vector<std::pair<std::uint64_t, std::string>> by_program;
        for (const auto& [program, count] : programs) {
            by_program.emplace_back(count, program);
        }
        std::ranges::sort(by_program, std::greater<> { });
        for (std::size_t rank = 0U; rank < by_program.size() && rank < 40U; ++rank) {
            std::cerr << "fsim-kernel: generic-program " << by_program[rank].second
                      << " count=" << by_program[rank].first << '\n';
        }
        // The lazy templates by interpreted work (note_lazy_work): their size,
        // runs and the work threshold of a behavioral one.
        std::vector<std::pair<std::uint64_t, std::size_t>> lazy_work;
        for (std::size_t index = 0U; index < lazy_templates_.size(); ++index) {
            if (lazy_templates_[index].work != 0U || lazy_templates_[index].runs != 0U) {
                lazy_work.emplace_back(lazy_templates_[index].work, index);
            }
        }
        std::ranges::sort(lazy_work, std::greater<> { });
        for (std::size_t rank = 0U; rank < lazy_work.size() && rank < 10U; ++rank) {
            const auto& lazy = lazy_templates_[lazy_work[rank].second];
            const std::uint64_t size = lazy.code.body->code.size();
            std::cerr << "fsim-kernel: lazy template " << lazy_work[rank].second
                      << " size=" << size << " behavioral="
                      << !lazy.code.body->resume_entries.empty() << " runs=" << lazy.runs
                      << " work=" << lazy.work << " work_threshold="
                      << size * (200U + size / 10U) * std::max<std::uint64_t>(1U, lazy_threshold_);
            for (const auto* unit : lazy.units) {
                for (std::size_t member = 0U; member < members_.size(); ++member) {
                    if (&members_[member].native == unit) {
                        std::cerr << " member=" << member << '('
                                  << (member < profile_names_.size() ? profile_names_[member]
                                                                     : std::string { })
                                  << ") entry=" << (unit->entry != nullptr)
                                  << " two_state=" << unit->two_state
                                  << " full_entry=" << (unit->full_entry != nullptr);
                    }
                }
            }
            std::cerr << '\n';
        }
        std::vector<std::pair<std::uint64_t, std::string>> counts;
        for (const auto& [key, count] : profile_counts_) {
            counts.emplace_back(count, key);
        }
        std::ranges::sort(counts, std::greater<> { });
        // The 40 most frequent bytecode runs (one key per member name), every
        // other count.
        std::size_t bytecode = 0U;
        for (const auto& [count, key] : counts) {
            if (key.starts_with("bytecode ") && ++bytecode > 40U) {
                continue;
            }
            std::cerr << "fsim-kernel: count " << count << ' ' << key << '\n';
        }
    }
    std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> groups;
    for (std::uint32_t index = 0U; index < profile_member_runs_.size(); ++index) {
        if (profile_member_runs_[index] == 0U) {
            continue;
        }
        const auto& name = profile_names_[index];
        std::string pattern;
        for (std::size_t at = 0U; at < name.size(); ++at) {
            if (std::isdigit(static_cast<unsigned char>(name[at])) != 0) {
                pattern += 'N';
                while (at + 1U < name.size()
                    && std::isdigit(static_cast<unsigned char>(name[at + 1U])) != 0) {
                    ++at;
                }
            } else {
                pattern += name[at];
            }
        }
        const auto& member = members_[index];
        auto& group = groups[std::to_string(static_cast<int>(member.kind))
            + (member.compiled ? " c " : " g ") + pattern];
        group.first += profile_member_runs_[index];
        group.second += profile_member_runs_[index]
            * (member.body_end - member.body_begin);
    }
    for (std::uint32_t partition = 0U;
         partition < profile_partition_counts_.size(); ++partition) {
        if (profile_partition_counts_[partition] == 0U) {
            continue;
        }
        const auto& name = profile_names_[partitions_[partition].members.front()];
        std::string pattern = "P ";
        for (std::size_t at = 0U; at < name.size(); ++at) {
            if (std::isdigit(static_cast<unsigned char>(name[at])) != 0) {
                pattern += 'N';
                while (at + 1U < name.size()
                    && std::isdigit(static_cast<unsigned char>(name[at + 1U])) != 0) {
                    ++at;
                }
            } else {
                pattern += name[at];
            }
        }
        pattern += " size=" + std::to_string(partitions_[partition].program.code.size());
        auto& group = groups[pattern];
        group.first += profile_partition_counts_[partition];
        group.second += profile_partition_operations_[partition];
    }
    std::vector<std::pair<std::uint64_t, std::string>> ordered;
    for (const auto& [pattern, group] : groups) {
        ordered.emplace_back(group.second, pattern);
    }
    std::ranges::sort(ordered, std::greater<> { });
    for (std::size_t rank = 0U; rank < ordered.size() && rank < 30U; ++rank) {
        std::cerr << "fsim-kernel: group ops~" << ordered[rank].first
                  << " runs=" << groups[ordered[rank].second].first << ' '
                  << ordered[rank].second << '\n';
    }
}

void Interpreter::Impl::StaticKernel::fail(const std::uint32_t member,
    const InstructionIndex instruction, const std::string& message) const
{
    throw InterpreterError { members_[member].process,
        members_[member].original_instruction(instruction), message };
}

void Interpreter::Impl::StaticKernel::fail(const std::uint32_t member,
    const InstructionIndex instruction, const std::string& message,
    const RunTimeCheck check) const
{
    throw InterpreterError { members_[member].process,
        members_[member].original_instruction(instruction), message, check };
}

void Interpreter::Impl::StaticKernel::warn(const std::uint32_t member,
    const std::string_view message) const
{
    if (impl_.report_hook) {
        impl_.report_hook(members_[member].process,
            std::string { message } + "; process '"
                + std::string {
                    impl_.processes.program_view(members_[member].process).name() }
                + "'",
            AssertionSeverity::warning, SourceLocation { }, kernel_now(),
            kernel_delta());
    }
}

void Interpreter::Impl::StaticKernel::fail_unsettled(
    const std::uint32_t member) const
{
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << kernel_now() << " "
                  << impl_.processes.program_view(members_[member].process).name()
                  << " did not settle\n";
    }
    throw DeltaCycleLimitError { kernel_now(), impl_.scheduler.max_delta_cycles(),
        { }, { } };
}

PackedLogic4 Interpreter::Impl::StaticKernel::slot_value(
    const std::uint32_t slot) const
{
    const auto& state = slots_[slot];
    const auto plane = [&](const std::uint32_t index) {
        return std::span<const std::uint64_t> {
            arena_.data() + state.offset + index * state.words, state.words
        };
    };
    if (state.planes == 4U) {
        return PackedLogic4::from_logic9_word_planes(state.width, plane(0U),
            plane(1U), plane(2U), plane(3U));
    }
    return PackedLogic4::from_word_planes(state.width, plane(0U), plane(1U));
}

Logic4 Interpreter::Impl::StaticKernel::slot_edge_bit(
    const std::uint32_t slot_index) const noexcept
{
    const auto& slot = slots_[slot_index];
    if (slot.planes != 4U) {
        return kernel_word::bit(slot_word(slot_index), 0U);
    }
    std::uint32_t code = 0U;
    for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
        code |= static_cast<std::uint32_t>(
                    arena_[slot.offset + plane * slot.words] & 1U)
            << plane;
    }
    return code <= static_cast<std::uint32_t>(Logic9::dont_care)
        ? to_logic4(static_cast<Logic9>(code)) : Logic4::x;
}

PackedLogic4 Interpreter::Impl::StaticKernel::read_signal(const SignalId signal)
{
    if (shadow_ != nullptr && shadow_->reference) {
        // The replay sees a host signal as it was before the compiled run's
        // blocking writes, and its own.
        if (const auto found = shadow_->host_values.find(signal);
            found != shadow_->host_values.end()) {
            return found->second;
        }
    }
    const auto slot = slot_of_signal_[signal];
    if (slot != no_slot) {
        return slot_value(slot);
    }
    if (const auto family = family_of_signal_[signal]; family != no_slot) {
        return assemble(families_[family]);
    }
    if (const auto input = input_of_signal_[signal];
        initialized_ && input != no_slot && inputs_[input].sole_writer) {
        // The kernel mirrors a sole writer's staged update at once
        // (write_host), and the readers it wakes read the mirror, as the
        // compiled bodies do.
        return inputs_[input].cached;
    }
    return impl_.logical_signal_value(signal);
}

PackedLogic4 Interpreter::Impl::StaticKernel::assemble(
    const Family& family) const
{
    PackedLogic4 value(family.width, Logic4::x);
    for (const auto& leaf : family.leaves) {
        value = insert_value(std::move(value), slot_value(leaf.slot),
            leaf.offset);
    }
    return value;
}

Interpreter::Impl::StaticKernel::Word
Interpreter::Impl::StaticKernel::read_field(const std::uint32_t slot_index,
    const std::uint32_t offset, const std::uint32_t width) const noexcept
{
    const auto& slot = slots_[slot_index];
    const auto* a = arena_.data() + slot.offset;
    const auto* b = a + slot.words;
    const auto word = offset / 64U;
    const auto shift = offset % 64U;
    auto value_a = a[word] >> shift;
    auto value_b = b[word] >> shift;
    if (shift != 0U && shift + width > 64U && word + 1U < slot.words) {
        value_a |= a[word + 1U] << (64U - shift);
        value_b |= b[word + 1U] << (64U - shift);
    }
    const auto m = kernel_word::mask(width);
    return { value_a & m, value_b & m };
}

void Interpreter::Impl::StaticKernel::schedule_target_serial(
    const ScheduleTarget& target)
{
    // Only for the leader (no worker lane) with profiling off. A target that
    // is already queued or triggered is a no-op in schedule_target, except
    // for the collapsed, mixed-kernel and committing-round paths, which are
    // left to it.
    const auto id = target.id;
    if ((id & partition_tag) != 0U) {
        if (!committing_round_ && partition_queued_[id & ~partition_tag] != 0U) {
            return;
        }
    } else if (!mixed_) {
        const auto& state = member_schedule_[id];
        if (!state.collapse) {
            if (state.kind == StaticKernelMemberKind::combinational) {
                if (state.partition == no_slot
                        ? state.queued
                        : partition_queued_[state.partition] != 0U) {
                    return;
                }
            } else if (state.kind == StaticKernelMemberKind::sequential
                && state.triggered) {
                return;
            }
        }
    }
    schedule_target(target);
}

void Interpreter::Impl::StaticKernel::slot_changed(const std::uint32_t slot_index,
    const std::uint64_t changed_mask, const std::uint64_t* before,
    const std::uint32_t field_offset)
{
    if (shadow_ != nullptr && shadow_->reference) {
        // FSIM_KERNEL_VERIFY's reference replay: the change is recorded, no
        // reader is scheduled. A force or assign keeps its held bits, as in
        // the compiled run (slot_changed_general), since the replay's state
        // is the one the run goes on with; the compiled run already gave the
        // host the driver's value, so it is not published again.
        if (overrides_active_ != 0U && slot_override_[slot_index] != 0U) {
            struct PublishedScope {
                bool& flag;
                const bool saved;
                ~PublishedScope() { flag = saved; }
            } const published { impl_.static_kernel_publishing,
                std::exchange(impl_.static_kernel_publishing, true) };
            (void)restore_override(slot_index, changed_mask, field_offset, before);
        }
        shadow_->changed.push_back(slot_index);
        return;
    }
    if (worker_lane_ == nullptr && slot_index < slot_history_.size()
        && slot_history_[slot_index] != no_slot) {
        history_event(slot_index, before);
    }
    if (worker_lane_ == nullptr && slot_index + 1U < sampled_.slot_ring_begin.size()
        && sampled_.slot_ring_begin[slot_index]
            != sampled_.slot_ring_begin[slot_index + 1U]) {
        sampled_clock_changed(slot_index);
    }
    if (auto* const lane = worker_lane_) {
        if (lane->domain == no_slot) {
            log_change(*lane, slot_index, changed_mask, before, field_offset);
            return;
        }
        // A domain lane schedules its domain's readers and logs the change
        // for the leader when anything outside the domain hears of it.
        const auto notify = slot_notify_[slot_index];
        for (auto index = notify.begin; index < notify.end; ++index) {
            schedule_target(notify_targets_[index]);
        }
        if (notify.general) {
            slot_changed_general(slot_index, changed_mask, before, field_offset);
        }
        // A triggered member's write can reach another domain's units: the
        // leader schedules them from the log.
        const auto readers = slot_reader_domain_[slot_index];
        if (slot_logged_[slot_index] != 0U || (readers != lane->domain && readers != no_slot)) {
            log_change(*lane, slot_index, changed_mask, before, field_offset);
        }
        return;
    }
    if (profile_) {
        profile_slot_changes_ += 1U;
    }
    if (profile_ && slot_index < profile_slot_change_counts_.size()) {
        ++profile_slot_change_counts_[slot_index];
    }
    if (profile_ && 2U * slot_index < fast_notify_.size()
        && fast_notify_[2U * slot_index] != static_kernel_no_fast_notify) {
        ++profile_schedule_outcomes_[4];
    }
    const auto notify = slot_notify_[slot_index];
    if (profile_) {
        for (auto index = notify.begin; index < notify.end; ++index) {
            schedule_target(notify_targets_[index]);
        }
    } else {
        for (auto index = notify.begin; index < notify.end; ++index) {
            schedule_target_serial(notify_targets_[index]);
        }
    }
    if (notify.general) {
        slot_changed_general(slot_index, changed_mask, before, field_offset);
    }
}

std::uint64_t Interpreter::Impl::StaticKernel::restore_override(
    const std::uint32_t slot_index, const std::uint64_t changed_mask,
    const std::uint32_t field_offset, const std::uint64_t* const before)
{
    const auto& slot = slots_[slot_index];
    if (slot.signal >= impl_.forced_values.size()
        || !impl_.forced_values[slot.signal]) {
        // The override ended without a notice reaching the kernel.
        slot_override_[slot_index] = 0U;
        --overrides_active_;
        return changed_mask;
    }
    if (before == nullptr && slot.words > 1U && !slot.resolved) {
        // One field of a wide write: the fields of one write are stored and
        // notified one at a time, so the others may still hold the held
        // value or a value whose own notice follows.
        return restore_override_field(slot_index, changed_mask, field_offset);
    }
    // The written value is the driver's: it reaches the host's stored layer
    // first, where the force keeps the effective value, so that a release
    // finds what the writers wrote meanwhile (IEEE 1800-2023 10.6.2;
    // IEEE 1076-2019 14.7.3.2). Only an output slot has a host copy.
    if (slot.output && initialized_ && !impl_.static_kernel_publishing) {
        // Under a debugger plan the earlier writes land first.
        flush_debug_writes();
        publish_slot(slot_index, true, false);
    }
    const auto held = Impl::coerce_value_kind(
        impl_.apply_force(slot.signal, slot_value(slot_index)),
        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
        const auto words = value_plane(held, plane);
        for (std::uint32_t word = 0U; word < slot.words; ++word) {
            arena_[slot.offset + plane * slot.words + word]
                = word < words.size() ? words[word] : 0U;
        }
    }
    if (slot.output) {
        // The host holds the written value; the held one is not a write.
        std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
            published_.begin() + slot.published);
    }
    const auto& mask = *impl_.forced_masks[slot.signal];
    std::uint64_t forced_bits { };
    for (std::uint32_t bit = 0U;
         bit < 64U && field_offset + bit < slot.width; ++bit) {
        if (mask.get(field_offset + bit) == Logic4::one) {
            forced_bits |= std::uint64_t { 1U } << bit;
        }
    }
    return changed_mask & ~forced_bits;
}

std::uint64_t Interpreter::Impl::StaticKernel::restore_override_field(
    const std::uint32_t slot_index, const std::uint64_t changed_mask,
    const std::uint32_t field_offset)
{
    const auto& slot = slots_[slot_index];
    const auto end = std::min(field_offset + 64U, slot.width);
    if (field_offset >= end) {
        return changed_mask;
    }
    // The field's written value is the driver's: it reaches the host's
    // stored layer, where the force keeps the effective value (IEEE
    // 1800-2023 10.6.2; IEEE 1076-2019 14.7.3.2), as a slice of the
    // writer's, so that the fields the write has not yet notified, and the
    // held bits of the ones it has, are not taken for written values. Only
    // an output slot has a host copy.
    if (slot.output && initialized_ && !impl_.static_kernel_publishing) {
        flush_debug_writes();
        publish_slot_field(slot_index, field_offset, end - field_offset);
    }
    // Only the field's overridden bits take the held value back.
    const auto held = Impl::coerce_value_kind(
        impl_.apply_force(slot.signal, slot_value(slot_index)),
        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    const auto& mask = *impl_.forced_masks[slot.signal];
    const auto mask_a = mask.aval_words();
    const auto mask_b = mask.bval_words();
    std::uint64_t forced_bits { };
    for (auto word = field_offset / 64U; word <= (end - 1U) / 64U; ++word) {
        const auto low = std::max(field_offset, word * 64U) - word * 64U;
        const auto high = std::min(end, (word + 1U) * 64U) - word * 64U;
        const auto field = kernel_word::mask(high - low) << low;
        // A forced bit is a one of the mask (aval set, bval clear).
        const auto forced = field
            & (word < mask_a.size() ? mask_a[word] : 0U)
            & ~(word < mask_b.size() ? mask_b[word] : 0U);
        if (forced == 0U) {
            continue;
        }
        for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
            const auto words = value_plane(held, plane);
            auto& stored = arena_[slot.offset + plane * slot.words + word];
            stored = (stored & ~forced)
                | ((word < words.size() ? words[word] : 0U) & forced);
        }
        // The forced bits in changed_mask's frame (bit 0 is field_offset).
        const auto base = word * 64U;
        forced_bits |= base >= field_offset
            ? forced << (base - field_offset)
            : forced >> (field_offset - base);
    }
    if (slot.output) {
        // The host holds the written value; the held one is not a write.
        std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
            published_.begin() + slot.published);
    }
    return changed_mask & ~forced_bits;
}

void Interpreter::Impl::StaticKernel::publish_slot_field(
    const std::uint32_t slot_index, const std::uint32_t offset,
    const std::uint32_t width)
{
    // As publish_slot, for the bits [offset, offset + width) of the slot.
    struct PublishingScope {
        bool& flag;
        bool saved;
        explicit PublishingScope(bool& value) noexcept
            : flag(value)
            , saved(value)
        {
            flag = true;
        }
        ~PublishingScope() { flag = saved; }
        PublishingScope(const PublishingScope&) = delete;
        PublishingScope& operator=(const PublishingScope&) = delete;
    } publishing { impl_.static_kernel_publishing };
    const auto& slot = slots_[slot_index];
    const auto domain = slot.vhdl_written ? SignalUpdateDomain::generic
        : slot.publish_nba ? SignalUpdateDomain::systemverilog_nba
                           : SignalUpdateDomain::systemverilog_active;
    const bool commit_now = domain == SignalUpdateDomain::systemverilog_active;
    const auto value = slot_value(slot_index);
    const auto hand = [&](const ProcessId writer, const std::uint32_t from,
                          const std::uint32_t to) {
        auto part = extract_value(value, from, to - from);
        if (commit_now) {
            impl_.commit_driver_slice(writer, slot.signal, std::move(part), from);
        } else {
            impl_.stage_update_slice(writer, slot.signal, std::move(part), from,
                domain);
        }
    };
    const auto end = offset + width;
    if (slot.disjoint_writers && !slot.writers.empty()) {
        for (const auto& writer : slot.writers) {
            const auto from = std::max(writer.offset, offset);
            const auto to = std::min(writer.offset + writer.width, end);
            if (from < to) {
                hand(writer.process, from, to);
            }
        }
        return;
    }
    hand(last_writer_[slot_index], offset, end);
}

bool Interpreter::Impl::StaticKernel::waiter_range_changed(
    const Waiter& waiter, const WaitChange& change) const
{
    if (change.input_after != nullptr) {
        const auto& before = *change.input_before;
        const auto& after = *change.input_after;
        if (change.event || before.width() != after.width()
            || waiter.offset + waiter.width > after.width()) {
            return true;
        }
        return packed_range_differs(before, after, waiter.offset, waiter.width,
            vhdl_);
    }
    if (change.slot_before != nullptr) {
        const auto& slot = slots_[change.slot];
        return word_range_changed(change.slot_before,
            arena_.data() + slot.offset, slot.words, slot.planes,
            waiter.offset, waiter.width);
    }
    const auto low = std::max(waiter.offset, change.field_offset);
    const auto high = std::min(waiter.offset + waiter.width,
        change.field_offset + 64U);
    return low < high
        && ((change.changed_mask >> (low - change.field_offset))
               & kernel_word::mask(high - low))
            != 0U;
}

void Interpreter::Impl::StaticKernel::slot_changed_general(
    const std::uint32_t slot_index, std::uint64_t changed_mask,
    const std::uint64_t* before, const std::uint32_t field_offset)
{
    auto& slot = slots_[slot_index];
    if (overrides_active_ != 0U && slot_override_[slot_index] != 0U) {
        // The host forces or assigns some bits of the signal: the write did
        // not change them (IEEE 1800-2023 10.6.1, 10.6.2).
        const auto visible
            = restore_override(slot_index, changed_mask, field_offset, before);
        if (changed_mask != 0U && visible == 0U) {
            return;
        }
        changed_mask = visible;
    }
    bool scan = before != nullptr || slot.chunk_begin.empty();
    if (!scan) {
        // The readers of the changed bits' chunks, in the group order of the
        // scan below: a group stays skipped once its target is pending.
        if (changed_mask != 0U) {
            const auto low = field_offset
                + static_cast<std::uint32_t>(std::countr_zero(changed_mask));
            const auto high = field_offset + 64U
                - static_cast<std::uint32_t>(std::countl_zero(changed_mask));
            const auto chunks
                = static_cast<std::uint32_t>(slot.chunk_begin.size() - 1U);
            const auto first = low >> slot.chunk_shift;
            const auto last
                = std::min((high - 1U) >> slot.chunk_shift, chunks - 1U);
            std::span<const std::uint32_t> candidates;
            if (first == last) {
                candidates = std::span { slot.chunk_readers }.subspan(
                    slot.chunk_begin[first],
                    slot.chunk_begin[first + 1U] - slot.chunk_begin[first]);
            } else if (first < last) {
                // Ordering many candidates costs more than the scan.
                const std::size_t count
                    = slot.chunk_begin[last + 1U] - slot.chunk_begin[first];
                scan = count * static_cast<std::size_t>(std::bit_width(count))
                    >= slot.readers.size();
                if (!scan) {
                    scratch().ranged_candidates.assign(
                        slot.chunk_readers.begin() + slot.chunk_begin[first],
                        slot.chunk_readers.begin() + slot.chunk_begin[last + 1U]);
                    std::ranges::sort(scratch().ranged_candidates);
                    const auto [end, unused] = std::ranges::unique(scratch().ranged_candidates);
                    scratch().ranged_candidates.erase(end, scratch().ranged_candidates.end());
                    candidates = scratch().ranged_candidates;
                }
            }
            for (const auto index : candidates) {
                if (target_pending(slot.reader_group[index])) {
                    continue;
                }
                const auto& reader = slot.readers[index];
                const auto from = std::max(reader.offset, field_offset);
                const auto to = std::min(reader.offset + reader.width,
                    field_offset + 64U);
                if (from < to
                    && ((changed_mask >> (from - field_offset))
                           & kernel_word::mask(to - from))
                        != 0U) {
                    schedule(reader.member);
                }
            }
        }
    }
    for (const auto& group : scan ? std::span<const RangedGroup> { slot.ranged }
                                  : std::span<const RangedGroup> { }) {
        // Scheduling a target that is already pending changes nothing.
        if (target_pending(group.id)) {
            continue;
        }
        for (auto index = group.begin; index < group.end; ++index) {
            const auto& reader = slot.readers[index];
            bool differs = true;
            if (before == nullptr) {
                const auto low = std::max(reader.offset, field_offset);
                const auto high = std::min(reader.offset + reader.width,
                    field_offset + 64U);
                differs = low < high
                    && ((changed_mask >> (low - field_offset))
                           & kernel_word::mask(high - low))
                        != 0U;
            } else {
                differs = word_range_changed(before,
                    arena_.data() + slot.offset, slot.words, slot.planes,
                    reader.offset, reader.width);
            }
            if (differs) {
                schedule(reader.member);
                if (target_pending(group.id)) {
                    break;
                }
            }
        }
    }
    if (worker_lane_ != nullptr) {
        // A domain lane: the rest is the leader's, from the logged change.
        return;
    }
    if (slot.output) {
        if (!slot.output_pending) {
            slot.output_pending = true;
            slot.publish_nba = false;
            output_queue_.push_back(slot_index);
        }
        // Inside the host's NBA region (the deferred commit) an Active update
        // is the next region.
        slot.publish_nba = slot.publish_nba
            || (nonblocking_committed_ && !in_host_nonblocking_region_);
        // A debugger plan reports every change of an output as the reference
        // evaluator does: each blocking write of one activation is its own
        // change, not only the value the activation leaves (the signal
        // change hooks and VPI value-change callbacks of a library-API
        // simulation hear them all). A write reaches the host once it is
        // complete (flush_debug_writes): the field stores of one wide write
        // are one change. The host's own commits and a foreign put are not
        // the kernel's writes.
        if ((debug_points_ || watch_writes_) && activating_
            && !impl_.static_kernel_publishing) {
            note_debug_write(slot_index);
        }
    }
    if (slot_index < slot_wait_seen_.size() && slot_waitable_[slot_index] != 0U) {
        const auto seen = slot_wait_seen_[slot_index];
        // A replayed change carries the edge bit its write left (a worker's
        // unit may have written the slot again since).
        const auto current = replay_edge_ != 0U
            ? static_cast<Logic4>(replay_edge_ - 1U)
            : slot_edge_bit(slot_index);
        slot_wait_seen_[slot_index] = current;
        if (!slot_waiters_[slot_index].empty()) {
            WaitChange change;
            change.before = seen;
            change.after = current;
            change.slot_before = before;
            change.slot = slot_index;
            change.field_offset = field_offset;
            change.changed_mask = changed_mask;
            wake_waiters(slot_waiters_[slot_index], change);
        }
    }
    if (!slot.edges.empty() && !slot.trigger_pending) {
        slot.trigger_pending = true;
        trigger_queue_.push_back(slot_index);
    }
}

// Native code's change notifications live beside slot_changed so the
// notify-target loop inlines into them. On a worker (a parallel batch)
// slot_changed logs the change for the leader's replay.
void Interpreter::Impl::StaticKernel::native_notify(
    StaticKernelNativeFrame* frame, const std::uint32_t slot,
    const std::uint64_t changed)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::notify);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[2];
    }
    try {
        if (kernel.worker_lane_ == nullptr && !kernel.profile_) {
            // The leader: a slot with whole-slot readers only.
            kernel.scratch_.running_position = frame->position;
            const auto notify = kernel.slot_notify_[slot];
            if (notify.tracks) {
                kernel.last_writer_[slot] = kernel.member_process_[frame->member];
            }
            if (!notify.general) {
                for (auto index = notify.begin; index < notify.end; ++index) {
                    kernel.schedule_target_serial(kernel.notify_targets_[index]);
                }
                return;
            }
        }
        kernel.scratch().running_position = frame->position;
        if (kernel.slot_notify_[slot].tracks) {
            kernel.last_writer_[slot] = kernel.member_process_[frame->member];
        }
        kernel.slot_changed(slot, changed, nullptr);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_notify_field(
    StaticKernelNativeFrame* frame, const std::uint32_t slot,
    const std::uint64_t changed, const std::uint32_t field_offset)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::notify_field);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[2];
    }
    try {
        if (kernel.worker_lane_ == nullptr && !kernel.profile_) {
            kernel.scratch_.running_position = frame->position;
            const auto notify = kernel.slot_notify_[slot];
            if (notify.tracks) {
                kernel.last_writer_[slot] = kernel.member_process_[frame->member];
            }
            if (!notify.general) {
                for (auto index = notify.begin; index < notify.end; ++index) {
                    kernel.schedule_target_serial(kernel.notify_targets_[index]);
                }
                return;
            }
        }
        kernel.scratch().running_position = frame->position;
        if (kernel.slot_notify_[slot].tracks) {
            kernel.last_writer_[slot] = kernel.member_process_[frame->member];
        }
        kernel.slot_changed(slot, changed, nullptr, field_offset);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::write_slot_word(
    const std::uint32_t slot_index, const Word value, const std::uint32_t offset,
    const std::uint32_t width, const std::uint32_t member)
{
    auto& slot = slots_[slot_index];
    if (slot.resolved) {
        // A net with several sources holds their resolution.
        const WordSnapshot before(arena_.data() + slot.offset, slot.planes * slot.words);
        set_net_bits(slot_index, member_process_[member], offset, width,
            kernel_word::logic9_planes(value, width));
        if (!slot.silent
            && !std::equal(before.begin(), before.end(),
                arena_.begin() + slot.offset)) {
            slot_changed(slot_index, 0U, before.data());
        }
        return;
    }
    if (slot_notify_[slot_index].tracks) {
        last_writer_[slot_index] = member_process_[member];
    }
    if (slot.words != 1U) {
        auto* a = arena_.data() + slot.offset;
        auto* b = a + slot.words;
        const auto old = read_field(slot_index, offset, width);
        const auto m = kernel_word::mask(width);
        const Word next { value.a & m, value.b & m };
        const auto changed = (old.a ^ next.a) | (old.b ^ next.b);
        if (changed == 0U) {
            return;
        }
        const auto word = offset / 64U;
        const auto shift = offset % 64U;
        a[word] = (a[word] & ~(m << shift)) | (next.a << shift);
        b[word] = (b[word] & ~(m << shift)) | (next.b << shift);
        if (shift != 0U && shift + width > 64U && word + 1U < slot.words) {
            const auto spill = 64U - shift;
            a[word + 1U] = (a[word + 1U] & ~(m >> spill)) | (next.a >> spill);
            b[word + 1U] = (b[word + 1U] & ~(m >> spill)) | (next.b >> spill);
        }
        if (!slot.silent) {
            slot_changed(slot_index, changed, nullptr, offset);
        }
        return;
    }
    if (slot.silent) {
        auto& a = arena_[slot.offset];
        auto& b = arena_[slot.offset + 1U];
        if (offset == 0U && width == slot.width) {
            a = value.a;
            b = value.b;
        } else {
            const auto next = kernel_word::insert({ a, b }, value, offset, width);
            a = next.a;
            b = next.b;
        }
        return;
    }
    const auto old = slot_word(slot_index);
    const auto next = offset == 0U && width == slot.width
        ? value
        : kernel_word::insert(old, value, offset, width);
    const auto changed = (old.a ^ next.a) | (old.b ^ next.b);
    if (changed == 0U) {
        return;
    }
    arena_[slot.offset] = next.a;
    arena_[slot.offset + 1U] = next.b;
    slot_changed(slot_index, changed, nullptr);
}

void Interpreter::Impl::StaticKernel::write_slot_value(
    const std::uint32_t slot_index, const PackedLogic4& written,
    const std::optional<std::uint32_t> offset, const std::uint32_t member,
    const InstructionIndex instruction)
{
    auto& slot = slots_[slot_index];
    // A nine-valued register (a concatenation or selection of a VHDL-driven
    // net) stored to a four-state slot takes the VHDL-to-SystemVerilog value
    // mapping (IEEE 1800-2023 6.6 / 1076-2019 std_logic: 'U', 'W' and '-'
    // read as x, 'L' as 0, 'H' as 1), as the reference's normalize_signal_value
    // does. The planes of a Logic9 value are code planes, not value planes.
    std::optional<PackedLogic4> collapsed;
    if (written.is_logic9() && slot.planes != 4U && !slot.resolved) {
        collapsed.emplace(collapse_to_logic4(written));
    }
    const PackedLogic4& value = collapsed ? *collapsed : written;
    const auto width = static_cast<std::uint32_t>(value.width());
    if (offset) {
        if (*offset > slot.width || width > slot.width - *offset) {
            fail(member, instruction,
                "static kernel write is outside its signal");
        }
    } else if (width != slot.width) {
        fail(member, instruction,
            "static kernel write width does not match its signal");
    }
    if (slot.resolved) {
        const WordSnapshot before(arena_.data() + slot.offset, slot.planes * slot.words);
        set_net_value(slot_index, member_process_[member], offset.value_or(0U), value);
        if (!std::equal(before.begin(), before.end(), arena_.begin() + slot.offset)) {
            slot_changed(slot_index, 0U, before.data());
        }
        return;
    }
    if (slot.words == 1U) {
        const auto aval = value.aval_words();
        const auto bval = value.bval_words();
        write_slot_word(slot_index,
            { aval.empty() ? 0U : aval[0], bval.empty() ? 0U : bval[0] },
            offset.value_or(0U), width, member);
        return;
    }
    last_writer_[slot_index] = member_process_[member];
    auto next = offset ? insert_value(slot_value(slot_index), value, *offset)
                       : value;
    const WordSnapshot before(arena_.data() + slot.offset, 2U * slot.words);
    const auto aval = next.aval_words();
    const auto bval = next.bval_words();
    bool changed = false;
    for (std::uint32_t word = 0U; word < slot.words; ++word) {
        const auto a = word < aval.size() ? aval[word] : 0U;
        const auto b = word < bval.size() ? bval[word] : 0U;
        changed = changed || a != arena_[slot.offset + word]
            || b != arena_[slot.offset + slot.words + word];
        arena_[slot.offset + word] = a;
        arena_[slot.offset + slot.words + word] = b;
    }
    if (changed) {
        slot_changed(slot_index, 0U, before.data());
    }
}

void Interpreter::Impl::StaticKernel::store_slot_bits(
    const std::uint32_t slot_index, const PackedLogic4& value,
    const std::uint32_t offset)
{
    const auto& slot = slots_[slot_index];
    const auto width = static_cast<std::uint32_t>(value.width());
    for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
        copy_bits(arena_.data() + slot.offset + plane * slot.words, offset,
            value_plane(value, plane), width);
    }
}

void Interpreter::Impl::StaticKernel::write_slot_immediate(
    const std::uint32_t slot_index, PackedLogic4 value,
    const std::optional<std::uint32_t> offset, const std::uint32_t member,
    const InstructionIndex instruction)
{
    auto& slot = slots_[slot_index];
    value = Impl::coerce_value_kind(std::move(value),
        slot.planes == 4U || slot.resolved ? ValueKind::logic9 : ValueKind::logic4);
    const auto width = static_cast<std::uint32_t>(value.width());
    if (offset) {
        if (*offset > slot.width || width > slot.width - *offset
            || width == 0U) {
            fail(member, instruction,
                "static kernel write is outside its signal");
        }
    } else if (width != slot.width) {
        fail(member, instruction,
            "static kernel write width does not match its signal");
    }
    last_writer_[slot_index] = member_process_[member];
    const WordSnapshot before(
        arena_.data() + slot.offset, slot.planes * slot.words);
    if (slot.resolved) {
        set_net_value(slot_index, member_process_[member], offset.value_or(0U), value);
    } else {
        store_slot_bits(slot_index, value, offset.value_or(0U));
    }
    if (!std::equal(before.begin(), before.end(),
            arena_.begin() + slot.offset)) {
        slot_changed(slot_index, 0U, before.data());
    }
}

void Interpreter::Impl::StaticKernel::write_slot_null(const std::uint32_t slot_index,
    const std::uint32_t offset, const std::uint32_t width, const std::uint8_t kind,
    const std::uint32_t member)
{
    auto& slot = slots_[slot_index];
    if (offset > slot.width || width > slot.width - offset || width == 0U) {
        fail(member, 0U, "static kernel null transaction is outside its signal");
    }
    last_writer_[slot_index] = member_process_[member];
    const WordSnapshot before(
        arena_.data() + slot.offset, slot.planes * slot.words);
    set_net_null(slot_index, member_process_[member], offset, width, kind);
    if (!std::equal(before.begin(), before.end(),
            arena_.begin() + slot.offset)) {
        slot_changed(slot_index, 0U, before.data());
    }
}

void Interpreter::Impl::StaticKernel::store_slot_word(
    const std::uint32_t slot_index, const Word value, const std::uint32_t offset,
    const std::uint32_t width, const std::uint64_t unknown,
    const std::uint64_t weak)
{
    const auto& slot = slots_[slot_index];
    store_planes_word(arena_.data() + slot.offset, slot.words, slot.planes,
        value, offset, width, unknown, weak);
}

void Interpreter::Impl::StaticKernel::store_planes_word(std::uint64_t* const base,
    const std::uint32_t words, const std::uint32_t planes, const Word value,
    const std::uint32_t offset, const std::uint32_t width,
    const std::uint64_t unknown, const std::uint64_t weak)
{
    const bool narrow = offset + width <= 64U;
    const auto field = kernel_word::mask(width) << offset;
    const auto put = [&](std::uint64_t* plane, const std::uint64_t bits) {
        if (narrow) {
            *plane = (*plane & ~field) | ((bits << offset) & field);
            return;
        }
        const std::uint64_t words[1] = { bits };
        copy_bits(plane, offset, std::span<const std::uint64_t> { words, 1U },
            width);
    };
    if (planes == 4U) {
        const auto codes = kernel_word::logic9_planes(value, width, unknown, weak);
        put(base, codes.p0);
        put(base + words, codes.p1);
        put(base + 2U * words, codes.p2);
        put(base + 3U * words, codes.p3);
        return;
    }
    // A Logic4 slot reads 'W' and '-' as X.
    const auto coerced = kernel_word::coerce_weak(value, weak);
    put(base, coerced.a);
    put(base + words, coerced.b);
}

std::uint32_t Interpreter::Impl::StaticKernel::net_source_index(
    const std::uint32_t slot_index, const ProcessId process) const
{
    const auto& sources = slots_[slot_index].net_processes;
    for (std::uint32_t index = 0U; index < sources.size(); ++index) {
        if (sources[index] == process) {
            return index;
        }
    }
    // plan_static_kernel owns a resolved net only when each writer is one
    // of its drivers.
    throw std::logic_error("static kernel net write from a process that is not its driver");
}

kernel_word::Logic9Planes Interpreter::Impl::StaticKernel::net_constant_codes(
    const StaticKernelWrite& write) const
{
    const auto& constants = members_[write.member].compiled->wide_constants;
    const auto& low = constants[write.a];
    const auto& high = constants[write.a + 1U];
    return { low.a, low.b, high.a, high.b };
}

void Interpreter::Impl::StaticKernel::begin_net_pending(const Slot& slot)
{
    auto& pending = net_pending(slot);
    if (pending == 0U) {
        const auto block = net_block_words(slot);
        std::copy_n(arena_.data() + slot.offset, block,
            arena_.data() + slot.offset + block);
        pending = 1U;
    }
}

void Interpreter::Impl::StaticKernel::commit_net_pending(const Slot& slot) noexcept
{
    auto& pending = net_pending(slot);
    if (pending != 0U) {
        const auto block = net_block_words(slot);
        std::copy_n(arena_.data() + slot.offset + block, block,
            arena_.data() + slot.offset);
        pending = 0U;
    }
}

void Interpreter::Impl::StaticKernel::set_net_bits(const std::uint32_t slot_index,
    const ProcessId process, const std::uint32_t offset, const std::uint32_t width,
    const kernel_word::Logic9Planes& codes, const bool vhdl)
{
    if (width == 0U) {
        return;
    }
    const auto& slot = slots_[slot_index];
    const auto words = slot.words;
    const auto source_row
        = (slot.planes + 4U * net_source_index(slot_index, process)) * words;
    const std::array<std::uint64_t, 4> planes { codes.p0, codes.p1, codes.p2, codes.p3 };
    const auto word = offset / 64U;
    const auto shift = offset % 64U;
    const auto last = (offset + width - 1U) / 64U;
    if (vhdl) {
        begin_net_pending(slot);
    }
    // The block the write lands in: the next one for a VHDL assignment; the
    // current one for a SystemVerilog write, and the next as well while the
    // slot is pending.
    const auto put = [&](const bool next) {
        auto* source = arena_.data() + slot.offset
            + (next ? net_block_words(slot) : 0U) + source_row;
        if (shift + width <= 64U) {
            // Within one word (most writes): a masked insert.
            const auto field = kernel_word::mask(width) << shift;
            for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                auto& target = source[plane * words + word];
                target = (target & ~field) | ((planes[plane] << shift) & field);
            }
        } else {
            for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                copy_bits(source + plane * words, offset,
                    std::span<const std::uint64_t> { &planes[plane], 1U }, width);
            }
        }
        resolve_net_words(slot_index, word, last, next);
    };
    if (!vhdl) {
        put(false);
    }
    if (vhdl || net_pending(slot) != 0U) {
        put(true);
    }
}

void Interpreter::Impl::StaticKernel::set_net_value(const std::uint32_t slot_index,
    const ProcessId process, const std::uint32_t offset, const PackedLogic4& value,
    const bool vhdl)
{
    const auto width = static_cast<std::uint32_t>(value.width());
    if (width == 0U) {
        return;
    }
    const auto& slot = slots_[slot_index];
    const auto words = slot.words;
    const auto codes = Impl::coerce_value_kind(value, ValueKind::logic9);
    const auto source_row
        = (slot.planes + 4U * net_source_index(slot_index, process)) * words;
    if (vhdl) {
        begin_net_pending(slot);
    }
    const auto put = [&](const bool next) {
        auto* source = arena_.data() + slot.offset
            + (next ? net_block_words(slot) : 0U) + source_row;
        for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
            copy_bits(source + plane * words, offset, codes.logic9_plane_words(plane),
                width);
        }
        resolve_net_words(slot_index, offset / 64U, (offset + width - 1U) / 64U, next);
    };
    if (!vhdl) {
        put(false);
    }
    if (vhdl || net_pending(slot) != 0U) {
        put(true);
    }
}

void Interpreter::Impl::StaticKernel::set_net_null(const std::uint32_t slot_index,
    const ProcessId process, const std::uint32_t offset, const std::uint32_t width,
    const std::uint8_t kind, const bool vhdl)
{
    if (width == 0U) {
        return;
    }
    const auto& slot = slots_[slot_index];
    const auto words = slot.words;
    const auto source_row
        = (slot.planes + 4U * net_source_index(slot_index, process)) * words;
    // Planes 0 to 3 of 1110 (bus) or 1101 (register).
    const std::array<bool, 4> set { kind != 1U, kind == 1U, true, true };
    const std::vector<std::uint64_t> ones((width + 63U) / 64U, ~std::uint64_t { 0 });
    const std::vector<std::uint64_t> zeros(ones.size(), 0U);
    if (vhdl) {
        begin_net_pending(slot);
    }
    const auto put = [&](const bool next) {
        auto* source = arena_.data() + slot.offset
            + (next ? net_block_words(slot) : 0U) + source_row;
        for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
            copy_bits(source + plane * words, offset, set[plane] ? ones : zeros, width);
        }
        resolve_net_words(slot_index, offset / 64U, (offset + width - 1U) / 64U, next);
    };
    if (!vhdl) {
        put(false);
    }
    if (vhdl || net_pending(slot) != 0U) {
        put(true);
    }
}

void Interpreter::Impl::StaticKernel::resolve_nine_word(std::uint64_t* const value,
    const std::uint32_t words, const std::uint32_t rows, const std::uint32_t count,
    const std::uint32_t word, const std::uint32_t width)
{
    // The std_logic_1164 resolution (IEEE 1076-2019 14.7.3.2) of the sources
    // that drive each element, as runtime::resolve of Logic9 folds them: one
    // source is the element as it is (also '-'); with several, 'U' wins,
    // then 'X' and '-' (any of them), a strong 0 against a strong 1 is 'X',
    // a strong value wins over the weak ones and 'Z', 'W' or both 'L' and
    // 'H' give 'W', and the rest give 'L', 'H' or 'Z'. Generated code
    // resolves the same way (static_kernel_codegen, emit_net_resolve_word).
    // Codes: U 0000, X 0001, 0 0010, 1 0011, Z 0100, W 0101, L 0110, H 0111,
    // - 1000; 1111 is an element the source has no driver for, 1110 and 1101
    // one a null transaction disconnected from a bus or register driver
    // (IEEE 1076-2019 10.5.2.2, set_net_null): none of the three is a
    // source.
    std::uint64_t seen = 0U;
    std::uint64_t bus_null = 0U;
    std::uint64_t many = 0U;
    std::uint64_t any_u = 0U;
    std::uint64_t any_x = 0U;
    std::uint64_t has_0 = 0U;
    std::uint64_t has_1 = 0U;
    std::uint64_t has_w = 0U;
    std::uint64_t has_l = 0U;
    std::uint64_t has_h = 0U;
    std::array<std::uint64_t, 4> single { };
    for (std::uint32_t source = 0U; source < count; ++source) {
        const auto* planes = value + (rows + 4U * source) * words + word;
        const std::array<std::uint64_t, 4> p { planes[0], planes[words],
            planes[2U * words], planes[3U * words] };
        const auto present = ~(p[3] & p[2] & (p[1] | p[0]));
        bus_null |= p[3] & p[2] & p[1] & ~p[0];
        many |= seen & present;
        seen |= present;
        for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
            single[plane] |= p[plane] & present;
        }
        any_u |= ~p[3] & ~p[2] & ~p[1] & ~p[0];
        any_x |= (~p[3] & ~p[2] & ~p[1] & p[0]) | (p[3] & ~p[2] & ~p[1] & ~p[0]);
        has_0 |= ~p[3] & ~p[2] & p[1] & ~p[0];
        has_1 |= ~p[3] & ~p[2] & p[1] & p[0];
        has_w |= ~p[3] & p[2] & ~p[1] & p[0];
        has_l |= ~p[3] & p[2] & p[1] & ~p[0];
        has_h |= ~p[3] & p[2] & p[1] & p[0];
    }
    const auto unknown = ~any_u & (any_x | (has_0 & has_1));
    const auto strong = ~any_u & ~unknown;
    const auto zero = strong & has_0;
    const auto one = strong & has_1;
    const auto weak = strong & ~has_0 & ~has_1;
    const auto w_out = weak & (has_w | (has_l & has_h));
    const auto l_out = weak & ~w_out & has_l;
    const auto h_out = weak & ~w_out & has_h;
    const auto z_out = weak & ~w_out & ~has_l & ~has_h;
    const std::array<std::uint64_t, 4> codes {
        unknown | one | w_out | h_out,
        zero | one | l_out | h_out,
        z_out | w_out | l_out | h_out,
        0U,
    };
    const auto bits = width - 64U * word;
    const auto m = bits >= 64U ? ~std::uint64_t { 0 } : kernel_word::mask(bits);
    // An element without a source is 'Z' (0100) when a bus driver of it is
    // disconnected, the resolution of a null array; otherwise it keeps its
    // value: a register's, or the default of one no process drives
    // (14.7.3.2).
    const auto empty_bus = ~seen & bus_null;
    const auto keep = ~seen & ~bus_null;
    for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
        auto& target = value[plane * words + word];
        target = ((seen & ((many & codes[plane]) | (~many & single[plane])))
                     | (plane == 2U ? empty_bus : std::uint64_t { 0 })
                     | (keep & target))
            & m;
    }
}

void Interpreter::Impl::StaticKernel::resolve_net_words(const std::uint32_t slot_index,
    const std::uint32_t first, const std::uint32_t last, const bool next)
{
    const auto& slot = slots_[slot_index];
    if (slot.user) {
        if (!next) {
            if (slot.driving_slot != no_slot) {
                resolve_split_now(slot_index);
            } else if (nettype_slot(slot_index)) {
                queue_nettype_resolution(slot_index);
            } else {
                resolve_user_slot(slot_index);
            }
        }
        return;
    }
    const auto words = slot.words;
    const auto count = static_cast<std::uint32_t>(slot.net_processes.size());
    auto* const value = arena_.data() + slot.offset
        + (next ? net_block_words(slot) : 0U);
    if (slot.nine()) {
        for (auto word = first; word <= last && word < words; ++word) {
            resolve_nine_word(value, words, slot.planes, count, word, slot.width);
        }
        return;
    }
    for (auto word = first; word <= last && word < words; ++word) {
        // Per element: the values a strong source drives (0, 1, both for
        // an unknown) and those a weak one does ('L', 'H', 'W'). Strong
        // sources decide; weak ones only where no strong source drives, and
        // z where none drives (IEEE 1800-2023 28.12, the fsim logic mapping
        // for a VHDL driver of a SystemVerilog net). Generated code resolves
        // the same way (static_kernel_codegen, emit_store_net).
        std::uint64_t strong0 = 0U;
        std::uint64_t strong1 = 0U;
        std::uint64_t weak0 = 0U;
        std::uint64_t weak1 = 0U;
        for (std::uint32_t source = 0U; source < count; ++source) {
            // Codes: U 0000, X 0001, 0 0010, 1 0011, Z 0100, W 0101,
            // L 0110, H 0111, - 1000.
            const auto* planes = value + (slot.planes + 4U * source) * words + word;
            const auto p0 = planes[0];
            const auto p1 = planes[words];
            const auto p2 = planes[2U * words];
            const auto p3 = planes[3U * words];
            const auto unknown = p3 | (~p2 & ~p1);
            const auto known = ~p3 & ~p2 & p1;
            const auto weak = ~p3 & p2 & (p1 | p0);
            strong0 |= unknown | (known & ~p0);
            strong1 |= unknown | (known & p0);
            weak0 |= weak & ~(p1 & p0);
            weak1 |= weak & p0;
        }
        const auto strong = strong0 | strong1;
        const auto zero = strong0 | (~strong & weak0);
        const auto one = strong1 | (~strong & weak1);
        const auto bits = slot.width - 64U * word;
        const auto m = bits >= 64U ? ~std::uint64_t { 0 } : kernel_word::mask(bits);
        value[word] = one & m;
        value[words + word] = ~(zero ^ one) & m;
    }
}

void Interpreter::Impl::StaticKernel::resolve_user_slot(const std::uint32_t slot_index)
{
    const auto& slot = slots_[slot_index];
    // A split formal's own drivers resolve into its mirror (Slot::driving_slot)
    // by the function over all of them (IEEE 1076-2019 14.7.3.2).
    const bool split = slot.driving_slot != no_slot;
    const auto& resolver = impl_.vhdl_resolvers.at(slot.signal);
    const auto target_slot = split ? slot.driving_slot : slot_index;
    const auto words = slot.words;
    const auto width = slot.width;
    // A source a null transaction disconnected (1110 from a bus driver,
    // 1101 from a register's; set_net_null) is no source (IEEE 1076-2019
    // 14.7.3.2); a guarded signal's driver is disconnected as a whole.
    std::vector<std::size_t> connected;
    connected.reserve(slot.net_processes.size());
    for (std::size_t source = 0U; source < slot.net_processes.size(); ++source) {
        const auto* planes = arena_.data() + slot.offset
            + (slot.planes + 4U * source) * words;
        // The elements the source's null transaction made null; a source
        // with only some of them null is an error (14.7.3.2).
        std::size_t nulls { };
        for (std::uint32_t word = 0U; word < words; ++word) {
            const auto bits = width - 64U * word;
            const auto null = planes[3U * words + word] & planes[2U * words + word]
                & (planes[words + word] ^ planes[word])
                & (bits >= 64U ? ~std::uint64_t { 0 } : kernel_word::mask(bits));
            nulls += static_cast<std::size_t>(std::popcount(null));
        }
        if (nulls == 0U) {
            connected.push_back(source);
        } else if (nulls != width) {
            throw VhdlPartialNullSourceError(impl_.get_signal_cold(slot.signal).name);
        }
    }
    // A split formal of a std_logic subtype has no program of its own: its
    // sources resolve as std_logic_1164's function does (resolve_nine_word)
    // into the mirror, which keeps its value where no source drives an
    // element, a bus's null array giving 'Z' (IEEE 1076-2019 14.7.3.2).
    if (split && !split_programs_.contains(slot_index) && slot.planes != 4U) {
        // An unresolved formal of two planes has one driver per scalar
        // subelement: each element's driving value is its own driver's
        // (IEEE 1076-2019 14.7.2, 14.7.3.2). A driver of some scalar
        // subelements is no source of the others (code 1111 there, set
        // where the kernel lays out the formal's sources), so each source
        // gives the mirror only the elements it drives; an element no
        // source drives keeps the mirror's value.
        const auto& mirror = slots_[target_slot];
        for (const auto source : connected) {
            const auto* planes = arena_.data() + slot.offset
                + (slot.planes + 4U * source) * words;
            const auto plane = [&](const std::uint32_t index) {
                return std::span<const std::uint64_t> { planes + index * words, words };
            };
            const auto value = Impl::coerce_value_kind(
                PackedLogic4::from_logic9_word_planes(
                    width, plane(0U), plane(1U), plane(2U), plane(3U)),
                ValueKind::logic4);
            for (std::uint32_t word = 0U; word < words; ++word) {
                const auto bits = width - 64U * word;
                const auto driven = ~(planes[word] & planes[words + word]
                                        & planes[2U * words + word]
                                        & planes[3U * words + word])
                    & (bits >= 64U ? ~std::uint64_t { 0 } : kernel_word::mask(bits));
                for (std::uint32_t index = 0U; index < mirror.planes; ++index) {
                    const auto source_words = value_plane(value, index);
                    const auto source_bits
                        = word < source_words.size() ? source_words[word] : 0U;
                    auto& held = arena_[mirror.offset + index * mirror.words + word];
                    held = (held & ~driven) | (source_bits & driven);
                }
            }
        }
        return;
    }
    if (split && !split_programs_.contains(slot_index)) {
        const auto& mirror = slots_[target_slot];
        const auto sources = static_cast<std::uint32_t>(slot.net_processes.size());
        const std::size_t block
            = (std::size_t { slot.planes } + 4U * sources) * words;
        std::vector<std::uint64_t> scratch(arena_.begin() + slot.offset,
            arena_.begin() + slot.offset + static_cast<std::ptrdiff_t>(block));
        std::copy_n(arena_.data() + mirror.offset,
            std::size_t { mirror.planes } * words, scratch.data());
        for (std::uint32_t word = 0U; word < words; ++word) {
            resolve_nine_word(scratch.data(), words, slot.planes, sources, word, width);
        }
        std::copy_n(scratch.data(), std::size_t { mirror.planes } * words,
            arena_.data() + mirror.offset);
        return;
    }
    const auto count = connected.size();
    auto program = split ? split_programs_.at(slot_index)
                         : VhdlResolverVariant { resolver.process, resolver.input,
                               resolver.output };
    if (count != slot.net_processes.size()) {
        // With no connected driver a bus takes the function's result for a
        // null array (null_value) and a register keeps its value; otherwise
        // the program for the connected count runs (the host's
        // run_vhdl_resolver).
        if (count == 0U) {
            if (resolver.guarded_kind == 1U && resolver.null_value) {
                store_slot_bits(target_slot,
                    Impl::coerce_value_kind(*resolver.null_value,
                        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4),
                    0U);
            }
            return;
        }
        if (count >= resolver.variants.size()) {
            throw std::invalid_argument { "VHDL resolved signal has no resolver "
                                          "for its connected drivers" };
        }
        program = resolver.variants[count];
    }
    // A slot of nine states passes the drivers' STD_ULOGIC values, as the
    // host's run_vhdl_resolver does.
    const auto kind = slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4;
    PackedLogic4 driving { width * count, Logic4::x };
    if (kind == ValueKind::logic9) {
        driving.fill(Logic9::u);
    }
    for (std::size_t index = 0U; index < count; ++index) {
        const auto source = connected[index];
        const auto* planes = arena_.data() + slot.offset
            + (slot.planes + 4U * source) * words;
        const auto plane = [&](const std::uint32_t index) {
            return std::span<const std::uint64_t> { planes + index * words, words };
        };
        driving.insert_bits(Impl::coerce_value_kind(
                                PackedLogic4::from_logic9_word_planes(width,
                                    plane(0U), plane(1U), plane(2U), plane(3U)),
                                kind),
            (count - 1U - index) * width);
    }
    auto value = Impl::coerce_value_kind(
        run_resolver(program.process, std::move(driving), program.input,
            program.output, std::nullopt),
        kind);
    if (value.width() != width) {
        throw std::runtime_error("VHDL resolution function result width "
            + std::to_string(value.width()) + " does not match its signal ("
            + std::to_string(width) + ")");
    }
    store_slot_bits(target_slot, value, 0U);
}

PackedLogic4 Interpreter::Impl::StaticKernel::net_source_value(
    const std::uint32_t slot_index, const std::uint32_t source) const
{
    const auto& slot = slots_[slot_index];
    const auto words = slot.words;
    const auto* planes
        = arena_.data() + slot.offset + (slot.planes + 4U * source) * words;
    std::vector<std::uint64_t> driven;
    {
        // An element the process has no driver for reads 'Z' in the
        // driver's public value (1111 is no driver, Slot::net_processes:
        // a nine-state slot's, or a split formal's of two planes whose
        // driver drives some of its scalar subelements, IEEE 1076-2019
        // 14.7.3.2), and so does one a null transaction disconnected (1110
        // from a bus, 1101 from a register; set_net_null). Every source
        // holds Logic9 codes, whose valid values never set both high planes.
        driven.assign(planes, planes + 4U * words);
        for (std::uint32_t word = 0U; word < words; ++word) {
            const auto p0 = driven[word];
            const auto p1 = driven[words + word];
            const auto p2 = driven[2U * words + word];
            const auto p3 = driven[3U * words + word];
            const auto absent = p3 & p2 & (p1 | p0);
            driven[word] &= ~absent;
            driven[words + word] &= ~absent;
            driven[3U * words + word] &= ~absent;
        }
        planes = driven.data();
    }
    const auto plane = [&](const std::uint32_t index) {
        return std::span<const std::uint64_t> { planes + index * words, words };
    };
    return PackedLogic4::from_logic9_word_planes(
        slot.width, plane(0U), plane(1U), plane(2U), plane(3U));
}

std::optional<PackedLogic4> Interpreter::Impl::StaticKernel::driver_value(
    const ProcessId process, const SignalId signal) const
{
    // The source of a member on a resolved slot the kernel owns is its
    // driver: its current value is in the arena, whatever the host's copy
    // of the net (IEEE 1076-2019 14.7.2).
    if (signal >= slot_of_signal_.size()) {
        return std::nullopt;
    }
    const auto slot_index = slot_of_signal_[signal];
    if (slot_index == no_slot) {
        return std::nullopt;
    }
    const auto& slot = slots_[slot_index];
    if (!slot.resolved) {
        // One source per element: a member's driver of the bits it writes
        // holds the slot's value (14.7.3.2), unless a force or assignment
        // of the host overrides it (the host's driver then) or a lazy
        // writer has not run (materialize refreshes it).
        if (!slot.disjoint_writers || !slot.lazy_writers.empty()
            || (slot_index < slot_override_.size()
                && slot_override_[slot_index] != 0U)
            || std::ranges::none_of(slot.writers,
                [&](const WriterRegion& writer) {
                    return writer.process == process;
                })) {
            return std::nullopt;
        }
        return slot_value(slot_index);
    }
    const auto& sources = slot.net_processes;
    for (std::uint32_t source = 0U; source < sources.size(); ++source) {
        if (sources[source] == process) {
            return net_source_value(slot_index, source);
        }
    }
    return std::nullopt;
}

std::optional<bool> Interpreter::Impl::StaticKernel::driver_disconnected(
    const ProcessId process, const SignalId signal, const std::uint32_t offset,
    const std::uint32_t width) const
{
    if (signal >= slot_of_signal_.size() || slot_of_signal_[signal] == no_slot) {
        return std::nullopt;
    }
    const auto slot_index = slot_of_signal_[signal];
    const auto& slot = slots_[slot_index];
    if (!slot.resolved || !slot.nine()) {
        return std::nullopt;
    }
    if (offset > slot.width || width > slot.width - offset) {
        return false;
    }
    const auto& sources = slot.net_processes;
    for (std::uint32_t source = 0U; source < sources.size(); ++source) {
        if (sources[source] != process) {
            continue;
        }
        // A disconnected element's code is 1110 (bus) or 1101 (register).
        const auto words = slot.words;
        const auto* planes
            = arena_.data() + slot.offset + (slot.planes + 4U * source) * words;
        for (std::uint32_t bit = offset; bit < offset + width; ++bit) {
            const auto code = [&](const std::uint32_t plane) {
                return (planes[plane * words + bit / 64U] >> (bit % 64U)) & 1U;
            };
            if (!(code(3U) && code(2U) && (code(1U) != code(0U)))) {
                return false;
            }
        }
        return true;
    }
    return false;
}

void Interpreter::Impl::StaticKernel::publish_net_sources(
    const std::uint32_t slot_index, const std::optional<SignalUpdateDomain> domain)
{
    const auto& slot = slots_[slot_index];
    const auto words = slot.words;
    if (slot.driving_slot != no_slot) {
        // A split formal's drivers resolve into its mirror (Slot::driving_slot);
        // the host's copy holds its effective value only.
        return;
    }
    std::optional<PackedLogic4> kept;
    for (std::uint32_t source = 0U; source < slot.net_processes.size(); ++source) {
        const auto* planes
            = arena_.data() + slot.offset + (slot.planes + 4U * source) * words;
        const auto plane = [&](const std::uint32_t index) {
            return std::span<const std::uint64_t> { planes + index * words, words };
        };
        const auto process = slot.net_processes[source];
        // A dormant source has no driver yet (Interpreter::add_host_driver
        // registers it): nothing of it reaches the host.
        if (!impl_.dormant_driver_regions.empty()
            && impl_.dormant_driver_regions.contains({ process, slot.signal })) {
            continue;
        }
        if (slot.user) {
            // The elements of a user-resolved signal's driver a null
            // transaction made null (resolve_user_slot): the host learns
            // them (vhdl_null_elements); a value reconnects them. A driver
            // with all of them null is no source and has no value to
            // stage; the host resolves the signal again from its connected
            // drivers (run_vhdl_resolver).
            std::vector<std::uint8_t> kinds;
            std::size_t nulls { };
            for (std::uint32_t word = 0U; word < words; ++word) {
                const auto bus = planes[3U * words + word] & planes[2U * words + word]
                    & planes[words + word] & ~planes[word];
                const auto reg = planes[3U * words + word] & planes[2U * words + word]
                    & ~planes[words + word] & planes[word];
                if ((bus | reg) == 0U) {
                    continue;
                }
                kinds.resize(slot.width, 0U);
                for (std::uint32_t bit = 0U; bit < 64U && 64U * word + bit < slot.width;
                     ++bit) {
                    if (((bus >> bit) & 1U) != 0U) {
                        kinds[64U * word + bit] = 1U;
                        ++nulls;
                    } else if (((reg >> bit) & 1U) != 0U) {
                        kinds[64U * word + bit] = 2U;
                        ++nulls;
                    }
                }
            }
            const bool wholly = nulls == slot.width;
            if (!kinds.empty() || impl_.vhdl_null_elements.contains(slot.signal)) {
                impl_.publish_vhdl_null_elements(process, slot.signal,
                    std::move(kinds), PackedLogic4 { });
            }
            if (wholly) {
                continue;
            }
        }
        std::vector<std::uint64_t> driven;
        if (slot.nine()) {
            // An element the process has no driver for reads 'Z' in the
            // driver's public value (1111 is no driver, Slot::net_processes),
            // and so does one a null transaction disconnected (1110 from a
            // bus, 1101 from a register; set_net_null), which the host
            // learns as such (vhdl_null_elements).
            driven.assign(planes, planes + 4U * words);
            std::vector<std::uint8_t> kinds;
            for (std::uint32_t word = 0U; word < words; ++word) {
                const auto p0 = driven[word];
                const auto p1 = driven[words + word];
                const auto p2 = driven[2U * words + word];
                const auto p3 = driven[3U * words + word];
                const auto bus = p3 & p2 & p1 & ~p0;
                const auto reg = p3 & p2 & ~p1 & p0;
                const auto absent = (p3 & p2 & p1 & p0) | bus | reg;
                driven[word] &= ~absent;
                driven[words + word] &= ~absent;
                driven[3U * words + word] &= ~absent;
                if ((bus | reg) == 0U) {
                    continue;
                }
                kinds.resize(slot.width, 0U);
                for (std::uint32_t bit = 0U; bit < 64U && 64U * word + bit < slot.width;
                     ++bit) {
                    if (((bus >> bit) & 1U) != 0U) {
                        kinds[64U * word + bit] = 1U;
                    } else if (((reg >> bit) & 1U) != 0U) {
                        kinds[64U * word + bit] = 2U;
                    }
                }
            }
            if (!slot.user
                && (!kinds.empty()
                    || impl_.vhdl_null_elements.contains(slot.signal))) {
                if (!kept) {
                    kept = Impl::coerce_value_kind(slot_value(slot_index),
                        ValueKind::logic9);
                }
                impl_.publish_vhdl_null_elements(process, slot.signal,
                    std::move(kinds), *kept);
            }
            planes = driven.data();
        }
        auto value = PackedLogic4::from_logic9_word_planes(
            slot.width, plane(0U), plane(1U), plane(2U), plane(3U));
        if (domain) {
            impl_.stage_update(process, slot.signal, std::move(value), *domain);
        } else {
            impl_.commit_driver(process, slot.signal, std::move(value));
        }
    }
}

void Interpreter::Impl::StaticKernel::feed_source_wire(
    const Wire& wire, const bool now)
{
    const auto value = wire_value(wire);
    set_net_value(wire.target, slots_[wire.target].net_processes[wire.target_source],
        wire.target_offset, value, !now);
}

void Interpreter::Impl::StaticKernel::resolve_split_now(const std::uint32_t slot_index)
{
    // A write that lands at once (a matured transaction, a deposit) changes
    // the formal's driving value outside the update commit: the mirror's
    // readers, the sources it feeds and the actuals they resolve follow in
    // the same step, as a wired formal's do (follow_slot_update). The
    // transactions that mature in one time step are resolved together, the
    // formals deepest first (flush_split_updates).
    if (defer_splits_ && !settling_splits_) {
        if (std::ranges::find(pending_splits_, slot_index) == pending_splits_.end()) {
            pending_splits_.push_back(slot_index);
        }
        return;
    }
    propagate_split(slot_index);
}

void Interpreter::Impl::StaticKernel::propagate_split(const std::uint32_t slot_index)
{
    const auto mirror = slots_[slot_index].driving_slot;
    const auto& held = slots_[mirror];
    const WordSnapshot before(
        arena_.data() + held.offset, static_cast<std::size_t>(held.planes) * held.words);
    resolve_user_slot(slot_index);
    if (settling_splits_
        || std::equal(before.begin(), before.end(), arena_.begin() + held.offset)) {
        return;
    }
    slot_changed(mirror, 0U, before.data());
    const auto [begin, end] = slot_wires_[mirror];
    for (auto index = begin; index < end; ++index) {
        const auto& wire = wires_[index];
        if (wire.target_source == std::numeric_limits<std::uint32_t>::max()) {
            // An unresolved actual converted from the mirror (a conversion
            // wire, IEEE 1076-2019 6.5.7.1) takes the new driving value in
            // the same step.
            const auto& target = slots_[wire.target];
            const WordSnapshot target_before(arena_.data() + target.offset,
                static_cast<std::size_t>(target.planes) * target.words);
            if (!copy_wire(wire)) {
                continue;
            }
            if (!defer_splits_) {
                slot_changed(wire.target, 0U, target_before.data());
                follow_slot_update(wire.target);
            } else if (std::ranges::none_of(changed_actuals_,
                           [&](const auto& entry) { return entry.first == wire.target; })) {
                changed_actuals_.emplace_back(wire.target,
                    std::vector<std::uint64_t>(
                        target_before.begin(), target_before.end()));
            }
            continue;
        }
        const auto& actual = slots_[wire.target];
        const WordSnapshot actual_before(arena_.data() + actual.offset,
            static_cast<std::size_t>(actual.planes) * actual.words);
        feed_source_wire(wire, true);
        if (std::equal(actual_before.begin(), actual_before.end(),
                arena_.begin() + actual.offset)) {
            continue;
        }
        if (!defer_splits_) {
            slot_changed(wire.target, 0U, actual_before.data());
            follow_slot_update(wire.target);
        } else if (std::ranges::none_of(changed_actuals_,
                       [&](const auto& entry) { return entry.first == wire.target; })) {
            changed_actuals_.emplace_back(wire.target,
                std::vector<std::uint64_t>(actual_before.begin(), actual_before.end()));
        }
    }
}

void Interpreter::Impl::StaticKernel::flush_split_updates()
{
    // The formals resolve deepest first, whichever chain they belong to, and
    // the actuals they changed then follow in declaration order: the host's
    // update commit does the same (drain_vhdl_resolutions).
    defer_splits_ = true;
    while (!pending_splits_.empty()) {
        auto pick = pending_splits_.begin();
        for (auto at = pending_splits_.begin(); at != pending_splits_.end(); ++at) {
            if (slots_[*at].level > slots_[*pick].level
                || (slots_[*at].level == slots_[*pick].level && *at < *pick)) {
                pick = at;
            }
        }
        const auto slot = *pick;
        pending_splits_.erase(pick);
        propagate_split(slot);
    }
    defer_splits_ = false;
    std::ranges::sort(changed_actuals_, {}, &decltype(changed_actuals_)::value_type::first);
    auto changed = std::move(changed_actuals_);
    changed_actuals_.clear();
    for (const auto& [slot, before] : changed) {
        slot_changed(slot, 0U, before.data());
        follow_slot_update(slot);
    }
}

bool Interpreter::Impl::StaticKernel::resolve_split(const std::uint32_t slot_index)
{
    // The formal's own drivers give its driving value, which the mirror holds
    // (IEEE 1076-2019 14.7.3.2).
    const auto& mirror = slots_[slots_[slot_index].driving_slot];
    const auto words = static_cast<std::size_t>(mirror.planes) * mirror.words;
    const std::vector<std::uint64_t> before(arena_.begin() + mirror.offset,
        arena_.begin() + mirror.offset + static_cast<std::ptrdiff_t>(words));
    resolve_user_slot(slot_index);
    return !std::equal(before.begin(), before.end(), arena_.begin() + mirror.offset);
}

void Interpreter::Impl::StaticKernel::settle_splits()
{
    // Initialization (IEEE 1076-2019 14.7.5.2) is the update commit's order
    // once: the driving values bottom-up (a formal's own drivers into its
    // mirror, which feeds the source of its actual, the formals deepest
    // first; Slot::level), then the effective values top-down (each actual's
    // value to its formals, shallowest first, and the wires that follow).
    // The levels follow the instance tree, so there is no cycle.
    quiet_commit_ = true;
    settling_splits_ = true;
    std::vector<std::uint32_t> formals;
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        if (slots_[index].driving_slot != no_slot) {
            formals.push_back(index);
        }
    }
    std::ranges::stable_sort(formals, {}, [&](const std::uint32_t slot) {
        return slots_[slot].level;
    });
    const auto none = std::numeric_limits<std::uint32_t>::max();
    for (auto formal = formals.rbegin(); formal != formals.rend(); ++formal) {
        if (slots_[*formal].user) {
            resolve_split(*formal);
        }
        const auto [begin, end] = slot_wires_[slots_[*formal].driving_slot];
        for (auto index = begin; index < end; ++index) {
            const auto& wire = wires_[index];
            if (wire.target_source == none) {
                continue;
            }
            feed_source_wire(wire, true);
            // The next block follows the current one.
            const auto& target = slots_[wire.target];
            std::copy_n(arena_.data() + target.offset,
                std::size_t { target.planes } * target.words,
                arena_.data() + target.offset + net_block_words(target));
        }
    }
    // The other sources of resolved actuals (a resolved formal's value, an
    // out formal its entity reads): each conversion driver starts at its
    // program's value over its source's initial value, and a source may be
    // another such actual, so the wires repeat until the values settle
    // (IEEE 1076-2019 14.7.3.2, 14.7.5.2). A mirror's wires were fed above.
    for (std::size_t pass = 0U; pass <= wires_.size(); ++pass) {
        bool changed = false;
        for (const auto& wire : wires_) {
            if (wire.target_source == none || slots_[wire.source].split_mirror) {
                continue;
            }
            const auto& target = slots_[wire.target];
            const auto words = std::size_t { target.planes } * target.words;
            const WordSnapshot before(arena_.data() + target.offset, words);
            feed_source_wire(wire, true);
            std::copy_n(arena_.data() + target.offset, words,
                arena_.data() + target.offset + net_block_words(target));
            changed = changed
                || !std::equal(before.begin(), before.end(),
                    arena_.begin() + target.offset);
        }
        if (!changed) {
            break;
        }
    }
    // The wires that follow a slot's new value, chained.
    const auto follow = [&](const std::uint32_t slot_index) {
        std::vector<std::uint32_t> updated { slot_index };
        for (std::size_t at = 0U; at < updated.size(); ++at) {
            if (at > wires_.size()) {
                throw std::logic_error("static kernel wiring has a cycle");
            }
            const auto [begin, end] = slot_wires_[updated[at]];
            for (auto index = begin; index < end; ++index) {
                if (wires_[index].target_source == none) {
                    copy_wire(wires_[index]);
                    updated.push_back(wires_[index].target);
                }
            }
        }
    };
    for (const auto& wire : wires_) {
        if (wire.target_source != none) {
            follow(wire.target);
        }
    }
    for (const auto formal : formals) {
        for (const auto& wire : wires_) {
            if (wire.target == formal && wire.target_source == none) {
                copy_wire(wire);
            }
        }
        follow(formal);
    }
    // The conversions of ordinary signals and of mirrors, chained: repeat
    // until the values settle (IEEE 1076-2019 14.7.5.2).
    for (std::size_t pass = 0U; has_convert_wires_ && pass <= wires_.size(); ++pass) {
        bool changed = false;
        for (const auto& wire : wires_) {
            if (wire.target_source == none) {
                changed = copy_wire(wire) || changed;
            }
        }
        if (!changed) {
            break;
        }
    }
    quiet_commit_ = false;
    settling_splits_ = false;
}

PackedLogic4 Interpreter::Impl::StaticKernel::wire_value(const Wire& wire)
{
    if (wire.convert == std::numeric_limits<ProcessId>::max()) {
        return slot_value(wire.source).extract_bits(wire.offset, wire.width);
    }
    // The conversion function or type conversion of the source's current
    // value (IEEE 1076-2019 6.5.7.1): one pass of its program, which the
    // kernel runs as it runs a resolution function (run_resolver).
    const auto& to = slots_[wire.target];
    auto value = Impl::coerce_value_kind(
        run_resolver(wire.convert, std::nullopt, 0U, wire.convert_output,
            std::nullopt),
        to.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    if (value.width() != wire.width) {
        throw std::runtime_error("VHDL conversion result width "
            + std::to_string(value.width()) + " does not match its target ("
            + std::to_string(wire.width) + ")");
    }
    return value;
}

bool Interpreter::Impl::StaticKernel::copy_converted_wire(const Wire& wire)
{
    const auto& to = slots_[wire.target];
    const WordSnapshot before(arena_.data() + to.offset,
        static_cast<std::size_t>(to.planes) * to.words);
    store_slot_bits(wire.target, wire_value(wire), wire.target_offset);
    return !std::equal(before.begin(), before.end(), arena_.begin() + to.offset);
}

bool Interpreter::Impl::StaticKernel::copy_wire(const Wire& wire)
{
    if (wire.target_source != std::numeric_limits<std::uint32_t>::max())
        [[unlikely]] {
        return false;
    }
    if (wire.convert != std::numeric_limits<ProcessId>::max()) [[unlikely]] {
        return copy_converted_wire(wire);
    }
    const auto& from = slots_[wire.source];
    const auto& to = slots_[wire.target];
    bool changed = false;
    for (std::uint32_t plane = 0U; plane < to.planes; ++plane) {
        const auto* source = arena_.data() + from.offset + plane * from.words;
        auto* target = arena_.data() + to.offset + plane * to.words;
        for (std::uint32_t done = 0U; done < wire.width;) {
            // At most to the end of the target word.
            const auto bit = wire.target_offset + done;
            const auto chunk = std::min(64U - bit % 64U, wire.width - done);
            const auto bits = read_plane_bits(
                source, from.words, wire.offset + done, chunk);
            auto& out = target[bit / 64U];
            const auto mask = kernel_word::mask(chunk) << (bit % 64U);
            const auto next = (out & ~mask) | (bits << (bit % 64U));
            changed = changed || next != out;
            out = next;
            done += chunk;
        }
    }
    return changed;
}

void Interpreter::Impl::StaticKernel::begin_update_cycle() noexcept
{
    // The kernel's cycle: a warped step's are past the scheduler's.
    const auto key = std::pair { kernel_now(), kernel_delta() };
    if (history_import_key_ == key) {
        history_import_key_.reset();
    } else {
        history_new_cycle();
    }
    history_update_key_ = key;
}

void Interpreter::Impl::StaticKernel::begin_import_cycle() noexcept
{
    if (impl_.scheduler.current_phase() != SchedulerPhase::update) {
        return;
    }
    const auto key = std::pair { impl_.scheduler.now(), impl_.scheduler.delta() };
    if (history_update_key_ == key || history_import_key_ == key) {
        return;
    }
    history_new_cycle();
    history_import_key_ = key;
}

void Interpreter::Impl::StaticKernel::commit_round()
{
    // After time zero (whose delta order the collapsed members' readers may
    // observe; plan_delta_collapse) a collapsed member woken by this update
    // phase runs in it. The kernel's own time: a warped step is past the
    // scheduler's.
    collapsing_ = collapse_enabled_ && kernel_now() != 0U;
    // A new update cycle: the events and transactions of the previous one
    // are past (IEEE 1076-2019 16.2.4).
    begin_update_cycle();
    if (collapsing_ && !guard_groups_.empty()) {
        ++guard_commit_;
        if (const auto now = kernel_now(); now != guard_time_) {
            guard_time_ = now;
            ++guard_epoch_;
        }
    }
    commit_writes();
    if (collapse_pending_ != 0U) {
        run_collapsed();
    }
    collapsing_ = false;
}

namespace {

/// The selection a history attribute query names (SignalEvent, SignalActive,
/// SignalLastValue, SignalLastEvent, SignalLastActive), else none.
std::optional<SignalSelection> attribute_selection(const Operation& operation)
{
    return visit_operation([](const auto& op) -> std::optional<SignalSelection> {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, SignalEvent> || std::is_same_v<T, SignalActive>
            || std::is_same_v<T, SignalLastValue> || std::is_same_v<T, SignalLastEvent>
            || std::is_same_v<T, SignalLastActive>) {
            return op.selection;
        } else {
            return std::nullopt;
        }
    }, operation);
}

} // namespace

void Interpreter::Impl::StaticKernel::build_histories()
{
    // The histories a member queries (IEEE 1076-2019 16.2.4). A history slot
    // is notified on the general path of every change, never silent, and
    // handed to the leader by a domain lane: the same needs as a slot a
    // thread waits on.
    slot_history_.assign(slots_.size(), no_slot);
    slot_history_end_.assign(slots_.size(), no_slot);
    histories_.clear();
    history_words_.clear();
    history_current_.clear();
    history_slots_.clear();
    std::vector<SlotHistory> keys;
    const auto note_transaction_wait = [&](const SignalId signal) {
        if (signal >= slot_of_signal_.size()
            || slot_of_signal_[signal] == no_slot) {
            return;
        }
        SlotHistory key;
        key.slot = slot_of_signal_[signal];
        key.whole = true;
        key.width = slots_[key.slot].width;
        keys.push_back(key);
    };
    // A contextual program's query of slot k needs the history of every
    // actual k may bind (REPLAN R3 step 4b), with the query's selection.
    const auto note_query = [&](const SignalId signal,
                                const std::optional<SignalSelection>& selection) {
        if (signal >= slot_of_signal_.size() || slot_of_signal_[signal] == no_slot) {
            return;
        }
        SlotHistory key;
        key.slot = slot_of_signal_[signal];
        const auto& state = slots_[key.slot];
        key.whole = !selection;
        key.offset = selection ? selection->offset : 0U;
        key.width = selection ? selection->width : state.width;
        if (key.width != 0U && key.offset <= state.width
            && key.width <= state.width - key.offset) {
            keys.push_back(key);
        }
    };
    for (const auto& member : members_) {
        for (const auto& [at, slot] : member.attribute_slots) {
            if (slot >= member.slot_actuals.size()) {
                continue;
            }
            const auto selection = attribute_selection(member.operations()[at]);
            for (const auto actual : member.slot_actuals[slot]) {
                note_query(actual, selection);
            }
        }
    }
    for (const auto& member : members_) {
        // A wait on a kernel signal's transactions (S'TRANSACTION, IEEE
        // 1076-2019 16.2.4) needs its transactions recorded and wakes on them.
        for (const auto& entry : member.wait_sensitivity) {
            if (entry.edge == EdgeKind::transaction && entry.width == 0U) {
                note_transaction_wait(entry.signal);
            }
        }
        for (const auto& operation : member.operations()) {
            if (const auto* wait = operation_get_if<WaitOn>(&operation)) {
                for (std::size_t at = 0U; at < wait->edges.size()
                     && at < wait->signals.size(); ++at) {
                    if (wait->edges[at] == EdgeKind::transaction) {
                        note_transaction_wait(wait->signals[at].id());
                    }
                }
            }
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, SignalEvent>
                    || std::is_same_v<T, SignalActive>
                    || std::is_same_v<T, SignalLastValue>
                    || std::is_same_v<T, SignalLastEvent>
                    || std::is_same_v<T, SignalLastActive>) {
                    if (op.signal.id() >= slot_of_signal_.size()
                        || slot_of_signal_[op.signal.id()] == no_slot) {
                        return;
                    }
                    SlotHistory key;
                    key.slot = slot_of_signal_[op.signal.id()];
                    const auto& state = slots_[key.slot];
                    key.whole = !op.selection;
                    key.offset = op.selection ? op.selection->offset : 0U;
                    key.width = op.selection ? op.selection->width : state.width;
                    if (key.width != 0U && key.offset <= state.width
                        && key.width <= state.width - key.offset) {
                        keys.push_back(key);
                    }
                }
            }, operation);
        }
    }
    const auto order = [](const SlotHistory& left, const SlotHistory& right) {
        return std::tuple { left.slot, !left.whole, left.offset, left.width }
            < std::tuple { right.slot, !right.whole, right.offset, right.width };
    };
    std::ranges::sort(keys, order);
    const auto [dup_begin, dup_end] = std::ranges::unique(keys,
        [&](const SlotHistory& left, const SlotHistory& right) {
            return !order(left, right) && !order(right, left);
        });
    keys.erase(dup_begin, dup_end);
    if (keys.empty()) {
        return;
    }
    history_words_.assign(2U + 8U * keys.size(), 0U);
    slot_waitable_.resize(slots_.size(), 0U);
    history_current_.resize(slots_.size());
    // The hidden signal of each history's value before its latest event: a
    // signal of the history's shape the host never reads, held in a slot the
    // kernel writes when the history sees an event, which 'LAST_VALUE reads
    // as it reads any signal.
    for (auto key : keys) {
        const auto slot_index = key.slot;
        const auto planes = slots_[slot_index].planes;
        const auto words = words_for(key.width);
        if (history_current_[slot_index].empty()) {
            history_slots_.push_back(slot_index);
            slot_waitable_[slot_index] = 1U;
            slot_history_[slot_index]
                = static_cast<std::uint32_t>(histories_.size());
            const auto total = static_cast<std::size_t>(planes)
                * slots_[slot_index].words;
            history_current_[slot_index].assign(
                arena_.begin() + slots_[slot_index].offset,
                arena_.begin() + slots_[slot_index].offset
                    + static_cast<std::ptrdiff_t>(total));
        }
        const auto id = push_history_signal(key);
        Slot copy;
        copy.signal = id;
        copy.width = key.width;
        copy.words = words;
        copy.planes = planes;
        copy.edge_seen = slots_[slot_index].edge_seen;
        copy.silent = true;
        copy.offset = static_cast<std::uint32_t>(arena_.size());
        arena_.resize(arena_.size() + static_cast<std::size_t>(planes) * words, 0U);
        const auto& source = history_current_[slot_index];
        for (std::uint32_t plane = 0U; plane < planes; ++plane) {
            for (std::uint32_t done = 0U; done < key.width; done += 64U) {
                const auto chunk = std::min(64U, key.width - done);
                const auto bits = read_plane_bits(
                    source.data() + plane * slots_[slot_index].words,
                    slots_[slot_index].words, key.offset + done, chunk);
                const std::uint64_t pieces[1] = { bits };
                copy_bits(arena_.data() + copy.offset + plane * words, done,
                    std::span<const std::uint64_t> { pieces, 1U }, chunk);
            }
        }
        key.last_value_slot = static_cast<std::uint32_t>(slots_.size());
        slot_of_signal_[id] = key.last_value_slot;
        slot_history_end_[slot_index]
            = static_cast<std::uint32_t>(histories_.size()) + 1U;
        histories_.push_back(key);
        slots_.push_back(std::move(copy));
    }
    slot_history_.resize(slots_.size(), no_slot);
    slot_history_end_.resize(slots_.size(), no_slot);
    slot_waitable_.resize(slots_.size(), 0U);
    history_current_.resize(slots_.size());
    rewrite_last_value_reads();
}

SignalId Interpreter::Impl::StaticKernel::push_history_signal(
    const SlotHistory& history)
{
    // A signal of the history's shape the host never reads: the value before
    // the history's latest event, which 'LAST_VALUE reads as it reads any
    // signal.
    const auto source_signal = slots_[history.slot].signal;
    auto initial = impl_.get_signal(source_signal).initial_value;
    if (!history.whole) {
        initial = initial.extract_bits(history.offset, history.width);
    }
    Signal hidden { impl_.get_signal_cold(source_signal).name + "'last_value",
        std::move(initial), ResolutionKind::none,
        impl_.get_signal(source_signal).value_kind };
    const auto id = impl_.push_signal_late(std::move(hidden));
    slot_of_signal_.resize(impl_.signals.size(), no_slot);
    family_of_signal_.resize(impl_.signals.size(), no_slot);
    input_of_signal_.resize(impl_.signals.size(), no_slot);
    mirror_of_signal_.resize(impl_.signals.size(), no_slot);
    return id;
}

void Interpreter::Impl::StaticKernel::rewrite_last_value_reads()
{
    // 'LAST_VALUE of a history reads its hidden signal, one operation for
    // one (the operation numbering does not move).
    for (auto& member : members_) {
        // A contextual program's query of a slot (REPLAN R3 step 4b): a
        // derived table entry per (slot, selection, form), the actual's
        // hidden slot ('LAST_VALUE, read as table entry slots + d) or its
        // history record (the other attributes).
        const auto slots = static_cast<std::uint32_t>(
            member.contextual_representatives.size());
        for (const auto& [at, slot] : member.attribute_slots) {
            if (member.attribute_derived.contains(at)) {
                // (Rewritten before: a 'LAST_VALUE query is a read now.)
                continue;
            }
            const auto& operation = std::as_const(member).operations()[at];
            const bool last_value = operation_holds<SignalLastValue>(operation);
            const auto selection = attribute_selection(operation);
            const auto same = [&](const Member::ContextualDerived& entry) {
                return !entry.net && entry.slot == slot && entry.last_value == last_value
                    && entry.selection.has_value() == selection.has_value()
                    && (!selection
                        || (entry.selection->offset == selection->offset
                            && entry.selection->width == selection->width));
            };
            auto found = std::ranges::find_if(member.contextual_derived, same);
            if (found == member.contextual_derived.end()) {
                member.contextual_derived.push_back({ slot, selection, last_value });
                found = std::prev(member.contextual_derived.end());
            }
            const auto derived = static_cast<std::uint32_t>(
                found - member.contextual_derived.begin());
            member.attribute_derived[at] = derived;
            if (last_value && at < member.read_slots.size()) {
                // The rewritten read below reads the activation's entry.
                member.read_slots[at] = slots + derived;
            }
        }
        // Edited only where a history serves the read (a shared program's
        // member keeps sharing otherwise).
        const auto& scanned = std::as_const(member).operations();
        for (std::size_t at = 0U; at < scanned.size(); ++at) {
            const auto* last = operation_get_if<SignalLastValue>(&scanned[at]);
            if (last == nullptr) {
                continue;
            }
            const auto index = history_index(last->signal.id(), last->selection);
            if (index == no_slot) {
                continue;
            }
            const ReadSignal read { last->destination,
                SignalRef::direct(slots_[histories_[index].last_value_slot].signal) };
            member.edit_operations()[at] = Operation { read };
        }
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::history_index(
    const SignalId signal, const std::optional<SignalSelection>& selection) const
{
    if (signal >= slot_of_signal_.size()) {
        return no_slot;
    }
    const auto slot = slot_of_signal_[signal];
    if (slot == no_slot || slot >= slot_history_.size()
        || slot_history_[slot] == no_slot) {
        return no_slot;
    }
    const auto offset = selection ? selection->offset : 0U;
    const auto width = selection ? selection->width : slots_[slot].width;
    for (auto at = slot_history_[slot]; at < slot_history_end_[slot]; ++at) {
        const auto& history = histories_[at];
        if (history.whole == !selection && history.offset == offset
            && history.width == width) {
            return at;
        }
    }
    return no_slot;
}

void Interpreter::Impl::StaticKernel::history_event(
    const std::uint32_t slot, const std::uint64_t* const before)
{
    auto& current = history_current_[slot];
    const auto& state = slots_[slot];
    const auto total = static_cast<std::size_t>(state.planes) * state.words;
    const auto* const now_words = arena_.data() + state.offset;
    if (std::equal(current.begin(), current.end(), now_words)) {
        // A notice of a value the histories already hold: no event.
        return;
    }
    const auto* const old_words = before != nullptr ? before : current.data();
    // The old words may be the shadow itself, which is replaced below.
    const std::vector<std::uint64_t> old(old_words, old_words + total);
    if (trace_) {
        std::cerr << "fsim-kernel-trace: history event "
                  << impl_.get_signal_cold(state.signal).name << " old=";
        for (const auto word : old) {
            std::cerr << std::hex << word << ' ';
        }
        std::cerr << "new=";
        for (std::size_t word = 0U; word < total; ++word) {
            std::cerr << std::hex << now_words[word] << ' ';
        }
        std::cerr << std::dec << '\n';
    }
    const auto now_cycle = history_words_[0];
    const auto now = static_cast<std::uint64_t>(kernel_now());
    for (auto at = slot_history_[slot]; at < slot_history_end_[slot]; ++at) {
        const auto& history = histories_[at];
        auto* const record = history_words_.data() + 2U + 8U * at;
        const bool changed = history.whole
            || word_range_changed(old.data(), now_words, state.words,
                state.planes, history.offset, history.width);
        // Parts of one signal that change in the same cycle may arrive one
        // after another: they are one event, and the last value is the one
        // before the first of them.
        const bool recorded = (record[0] & 1U) != 0U && record[1] == now
            && record[2] == now_cycle;
        if (changed) {
            record[0] |= 1U;
            record[1] = now;
            record[2] = now_cycle;
        }
        if (changed && !recorded) {
            const auto& hidden = slots_[history.last_value_slot];
            for (std::uint32_t plane = 0U; plane < state.planes; ++plane) {
                for (std::uint32_t done = 0U; done < history.width; done += 64U) {
                    const auto chunk = std::min(64U, history.width - done);
                    const auto bits = read_plane_bits(
                        old.data() + plane * state.words, state.words,
                        history.offset + done, chunk);
                    const std::uint64_t pieces[1] = { bits };
                    copy_bits(arena_.data() + hidden.offset + plane * hidden.words,
                        done, std::span<const std::uint64_t> { pieces, 1U }, chunk);
                }
            }
        }
    }
    current.assign(now_words, now_words + total);
    if (trace_) {
        for (auto at = slot_history_[slot]; at < slot_history_end_[slot]; ++at) {
            const auto& hidden = slots_[histories_[at].last_value_slot];
            std::cerr << "fsim-kernel-trace: history " << at << " last_value slot="
                      << histories_[at].last_value_slot << " offset=" << hidden.offset
                      << " words=";
            for (std::size_t word = 0U; word < total; ++word) {
                std::cerr << std::hex << arena_[hidden.offset + word] << ' ';
            }
            std::cerr << std::dec << '\n';
        }
    }
}

void Interpreter::Impl::StaticKernel::history_sync(const std::uint32_t slot)
{
    auto& current = history_current_[slot];
    const auto& state = slots_[slot];
    const auto total = static_cast<std::size_t>(state.planes) * state.words;
    current.assign(arena_.begin() + state.offset,
        arena_.begin() + state.offset + static_cast<std::ptrdiff_t>(total));
    for (auto at = slot_history_[slot]; at < slot_history_end_[slot]; ++at) {
        const auto& history = histories_[at];
        const auto& hidden = slots_[history.last_value_slot];
        for (std::uint32_t plane = 0U; plane < state.planes; ++plane) {
            for (std::uint32_t done = 0U; done < history.width; done += 64U) {
                const auto chunk = std::min(64U, history.width - done);
                const auto bits = read_plane_bits(
                    current.data() + plane * state.words, state.words,
                    history.offset + done, chunk);
                const std::uint64_t pieces[1] = { bits };
                copy_bits(arena_.data() + hidden.offset + plane * hidden.words,
                    done, std::span<const std::uint64_t> { pieces, 1U }, chunk);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::history_transaction(
    const std::uint32_t slot, const std::uint32_t offset,
    const std::uint32_t width)
{
    // A slot without a history of its own still passes the transaction on
    // to what reads its activity (a conversion, a waiter, a wired formal).
    const bool recorded
        = slot < slot_history_.size() && slot_history_[slot] != no_slot;
    const auto now = static_cast<std::uint64_t>(kernel_now());
    for (auto at = recorded ? slot_history_[slot] : 0U;
         recorded && at < slot_history_end_[slot]; ++at) {
        const auto& history = histories_[at];
        if (!history.whole
            && (offset >= history.offset + history.width
                || history.offset >= offset + width)) {
            continue;
        }
        auto* const record = history_words_.data() + 2U + 8U * at;
        record[0] |= 2U;
        record[3] = now;
        record[4] = history_words_[0];
    }
    // A conversion that reads the slot's S'ACTIVE (S'QUIET, IEEE 1076-2019
    // 14.7.4) runs in this update phase, as one that reads its events runs
    // when the value changes.
    if (slot < slot_conversions_.size()) {
        for (const auto member : slot_conversions_[slot]) {
            if (conversion_queued_[member] == 0U) {
                conversion_queued_[member] = 1U;
                conversion_queue_.push_back(member);
            }
        }
    }
    // A thread waiting on the slot's transactions resumes whether or not the
    // value changed (an event wakes it from slot_changed_general).
    if (slot < slot_waiters_.size() && !slot_waiters_[slot].empty()) {
        auto& waiters = slot_waiters_[slot];
        std::size_t kept = 0U;
        for (std::size_t at = 0U; at < waiters.size(); ++at) {
            const auto waiter = waiters[at];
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
    // A formal wired to the slot takes its effective value from it in the
    // same update phase, so it is active when its source part is (IEEE
    // 1076-2019 14.7.3.3).
    if (slot < slot_wires_.size()) {
        const auto [begin, end] = slot_wires_[slot];
        for (auto index = begin; index < end; ++index) {
            const auto& wire = wires_[index];
            if (wire.target_source != std::numeric_limits<std::uint32_t>::max()) {
                continue;
            }
            const auto low = std::max(offset, wire.offset);
            const auto high = std::min(offset + width, wire.offset + wire.width);
            if (low < high) {
                history_transaction(wire.target,
                    wire.target_offset + (low - wire.offset), high - low);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::note_history_transactions(
    const std::uint32_t count)
{
    // Each assignment of the round is a transaction on its signal in this
    // update phase, changed or not (IEEE 1076-2019 14.7.3.1). (Read before
    // the commit moves the generic assignments' values.)
    for (std::uint32_t index = 0U; index < count; ++index) {
        const auto& item = writes_.data[index];
        if (item.kind == 0U || item.kind == 3U || item.kind == 4U) {
            history_transaction(item.slot, item.offset, item.width);
            continue;
        }
        const auto& entry = pending_generic_[item.member];
        if (host_pending(entry.kind)) {
            continue;
        }
        const auto slot_index = slot_of_signal_[entry.target];
        const bool slice = entry.kind == PendingKind::slice;
        history_transaction(slot_index, slice ? entry.offset : 0U,
            slice ? static_cast<std::uint32_t>(entry.value.width())
                  : slots_[slot_index].width);
    }
}

bool Interpreter::Impl::StaticKernel::history_event_now(
    const std::uint32_t history) const
{
    const auto* const record = history_words_.data() + 2U + 8U * history;
    return (record[0] & 1U) != 0U
        && record[1] == static_cast<std::uint64_t>(kernel_now())
        && record[2] == history_words_[0];
}

bool Interpreter::Impl::StaticKernel::history_active_now(
    const std::uint32_t history) const
{
    const auto* const record = history_words_.data() + 2U + 8U * history;
    return (record[0] & 2U) != 0U
        && record[3] == static_cast<std::uint64_t>(kernel_now())
        && record[4] == history_words_[0];
}

SimulationTick Interpreter::Impl::StaticKernel::history_elapsed(
    const std::uint32_t history, const bool active) const
{
    const auto* const record = history_words_.data() + 2U + 8U * history;
    if ((record[0] & (active ? 2U : 1U)) == 0U) {
        // TIME'HIGH (IEEE 1076-2019 16.2.4).
        return static_cast<SimulationTick>(
            std::numeric_limits<std::int64_t>::max());
    }
    return kernel_now() - static_cast<SimulationTick>(record[active ? 3U : 1U]);
}

void Interpreter::Impl::StaticKernel::run_collapsed()
{
    // A collapsed member is pure and reads only signals its sensitivity
    // names, so running it once its inputs' writers (lower levels) have
    // committed gives the value the delta schedule settles to. Each level
    // commits before the next runs; its changes wake only higher levels.
    if (profile_ && profile_cone_of_.empty()) {
        profile_cone_census_setup();
    }
    bool first_level = true;
    if (profile_) {
        ++profile_cones_[0];
    }
    for (auto level = collapse_low_; collapse_pending_ != 0U; ++level) {
        auto& bucket = collapse_buckets_[level];
        if (bucket.empty()) {
            continue;
        }
        collapse_batch_.swap(bucket);
        collapse_pending_ -= collapse_batch_.size();
        collapse_floor_ = level + 1U;
        std::ranges::sort(collapse_batch_);
        for (const auto member : collapse_batch_) {
            member_schedule_[member].collapse_queued = false;
            if (!member_guard_.empty() && member_guard_[member] != 0U
                && !open_guard(member_guard_[member] - 1U)) {
                // Its group runs in the delta schedule in this step.
                schedule(member);
                continue;
            }
            run(member);
        }
        if (profile_) {
            profile_collapsed_runs_ += collapse_batch_.size();
            for (const auto member : collapse_batch_) {
                const auto cone = profile_cone_of_[member];
                if (cone != no_slot && profile_cone_phase_[cone] != profile_cones_[0]) {
                    profile_cone_phase_[cone] = profile_cones_[0];
                    profile_cones_[1] += profile_cone_size_[cone];
                }
            }
            if (first_level) {
                profile_cones_[2] += collapse_batch_.size();
            }
            ++profile_cones_[3];
        }
        first_level = false;
        collapse_batch_.clear();
        commit_writes();
    }
    collapse_low_ = static_cast<std::uint32_t>(collapse_buckets_.size());
    collapse_floor_ = 0U;
}

void Interpreter::Impl::StaticKernel::profile_cone_census_setup()
{
    // Union-find over collapsed members: a member and the collapsed readers
    // of a slot it drives share a cone, following wires and conversion
    // members as plan_delta_collapse does (slots joined into classes).
    const auto find_in = [](std::vector<std::uint32_t>& parent, std::uint32_t node) {
        while (parent[node] != node) {
            parent[node] = parent[parent[node]];
            node = parent[node];
        }
        return node;
    };
    std::vector<std::uint32_t> slot_parent(slots_.size());
    for (std::uint32_t index = 0U; index < slot_parent.size(); ++index) {
        slot_parent[index] = index;
    }
    const auto join_slots = [&](const std::uint32_t left, const std::uint32_t right) {
        if (left < slots_.size() && right < slots_.size()) {
            slot_parent[find_in(slot_parent, left)] = find_in(slot_parent, right);
        }
    };
    for (const auto& wire : wires_) {
        join_slots(wire.target, wire.source);
    }
    for (std::uint32_t source = 0U; source < slot_conversions_.size(); ++source) {
        for (const auto member : slot_conversions_[source]) {
            const auto& write = operation_get<WriteUpdate>(
                members_[member].operations()[members_[member].body_end - 1U]);
            join_slots(slot_of_signal_[write.signal.id()], source);
        }
    }
    std::vector<std::uint32_t> parent(members_.size());
    for (std::uint32_t index = 0U; index < parent.size(); ++index) {
        parent[index] = index;
    }
    // Per slot class, its first collapsed writer; every collapsed writer
    // and reader of the class joins it.
    std::vector<std::uint32_t> anchor(slots_.size(), no_slot);
    const auto join = [&](const std::uint32_t slot, const std::uint32_t member) {
        auto& first = anchor[find_in(slot_parent, slot)];
        if (first == no_slot) {
            first = member;
        } else {
            parent[find_in(parent, member)] = find_in(parent, first);
        }
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (member_schedule_[index].collapse) {
            for (const auto slot : members_[index].collapse_outputs) {
                if (slot < slots_.size()) {
                    join(slot, index);
                }
            }
        }
    }
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        if (anchor[find_in(slot_parent, slot)] == no_slot) {
            continue;
        }
        for_each_wake_reader(slot, [&](const std::uint32_t reader) {
            if (reader != no_slot && member_schedule_[reader].collapse) {
                join(slot, reader);
            }
        });
    }
    const auto find = [&](const std::uint32_t node) { return find_in(parent, node); };
    profile_cone_of_.assign(members_.size(), no_slot);
    std::vector<std::uint32_t> cone_of_root(members_.size(), no_slot);
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (!member_schedule_[index].collapse) {
            continue;
        }
        auto& cone = cone_of_root[find(index)];
        if (cone == no_slot) {
            cone = static_cast<std::uint32_t>(profile_cone_size_.size());
            profile_cone_size_.push_back(0U);
        }
        profile_cone_of_[index] = cone;
        ++profile_cone_size_[cone];
    }
    profile_cone_phase_.assign(profile_cone_size_.size(), 0U);
    std::uint32_t largest = 0U;
    std::size_t shared = 0U;
    std::size_t joined = 0U;
    for (const auto size : profile_cone_size_) {
        largest = std::max(largest, size);
        if (size > 1U) {
            ++shared;
            joined += size;
        }
    }
    std::cerr << "fsim-kernel: cones=" << profile_cone_size_.size()
              << " largest_cone=" << largest << " multi_member_cones=" << shared
              << " members_in_multi=" << joined << '\n';
    // Slots the members of multi-member cones drive: internal (every
    // writer and reader in the cone, nothing else observes it), internal
    // through wires (likewise for each wire target), or boundary.
    std::unordered_map<ProcessId, std::uint32_t> member_of_process;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        member_of_process.emplace(members_[index].process, index);
    }
    const auto in_cone = [&](const std::uint32_t member, const std::uint32_t cone) {
        return member < profile_cone_of_.size() && profile_cone_of_[member] == cone;
    };
    const auto unobserved = [&](const std::uint32_t slot) {
        const auto& state = slots_[slot];
        return !state.output && state.edges.empty() && state.lazy_writers.empty()
            && (slot >= slot_waitable_.size() || slot_waitable_[slot] == 0U)
            && (slot >= slot_conversions_.size() || slot_conversions_[slot].empty());
    };
    const auto readers_in = [&](const std::uint32_t slot, const std::uint32_t cone) {
        bool all = true;
        for_each_wake_reader(slot, [&](const std::uint32_t reader) {
            all = all && reader != no_slot && in_cone(reader, cone);
        });
        return all;
    };
    std::array<std::size_t, 3> kinds { };
    std::vector<std::uint8_t> seen(slots_.size(), 0U);
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto cone = profile_cone_of_[index];
        if (cone == no_slot || profile_cone_size_[cone] < 2U) {
            continue;
        }
        for (const auto slot : members_[index].collapse_outputs) {
            if (slot >= slots_.size() || seen[slot] != 0U) {
                continue;
            }
            seen[slot] = 1U;
            const bool writers_in = std::ranges::all_of(slots_[slot].writers,
                [&](const auto& writer) {
                    const auto found = member_of_process.find(writer.process);
                    return found != member_of_process.end()
                        && in_cone(found->second, cone);
                });
            bool internal = writers_in && unobserved(slot) && readers_in(slot, cone);
            bool wired = false;
            if (internal && slot < slot_wires_.size()) {
                for (auto wire = slot_wires_[slot].first; wire < slot_wires_[slot].second;
                     ++wire) {
                    wired = true;
                    const auto target = wires_[wire].target;
                    internal = internal && unobserved(target) && readers_in(target, cone);
                }
            }
            ++kinds[!internal ? 2U : wired ? 1U : 0U];
        }
    }
    std::cerr << "fsim-kernel: cone-slots internal=" << kinds[0]
              << " internal_wired=" << kinds[1] << " boundary=" << kinds[2] << '\n';
}

bool Interpreter::Impl::StaticKernel::slot_known(const std::uint32_t slot_index) const
{
    const auto& slot = slots_[slot_index];
    const auto* words = arena_.data() + slot.offset;
    for (std::uint32_t word = 0U; word < slot.words; ++word) {
        const auto bits = slot.width - 64U * word;
        const auto mask = bits >= 64U ? ~std::uint64_t { 0 }
                                      : (std::uint64_t { 1 } << bits) - 1U;
        if (slot.planes == 4U) {
            // Strong '0' and '1' are codes 2 and 3: plane 1 set, planes 2
            // and 3 clear.
            if (((~words[slot.words + word] | words[2U * slot.words + word]
                     | words[3U * slot.words + word])
                    & mask)
                != 0U) {
                return false;
            }
        } else if (slot.planes == 2U && (words[slot.words + word] & mask) != 0U) {
            return false;
        }
    }
    return true;
}

bool Interpreter::Impl::StaticKernel::guard_closed(const std::uint32_t member) const
{
    if (member_guard_.empty() || member_guard_[member] == 0U) {
        return false;
    }
    const auto& group = guard_groups_[member_guard_[member] - 1U];
    return group.epoch == guard_epoch_ && !group.open;
}

bool Interpreter::Impl::StaticKernel::open_guard(const std::uint32_t index)
{
    // A group's sources change only in the update phase of a time step's
    // first delta (decide_delta_collapse), so it activates at most once
    // per step. If every slot its members read holds strong 0/1 values
    // then, each member maps known inputs to known values, so every value
    // the delta schedule would pass through is known and no metavalue
    // assertion fires: running it collapsed is exact. Otherwise it runs in
    // the delta schedule from this update phase on, as the reference does,
    // from the same (settled) state.
    auto& group = guard_groups_[index];
    if (group.epoch != guard_epoch_) {
        group.epoch = guard_epoch_;
        group.commit = guard_commit_;
        group.open = std::ranges::all_of(group.inputs,
            [&](const std::uint32_t slot) { return slot_known(slot); });
        if (profile_) {
            ++profile_guards_[group.open ? 0U : 1U];
        }
    } else if (group.open && group.commit != guard_commit_) {
        throw std::logic_error(
            "static kernel guarded collapse group woken in two update phases of a time step");
    }
    return group.open;
}

void Interpreter::Impl::report_driver_transaction(
    const ProcessId process, const SignalId signal,
    const std::uint32_t offset, const std::uint32_t width)
{
    if (!driver_transaction_hook || width == 0U) {
        return;
    }
    // A driver of a signal the v4 kernel holds is reported by the kernel
    // when its transaction matures; the host only sees its republication.
    if (static_kernel && static_kernel->reports_driver(process, signal)) {
        return;
    }
    driver_transaction_hook(process, signal, offset, width);
}

bool Interpreter::Impl::StaticKernel::reports_driver(
    const ProcessId process, const SignalId signal)
{
    if (signal >= slot_of_signal_.size()
        || slot_of_signal_[signal] == static_kernel_detail::no_slot) {
        return false;
    }
    if (member_of_process_.empty()) {
        member_of_process_.reserve(members_.size());
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            member_of_process_.emplace_back(members_[member].process, member);
        }
        std::ranges::sort(member_of_process_);
    }
    const auto found = std::ranges::lower_bound(member_of_process_,
        std::pair { process, std::uint32_t { 0U } });
    return found != member_of_process_.end() && found->first == process;
}

void Interpreter::Impl::StaticKernel::report_driver_writes(
    const std::uint32_t count)
{
    for (std::uint32_t index = 0U; index < count; ++index) {
        const auto& item = writes_.data[index];
        if (item.kind == 0U || item.kind == 3U || item.kind == 4U) {
            impl_.driver_transaction_hook(member_process_[item.member],
                slots_[item.slot].signal, item.offset, item.width);
            continue;
        }
        const auto& entry = pending_generic_[item.member];
        if (host_pending(entry.kind)) {
            // The host's commit reports it.
            continue;
        }
        const auto& slot = slots_[slot_of_signal_[entry.target]];
        const bool slice = entry.kind == PendingKind::slice;
        impl_.driver_transaction_hook(member_process_[entry.member], slot.signal,
            slice ? entry.offset : 0U,
            slice ? static_cast<std::uint32_t>(entry.value.width()) : slot.width);
    }
}

void Interpreter::Impl::StaticKernel::note_unchanged_transactions(
    const std::uint32_t count)
{
    // A watched signal is published when its value changes, and the host's
    // commit makes that a transaction; an assignment of the value it holds
    // is a transaction too (IEEE 1076-2019 14.7.3.1), which only the kernel
    // sees. (The writing drivers are reported by report_driver_writes.)
    std::vector<std::uint32_t> noted;
    for (std::uint32_t index = 0U; index < count; ++index) {
        const auto& item = writes_.data[index];
        if (item.kind == 1U && host_pending(pending_generic_[item.member].kind)) {
            // A host signal's update (the host's commit is its transaction)
            // or a host event.
            continue;
        }
        const auto slot_index = item.kind == 0U || item.kind == 3U || item.kind == 4U
            ? item.slot
            : slot_of_signal_[pending_generic_[item.member].target];
        if (!std::ranges::binary_search(transaction_slots_, slot_index)) {
            continue;
        }
        if (!commit_unchanged(commit_slots_[slot_index])) {
            continue;
        }
        if (std::ranges::find(noted, slot_index) == noted.end()) {
            noted.push_back(slot_index);
        }
    }
    for (const auto slot_index : noted) {
        impl_.note_signal_transaction(slots_[slot_index].signal, false,
            SignalChangeOrigin { ProcessSchedulingDomain::generic,
                SchedulerPhase::active });
    }
}

void Interpreter::Impl::StaticKernel::commit_touch(const std::uint32_t slot_index)
{
    auto& slot = commit_slots_[slot_index];
    if (slot.touched == CommitTouch::none) {
        slot.touched = CommitTouch::whole;
        const auto words = static_cast<std::size_t>(slot.planes) * slot.words;
        slot.before = static_cast<std::uint32_t>(round_before_.size());
        const auto* current = arena_.data() + slot.offset;
        // A few words: a loop, not a library call.
        for (std::size_t word = 0U; word < words; ++word) {
            round_before_.push_back(current[word]);
        }
        touched_.push_back(slot_index);
    } else if (slot.touched == CommitTouch::words) {
        commit_save_whole(slot);
    }
}

void Interpreter::Impl::StaticKernel::commit_save_whole(CommitSlot& slot)
{
    const auto at = round_before_.size();
    const auto* const current = arena_.data() + slot.offset;
    round_before_.insert(round_before_.end(), current,
        current + static_cast<std::size_t>(slot.planes) * slot.words);
    for (auto index = slot.before; index != static_kernel_detail::no_slot;
         index = round_words_[index].next) {
        const auto& saved = round_words_[index];
        for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
            round_before_[at + static_cast<std::size_t>(plane) * slot.words + saved.word]
                = saved.planes[plane];
        }
    }
    slot.before = static_cast<std::uint32_t>(at);
    slot.touched = CommitTouch::whole;
}

void Interpreter::Impl::StaticKernel::commit_touch_field(const std::uint32_t slot_index,
    const std::uint32_t offset, const std::uint32_t width)
{
    // Below this size the whole value is as cheap to save as a word, and a
    // round that writes more words than this saves the whole value.
    constexpr std::uint32_t least_words = 8U;
    constexpr std::uint32_t most_saved = 16U;
    auto& slot = commit_slots_[slot_index];
    if (slot.touched == CommitTouch::whole) {
        return;
    }
    if (slot.words <= least_words || slot.resolved) {
        commit_touch(slot_index);
        return;
    }
    if (slot.touched == CommitTouch::none) {
        slot.touched = CommitTouch::words;
        slot.before = static_kernel_detail::no_slot;
        touched_.push_back(slot_index);
    }
    const auto* const current = arena_.data() + slot.offset;
    const auto last = (offset + width - 1U) / 64U;
    for (auto word = offset / 64U; word <= last; ++word) {
        std::uint32_t count { };
        auto index = slot.before;
        while (index != static_kernel_detail::no_slot && round_words_[index].word != word) {
            index = round_words_[index].next;
            ++count;
        }
        if (index != static_kernel_detail::no_slot) {
            continue;
        }
        if (count == most_saved) {
            commit_save_whole(slot);
            return;
        }
        RoundWord saved { slot.before, word, { } };
        for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
            saved.planes[plane] = current[static_cast<std::size_t>(plane) * slot.words + word];
        }
        slot.before = static_cast<std::uint32_t>(round_words_.size());
        round_words_.push_back(saved);
    }
}

bool Interpreter::Impl::StaticKernel::commit_unchanged(const CommitSlot& slot) const
{
    const auto* const current = arena_.data() + slot.offset;
    if (slot.touched == CommitTouch::words) {
        for (auto index = slot.before; index != static_kernel_detail::no_slot;
             index = round_words_[index].next) {
            const auto& saved = round_words_[index];
            for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
                if (saved.planes[plane]
                    != current[static_cast<std::size_t>(plane) * slot.words + saved.word]) {
                    return false;
                }
            }
        }
        return true;
    }
    if (slot.touched == CommitTouch::whole) {
        const auto words = static_cast<std::size_t>(slot.planes) * slot.words;
        const auto* const before = round_before_.data() + slot.before;
        for (std::size_t word = 0U; word < words; ++word) {
            if (before[word] != current[word]) {
                return false;
            }
        }
    }
    return true;
}

void Interpreter::Impl::StaticKernel::commit_writes()
{
    // VHDL update phase: apply this round's assignments in program order
    // (the last one to an element wins), then report each signal whose
    // value differs from the start of the round exactly once.
    if (commit_slots_.size() != slots_.size()) {
        commit_slots_.assign(slots_.size(), CommitSlot { });
        for (std::size_t index = 0U; index < slots_.size(); ++index) {
            auto& commit = commit_slots_[index];
            commit.offset = slots_[index].offset;
            commit.words = slots_[index].words;
            commit.planes = static_cast<std::uint8_t>(slots_[index].planes);
            commit.tracks_writer = slots_[index].tracks_writer;
            commit.resolved = slots_[index].resolved;
        }
    }
    const auto touch = [&](const std::uint32_t slot_index)
        __attribute__((always_inline)) {
        if (commit_slots_[slot_index].touched != CommitTouch::whole) {
            commit_touch(slot_index);
        }
    };
    const auto count = writes_.count;
    if (impl_.driver_transaction_hook) {
        report_driver_writes(count);
    }
    if (!histories_.empty() && !quiet_commit_) {
        note_history_transactions(count);
    }
    const bool weak_design = weak_possible_.value_or(false);
    // The round's slots are scattered across the arena: fetch a write's
    // commit slot eight writes ahead and its value four ahead, so the loads
    // below rarely wait on memory.
    constexpr std::uint32_t slot_ahead = 8U;
    constexpr std::uint32_t value_ahead = 4U;
    const auto fetch_slot = [&](const std::uint32_t at) {
        if (writes_.data[at].kind == 0U) {
            __builtin_prefetch(&commit_slots_[writes_.data[at].slot]);
        }
    };
    for (std::uint32_t at = 0U; at < std::min(count, slot_ahead); ++at) {
        fetch_slot(at);
    }
    std::uint64_t unchanged = 0U;
    for (std::uint32_t index = 0U; index < count; ++index) {
        if (index + slot_ahead < count) {
            fetch_slot(index + slot_ahead);
        }
        if (index + value_ahead < count) {
            const auto& later = writes_.data[index + value_ahead];
            if (later.kind == 0U) {
                __builtin_prefetch(arena_.data() + commit_slots_[later.slot].offset);
            }
        }
        const auto& item = writes_.data[index];
        if (item.kind == 0U) {
            // Only a design with weak elements fills the weak mask of a
            // write (CompiledBody::weak); a Logic4 slot reads 'W' and '-'
            // as X.
            const auto weak = weak_design ? item.weak : std::uint64_t { 0 };
            const auto narrow_a = weak_design ? (item.a | (weak & item.b)) : item.a;
            auto& pending = commit_slots_[item.slot];
            if (pending.resolved) {
                // A SystemVerilog nonblocking assignment's value as the
                // member's source of a net with several sources.
                touch(item.slot);
                set_net_bits(item.slot, member_process_[item.member], item.offset,
                    item.width,
                    kernel_word::logic9_planes({ item.a, item.b }, item.width,
                        item.unknown, weak));
                continue;
            }
            if (pending.tracks_writer) {
                last_writer_[item.slot] = member_process_[item.member];
            }
            if (pending.touched == CommitTouch::none
                && item.offset + item.width <= 64U) {
                // Most assignments rewrite the value a signal already
                // holds; one that leaves an untouched slot as it is needs
                // neither its prior value saved nor a change check. (The
                // planes compared are the ones store_planes_word writes.)
                const auto* current = arena_.data() + pending.offset;
                const auto words = pending.words;
                const auto field = kernel_word::mask(item.width) << item.offset;
                const auto same = [&](const std::uint32_t plane,
                                      const std::uint64_t bits) {
                    return ((current[plane * words] ^ (bits << item.offset)) & field)
                        == 0U;
                };
                if (pending.planes == 2U) {
                    if (same(0U, narrow_a) && same(1U, item.b)) {
                        ++unchanged;
                        continue;
                    }
                } else if (pending.planes == 4U) {
                    const auto codes = kernel_word::logic9_planes(
                        { item.a, item.b }, item.width, item.unknown, weak);
                    if (same(0U, codes.p0) && same(1U, codes.p1)
                        && same(2U, codes.p2) && same(3U, codes.p3)) {
                        ++unchanged;
                        continue;
                    }
                }
            }
            const auto& slot = pending;
            if (slot.touched != CommitTouch::whole) {
                commit_touch_field(item.slot, item.offset, item.width);
            }
            if (item.offset + item.width <= 64U) {
                // store_planes_word's narrow case, inline.
                auto* const base = arena_.data() + slot.offset;
                const auto field = kernel_word::mask(item.width) << item.offset;
                const auto put = [&](std::uint64_t& word, const std::uint64_t bits) {
                    word = (word & ~field) | ((bits << item.offset) & field);
                };
                if (slot.planes == 4U) {
                    const auto codes = kernel_word::logic9_planes(
                        { item.a, item.b }, item.width, item.unknown, weak);
                    put(base[0], codes.p0);
                    put(base[slot.words], codes.p1);
                    put(base[2U * slot.words], codes.p2);
                    put(base[3U * slot.words], codes.p3);
                } else {
                    put(base[0], narrow_a);
                    put(base[slot.words], item.b);
                }
                continue;
            }
            store_planes_word(arena_.data() + slot.offset, slot.words,
                slot.planes, { item.a, item.b }, item.offset, item.width,
                item.unknown, weak);
            continue;
        }
        if (item.kind == 3U || item.kind == 4U) {
            // A VHDL assignment to a resolved slot resolved into the slot's
            // next block when it was made; the block lands below
            // (StaticKernelWrite).
            touch(item.slot);
            continue;
        }
        auto& entry = pending_generic_[item.member];
        if (host_pending(entry.kind)) {
            // A SystemVerilog member's update of a host signal or host event,
            // in its place (commit_pending).
            commit_host_update(entry);
            continue;
        }
        const auto slot_index = slot_of_signal_[entry.target];
        auto& slot = slots_[slot_index];
        auto value = Impl::coerce_value_kind(std::move(entry.value),
            slot.planes == 4U || slot.resolved ? ValueKind::logic9
                                               : ValueKind::logic4);
        const auto width = static_cast<std::uint32_t>(value.width());
        if (entry.kind == PendingKind::slice) {
            if (entry.offset > slot.width || width > slot.width - entry.offset
                || width == 0U) {
                fail(entry.member, entry.instruction,
                    "partial update range is outside its target signal");
            }
        } else if (width != slot.width) {
            fail(entry.member, entry.instruction,
                "SimIR signal assignment width mismatch (signal width "
                    + std::to_string(slot.width) + ", value width "
                    + std::to_string(width) + ")");
        }
        touch(slot_index);
        last_writer_[slot_index] = member_process_[entry.member];
        if (slot.resolved) {
            if (members_[entry.member].vhdl) {
                // A VHDL assignment: applied to the slot's next block when it
                // was queued (push_generic_pending).
                continue;
            }
            set_net_value(slot_index, member_process_[entry.member],
                entry.kind == PendingKind::slice ? entry.offset : 0U, value);
            continue;
        }
        store_slot_bits(slot_index, value,
            entry.kind == PendingKind::slice ? entry.offset : 0U);
    }
    if (profile_) {
        profile_commit_writes_[0] += count;
        profile_commit_writes_[1] += unchanged;
        profile_commit_writes_[2] += 1U;
        profile_commit_writes_[3] += touched_.size();
    }
    if (!transaction_slots_.empty()) {
        note_unchanged_transactions(count);
    }
    writes_.count = 0U;
    pending_generic_.clear();
    // Marks of this round no longer match (a wrapped round only makes a
    // stale mark look queued, which queues the write).
    ++write_round_;
    mark_transaction_slots();
    // A resolved slot assigned in VHDL resolved the round's assignments into
    // its next block as they were made; the update phase makes it the
    // slot's value.
    if (!has_source_wires_) {
        for (const auto slot_index : touched_) {
            if (commit_slots_[slot_index].resolved) {
                commit_net_pending(slots_[slot_index]);
                if (slots_[slot_index].user) {
                    // The function resolves the round's sources once.
                    resolve_user_slot(slot_index);
                }
            }
        }
    } else {
        // Split formals (Slot::driving_slot): a formal's own drivers resolve
        // into its mirror, which feeds a source of its actual's resolution,
        // so the slots resolve deepest first (Slot::level); the actual
        // resolves once with all its sources new (IEEE 1076-2019 14.7.3.2).
        const auto level = [&](const std::uint32_t slot) {
            return slots_[slot].level;
        };
        // The sources of the conversion drivers of a resolved actual that
        // changed feed the actual's rows before it resolves. A source that
        // is resolved itself (a resolved formal) feeds them below, after it
        // resolves, and so does the mirror of a split formal, after its
        // drivers resolve (IEEE 1076-2019 14.7.3.2).
        for (std::size_t at = 0U; at < touched_.size(); ++at) {
            const auto source_slot = touched_[at];
            if (slots_[source_slot].split_mirror || source_slot >= slot_wires_.size()
                || (commit_slots_[source_slot].resolved
                    && slots_[source_slot].driving_slot == no_slot)) {
                continue;
            }
            const auto [begin, end] = slot_wires_[source_slot];
            for (auto index = begin; index < end; ++index) {
                const auto& wire = wires_[index];
                if (wire.target_source
                    != std::numeric_limits<std::uint32_t>::max()) {
                    touch(wire.target);
                    feed_source_wire(wire, false);
                }
            }
        }
        resolve_work_.clear();
        for (const auto slot_index : touched_) {
            if (commit_slots_[slot_index].resolved) {
                resolve_work_.push_back(slot_index);
            }
        }
        std::ranges::stable_sort(resolve_work_, std::greater<> { }, level);
        for (std::size_t at = 0U; at < resolve_work_.size(); ++at) {
            const auto slot_index = resolve_work_[at];
            const auto& resolving = slots_[slot_index];
            const auto mirror = resolving.driving_slot;
            // The slot whose new value feeds the rows of the actuals it is a
            // source of: the slot itself once it resolves, or a split
            // formal's mirror.
            auto fed = slot_index;
            if (mirror == no_slot) {
                const WordSnapshot before(arena_.data() + resolving.offset,
                    std::size_t { resolving.planes } * resolving.words);
                commit_net_pending(resolving);
                if (resolving.user) {
                    resolve_user_slot(slot_index);
                }
                if (std::equal(before.begin(), before.end(),
                        arena_.begin() + resolving.offset)) {
                    continue;
                }
            } else {
                commit_net_pending(resolving);
                if (!resolving.user) {
                    continue;
                }
                touch(mirror);
                if (!resolve_split(slot_index)) {
                    continue;
                }
                fed = mirror;
            }
            if (fed >= slot_wires_.size()) {
                continue;
            }
            const auto [begin, end] = slot_wires_[fed];
            for (auto index = begin; index < end; ++index) {
                const auto& wire = wires_[index];
                if (wire.target_source
                    == std::numeric_limits<std::uint32_t>::max()) {
                    continue;
                }
                touch(wire.target);
                feed_source_wire(wire, false);
                if (std::ranges::find(resolve_work_.begin() + static_cast<std::ptrdiff_t>(at + 1U),
                        resolve_work_.end(), wire.target)
                    == resolve_work_.end()) {
                    resolve_work_.insert(
                        std::upper_bound(resolve_work_.begin() + static_cast<std::ptrdiff_t>(at + 1U),
                            resolve_work_.end(), level(wire.target),
                            [&](const std::uint32_t value, const std::uint32_t slot) {
                                return value > level(slot);
                            }),
                        wire.target);
                }
            }
        }
    }
    // Wired formals follow their sources' new values in this update phase.
    // A wire's target joins the touched list, so wires chain.
    for (std::size_t at = 0U; !wires_.empty() && at < touched_.size(); ++at) {
        const auto [begin, end] = slot_wires_[touched_[at]];
        for (auto index = begin; index < end; ++index) {
            if (wires_[index].target_source
                != std::numeric_limits<std::uint32_t>::max()) {
                continue;
            }
            touch(wires_[index].target);
            copy_wire(wires_[index]);
        }
    }
    if (has_source_wires_) {
        // The changes are reported as the host's update commit reports them:
        // the mirrors first (deepest formal first), then the other slots,
        // then the formals, whose values follow their actuals' (shallowest
        // first).
        const auto rest = std::ranges::stable_partition(touched_,
            [&](const std::uint32_t slot) { return slots_[slot].split_mirror; });
        std::stable_sort(touched_.begin(), rest.begin(),
            [&](const std::uint32_t left, const std::uint32_t right) {
                return slots_[left].level > slots_[right].level;
            });
        const auto split = std::ranges::stable_partition(rest,
            [&](const std::uint32_t slot) {
                return slots_[slot].driving_slot == no_slot;
            });
        std::ranges::stable_sort(split, {}, [&](const std::uint32_t slot) {
            return slots_[slot].level;
        });
    }
    for (const auto slot_index : touched_) {
        auto& slot = commit_slots_[slot_index];
        const bool same = commit_unchanged(slot);
        if (same) {
            slot.touched = CommitTouch::none;
        } else {
            // A change of one word is reported as that field; anything else
            // that reads the prior value gets all of it.
            const bool one_word = slot.touched == CommitTouch::words
                && round_words_[slot.before].next == static_kernel_detail::no_slot;
            const bool history = slot_index < slot_history_.size()
                && slot_history_[slot_index] != no_slot;
            const bool general = slot_index >= slot_notify_.size()
                || slot_notify_[slot_index].general;
            if (slot.touched == CommitTouch::words
                && (history || shadow_ != nullptr || worker_lane_ != nullptr
                    || overrides_active_ != 0U || (general && !one_word))) {
                commit_save_whole(slot);
            }
            const auto touched = std::exchange(slot.touched, CommitTouch::none);
            if (quiet_commit_) {
                ++quiet_changes_;
                if (slot_index < slot_history_.size()
                    && slot_history_[slot_index] != no_slot) {
                    // A settling change is no event: the histories take the
                    // value as their own.
                    history_sync(slot_index);
                }
                continue;
            }
            if (trace_) {
                std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                          << " commit "
                          << impl_.get_signal_cold(slots_[slot_index].signal).name
                          << " = " << slot_value(slot_index).to_msb_string()
                          << '\n';
            }
            if (touched == CommitTouch::whole) {
                slot_changed(slot_index, 0U, round_before_.data() + slot.before);
            } else {
                const auto& saved = round_words_[slot.before];
                const auto* const current = arena_.data() + slot.offset + saved.word;
                std::uint64_t changed { };
                for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
                    changed |= saved.planes[plane]
                        ^ current[static_cast<std::size_t>(plane) * slot.words];
                }
                slot_changed(slot_index, changed, nullptr, saved.word * 64U);
            }
            if (!slot_conversions_.empty()) {
                for (const auto member : slot_conversions_[slot_index]) {
                    if (conversion_queued_[member] == 0U) {
                        conversion_queued_[member] = 1U;
                        conversion_queue_.push_back(member);
                    }
                }
            }
        }
    }
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                  << " end-of-round\n";
    }
    touched_.clear();
    round_before_.clear();
    round_words_.clear();
    if (!conversion_queue_.empty() && !running_conversions_) {
        run_conversions();
    }
}

void Interpreter::Impl::StaticKernel::run_conversions()
{
    // The formal's effective value is the conversion of its actual's in
    // the same update phase (IEEE 1076-2008 14.7.3.3), so a conversion's
    // change may queue further conversions. As the host's drain, each
    // formal is converted at most once per update phase.
    struct Running {
        StaticKernel& kernel;
        ~Running()
        {
            kernel.running_conversions_ = false;
            for (const auto member : kernel.conversion_queue_) {
                kernel.conversion_queued_[member] = 0U;
            }
            kernel.conversion_queue_.clear();
        }
    } running { *this };
    running_conversions_ = true;
    for (std::size_t at = 0U; at < conversion_queue_.size(); ++at) {
        run(conversion_queue_[at]);
        commit_writes();
    }
}

void Interpreter::Impl::StaticKernel::publish_initialized_values()
{
    std::vector<std::uint8_t> seen(impl_.signals.size(), 0U);
    for (const auto& slot : slots_) {
        const auto signal = slot.signal;
        if (signal >= seen.size() || seen[signal] != 0U) {
            continue;
        }
        seen[signal] = 1U;
        std::optional<PackedLogic4> owned;
        if (signal < family_of_signal_.size()
            && family_of_signal_[signal] != no_slot) {
            owned = assemble(families_[family_of_signal_[signal]]);
        } else if (signal < slot_of_signal_.size()
            && slot_of_signal_[signal] != no_slot) {
            owned = slot_value(slot_of_signal_[signal]);
        }
        if (!owned) {
            continue;
        }
        auto value = Impl::coerce_value_kind(*owned,
            impl_.signals[signal].value_kind);
        if (value == impl_.logical_signal_value(signal)) {
            continue;
        }
        if (signal < impl_.driven_values.size()) {
            impl_.driven_values[signal] = value;
        }
        impl_.signals[signal].initial_value = std::move(value);
        impl_.refresh_direct_signal_planes(signal);
    }
}

void Interpreter::Impl::StaticKernel::settle_conversions()
{
    // A converted formal starts at the conversion of its sources' initial
    // values (IEEE 1076-2008 14.7.5.2); conversions and wires chain, so
    // repeat until the values settle, as the host's initial resolution does.
    quiet_commit_ = true;
    const auto bound = conversion_members_.size() + wires_.size() + 1U;
    for (std::size_t pass = 0U; pass <= bound; ++pass) {
        quiet_changes_ = 0U;
        for (const auto member : conversion_members_) {
            run(member);
            commit_writes();
        }
        bool changed = quiet_changes_ != 0U;
        for (const auto& wire : wires_) {
            changed = copy_wire(wire) || changed;
        }
        if (!changed) {
            break;
        }
    }
    quiet_commit_ = false;
    // The host's copies of the formals: what a host process reads before
    // the kernel's first activation publishes them.
    for (const auto member : conversion_members_) {
        const auto& write = operation_get<WriteUpdate>(
            members_[member].operations()[members_[member].body_end - 1U]);
        const auto signal = write.signal.id();
        auto value = Impl::coerce_value_kind(slot_value(slot_of_signal_[signal]),
            impl_.signals[signal].value_kind);
        if (signal < impl_.driven_values.size()) {
            impl_.driven_values[signal] = value;
        }
        impl_.signals[signal].initial_value = std::move(value);
        impl_.refresh_direct_signal_planes(signal);
    }
}

void Interpreter::Impl::StaticKernel::write_signal_owned(const SignalId signal,
    PackedLogic4 value, const std::optional<std::uint32_t> offset,
    const std::uint32_t member, const InstructionIndex instruction)
{
    if (const auto slot = slot_of_signal_[signal]; slot != no_slot) {
        write_slot_value(slot, value, offset, member, instruction);
        return;
    }
    const auto& family = families_[family_of_signal_[signal]];
    PackedLogic4 next;
    try {
        if (offset) {
            next = insert_value(assemble(family), value, *offset);
        } else {
            if (value.width() != family.width) {
                fail(member, instruction,
                    "static kernel write width does not match its signal");
            }
            next = std::move(value);
        }
    } catch (const std::invalid_argument& error) {
        fail(member, instruction, error.what());
    }
    for (const auto& leaf : family.leaves) {
        write_slot_value(leaf.slot, extract_value(next, leaf.offset, leaf.width),
            std::nullopt, member, instruction);
    }
}

void Interpreter::Impl::StaticKernel::write_host(const std::uint32_t member,
    const SignalId signal, PackedLogic4 value,
    const std::optional<std::uint32_t> offset, const bool blocking,
    const SignalUpdateDomain domain)
{
    if (shadow_ != nullptr) {
        VerifyHostWrite record;
        record.kind = blocking ? 1U : 0U;
        record.signal = signal;
        record.offset = offset ? static_cast<std::int64_t>(*offset) : -1;
        record.domain = static_cast<std::uint32_t>(domain);
        record.value = value.to_msb_string();
        if (shadow_host_write(std::move(record), blocking, &value)) {
            // The replay keeps its own queue, which replaces the compiled
            // run's (verify_run): an update the kernel queues is the
            // replay's to queue.
            if (!blocking && domain == SignalUpdateDomain::systemverilog_nba
                && members_[member].phase == SchedulerPhase::active
                && !hosted_running_region_.has_value()) {
                queue_host_update(member, signal, std::move(value), offset);
            }
            return;
        }
    }
    if (verify_ && signal < input_of_signal_.size()
        && input_of_signal_[signal] != no_slot
        && inputs_[input_of_signal_[signal]].mirror != no_slot) {
        // The host's response in the kernel's mirror of the signal
        // (refresh_input, or a sole writer's update), checked against the
        // host's store; the replay's same write lands the checked words too
        // (shadow_host_write).
        const auto response = shadow_ != nullptr ? shadow_->host_mirrors.size() : 0U;
        auto words = verify_host_write_mirror(member, signal, std::move(value),
            offset, blocking, domain);
        if (response != 0U) {
            shadow_->host_mirrors[response - 1U] = std::move(words);
        }
        return;
    }
    (void)deliver_host_write(member, signal, std::move(value), offset, blocking,
        domain);
}

std::vector<std::uint64_t> Interpreter::Impl::StaticKernel::verify_host_write_mirror(
    const std::uint32_t member, const SignalId signal, PackedLogic4 value,
    const std::optional<std::uint32_t> offset, const bool blocking,
    const SignalUpdateDomain domain)
{
    const auto index = input_of_signal_[signal];
    auto& input = inputs_[index];
    const auto& slot = slots_[input.mirror];
    const auto* const first = arena_.data() + slot.offset;
    const std::vector<std::uint64_t> before(first,
        first + std::size_t { slot.planes } * slot.words);
    // A sole writer's update the kernel mirrors at once lands on the value
    // the host will hold when it commits the updates it holds before it:
    // with none pending, the host's own value; else the mirror, checked at
    // the write that put it there.
    std::optional<PackedLogic4> base;
    if (!blocking && input.sole_writer) {
        base = host_update_pending(signal)
            ? slot_value(input.mirror)
            : impl_.logical_signal_value(signal);
    }
    // A write the kernel does not mirror at once is not predictable here:
    // an update the mirror is ahead by is no longer the host's next value
    // (a blocking write's refresh ends the entry, as the host's commit does).
    if (const auto found = verify_mirror_ahead_.find(index);
        found != verify_mirror_ahead_.end()) {
        found->second.reset();
    }
    const auto written = base ? std::optional<PackedLogic4> { value } : std::nullopt;
    const bool ahead = deliver_host_write(member, signal, std::move(value), offset,
        blocking, domain);
    if (ahead) {
        // The host commits the update as it stages it (Impl::stage_update,
        // stage_update_slice): the signal's value with the written bits.
        auto next = offset ? insert_value(std::move(*base), *written, *offset)
                           : *written;
        auto committed = Impl::coerce_value_kind(
            impl_.normalize_signal_value(signal, std::move(next)), ValueKind::logic4);
        verify_mirror(input, committed, "after a host update it mirrors at once");
        auto words = mirror_image(slot, committed);
        verify_mirror_ahead_.insert_or_assign(index, std::move(committed));
        return words == before ? std::vector<std::uint64_t> { } : words;
    }
    if (blocking && !deposited_now(input) && !verify_mirror_ahead_.contains(index)) {
        // The host committed the write (commit_driver, its resolution
        // included), and refresh_input took the host's value.
        const auto& host = impl_.logical_signal_value(signal);
        verify_mirror(input, host, "after a blocking host write");
        auto words = mirror_image(slot, host);
        return words == before ? std::vector<std::uint64_t> { } : words;
    }
    // A staged update the host commits later (refresh_input checks the
    // mirror then), or a blocking write whose refresh waits: the mirror
    // keeps the host's value, unless it is ahead of it (verify_mirror_ahead_)
    // or the host's latest commit is not taken yet.
    const auto plane = [&](const std::uint32_t number) {
        return std::span<const std::uint64_t> {
            before.data() + std::size_t { number } * slot.words, slot.words
        };
    };
    verify_mirror(input,
        slot.planes == 4U
            ? PackedLogic4::from_logic9_word_planes(slot.width, plane(0U), plane(1U),
                  plane(2U), plane(3U))
            : PackedLogic4::from_word_planes(slot.width, plane(0U), plane(1U)),
        "after a host write it does not mirror (its value before the write)");
    if (!verify_mirror_ahead_.contains(index) && !deposited_now(input)
        && impl_.signal_value_revisions[signal] == input.revision) {
        verify_mirror(input, impl_.logical_signal_value(signal),
            "after a host write it does not mirror");
    }
    return { };
}

void Interpreter::Impl::StaticKernel::verify_activation_mirrors(
    const std::vector<VerifyHostWrite>& writes)
{
    std::vector<std::uint32_t> checked;
    for (const auto& write : writes) {
        if (write.signal >= input_of_signal_.size()) {
            continue;
        }
        const auto index = input_of_signal_[write.signal];
        if (index == no_slot || inputs_[index].mirror == no_slot
            || std::ranges::find(checked, index) != checked.end()) {
            continue;
        }
        checked.push_back(index);
        const auto& input = inputs_[index];
        if (const auto found = verify_mirror_ahead_.find(index);
            found != verify_mirror_ahead_.end()) {
            // Ahead of the host by an update it has not committed yet.
            if (found->second) {
                verify_mirror(input, *found->second,
                    "at the end of the activation (the update the host will commit)");
            }
        } else if (!deposited_now(input)
            && impl_.signal_value_revisions[input.signal] == input.revision) {
            // The kernel has taken the host's latest value.
            verify_mirror(input, impl_.logical_signal_value(input.signal),
                "at the end of the activation");
        }
    }
}

std::vector<std::uint64_t> Interpreter::Impl::StaticKernel::mirror_image(
    const Slot& slot, const PackedLogic4& value) const
{
    const auto coded = Impl::coerce_value_kind(value,
        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    std::vector<std::uint64_t> out(std::size_t { slot.planes } * slot.words, 0U);
    for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
        const auto words = value_plane(coded, plane);
        std::copy_n(words.begin(), std::min<std::size_t>(words.size(), slot.words),
            out.data() + std::size_t { plane } * slot.words);
    }
    return out;
}

bool Interpreter::Impl::StaticKernel::host_update_pending(const SignalId signal) const
{
    return std::ranges::any_of(impl_.systemverilog_update_slots,
        [&](const auto& update) { return update.occupied && update.signal == signal; });
}

void Interpreter::Impl::StaticKernel::verify_mirror(const Input& input,
    const PackedLogic4& expected, const std::string_view when) const
{
    const auto& slot = slots_[input.mirror];
    const auto image = mirror_image(slot, expected);
    const auto* const words = arena_.data() + slot.offset;
    const auto [position, held] = std::ranges::mismatch(image,
        std::span<const std::uint64_t> { words, image.size() });
    if (position == image.end()) {
        return;
    }
    // A difference is a kernel bug: report it and fail the run.
    const auto word = static_cast<std::size_t>(position - image.begin());
    const auto& name = impl_.get_signal_cold(input.signal).name;
    std::cerr << "fsim-kernel-verify: t=" << kernel_now() << " mirror of "
              << name << ' ' << when << " differs from the host (plane "
              << word / slot.words << " word " << word % slot.words << " mirror "
              << *held << " host " << *position << "): mirror "
              << slot_value(input.mirror).to_msb_string() << " host "
              << expected.to_msb_string() << '\n';
    throw std::runtime_error("FSIM_KERNEL_VERIFY: the kernel's mirror of " + name
        + " differs from the host");
}

bool Interpreter::Impl::StaticKernel::deliver_host_write(const std::uint32_t member,
    const SignalId signal, PackedLogic4 value,
    const std::optional<std::uint32_t> offset, const bool blocking,
    const SignalUpdateDomain domain)
{
    // A fork child's updates are its own process's (Interpreter::
    // spawn_fork): the host orders the region's updates by process.
    const auto process = members_[member].process;
    const auto order = running_thread_ != no_slot
            && threads_[running_thread_].member == member
        ? StableOrder { threads_[running_thread_].order }
        : StableOrder { process };
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                  << " host-write " << impl_.get_signal_cold(signal).name
                  << (blocking ? " blocking " : " staged ")
                  << value.to_msb_string() << '\n';
    }
    // An Observed or Reactive member, or a thread a WaitRegion moved to a
    // later region, runs outside the kernel's activations: its updates are
    // staged from its region (capture_signal_change_origin), and the host
    // wakes their readers when it applies them.
    const bool region = members_[member].phase != SchedulerPhase::active
        || hosted_running_region_.has_value();
    if (!blocking && region) {
        if (offset) {
            impl_.stage_update_slice(process, signal, std::move(value),
                *offset, domain, order);
        } else {
            impl_.stage_update(process, signal, std::move(value), domain,
                order);
        }
        return false;
    }
    if (!blocking && domain == SignalUpdateDomain::systemverilog_active) {
        // An Active event behind this activation: #0 threads (Inactive
        // region) wait for it (IEEE 1800-2023 4.5).
        host_active_staged_ = true;
    }
    if (!blocking && domain == SignalUpdateDomain::systemverilog_nba) {
        // The NBA region performs its updates in the order their statements
        // executed (IEEE 1800-2023 4.6 b)): the update waits in the kernel's
        // queue among the kernel's own, not in the host's region ahead of
        // the batch.
        queue_host_update(member, signal, std::move(value), offset);
        return false;
    }
    if (blocking) {
        if (offset) {
            impl_.commit_driver_slice(process, signal, std::move(value), *offset);
        } else {
            impl_.commit_driver(process, signal, std::move(value));
        }
        // A blocking write is visible to the statements and members that
        // follow it (IEEE 1800-2023 10.4.1), including kernel readers of the
        // host signal.
        if (const auto input = input_of_signal_[signal]; input != no_slot) {
            (void)refresh_input(inputs_[input]);
        }
        return false;
    }
    if (const auto input = input_of_signal_[signal];
        input != no_slot
        && (!inputs_[input].readers.empty() || !inputs_[input].edges.empty())) {
        // A process does not wake on its own updates; run again once they
        // commit. (Mirror-only inputs have no readers to wake.)
        yield_requested_ = true;
    }
    bool mirrored_now = false;
    if (const auto input = input_of_signal_[signal];
        input != no_slot && inputs_[input].sole_writer
        && domain == SignalUpdateDomain::systemverilog_active) {
        // The host applies this update unchanged; members that run after
        // this write read it (see sole_writer_inputs).
        // An update to the value the signal holds is no change, so no
        // event (IEEE 1800-2023 4.3, 9.4.2): it wakes nothing.
        auto& mirrored = inputs_[input];
        auto next = mirrored.cached;
        const auto mirror = [&](PackedLogic4 updated) {
            auto normalized = Impl::coerce_value_kind(
                impl_.normalize_signal_value(signal, std::move(updated)), ValueKind::logic4);
            if (!(normalized == mirrored.cached)) {
                apply_input(mirrored, std::move(normalized));
            }
            mirrored.mirrored_ahead = true;
            mirrored_now = true;
        };
        if (offset) {
            if (*offset <= next.width() && value.width() <= next.width() - *offset) {
                for (std::uint32_t bit = 0U; bit < value.width(); ++bit) {
                    next.set(*offset + bit, value.get(bit));
                }
                mirror(std::move(next));
            }
        } else if (value.width() == next.width()) {
            mirror(value);
        }
    }
    // The Active update events of one activation are performed in the order
    // their statements executed (one key, the scheduler's insertion
    // sequence), as the reference performs a process's update before that
    // process runs again: a member that runs twice in one activation, its
    // first update still pending, does not have both updates applied ahead
    // of an earlier member's (IEEE 1800-2023 4.9.1, 4.7). Two continuous
    // assignments of one net evaluated at time zero and again after an
    // initial block's write would otherwise resolve the net through the
    // values x, z, x, z rather than x, z.
    const auto active_order
        = domain == SignalUpdateDomain::systemverilog_active
        ? StableOrder { host_process_ }
        : order;
    if (offset) {
        impl_.stage_update_slice(process, signal, std::move(value), *offset,
            domain, active_order);
    } else {
        impl_.stage_update(process, signal, std::move(value), domain,
            active_order);
    }
    return mirrored_now;
}

void Interpreter::Impl::StaticKernel::write_host_projected(
    const std::uint32_t member, const SignalId signal,
    std::span<const ProjectedWaveformValue> elements,
    const std::optional<std::size_t> offset, const SimulationTick rejection,
    const ProjectedDelayMode mode)
{
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+"
                  << impl_.scheduler.delta() << " host-projected "
                  << impl_.get_signal_cold(signal).name << '\n';
    }
    // A zero-delay transaction updates the signal in the host's next update
    // phase, before the next delta's processes run (IEEE 1076-2019 14.7.5.3).
    // The kernel's rounds are host deltas (vhdl_host_cycles_): a round with
    // more work yields to the host, and the update wakes the signal's
    // kernel readers in its delta, so no further activation is needed.
    impl_.schedule_projected_waveform(members_[member].process, signal,
        std::vector<ProjectedWaveformValue>(elements.begin(), elements.end()),
        offset, rejection, mode);
}

namespace {

// The slot bit of each leaf of a bridged object's elements, in leaf order:
// element e's leaf l at (count - 1 - e) * bits + the bits after the leaf in
// its element (the first leaf leftmost).
[[nodiscard]] std::vector<std::pair<std::uint32_t, std::uint32_t>> bridged_leaf_fields(
    const ContainerType& type, const std::uint32_t count, const std::uint32_t bits)
{
    const auto widths = static_kernel_detail::bridged_leaf_widths(type);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> fields;
    fields.reserve(widths.size() * count);
    for (std::uint32_t element = 0U; element < count; ++element) {
        auto below = bits;
        for (const auto width : widths) {
            below -= width;
            fields.emplace_back((count - 1U - element) * bits + below, width);
        }
    }
    return fields;
}

} // namespace

bool Interpreter::Impl::StaticKernel::bridged_object(const std::uint32_t container) const noexcept
{
    if (container >= containers_.size()) {
        return false;
    }
    const auto& object = containers_[container];
    if (object.storage != StaticKernelContainerStorage::packed_signal
        || object.packed_slot >= slots_.size() || slots_[object.packed_slot].planes != 2U
        || slots_[object.packed_slot].resolved) {
        return false;
    }
    return object.type.element_kind == ContainerElementKind::Aggregate
        || (object.type.element_kind == ContainerElementKind::Packed
            && object.type.element_width >= 1U && object.type.element_width <= 64U);
}

std::uint8_t Interpreter::Impl::StaticKernel::memory_copy_form(const std::uint32_t destination,
    const std::uint32_t source) const noexcept
{
    // Two kernel-held arrays (container info storage 3, which
    // build_container_info gives them): their arena words copied (sub 1).
    const auto held = [&](const std::uint32_t container) {
        const auto& held_container = containers_[container];
        const auto& type = held_container.type;
        return held_container.storage == StaticKernelContainerStorage::elements
            && type.fixed && !type.associative && held_container.element_words >= 1U
            && (type.element_kind == ContainerElementKind::Packed
                || type.element_kind == ContainerElementKind::Scalar);
    };
    if (held(destination) && held(source)
        && containers_[destination].element_words == containers_[source].element_words
        && containers_[destination].element_planes == containers_[source].element_planes) {
        return 1U;
    }
    // A four-plane array copies through the reference (copy_container).
    if (containers_[destination].element_planes == 4U
        || containers_[source].element_planes == 4U) {
        return 0U;
    }
    // Two packed memories in variables' two-plane slots of one width
    // (bridged_object): the target's words stored as slot fields (sub 2).
    const auto& to = containers_[destination];
    const auto& from = containers_[source];
    if (bridged_object(destination) && bridged_object(source)
        && to.type.element_kind == ContainerElementKind::Packed
        && slots_[to.packed_slot].width == slots_[from.packed_slot].width) {
        return 2U;
    }
    // A kernel-held array and a packed memory's slot (either way), packed
    // elements of up to 64 bits: element by element (sub 3).
    const auto packed = [&](const std::uint32_t container) {
        return bridged_object(container)
            && containers_[container].type.element_kind == ContainerElementKind::Packed;
    };
    if (to.type.element_kind == ContainerElementKind::Packed && to.type.element_width <= 64U
        && ((held(destination) && packed(source)) || (packed(destination) && held(source)))) {
        return 3U;
    }
    // Else the runtime's copy (copy_container).
    return 0U;
}

std::uint32_t Interpreter::Impl::StaticKernel::copy_form_width(const std::uint8_t form,
    const std::uint32_t destination) const noexcept
{
    // Form 2 copies the slots' words, form 3 the elements.
    return form == 2U ? slots_[containers_[destination].packed_slot].width
        : form == 3U  ? static_cast<std::uint32_t>(containers_[destination].type.element_width)
                      : 0U;
}

ContainerValue Interpreter::Impl::StaticKernel::bridged_aggregate_value(
    const std::uint32_t container) const
{
    const auto& object = containers_[container];
    auto value = default_container_value(object.type);
    const auto slot = slot_value(object.packed_slot);
    const auto fields = bridged_leaf_fields(object.type, object.count, object.element_bits);
    std::size_t leaf = 0U;
    static_kernel_detail::for_each_aggregate_leaf(value, [&](ContainerValue& element) {
        if (leaf >= fields.size() || element.elements.size() != 1U) {
            throw std::logic_error { "static kernel bridged aggregate does not match its slot" };
        }
        element.elements.front() = extract_value(slot, fields[leaf].first, fields[leaf].second);
        ++leaf;
    });
    return value;
}

void Interpreter::Impl::StaticKernel::set_bridged_aggregate_value(const std::uint32_t container,
    const ContainerValue& value, const std::uint32_t member, const InstructionIndex instruction)
{
    const auto& object = containers_[container];
    const auto fields = bridged_leaf_fields(object.type, object.count, object.element_bits);
    std::size_t leaf = 0U;
    static_kernel_detail::for_each_aggregate_leaf(value, [&](const ContainerValue& element) {
        if (leaf >= fields.size() || element.elements.size() != 1U
            || element.elements.front().width() != fields[leaf].second) {
            throw std::invalid_argument { "aggregate value does not match its type" };
        }
        write_slot_value(object.packed_slot, element.elements.front(), fields[leaf].first,
            member, instruction);
        ++leaf;
    });
    if (leaf != fields.size()) {
        throw std::invalid_argument { "aggregate value does not match its type" };
    }
}

void Interpreter::Impl::StaticKernel::aggregate_slot_transfer(const CompiledBody& body,
    const KInst& inst, const std::uint32_t member)
{
    // DynOp::aggregate_unpack and aggregate_pack on the bytecode tier, as
    // generated code runs them (emit_dyn_aggregate_slot).
    auto& header = dynamic_headers_[containers_[inst.aux].dynamic_header];
    const auto& object = containers_[inst.z];
    const auto& slot = slots_[object.packed_slot];
    const auto begin = static_kernel_detail::dyn_graph_begin(inst.imm_b);
    const auto leaves = static_kernel_detail::dyn_graph_count(inst.imm_b);
    const auto elements = header.size / leaves;
    const bool pack = static_cast<static_kernel_detail::DynOp>(inst.sub)
        == static_kernel_detail::DynOp::aggregate_pack;
    for (std::uint64_t element = 0U; element < elements; ++element) {
        auto below = static_cast<std::uint64_t>(object.element_bits);
        const auto base = (elements - 1U - element) * object.element_bits;
        for (std::uint64_t leaf = 0U; leaf < leaves; ++leaf) {
            const auto width = static_cast<std::uint32_t>(body.predicate_words[
                static_cast<std::size_t>((begin + leaf) * static_kernel_detail::dyn_graph_node_words)]);
            below -= width;
            const auto bit = static_cast<std::uint32_t>(base + below);
            const auto ordinal = element * leaves + leaf;
            if (pack) {
                write_slot_word(object.packed_slot,
                    static_kernel_detail::dynamic_element(header, ordinal), bit, width, member);
                continue;
            }
            const auto word = bit / 64U;
            const auto shift = bit % 64U;
            const auto* a = arena_.data() + slot.offset;
            const auto* b = a + slot.words;
            auto value_a = a[word] >> shift;
            auto value_b = b[word] >> shift;
            if (shift != 0U && word + 1U < slot.words) {
                value_a |= a[word + 1U] << (64U - shift);
                value_b |= b[word + 1U] << (64U - shift);
            }
            const auto m = kernel_word::mask(width);
            static_kernel_detail::set_dynamic_element(header, ordinal,
                { value_a & m, value_b & m });
        }
    }
}

Interpreter::Impl::StaticKernel::Word
Interpreter::Impl::StaticKernel::container_element_word(
    const Container& container, const std::size_t ordinal) const
{
    const auto width = static_cast<std::uint32_t>(container.type.element_width);
    switch (container.storage) {
    case StaticKernelContainerStorage::element_signals:
        return slot_word(container.element_slots[ordinal]);
    case StaticKernelContainerStorage::packed_signal: {
        const auto& slot = slots_[container.packed_slot];
        const auto offset = static_cast<std::uint32_t>(
            slot.width - (ordinal + 1U) * width);
        const auto word = offset / 64U;
        const auto shift = offset % 64U;
        const auto* a = arena_.data() + slot.offset;
        const auto* b = a + slot.words;
        auto value_a = a[word] >> shift;
        auto value_b = b[word] >> shift;
        if (shift != 0U && word + 1U < slot.words) {
            value_a |= a[word + 1U] << (64U - shift);
            value_b |= b[word + 1U] << (64U - shift);
        }
        const auto m = kernel_word::mask(width);
        return { value_a & m, value_b & m };
    }
    case StaticKernelContainerStorage::dynamic:
        return static_kernel_detail::dynamic_element(
            dynamic_headers_[container.dynamic_header], ordinal);
    case StaticKernelContainerStorage::strings:
        throw std::logic_error { "static kernel string file has no elements" };
    case StaticKernelContainerStorage::elements:
        break;
    }
    const auto base = container.element_offset
        + container.element_stride() * static_cast<std::uint32_t>(ordinal);
    return { arena_[base], arena_[base + container.element_words] };
}

PackedLogic4 Interpreter::Impl::StaticKernel::container_element(
    const Container& container, const std::size_t ordinal) const
{
    const auto width = container.type.element_width;
    switch (container.storage) {
    case StaticKernelContainerStorage::element_signals:
        return slot_value(container.element_slots[ordinal]);
    case StaticKernelContainerStorage::packed_signal:
        if (width <= 64U) {
            const auto value = container_element_word(container, ordinal);
            return PackedLogic4::from_aval_bval(width, value.a, value.b);
        }
        return extract_value(slot_value(container.packed_slot),
            slots_[container.packed_slot].width - (ordinal + 1U) * width, width);
    case StaticKernelContainerStorage::dynamic: {
        const auto value = static_kernel_detail::dynamic_element(
            dynamic_headers_[container.dynamic_header], ordinal);
        return PackedLogic4::from_aval_bval(width, value.a, value.b);
    }
    case StaticKernelContainerStorage::strings:
        throw std::logic_error { "static kernel string file has no elements" };
    case StaticKernelContainerStorage::elements:
        break;
    }
    return load_arena_element(container, container.element_offset
        + container.element_stride() * static_cast<std::uint32_t>(ordinal));
}

PackedLogic4 Interpreter::Impl::StaticKernel::load_arena_element(
    const Container& container, const std::size_t base) const
{
    const auto width = container.type.element_width;
    const auto words = container.element_words;
    if (container.element_planes != 4U) {
        return PackedLogic4::from_word_planes(width,
            std::span<const std::uint64_t> { arena_.data() + base, words },
            std::span<const std::uint64_t> { arena_.data() + base + words, words });
    }
    // The Logic9 code planes of each word and its masks (as wide_value_at
    // reads a register with masks).
    std::vector<std::uint64_t> codes(4U * std::size_t { words });
    for (std::uint32_t word = 0U; word < words; ++word) {
        const auto planes = kernel_word::logic9_planes(
            Word { arena_[base + word], arena_[base + words + word] },
            static_cast<std::uint32_t>(std::min<std::size_t>(64U, width - 64U * word)),
            arena_[base + 2U * words + word], arena_[base + 3U * words + word]);
        codes[word] = planes.p0;
        codes[words + word] = planes.p1;
        codes[2U * words + word] = planes.p2;
        codes[3U * words + word] = planes.p3;
    }
    const std::span<const std::uint64_t> all { codes };
    return PackedLogic4::from_logic9_word_planes(width, all.subspan(0U, words),
        all.subspan(words, words), all.subspan(2U * std::size_t { words }, words),
        all.subspan(3U * std::size_t { words }, words));
}

void Interpreter::Impl::StaticKernel::store_arena_element(
    const Container& container, const std::size_t base, const PackedLogic4& value)
{
    const auto width = container.type.element_width;
    const auto words = container.element_words;
    const bool masks = container.element_planes == 4U;
    if (masks && value.is_logic9()) {
        // Each word's value with its 'U' and weak masks (set_wide_value_at).
        const std::array planes { value.logic9_plane_words(0U), value.logic9_plane_words(1U),
            value.logic9_plane_words(2U), value.logic9_plane_words(3U) };
        const auto plane = [&](const std::uint32_t index, const std::uint32_t word) {
            const auto& plane_words = planes[index];
            return word < plane_words.size() ? plane_words[word] : 0U;
        };
        for (std::uint32_t word = 0U; word < words; ++word) {
            const auto field = kernel_word::logic9_uword(plane(0U, word), plane(1U, word),
                plane(2U, word), plane(3U, word),
                static_cast<std::uint32_t>(std::min<std::size_t>(64U, width - 64U * word)));
            arena_[base + word] = field.value.a;
            arena_[base + words + word] = field.value.b;
            arena_[base + 2U * words + word] = field.unknown;
            arena_[base + 3U * words + word] = field.weak;
        }
        return;
    }
    // A Logic4 value's plane words (a Logic9 value without masks reads as
    // its Logic4 words, as before).
    const auto aval = value.aval_words();
    const auto bval = value.bval_words();
    for (std::uint32_t word = 0U; word < words; ++word) {
        arena_[base + word] = word < aval.size() ? aval[word] : 0U;
        arena_[base + words + word] = word < bval.size() ? bval[word] : 0U;
        if (masks) {
            arena_[base + 2U * words + word] = 0U;
            arena_[base + 3U * words + word] = 0U;
        }
    }
}

std::pair<std::uint64_t, std::uint64_t>
Interpreter::Impl::StaticKernel::container_element_masks(
    const Container& container, const std::size_t ordinal) const noexcept
{
    if (container.storage != StaticKernelContainerStorage::elements
        || container.element_planes != 4U) {
        return { };
    }
    const auto base = container.element_offset
        + std::size_t { container.element_stride() } * ordinal;
    return { arena_[base + 2U * container.element_words],
        arena_[base + 3U * container.element_words] };
}

bool Interpreter::Impl::StaticKernel::container_element_unchanged(
    const Container& container, const std::size_t ordinal,
    const PackedLogic4& element) const
{
    if (container.storage != StaticKernelContainerStorage::elements
        || container.element_planes == 4U) {
        return element == container_element(container, ordinal);
    }
    // write_container_element stores the value's plane words as they are
    // (a Logic9 value's too), a missing word as zero.
    const auto base = container.element_offset
        + container.element_stride() * static_cast<std::uint32_t>(ordinal);
    const auto aval = element.aval_words();
    const auto bval = element.bval_words();
    for (std::uint32_t word = 0U; word < container.element_words; ++word) {
        if (arena_[base + word] != (word < aval.size() ? aval[word] : 0U)
            || arena_[base + container.element_words + word]
                != (word < bval.size() ? bval[word] : 0U)) {
            return false;
        }
    }
    return true;
}

void Interpreter::Impl::observe_static_kernel_container(
    const ContainerObjectId object)
{
    if (static_kernel) {
        static_cast<void>(static_kernel->read_owned_container_object(
            object, get_container_object(object).initial_value));
    }
}

void Interpreter::Impl::deposit_static_kernel_container(
    const ContainerObjectId object)
{
    if (static_kernel) {
        static_cast<void>(static_kernel->write_owned_container_object(
            object, get_container_object(object).initial_value));
    }
}

void Interpreter::Impl::StaticKernel::build_references(
    const StaticKernelRuntimeSpec& spec)
{
    reference_of_object_.assign(impl_.container_objects.size(), no_container);
    references_.clear();
    reference_objects_.clear();
    // (Views and their holders follow the objects and members built now.)
    object_views_.clear();
    view_holders_.clear();
    for (const auto object : spec.reference_objects) {
        if (object >= impl_.container_objects.size()
            || container_of_object_[object] != no_container
            || reference_of_object_[object] != no_container) {
            throw std::invalid_argument(
                "static kernel shared-value object is invalid");
        }
        share_reference(object);
    }
    // Program heaps share_slot_bound_program_heaps gave up as kernel storage
    // (a restored image's containers say so), in the specification's order
    // as that function shares them.
    for (const auto& container : spec.containers) {
        if (container.program_heap && container.object < container_of_object_.size()
            && container_of_object_[container.object] == no_container
            && reference_of_object_[container.object] == no_container) {
            share_reference(container.object);
        }
    }
}

void Interpreter::Impl::StaticKernel::share_reference(const ContainerObjectId object)
{
    const auto& host = impl_.container_objects[object];
    // An object whose writes the host must see as they happen (a process
    // waits on it, a reference to its value is exposed, signals alias it)
    // stays the host's.
    if (host.slice_alias || host.change_signal
        || (object < impl_.container_dynamic_fanout.size()
            && !impl_.container_dynamic_fanout[object].empty())
        || (object < impl_.container_value_reference_exposed.size()
            && impl_.container_value_reference_exposed[object] != 0U)
        || impl_.container_has_signal_alias(object)) {
        return;
    }
    reference_of_object_[object] = static_cast<std::uint32_t>(references_.size());
    references_.push_back(std::make_shared<ContainerValue>(host.initial_value));
    reference_objects_.push_back(object);
}

void Interpreter::Impl::StaticKernel::share_slot_bound_program_heaps(
    const StaticKernelRuntimeSpec& spec)
{
    // A program heap (StaticKernelContainerSpec::program_heap) is kernel
    // storage so that the fixed members binding it (H4(b) tuple members)
    // alias it. A member binding its slots per activation cannot: its
    // reference-format register reads the whole heap at each binding and
    // writes it back whole (Q-R19-1, 12-17: UVVM uart's VVC queue methods,
    // one program for several VVCs' queues, 1.81 -> 3.14 s). Such a heap is
    // held as one shared value instead, as without program heaps.
    std::vector<std::uint8_t> candidate(container_of_object_.size(), 0U);
    bool any = false;
    for (const auto& container : spec.containers) {
        if (container.program_heap && container.object < candidate.size()
            && container_of_object_[container.object] != no_container) {
            candidate[container.object] = 1U;
            any = true;
        }
    }
    if (!any) {
        return;
    }
    std::vector<std::uint8_t> per_activation(candidate.size(), 0U);
    bool unknown = false;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        const auto& operations = member.operations();
        for (std::uint32_t at = 0U; at < operations.size(); ++at) {
            const auto* invoke = operation_get_if<InvokeSubprogram>(&operations[at]);
            if (invoke == nullptr || invoke->containers.empty()) {
                continue;
            }
            const auto site = (std::uint64_t { index } << 32U)
                | (at < member.origin.size() ? member.origin[at] : at);
            if (const auto callee = specialized_callees_.find(site);
                callee != specialized_callees_.end() && callee->second < members_.size()
                && members_[callee->second].fixed_containers) {
                continue;
            }
            for (const auto ref : invoke->containers) {
                const auto object = member_object(member, ref);
                if (object < per_activation.size()) {
                    per_activation[object] = 1U;
                } else if (member.subprogram == no_slot) {
                    // A process's own slot: the objects it passes are not
                    // known here (a program's slots are, at its own sites).
                    unknown = true;
                }
            }
        }
    }
    for (const auto& container : spec.containers) {
        const auto object = container.object;
        if (object >= candidate.size() || candidate[object] == 0U
            || (!unknown && per_activation[object] == 0U)) {
            continue;
        }
        if (profile_) {
            ++profile_counts_["program heap shared (bound per activation)"];
        }
        containers_[container_of_object_[object]].object = no_container_object;
        container_of_object_[object] = no_container;
        share_reference(object);
    }
}

void Interpreter::Impl::StaticKernel::release_reference(const ContainerObjectId object)
{
    const auto index = reference_of(object);
    if (index == no_container) {
        return;
    }
    impl_.get_container_object(object).initial_value = *references_[index];
    reference_of_object_[object] = no_container;
    references_[index].reset();
}

bool Interpreter::Impl::StaticKernel::read_owned_container_object(
    const ContainerObjectId object, ContainerValue& value) const
{
    if (const auto index = reference_of(object); index != no_container) {
        value = *references_[index];
        return true;
    }
    if (object >= container_of_object_.size()
        || container_of_object_[object] == no_container) {
        return false;
    }
    const auto& container = containers_[container_of_object_[object]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        // A queue, dynamic, associative or sparse array of the design: the
        // host's copy takes the kernel's value whole.
        value = static_kernel_detail::dynamic_value(
            dynamic_headers_[container.dynamic_header], container.type);
        return true;
    }
    if (container.storage != StaticKernelContainerStorage::elements
        || value.elements.size() != container.count) {
        return false;
    }
    for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
        value.elements[ordinal] = container_element(container, ordinal);
    }
    return true;
}

bool Interpreter::Impl::StaticKernel::write_owned_container_object(
    const ContainerObjectId object, const ContainerValue& value)
{
    if (const auto index = reference_of(object); index != no_container) {
        if (!(value.type == references_[index]->type)) {
            return false;
        }
        references_[index] = std::make_shared<ContainerValue>(value);
        return true;
    }
    if (object >= container_of_object_.size()
        || container_of_object_[object] == no_container) {
        return false;
    }
    auto& container = containers_[container_of_object_[object]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        if (!(value.type == container.type)) {
            return false;
        }
        static_kernel_detail::assign_dynamic_value(
            dynamic_headers_[container.dynamic_header], value);
        return true;
    }
    if (container.storage != StaticKernelContainerStorage::elements
        || value.elements.size() != container.count) {
        return false;
    }
    for (std::uint32_t ordinal = 0U; ordinal < container.count; ++ordinal) {
        // Element storage notifies no reader: a member reads it when it
        // runs (write_container_element).
        write_container_element(
            container, ordinal, value.elements[ordinal], 0U, 0U);
    }
    return true;
}

std::optional<PackedLogic4>
Interpreter::Impl::StaticKernel::owned_container_element(
    const ContainerObjectId object, const std::size_t ordinal) const
{
    if (const auto index = reference_of(object); index != no_container) {
        const auto& value = *references_[index];
        if (value.type.element_kind == ContainerElementKind::String
            || ordinal >= container_element_count(value)) {
            return std::nullopt;
        }
        return container_packed_element(value, ordinal);
    }
    if (object >= container_of_object_.size()
        || container_of_object_[object] == no_container) {
        return std::nullopt;
    }
    const auto& container = containers_[container_of_object_[object]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        // The element at `ordinal` of the kernel's value, as the host's
        // copy orders it (a string element goes through the whole value).
        if (container.type.element_kind == ContainerElementKind::String) {
            return std::nullopt;
        }
        const auto value = static_kernel_detail::dynamic_value(
            dynamic_headers_[container.dynamic_header], container.type);
        if (ordinal >= container_element_count(value)) {
            return std::nullopt;
        }
        return container_packed_element(value, ordinal);
    }
    if (container.storage != StaticKernelContainerStorage::elements
        || ordinal >= container.count) {
        return std::nullopt;
    }
    return container_element(container, ordinal);
}

bool Interpreter::Impl::StaticKernel::write_owned_container_element(
    const ContainerObjectId object, const std::size_t ordinal,
    const PackedLogic4& value)
{
    if (const auto index = reference_of(object); index != no_container) {
        auto current = *references_[index];
        if (current.type.element_kind == ContainerElementKind::String
            || ordinal >= container_element_count(current)) {
            return false;
        }
        set_container_packed_element(current, ordinal, value);
        references_[index] = std::make_shared<ContainerValue>(std::move(current));
        return true;
    }
    if (object >= container_of_object_.size()
        || container_of_object_[object] == no_container) {
        return false;
    }
    auto& container = containers_[container_of_object_[object]];
    if (container.storage == StaticKernelContainerStorage::dynamic) {
        if (container.type.element_kind == ContainerElementKind::String) {
            return false;
        }
        auto& header = dynamic_headers_[container.dynamic_header];
        auto current = static_kernel_detail::dynamic_value(header, container.type);
        if (ordinal >= container_element_count(current)) {
            return false;
        }
        set_container_packed_element(current, ordinal, value);
        static_kernel_detail::assign_dynamic_value(header, current);
        return true;
    }
    if (container.storage != StaticKernelContainerStorage::elements
        || ordinal >= container.count) {
        return false;
    }
    // As write_owned_container_object: element storage notifies no reader.
    write_container_element(container, ordinal, value, 0U, 0U);
    return true;
}

void Interpreter::Impl::StaticKernel::place_elements(
    Container& container, const ContainerValue& initial)
{
    // Nine-valued elements keep their 'U' and weak masks at every width
    // (two more planes; KOp::mem_read and mem_write mem_nine_valued, and
    // sub 1 with a wide register's masks; owner 12-15).
    container.element_planes = container.type.logic9_elements
            && container.type.element_width >= 1U
        ? 4U : 2U;
    container.element_offset = static_cast<std::uint32_t>(arena_.size());
    arena_.resize(arena_.size()
            + std::size_t { container.element_stride() } * container.count,
        0U);
    for (std::uint32_t index = 0U; index < container.count; ++index) {
        store_arena_element(container,
            container.element_offset + std::size_t { container.element_stride() } * index,
            initial.elements[index]);
    }
}

void Interpreter::Impl::StaticKernel::write_container_element(
    Container& container, const std::size_t ordinal, const PackedLogic4& value,
    const std::uint32_t member, const InstructionIndex instruction)
{
    const auto width = container.type.element_width;
    switch (container.storage) {
    case StaticKernelContainerStorage::element_signals:
        write_slot_value(container.element_slots[ordinal], value, std::nullopt,
            member, instruction);
        return;
    case StaticKernelContainerStorage::packed_signal:
        write_slot_value(container.packed_slot, value,
            static_cast<std::uint32_t>(
                slots_[container.packed_slot].width - (ordinal + 1U) * width),
            member, instruction);
        return;
    case StaticKernelContainerStorage::dynamic: {
        const auto a = value.aval_words();
        const auto b = value.bval_words();
        static_kernel_detail::set_dynamic_element(
            dynamic_headers_[container.dynamic_header], ordinal,
            Word { a.empty() ? 0U : a.front(), b.empty() ? 0U : b.front() });
        return;
    }
    case StaticKernelContainerStorage::strings:
        throw std::logic_error { "static kernel string file has no elements" };
    case StaticKernelContainerStorage::elements:
        break;
    }
    store_arena_element(container, container.element_offset
        + std::size_t { container.element_stride() } * ordinal, value);
}

void Interpreter::Impl::StaticKernel::push_container_copy(
    const std::uint32_t destination, const std::uint32_t source,
    const std::uint32_t member, const InstructionIndex instruction)
{
    const auto& to = containers_[destination];
    const auto& from = containers_[source];
    if (!(to.type == from.type) || to.count != from.count) {
        fail(member, instruction, "static kernel container copy needs arrays of one type");
    }
    for (std::uint32_t ordinal = 0U; ordinal < to.count; ++ordinal) {
        push_container_element(destination, ordinal, container_element(from, ordinal), member,
            instruction);
    }
}

void Interpreter::Impl::StaticKernel::copy_container(
    const std::uint32_t destination, const std::uint32_t source,
    const std::uint32_t member, const InstructionIndex instruction)
{
    auto& to = containers_[destination];
    const auto& from = containers_[source];
    if (!(to.type == from.type) || to.count != from.count) {
        fail(member, instruction,
            "static kernel container copy needs arrays of one type");
    }
    if (destination == source) {
        return;
    }
    if (to.storage != StaticKernelContainerStorage::elements
        || from.storage != StaticKernelContainerStorage::elements
        || to.element_words != from.element_words
        || to.element_planes != from.element_planes) {
        // A memory held as signals (an array argument copied in or out):
        // changed elements are written as element writes, which notify the
        // memory's readers. (Arena storage has none: an element write is
        // its words, write_container_element.)
        for (std::uint32_t ordinal = 0U; ordinal < to.count; ++ordinal) {
            auto value = container_element(from, ordinal);
            if (!(value == container_element(to, ordinal))) {
                write_container_element(to, ordinal, value, member, instruction);
            }
        }
        return;
    }
    const auto words = static_cast<std::size_t>(to.element_stride()) * to.count;
    std::copy_n(arena_.begin() + from.element_offset, words,
        arena_.begin() + to.element_offset);
}

void Interpreter::Impl::StaticKernel::write_container_element_word(
    Container& container, const std::size_t ordinal, const Word value,
    const std::uint32_t member)
{
    const auto width = static_cast<std::uint32_t>(container.type.element_width);
    switch (container.storage) {
    case StaticKernelContainerStorage::element_signals:
        write_slot_word(container.element_slots[ordinal], value, 0U, width,
            member);
        return;
    case StaticKernelContainerStorage::packed_signal:
        write_slot_word(container.packed_slot, value,
            static_cast<std::uint32_t>(
                slots_[container.packed_slot].width - (ordinal + 1U) * width),
            width, member);
        return;
    case StaticKernelContainerStorage::dynamic:
        static_kernel_detail::set_dynamic_element(
            dynamic_headers_[container.dynamic_header], ordinal, value);
        return;
    case StaticKernelContainerStorage::strings:
        throw std::logic_error { "static kernel string file has no elements" };
    case StaticKernelContainerStorage::elements:
        break;
    }
    const auto base = container.element_offset
        + container.element_stride() * static_cast<std::uint32_t>(ordinal);
    arena_[base] = value.a;
    arena_[base + container.element_words] = value.b;
    if (container.element_planes == 4U) {
        // A Logic4 word: no 'U' or weak element.
        arena_[base + 2U * container.element_words] = 0U;
        arena_[base + 3U * container.element_words] = 0U;
    }
}

bool Interpreter::Impl::StaticKernel::write_element_narrow(const NbaEntry& entry)
{
    auto& container = containers_[entry.target];
    const auto& type = container.type;
    const auto element_width = static_cast<std::uint32_t>(type.element_width);
    if (element_width == 0U || element_width > 64U
        || (type.element_kind != ContainerElementKind::Packed
            && type.element_kind != ContainerElementKind::Scalar)
        || !kernel_word::known(entry.index)) {
        return false;
    }
    const auto index = kernel_word::sign_extend(
        entry.index.a & kernel_word::mask(entry.index_width), entry.index_width);
    std::size_t ordinal = 0U;
    if (entry.linear_index) {
        if (index < 0 || static_cast<std::uint64_t>(index) >= container.count) {
            return false;
        }
        ordinal = static_cast<std::size_t>(index);
    } else {
        const auto low = std::min(type.index_left, type.index_right);
        const auto high = std::max(type.index_left, type.index_right);
        if (index < low || index > high) {
            return false;
        }
        ordinal = fixed_offset(type, static_cast<std::int32_t>(index));
        if (ordinal >= container.count) {
            return false;
        }
    }
    auto value = entry.value;
    if (entry.kind == NbaKind::element_part) {
        const auto& selection = *entry.part;
        if (selection.width == 0U || entry.width != selection.width
            || (type.two_state && !kernel_word::known(value))) {
            return false;
        }
        const auto write
            = kernel_word::dynamic_part_write(value, entry.base, selection);
        if (!write.valid) {
            return false;
        }
        if (!write.write) {
            return true;
        }
        if (write.write->offset > element_width
            || write.write->width > element_width - write.write->offset) {
            return false;
        }
        if (container.storage == StaticKernelContainerStorage::elements
            && container.element_planes == 4U) {
            // The masks of the element's other bits stay (the lowering
            // gives no part write of a four-plane array; a host one).
            const auto masks = container_element_masks(container, ordinal);
            const auto moved = kernel_word::dynamic_part_write(
                Word { entry.unknown, entry.weak }, entry.base, selection);
            const Word kept = moved.write
                ? kernel_word::insert(Word { masks.first, masks.second }, moved.write->value,
                      write.write->offset, write.write->width)
                : Word { masks.first, masks.second };
            write_container_element_masked(container, ordinal,
                kernel_word::insert(container_element_word(container, ordinal),
                    write.write->value, write.write->offset, write.write->width),
                kept.a, kept.b);
            return true;
        }
        value = kernel_word::insert(container_element_word(container, ordinal),
            write.write->value, write.write->offset, write.write->width);
    } else if (entry.width != element_width) {
        return false;
    }
    if (type.two_state && !kernel_word::known(value)) {
        return false;
    }
    if (container.storage == StaticKernelContainerStorage::elements
        && container.element_planes == 4U) {
        write_container_element_masked(container, ordinal, value, entry.unknown, entry.weak);
        return true;
    }
    write_container_element_word(container, ordinal, value, entry.member);
    return true;
}

void Interpreter::Impl::StaticKernel::write_container_element_masked(Container& container,
    const std::size_t ordinal, const Word value, const std::uint64_t unknown,
    const std::uint64_t weak) noexcept
{
    // Kernel-held element storage notifies no reader (write_container_element).
    const auto base = container.element_offset
        + std::size_t { container.element_stride() } * ordinal;
    const auto m = kernel_word::mask(static_cast<std::uint32_t>(container.type.element_width));
    arena_[base] = value.a & m;
    arena_[base + 1U] = value.b & m;
    arena_[base + 2U] = unknown & m;
    arena_[base + 3U] = weak & m;
}

void Interpreter::Impl::StaticKernel::write_element_entry(const NbaEntry& entry)
{
    if (write_element_narrow(entry)) {
        return;
    }
    // Error and corner cases take the reference path with exact messages.
    write_element(element_pending(entry));
}

Interpreter::Impl::StaticKernel::Pending
Interpreter::Impl::StaticKernel::element_pending(const NbaEntry& entry)
{
    Pending slow;
    slow.kind = entry.kind == NbaKind::element_part ? PendingKind::element_part
                                                    : PendingKind::element;
    slow.member = entry.member;
    slow.instruction = entry.instruction;
    slow.target = entry.target;
    slow.linear_index = entry.linear_index;
    slow.value = PackedLogic4::from_aval_bval(entry.width, entry.value.a,
        entry.value.b);
    slow.index = PackedLogic4::from_aval_bval(entry.index_width, entry.index.a,
        entry.index.b);
    if (entry.kind == NbaKind::element_part) {
        slow.base = PackedLogic4::from_aval_bval(32U, entry.base.a, entry.base.b);
        slow.part = *entry.part;
    }
    return slow;
}

void Interpreter::Impl::StaticKernel::push_write(const StaticKernelWrite& write)
{
    if (auto* const lane = worker_lane_) {
        auto& queue = lane->writes;
        if (queue.count == queue.capacity) {
            lane->write_storage.resize(std::max<std::size_t>(256U,
                2U * lane->write_storage.size()));
            queue.data = lane->write_storage.data();
            queue.capacity = static_cast<std::uint32_t>(lane->write_storage.size());
        }
        queue.data[queue.count++] = write;
        return;
    }
    if (write.kind == 0U || write.kind == 3U || write.kind == 4U) {
        mark_write(write.slot);
    }
    if (writes_.count == writes_.capacity) {
        write_storage_.resize(std::max<std::size_t>(256U,
            2U * write_storage_.size()));
        writes_.data = write_storage_.data();
        writes_.capacity = static_cast<std::uint32_t>(write_storage_.size());
    }
    writes_.data[writes_.count++] = write;
}

void Interpreter::Impl::StaticKernel::push_generic_pending(Pending pending)
{
    StaticKernelWrite write;
    write.kind = 1U;
    if (auto* const lane = worker_lane_) {
        // The replay moves the write into pending_generic_ and renumbers it.
        write.member = static_cast<std::uint32_t>(lane->generic.size());
        lane->generic.push_back(std::move(pending));
        push_write(write);
        return;
    }
    write.member = static_cast<std::uint32_t>(pending_generic_.size());
    if (pending.kind == PendingKind::element
        || pending.kind == PendingKind::element_part) {
        // `target` names a kernel memory, not a signal.
        mark_element_write(pending.target);
    } else if (!host_pending(pending.kind)
        && pending.target < slot_of_signal_.size()) {
        const auto slot_index = slot_of_signal_[pending.target];
        mark_write(slot_index);
        if (slot_index != no_slot && slots_[slot_index].resolved
            && members_[pending.member].vhdl
            && (pending.kind == PendingKind::whole
                || pending.kind == PendingKind::slice)) {
            // A VHDL assignment resolves into the slot's next block when it
            // is made, in program order with the compiled writes' (the
            // update phase lands the block; commit_writes).
            const auto& slot = slots_[slot_index];
            const auto value = Impl::coerce_value_kind(
                pending.value, ValueKind::logic9);
            const auto width = static_cast<std::uint32_t>(value.width());
            if (pending.kind == PendingKind::slice) {
                if (pending.offset > slot.width || width > slot.width - pending.offset
                    || width == 0U) {
                    fail(pending.member, pending.instruction,
                        "partial update range is outside its target signal");
                }
            } else if (width != slot.width) {
                fail(pending.member, pending.instruction,
                    "SimIR signal assignment width mismatch (signal width "
                        + std::to_string(slot.width) + ", value width "
                        + std::to_string(width) + ")");
            }
            if (pending.null != 0U) {
                set_net_null(slot_index, member_process_[pending.member],
                    pending.kind == PendingKind::slice ? pending.offset : 0U, width,
                    pending.null, true);
            } else {
                set_net_value(slot_index, member_process_[pending.member],
                    pending.kind == PendingKind::slice ? pending.offset : 0U, value,
                    true);
            }
        }
    }
    pending_generic_.push_back(std::move(pending));
    push_write(write);
}

void Interpreter::Impl::StaticKernel::queue_host_update(const std::uint32_t member,
    const SignalId signal, PackedLogic4 value,
    const std::optional<std::uint32_t> offset)
{
    Pending pending;
    pending.kind = offset ? PendingKind::host_slice : PendingKind::host;
    pending.member = member;
    pending.target = signal;
    pending.offset = offset.value_or(0U);
    pending.value = std::move(value);
    if (shadow_ != nullptr && !shadow_->reference && shadow_->in_generic) {
        // A generic operation's: a thread's replay does not run it again.
        shadow_->pending_host_updates.push_back(pending);
    }
    push_generic_pending(std::move(pending));
}

void Interpreter::Impl::StaticKernel::queue_host_task(const std::uint32_t member,
    const ProcessId order, Scheduler::Task task, const bool host_object)
{
    const auto origin = impl_.capture_signal_change_origin(
        members_[member].process, SignalUpdateDomain::systemverilog_nba);
    if (members_[member].phase != SchedulerPhase::active
        || hosted_running_region_.has_value()) {
        // An Observed or Reactive member, or a thread a WaitRegion moved:
        // the host performs the event in that member's region, at the
        // thread's stable order (deliver_host_write stages its updates
        // there too); the kernel's NBA commit joins that region after it.
        impl_.scheduler.schedule_systemverilog(origin.phase, order,
            std::move(task));
        host_nba_staged_ = true;
        host_nba_time_ = impl_.scheduler.now();
        return;
    }
    // The NBA region performs its events in the order their statements
    // executed (IEEE 1800-2023 4.6 b)): the event waits in the kernel's
    // queue among the kernel's updates, not in the host's region ahead of
    // the batch.
    Pending pending;
    pending.kind = PendingKind::host_task;
    pending.member = member;
    pending.target = order;
    pending.offset = static_cast<std::uint32_t>(origin.phase);
    pending.task = std::move(task);
    pending.host_object = host_object;
    if (shadow_ != nullptr && !shadow_->reference && shadow_->in_generic) {
        // A generic operation's: a thread's replay does not run it again.
        shadow_->pending_host_updates.push_back(pending);
    }
    push_generic_pending(std::move(pending));
}

void Interpreter::Impl::StaticKernel::queue_string_update(const std::uint32_t member,
    const StringObjectId object, std::string value)
{
    // The update of a watched variable is an event where it lands (9.4.2).
    const auto origin = impl_.capture_signal_change_origin(
        members_[member].process, SignalUpdateDomain::systemverilog_nba);
    queue_host_task(member, running_process(member),
        [owner = &impl_, object, origin, value = std::move(value)](Scheduler&) {
            owner->store_string_object(object, value, origin);
        },
        impl_.string_object_watched(object));
}

void Interpreter::Impl::StaticKernel::store_string_object(const std::uint32_t member,
    const StringObjectId object, const std::string_view value)
{
    if (shadow_ != nullptr && !shadow_->reference && shadow_->in_generic) {
        shadow_->pending_string_stores.emplace_back(object, value);
    }
    if ((shadow_ != nullptr && shadow_->reference)
        || !impl_.string_object_watched(object)) {
        impl_.string_object_storage(object) = value;
        return;
    }
    impl_.store_string_object(object, value,
        impl_.capture_signal_change_origin(members_[member].process));
    host_object_written();
}

void Interpreter::Impl::StaticKernel::schedule_host_after(const std::uint32_t member,
    const SignalId signal, PackedLogic4 value,
    const std::optional<std::uint32_t> offset, const SignalUpdateDomain domain,
    const SimulationTick delay)
{
    // `v <= #0 e` updates in the NBA region of this time step (IEEE 1800-2023
    // 10.4.2), in execution order with the plain nonblocking updates (4.6
    // b)), as the host's stage of either would.
    if (delay == 0U && domain == SignalUpdateDomain::systemverilog_nba
        && members_[member].phase == SchedulerPhase::active
        && !hosted_running_region_.has_value()) {
        queue_host_update(member, signal, std::move(value), offset);
        return;
    }
    impl_.schedule_after_update(members_[member].process, signal,
        std::move(value), offset, domain, delay);
}

bool Interpreter::Impl::StaticKernel::host_updates_queued() const noexcept
{
    // Generic entries are few (the common NBA write is a slot word).
    return std::ranges::any_of(pending_generic_,
        [](const Pending& pending) { return host_pending(pending.kind); });
}

void Interpreter::Impl::StaticKernel::commit_host_update(Pending& entry)
{
    // The update lands in its place among the batch's (IEEE 1800-2023 4.6
    // b)): the outputs the updates before it changed reach the host first,
    // in the domain publish_slot gives them, and under a debugger plan the
    // earlier writes too.
    if (!output_queue_.empty()) {
        publish(true);
    } else {
        flush_debug_writes();
    }
    if (entry.kind == PendingKind::host_task) {
        if (in_host_nonblocking_region_) {
            // The host's NBA region: the event happens here, as the host's
            // own would in its place (a trigger resumes its waiters, which
            // run once the region's updates have landed).
            auto task = std::move(entry.task);
            task(impl_.scheduler);
            if (entry.host_object) {
                // Kernel readers of the object see its new value, as after
                // a blocking write of it.
                host_object_written();
            }
            return;
        }
        // A commit inside the activation: the event follows the outputs
        // staged above into the host's region.
        host_nba_staged_ = true;
        host_nba_time_ = impl_.scheduler.now();
        impl_.scheduler.schedule_systemverilog(
            static_cast<SchedulerPhase>(entry.offset), StableOrder { entry.target },
            std::move(entry.task));
        return;
    }
    const auto process = members_[entry.member].process;
    const auto signal = static_cast<SignalId>(entry.target);
    const bool slice = entry.kind == PendingKind::host_slice;
    const auto input = signal < input_of_signal_.size() ? input_of_signal_[signal]
                                                        : no_slot;
    // The first simulation cycle's update phase (schedule_initial_update)
    // commits the initialization's transactions there too.
    if (in_host_nonblocking_region_ || initial_update_running_) {
        // The host's NBA region: the outputs above committed at once, and so
        // does this update, as the host's own NBA update would
        // (dispatch_systemverilog_update). The kernel's readers of the signal
        // wake with the readers of the batch's other updates.
        if (slice) {
            impl_.commit_driver_slice(process, signal, std::move(entry.value),
                entry.offset);
        } else {
            impl_.commit_driver(process, signal, std::move(entry.value));
        }
        if (input != no_slot) {
            (void)refresh_input(inputs_[input]);
        }
        return;
    }
    // A commit inside the activation (a closed or warping kernel, a mixed
    // kernel's drain, or a VHDL update phase): the outputs above were staged
    // to the host's NBA region, and this update follows them there. Kernel
    // readers run again once the host applies it.
    host_nba_staged_ = true;
    host_nba_time_ = impl_.scheduler.now();
    if (input != no_slot
        && (!inputs_[input].readers.empty() || !inputs_[input].edges.empty())) {
        yield_requested_ = true;
    }
    if (slice) {
        impl_.stage_update_slice(process, signal, std::move(entry.value),
            entry.offset, SignalUpdateDomain::systemverilog_nba,
            StableOrder { process });
    } else {
        impl_.stage_update(process, signal, std::move(entry.value),
            SignalUpdateDomain::systemverilog_nba, StableOrder { process });
    }
}

void Interpreter::Impl::StaticKernel::push_element_write(const NbaEntry& entry)
{
    StaticKernelWrite write;
    write.kind = 2U;
    if (auto* const lane = worker_lane_) {
        // The replay moves the entry into nba_ and renumbers the write.
        write.member = static_cast<std::uint32_t>(lane->elements.size());
        lane->elements.push_back(entry);
        push_write(write);
        return;
    }
    write.member = static_cast<std::uint32_t>(nba_.size());
    mark_element_write(entry.target);
    nba_.push_back(entry);
    push_write(write);
}

void Interpreter::Impl::StaticKernel::write_element(const Pending& pending)
{
    if (const auto write = resolve_element_write(pending)) {
        write_container_element(containers_[pending.target], write->element,
            write->value, pending.member, pending.instruction);
    }
}

std::optional<Interpreter::Impl::StaticKernel::ElementWrite>
Interpreter::Impl::StaticKernel::resolve_element_write(const Pending& pending)
{
    const auto& container = containers_[pending.target];
    const auto& type = container.type;
    const auto member = pending.member;
    const auto instruction = pending.instruction;
    const auto process = members_[member].process;
    auto value = pending.value;
    std::uint32_t offset = 0U;
    auto width = static_cast<std::uint32_t>(type.element_width);
    if (pending.kind == PendingKind::element_part) {
        const auto& selection = pending.part;
        if (selection.width == 0U || value.width() != selection.width
            || pending.base.width() != 32U || type.element_width == 0U
            || (type.two_state && has_unknown(value))) {
            fail(member, instruction,
                "dynamic part-select container element write type mismatch");
        }
        if (!pending.linear_index && !fixed_index_in_range(type, pending.index)) {
            // An unknown or out-of-range index writes nothing (7.4.6).
            return std::nullopt;
        }
        const auto selected = pending.linear_index
            ? known_index(process, instruction, pending.index, true,
                  "multidimensional linear index")
            : fixed_offset(process, instruction, type, pending.index);
        if (selected >= container.count) {
            fail(member, instruction, "container index is out of range");
        }
        try {
            // The selected bits that lie in the element (none: the element
            // stays as it is).
            const auto part = dynamic_part_write_value(value, pending.base,
                selection);
            value = container_element(container, selected);
            width = 0U;
            if (part) {
                offset = part->offset;
                width = static_cast<std::uint32_t>(part->value.width());
                value = insert_value(std::move(value), part->value, part->offset);
            }
        } catch (const std::invalid_argument&) {
            fail(member, instruction,
                "invalid dynamic part-select container element write");
        }
    }
    // (A Logic9 value goes to an array that keeps nine-valued elements
    // with their masks, four planes: a reference step after a deopt in a
    // body whose round trips of such an element were elided, audit r23 F3.)
    if ((type.element_kind != ContainerElementKind::Packed
            && type.element_kind != ContainerElementKind::Scalar)
        || value.width() != type.element_width
        || (value.is_logic9()
            && !(container.storage == StaticKernelContainerStorage::elements
                && container.element_planes == 4U))
        || (type.two_state && has_unknown(value))) {
        fail(member, instruction, "container element write type mismatch");
    }
    if (!pending.linear_index && !fixed_index_in_range(type, pending.index)) {
        // A fixed-size array ignores a write through an unknown or
        // out-of-range index (IEEE 1800-2023 7.4.6).
        return std::nullopt;
    }
    const auto selected = pending.linear_index
        ? known_index(process, instruction, pending.index, true,
              "multidimensional linear index")
        : fixed_offset(process, instruction, type, pending.index);
    if (selected >= container.count) {
        fail(member, instruction, "container index is out of range");
    }
    return ElementWrite { selected, std::move(value), offset, width };
}

void Interpreter::Impl::StaticKernel::enqueue(const std::uint32_t level,
    const std::uint32_t entry)
{
    if (reconstructing_) {
        // A domain in the merge scheduled all of its units itself.
        const auto domain = unit_domain_[unit_of_entry(entry)];
        if (domain != no_slot && domain_seen_[domain] == domain_epoch_) {
            throw std::logic_error("static kernel: a serial unit woke a domain unit");
        }
    }
    auto& queue = buckets_[level];
    const auto slot = (entry & partition_tag) != 0U
        ? partition_queue_slot_[entry & ~partition_tag]
        : member_schedule_[entry].queue_slot;
    queue.bits[slot / 64U] |= std::uint64_t { 1 } << (slot % 64U);
    ++queue.count;
    queue.cursor = std::min(queue.cursor, slot / 64U);
    if (queued_count_++ == 0U || level < scan_level_) {
        scan_level_ = level;
    }
}

void Interpreter::Impl::StaticKernel::schedule_target(const ScheduleTarget& target)
{
    if (profile_) {
        profile_schedules_ += 1U;
    }
    if ((target.id & partition_tag) != 0U) {
        if (committing_round_) {
            deferred_targets_.push_back(target);
            return;
        }
        if (replay_external_) {
            // A replayed domain change: the domain scheduled its partitions.
            return;
        }
        const auto partition = target.id & ~partition_tag;
        if (partition == scratch().running_partition
            && target.min_position >= scratch().running_position) {
            // Later readers run in this pass; the running member itself does
            // not wake on its own writes (it is not waiting while it runs).
            if (profile_) {
                ++profile_schedule_outcomes_[0];
            }
            return;
        }
        if (profile_) {
            note_partition_wake(partition, target.min_position);
        }
        if (partition_queued_[partition] == 0U) {
            if (auto* const lane = worker_lane_) {
                schedule_in_domain(*lane, target.id);
                return;
            }
            if (profile_) {
                ++profile_schedule_outcomes_[2];
            }
            partition_queued_[partition] = 1U;
            enqueue(partition_level_[partition], target.id);
        } else if (profile_) {
            ++profile_schedule_outcomes_[1];
        }
        return;
    }
    schedule(target.id);
}

void Interpreter::Impl::StaticKernel::build_dispatch_groups()
{
    // Each member's edge sensitivities as (list, edge), where the lists
    // number slots, then inputs. Only an edge wakes a grouped member.
    std::vector<std::vector<std::uint64_t>> keys(members_.size());
    std::vector<std::uint8_t> eligible(members_.size(), 0U);
    for (std::size_t index = 0U; index < members_.size(); ++index) {
        eligible[index] = members_[index].kind == StaticKernelMemberKind::sequential
                && !members_[index].vhdl
            ? 1U : 0U;
    }
    const auto collect = [&](const std::vector<EdgeReader>& edges,
                             const std::uint64_t list) {
        for (const auto& reader : edges) {
            keys[reader.member].push_back(
                (list << 8U) | static_cast<std::uint64_t>(reader.edge));
        }
    };
    const auto exclude = [&](const std::vector<Reader>& readers) {
        for (const auto& reader : readers) {
            eligible[reader.member] = 0U;
        }
    };
    for (std::size_t index = 0U; index < slots_.size(); ++index) {
        collect(slots_[index].edges, index);
        exclude(slots_[index].readers);
    }
    for (std::size_t index = 0U; index < inputs_.size(); ++index) {
        collect(inputs_[index].edges, slots_.size() + index);
        exclude(inputs_[index].readers);
    }
    std::map<std::vector<std::uint64_t>, std::vector<std::uint32_t>> sets;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (eligible[index] != 0U && !keys[index].empty()) {
            std::ranges::sort(keys[index]);
            sets[keys[index]].push_back(index);
        }
    }
    std::vector<std::uint32_t> group_of(members_.size(), no_slot);
    for (auto& [key, members] : sets) {
        if (members.size() < 2U) {
            continue;
        }
        const auto group = static_cast<std::uint32_t>(dispatch_groups_.size());
        for (const auto member : members) {
            group_of[member] = group;
        }
        dispatch_groups_.emplace_back();
        dispatch_groups_.back().members = std::move(members);
    }
    if (dispatch_groups_.empty()) {
        return;
    }
    // One reader per group and edge in each list.
    const auto rewrite = [&](std::vector<EdgeReader>& edges) {
        std::vector<EdgeReader> rewritten;
        rewritten.reserve(edges.size());
        // (group, edge) pairs already kept in this list.
        std::unordered_set<std::uint64_t> kept;
        for (const auto& reader : edges) {
            const auto group = group_of[reader.member];
            if (group == no_slot) {
                rewritten.push_back(reader);
                continue;
            }
            const EdgeReader entry { group | dispatch_group_tag, reader.edge };
            if (kept.insert((static_cast<std::uint64_t>(group) << 8U)
                    | static_cast<std::uint64_t>(reader.edge)).second) {
                rewritten.push_back(entry);
            }
        }
        edges = std::move(rewritten);
    };
    for (auto& slot : slots_) {
        rewrite(slot.edges);
    }
    for (auto& input : inputs_) {
        rewrite(input.edges);
    }
}

void Interpreter::Impl::StaticKernel::index_ranged_readers(Slot& slot)
{
    slot.chunk_begin.clear();
    slot.chunk_readers.clear();
    slot.reader_group.clear();
    // A few readers scan faster than they index.
    constexpr std::size_t indexed_readers = 8U;
    if (slot.readers.size() < indexed_readers) {
        return;
    }
    std::uint64_t bits = slot.width;
    for (const auto& reader : slot.readers) {
        bits = std::max<std::uint64_t>(bits,
            std::uint64_t { reader.offset } + reader.width);
    }
    // About one chunk per reader, coarser while readers spanning many chunks
    // would make the index much larger than the reader list.
    auto shift = static_cast<std::uint32_t>(std::countr_zero(std::bit_ceil(
        std::max<std::uint64_t>(1U, bits / slot.readers.size()))));
    const auto entries = [&](const std::uint32_t s) {
        std::uint64_t total = 0U;
        for (const auto& reader : slot.readers) {
            total += ((std::uint64_t { reader.offset } + reader.width - 1U) >> s)
                - (reader.offset >> s) + 1U;
        }
        return total;
    };
    while (shift < 31U && entries(shift) > 8U * slot.readers.size()) {
        ++shift;
    }
    const auto chunks = static_cast<std::size_t>(((bits - 1U) >> shift) + 1U);
    slot.chunk_shift = shift;
    slot.chunk_begin.assign(chunks + 1U, 0U);
    for (const auto& reader : slot.readers) {
        for (auto chunk = reader.offset >> shift;
             chunk <= (reader.offset + reader.width - 1U) >> shift; ++chunk) {
            ++slot.chunk_begin[chunk + 1U];
        }
    }
    for (std::size_t chunk = 0U; chunk < chunks; ++chunk) {
        slot.chunk_begin[chunk + 1U] += slot.chunk_begin[chunk];
    }
    slot.chunk_readers.resize(slot.chunk_begin[chunks]);
    auto fill = slot.chunk_begin;
    for (std::uint32_t index = 0U; index < slot.readers.size(); ++index) {
        const auto& reader = slot.readers[index];
        for (auto chunk = reader.offset >> shift;
             chunk <= (reader.offset + reader.width - 1U) >> shift; ++chunk) {
            slot.chunk_readers[fill[chunk]++] = index;
        }
    }
    slot.reader_group.resize(slot.readers.size());
    for (const auto& group : slot.ranged) {
        std::fill(slot.reader_group.begin() + group.begin,
            slot.reader_group.begin() + group.end, group.id);
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::container_store_flags(
    const std::span<const std::uint32_t> element_slots) const
{
    const auto silent = std::ranges::all_of(element_slots,
        [&](const std::uint32_t slot) { return slots_[slot].silent; });
    const auto announced = std::ranges::none_of(element_slots,
        [&](const std::uint32_t slot) { return slots_[slot].silent; });
    return silent || announced ? 4U | (silent ? 8U : 0U) : 0U;
}

void Interpreter::Impl::StaticKernel::build_schedule_targets()
{
    // Position in the slot's target list by target id (members, then
    // partitions); reset after each slot.
    std::vector<std::uint32_t> target_at(members_.size() + partitions_.size(), no_slot);
    const auto target_index = [&](const std::uint32_t id) -> std::uint32_t& {
        return target_at[(id & partition_tag) != 0U
            ? members_.size() + (id & ~partition_tag) : id];
    };
    for (std::uint32_t slot_index = 0U; slot_index < slots_.size(); ++slot_index) {
        auto& slot = slots_[slot_index];
        std::vector<Reader> ranged;
        std::vector<ScheduleTarget> targets;
        for (const auto& reader : slot.readers) {
            if (members_[reader.member].partition != no_slot) {
                partition_readers_.push_back(reader);
                partition_reader_slots_.push_back(slot_index);
            }
            if (reader.width != 0U) {
                ranged.push_back(reader);
                continue;
            }
            const auto& member = members_[reader.member];
            ScheduleTarget target { reader.member, 0U };
            if (member.kind == StaticKernelMemberKind::combinational
                && member.partition != no_slot) {
                target = { member.partition | partition_tag, member.position };
            }
            auto& at = target_index(target.id);
            if (at == no_slot) {
                at = static_cast<std::uint32_t>(targets.size());
                targets.push_back(target);
            } else {
                targets[at].min_position
                    = std::min(targets[at].min_position, target.min_position);
            }
        }
        for (const auto& target : targets) {
            target_index(target.id) = no_slot;
        }
        group_ranged_readers(slot, std::move(ranged));
        slot.targets = std::move(targets);
    }
    // Native blocking element writes store in place when the element slots
    // agree on whether a change is announced: as for native slot stores, a
    // changing write announces itself (and records its writer) through
    // native_notify_field.
    for (std::size_t index = 0U; index < container_info_.size(); ++index) {
        auto& info = container_info_[index];
        std::span<const std::uint32_t> element_slots;
        if (info.storage == 1U) {
            element_slots = containers_[index].element_slots;
        } else if (info.storage == 2U) {
            element_slots = std::span { &info.slot, 1U };
        } else {
            continue;
        }
        info.flags |= container_store_flags(element_slots);
    }
    member_schedule_.resize(members_.size());
    for (std::size_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        auto& state = member_schedule_[index];
        state.partition = member.partition;
        state.position = member.position;
        state.level = member.level;
        state.kind = member.kind;
        state.vhdl = member.vhdl;
    }
    partition_queued_.assign(partitions_.size(), 0U);
    partition_level_.resize(partitions_.size());
    for (std::size_t index = 0U; index < partitions_.size(); ++index) {
        partition_level_[index] = partitions_[index].level;
    }
    build_level_queues();
    rebuild_notify_tables();
    if (profile_ && std::getenv("FSIM_PROFILE_KERNEL_SLOTS") != nullptr) {
        profile_slot_change_counts_.assign(slots_.size(), 0U);
    }
}

void Interpreter::Impl::StaticKernel::group_ranged_readers(Slot& slot,
    std::vector<Reader> ranged)
{
    // Group ranged readers by the target that schedule() would queue.
    const auto group_of = [&](const Reader& reader) {
        const auto& member = members_[reader.member];
        return member.kind == StaticKernelMemberKind::combinational
                && member.partition != no_slot
            ? member.partition | partition_tag
            : reader.member;
    };
    std::ranges::stable_sort(ranged, {}, group_of);
    slot.ranged.clear();
    for (std::uint32_t index = 0U; index < ranged.size(); ++index) {
        const auto id = group_of(ranged[index]);
        if (slot.ranged.empty() || slot.ranged.back().id != id) {
            slot.ranged.push_back({ id, index, index });
        }
        slot.ranged.back().end = index + 1U;
    }
    slot.readers = std::move(ranged);
    index_ranged_readers(slot);
}

void Interpreter::Impl::StaticKernel::build_level_queues()
{
    // Level queues over every unit settle can queue.
    buckets_.clear();
    const auto add_unit = [&](const std::uint32_t level, const std::uint32_t entry) {
        if (level >= buckets_.size()) {
            buckets_.resize(static_cast<std::size_t>(level) + 1U);
        }
        auto& queue = buckets_[level];
        queue.entries.push_back(entry);
        return static_cast<std::uint32_t>(queue.entries.size() - 1U);
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        auto& state = member_schedule_[index];
        if (state.kind == StaticKernelMemberKind::combinational
            && state.partition == no_slot) {
            state.queue_slot = add_unit(state.level, index);
        }
    }
    partition_queue_slot_.resize(partitions_.size());
    for (std::uint32_t index = 0U; index < partitions_.size(); ++index) {
        partition_queue_slot_[index] = add_unit(partition_level_[index],
            index | partition_tag);
    }
    for (auto& queue : buckets_) {
        queue.bits.assign((queue.entries.size() + 63U) / 64U, 0U);
        queue.cursor = static_cast<std::uint32_t>(queue.bits.size());
    }
}

void Interpreter::Impl::StaticKernel::rebuild_notify_tables()
{
    slot_notify_.resize(slots_.size());
    fast_notify_.assign(2U * slots_.size(), static_kernel_no_fast_notify);
    // A slot's last writer is run time state where the slot tracks it: only
    // the slots new since the last build take the planned one.
    const auto known = last_writer_.size();
    last_writer_.resize(slots_.size());
    notify_targets_.clear();
    for (std::size_t index = 0U; index < slots_.size(); ++index) {
        const auto& slot = slots_[index];
        auto& notify = slot_notify_[index];
        notify.begin = static_cast<std::uint32_t>(notify_targets_.size());
        notify_targets_.insert(
            notify_targets_.end(), slot.targets.begin(), slot.targets.end());
        notify.end = static_cast<std::uint32_t>(notify_targets_.size());
        notify.general = !slot.ranged.empty() || slot.output
            || !slot.edges.empty()
            || (index < slot_waitable_.size() && slot_waitable_[index] != 0U);
        notify.tracks = slot.tracks_writer;
        if (index >= known) {
            last_writer_[index] = slot.last_writer;
        }
        if (!notify.general && !notify.tracks && slot.targets.size() == 1U
            && (slot.targets.front().id & partition_tag) != 0U) {
            fast_notify_[2U * index] = slot.targets.front().id & ~partition_tag;
            fast_notify_[2U * index + 1U] = slot.targets.front().min_position;
        }
    }
}

bool Interpreter::Impl::StaticKernel::target_pending(const std::uint32_t id) const
{
    if (const auto* const lane = worker_lane_) {
        // A domain lane: the domain's bit is a unit's queued flag; what the
        // lane does not schedule is never pending for it.
        const auto unit = unit_of_entry(id);
        if (unit >= unit_domain_.size() || unit_domain_[unit] != lane->domain) {
            return false;
        }
        const auto& queue = domains_[lane->domain].buckets[unit_bucket_[unit]];
        const auto bit = unit_bit_[unit];
        return ((queue.bits[bit / 64U] >> (bit % 64U)) & 1U) != 0U;
    }
    if ((id & partition_tag) != 0U) {
        return partition_queued_[id & ~partition_tag] != 0U;
    }
    const auto& member = member_schedule_[id];
    switch (member.kind) {
    case StaticKernelMemberKind::combinational:
        return member.queued;
    case StaticKernelMemberKind::sequential:
        return member.triggered;
    default:
        return false;
    }
}

void Interpreter::Impl::StaticKernel::schedule(const std::uint32_t member)
{
    if (profile_) {
        profile_schedules_ += 1U;
        ++profile_schedule_outcomes_[3];
    }
    auto& state = member_schedule_[member];
    if (state.collapse && collapsing_ && !guard_closed(member)) {
        // Runs in this update phase (run_collapsed).
        if (!state.collapse_queued) {
            if (state.collapse_level < collapse_floor_) {
                throw std::logic_error(
                    "static kernel collapsed member woken below its writer's level");
            }
            state.collapse_queued = true;
            collapse_buckets_[state.collapse_level].push_back(member);
            collapse_low_ = std::min(collapse_low_, state.collapse_level);
            ++collapse_pending_;
        }
        return;
    }
    if (mixed_) {
        // A VHDL member woken by SystemVerilog work runs in the drain's
        // Active region, before its nonblocking updates (S16); one woken
        // otherwise runs in the next round. A SystemVerilog member woken by a
        // VHDL commit runs in the next delta.
        if (state.vhdl) {
            if (!state.round) {
                state.round = true;
                (sv_draining_ && !committing_round_ ? sv_woken_round_
                                                    : next_round_)
                    .push_back(member);
            }
            return;
        }
        if (committing_round_) {
            if (!state.deferred) {
                state.deferred = true;
                deferred_targets_.push_back({ member, 0U });
            }
            return;
        }
    }
    if (state.kind == StaticKernelMemberKind::combinational) {
        if (replay_external_) {
            // A replayed domain change: the domain scheduled its members.
            return;
        }
        if (state.partition != no_slot) {
            if (state.partition == scratch().running_partition
                && state.position >= scratch().running_position) {
                // Runs later in the current partition pass.
                return;
            }
            if (profile_) {
                note_partition_wake(state.partition, state.position);
            }
            if (partition_queued_[state.partition] == 0U) {
                if (auto* const lane = worker_lane_) {
                    schedule_in_domain(*lane, state.partition | partition_tag);
                    return;
                }
                partition_queued_[state.partition] = 1U;
                enqueue(partition_level_[state.partition],
                    state.partition | partition_tag);
            }
            return;
        }
        if (!state.queued
            && (member != scratch().running_member || self_waking_[member] != 0U)) {
            if (auto* const lane = worker_lane_) {
                schedule_in_domain(*lane, member);
                return;
            }
            state.queued = true;
            enqueue(state.level, member);
        }
    } else if (worker_lane_ != nullptr) {
        // A domain lane: the leader schedules the rest from the log.
        return;
    } else if (state.kind == StaticKernelMemberKind::sequential) {
        if (!state.triggered) {
            state.triggered = true;
            triggered_.push_back(member);
        }
    }
}

void Interpreter::Impl::StaticKernel::schedule_edge(const std::uint32_t id)
{
    if ((id & dispatch_group_tag) == 0U) {
        schedule(id);
        return;
    }
    auto& group = dispatch_groups_[id & ~dispatch_group_tag];
    if (group.running) {
        // The members that have run (or are running) in this pass are
        // scheduled again; the rest are still pending.
        const auto ran = group.fused_running ? scratch().running_position + 1U
                                             : group.next;
        for (std::uint32_t position = 0U; position < ran; ++position) {
            schedule(group.members[position]);
        }
        return;
    }
    if (group.expanded || (mixed_ && committing_round_)) {
        // The member flags say what is pending, or the members wait for the
        // next delta.
        for (const auto member : group.members) {
            schedule(member);
        }
        return;
    }
    if (profile_) {
        profile_schedules_ += 1U;
    }
    if (!group.triggered) {
        group.triggered = true;
        triggered_.push_back(id);
    }
}

void Interpreter::Impl::StaticKernel::run_triggered()
{
    const MtPhaseTimer timer { mt_stats_, 1U };
    if (batch_profile_.enabled) {
        // FSIM_PROFILE_KERNEL_BATCHES: a triggered round is one batch.
        const auto runs = [&] {
            return profile_runs_[0] + profile_runs_[1] + profile_runs_[2]
                + profile_partition_runs_;
        };
        const auto first_run = runs();
        const auto round_started = std::chrono::steady_clock::now();
        run_triggered_round();
        if (runs() != first_run) {
            batch_profile_.record(runs() - first_run,
                static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - round_started).count()),
                false);
        }
        return;
    }
    run_triggered_round();
}

void Interpreter::Impl::StaticKernel::BatchProfile::record(
    const std::uint64_t size, const std::uint64_t elapsed, const bool settle)
{
    const auto bucket = std::min<std::size_t>(
        static_cast<std::size_t>(std::bit_width(size)) - 1U, classes - 1U);
    ++batches[bucket];
    units[bucket] += size;
    ns[bucket] += elapsed;
    (settle ? settle_ns : triggered_ns) += elapsed;
    // A batch of one runs on the leader without a barrier.
    for (std::size_t index = 0U; index < threads.size(); ++index) {
        const auto workers = std::min<std::uint64_t>(threads[index], size);
        modeled_ns[index] += workers <= 1U
            ? static_cast<double>(elapsed)
            : static_cast<double>(elapsed) / static_cast<double>(workers)
                + barrier_pair_ns;
    }
}

void Interpreter::Impl::StaticKernel::run_triggered_round()
{
    static_kernel_detail::QueueDrain<std::uint32_t> drained(
        triggered_, triggered_spare_);
    auto& triggered = drained.items();
    constexpr std::size_t merge_limit = 8U;
    if (triggered.size() <= merge_limit
        && std::ranges::all_of(triggered, [](const std::uint32_t id) {
               return (id & dispatch_group_tag) != 0U;
           })) {
        // Groups only: merge their member lists into index order.
        std::array<DispatchGroup*, merge_limit> groups { };
        const auto count = triggered.size();
        for (std::size_t entry = 0U; entry < count; ++entry) {
            auto& group = dispatch_groups_[triggered[entry] & ~dispatch_group_tag];
            group.triggered = false;
            group.running = true;
            group.next = 0U;
            groups[entry] = &group;
        }
        if (auto& group = *groups[0]; count == 1U && group.fused
            && group.native.entry != nullptr && pool_ == nullptr && !trace_
            && !observe_pending_) {
            // One native call runs the members in index order, as the
            // merge below would.
            if (profile_) {
                ++profile_fused_runs_;
                profile_runs_[1] += group.members.size();
                if (profile_member_runs_.empty()) {
                    profile_member_runs_.assign(members_.size(), 0U);
                }
                for (const auto member : group.members) {
                    ++profile_member_runs_[member];
                }
            }
            group.fused_running = true;
            fused_running_ = true;
            scratch().running_position = 0U;
            try {
                run_native(group.native, group.program, group.members.front());
            } catch (...) {
                group.fused_running = false;
                fused_running_ = false;
                group.running = false;
                throw;
            }
            group.fused_running = false;
            fused_running_ = false;
            group.running = false;
            return;
        }
        if (pool_ != nullptr) {
            // The merged order is fixed before any member runs (a member
            // scheduled again in this pass waits for the next round).
            std::array<std::uint32_t, merge_limit> next { };
            batch_.clear();
            batch_groups_.clear();
            for (;;) {
                std::size_t first = merge_limit;
                for (std::size_t entry = 0U; entry < count; ++entry) {
                    const auto& members = groups[entry]->members;
                    if (next[entry] < members.size()
                        && (first == merge_limit
                            || members[next[entry]]
                                < groups[first]->members[next[first]])) {
                        first = entry;
                    }
                }
                if (first == merge_limit) {
                    break;
                }
                batch_.push_back(groups[first]->members[next[first]++]);
                batch_groups_.push_back(groups[first]);
            }
            std::size_t unused = 0U;
            if (run_parallel_batch(BatchPhase::merged, unused, 0U)) {
                for (std::size_t entry = 0U; entry < count; ++entry) {
                    groups[entry]->running = false;
                }
                return;
            }
        }
        for (;;) {
            DispatchGroup* first = nullptr;
            for (std::size_t entry = 0U; entry < count; ++entry) {
                auto* group = groups[entry];
                if (group->next < group->members.size()
                    && (first == nullptr
                        || group->members[group->next]
                            < first->members[first->next])) {
                    first = group;
                }
            }
            if (first == nullptr) {
                break;
            }
            run(first->members[first->next++]);
        }
        for (std::size_t entry = 0U; entry < count; ++entry) {
            groups[entry]->running = false;
        }
        return;
    }
    // Groups with members or many groups: expand them; a member pending
    // twice runs once.
    const auto entries = triggered.size();
    for (std::size_t entry = 0U; entry < entries; ++entry) {
        const auto id = triggered[entry];
        if ((id & dispatch_group_tag) == 0U) {
            continue;
        }
        const auto index = id & ~dispatch_group_tag;
        auto& group = dispatch_groups_[index];
        group.triggered = false;
        group.expanded = true;
        expanded_groups_.push_back(index);
        for (const auto member : group.members) {
            auto& state = member_schedule_[member];
            if (!state.triggered) {
                state.triggered = true;
                triggered.push_back(member);
            }
        }
    }
    if (!expanded_groups_.empty()) {
        std::erase_if(triggered, [](const std::uint32_t id) {
            return (id & dispatch_group_tag) != 0U;
        });
    }
    std::ranges::sort(triggered);
    bool ran = false;
    if (pool_ != nullptr) {
        batch_.assign(triggered.begin(), triggered.end());
        std::size_t unused = 0U;
        ran = run_parallel_batch(BatchPhase::flagged, unused, 0U);
    }
    for (const auto member : ran ? std::span<const std::uint32_t> { }
                                 : std::span<const std::uint32_t> { triggered }) {
        member_schedule_[member].triggered = false;
        run(member);
    }
    for (const auto index : expanded_groups_) {
        dispatch_groups_[index].expanded = false;
    }
    expanded_groups_.clear();
}

void Interpreter::Impl::StaticKernel::run(const std::uint32_t member_index)
{
    if (const auto& fast = fast_runs_[member_index]; fast.entry != nullptr) {
        auto* const lane = worker_lane_;
        StaticKernelNativeFrame frame;
        frame.arena = arena_.data();
        frame.bindings = fast.bindings;
        frame.kernel = this;
        frame.program = fast.program;
        frame.instance = fast.body;
        frame.call_stack = &fast.body->call_entries;
        frame.frame_stack = &fast.body->frame_entries;
        frame.writes = lane != nullptr ? &lane->writes : &writes_;
        frame.containers = container_info_.data();
        frame.member = member_index;
        frame.position = 0U;
        frame.status = 0U;
        frame.reserved = 0U;
        bind_fast_notify(frame);
        std::uint32_t status = 0U;
        if (fast.two_state) [[unlikely]] {
            auto& running = (lane != nullptr ? lane->scratch : scratch_).two_state_running;
            running = true;
            status = fast.entry(&frame, fast.registers);
            running = false;
            ++fast_runs_[member_index].two_state_runs;
        } else {
            status = fast.entry(&frame, fast.registers);
        }
        if (status == 0U && frame.status == 0U) [[likely]] {
            return;
        }
        auto& member = members_[member_index];
        finish_native(member.native, *member.compiled, member_index, frame,
            status, false);
        refresh_fast_run(member_index);
        return;
    }
    if (observe_pending_) [[unlikely]] {
        observe_pending_units();
    }
    run_member(member_index);
    refresh_fast_run(member_index);
}

bool Interpreter::Impl::StaticKernel::first_run_is_activation(const Member& member)
{
    if (member.prologue_end >= member.operations().size()) {
        return false;
    }
    const auto* jump = operation_get_if<Jump>(&member.operations()[member.prologue_end]);
    return member.prologue_end == 0U || (jump != nullptr && jump->target == 0U);
}

bool Interpreter::Impl::StaticKernel::native_prologue(const Member& member)
{
    return member.vhdl && member.body_begin != 0U && member.prologue_end != 0U
        && !first_run_is_activation(member);
}

void Interpreter::Impl::StaticKernel::run_member(const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                  << " d=" << impl_.scheduler.delta() << " run "
                  << profile_names_[member_index]
                  << (member.fresh ? " fresh" : "")
                  << (member.compiled ? " compiled" : "")
                  << (member.generic_mode ? " generic" : "") << '\n';
    }
    if (profile_) {
        ++profile_runs_[static_cast<int>(member.kind)];
        if (profile_member_runs_.empty()) {
            profile_member_runs_.assign(members_.size(), 0U);
        }
        ++profile_member_runs_[member_index];
    }
    if (member.vhdl && member.compiled && member.fresh && !member.generic_mode
        && !verify_
        && (first_run_is_activation(member)
            || has_prologue_entry(*member.compiled, member.vhdl))) {
        // Either the prologue is the body itself (the activation's entry
        // jumps to operation 0), so the first run is an ordinary activation,
        // or the code enters at operation 0 and runs the prologue into the
        // activation (IEEE 1076-2019 14.7.5.2: each process runs until it
        // suspends).
        member.fresh = false;
        if (profile_) {
            profile_compiled_runs_ += 1U;
        }
        run_compiled(member_index, first_run_is_activation(member)
                ? 0U : static_kernel_prologue_entry);
        return;
    }
    if (member.vhdl && member.compiled && member.fresh && !member.generic_mode
        && !verify_) {
        // The first run is the process prologue followed by an ordinary
        // activation: the prologue runs on the reference evaluator, the body
        // from its start (prologue_end) in compiled code.
        member.fresh = false;
        if (const auto stopped = run_operation_tier(member_index, 0U, false)) {
            // The whole first run in operation-tier code.
            if (*stopped != member.body_end) {
                const InterpretingScope scope { *this, InterpretedCause::prologue };
                run_generic_from(member_index, *stopped);
            }
            sync_compiled_registers(member_index);
            return;
        }
        const auto pc = [&] {
            const InterpretingScope scope { *this, InterpretedCause::prologue };
            return run_generic_from(member_index, 0U, member.prologue_end);
        }();
        sync_compiled_registers(member_index);
        if (pc == member.body_end) {
            return;
        }
        if (member.generic_mode) {
            const InterpretingScope scope { *this,
                InterpretedCause::generic_mode };
            run_generic_from(member_index, pc);
            sync_compiled_registers(member_index);
            return;
        }
        if (profile_) {
            profile_compiled_runs_ += 1U;
        }
        run_compiled(member_index);
        return;
    }
    if (member.vhdl && member.compiled && (member.fresh || member.generic_mode)) {
        if (profile_) {
            ++profile_generic_runs_;
            profile_member_deopts_.resize(members_.size(), 0U);
            ++profile_member_deopts_[member_index];
        }
        const InterpretingScope scope { *this, member.fresh
                ? InterpretedCause::prologue : InterpretedCause::generic_mode };
        run_generic(member_index);
        sync_compiled_registers(member_index);
        return;
    }
    if (member.compiled) {
        if (profile_) {
            profile_compiled_runs_ += 1U;
        }
        // FSIM_KERNEL_VERIFY replays every compiled member on the reference
        // evaluator, SystemVerilog as well as VHDL; a debugger plan stops
        // SystemVerilog members at statements, outside the replay.
        if (verify_
            && (member.vhdl || verify_thread_skip_reason(member_index) == nullptr)) {
            verify_run(member_index);
            return;
        }
        run_compiled(member_index);
    } else {
        const InterpretingScope scope { *this, InterpretedCause::uncompiled };
        run_generic(member_index);
    }
}

// Writes appended by a run since `first`: slot writes as (slot, offset,
// Logic9-exact value), element writes of kernel memories as their commit
// applies them (write_container_element): the written bits of the element's
// slot for a memory held as kernel signals, the element for one the kernel
// holds itself.
Interpreter::Impl::StaticKernel::VerifyWrites
Interpreter::Impl::StaticKernel::verify_writes(const std::size_t first)
{
    std::vector<std::tuple<std::uint32_t, std::uint32_t, std::string>> out;
    VerifyWrites merged;
    const auto element_write = [&](const Pending& pending) {
        VerifyElementWrite write;
        write.container = pending.target;
        try {
            const auto resolved = resolve_element_write(pending);
            if (!resolved) {
                // An unknown or out-of-range index: nothing lands.
                return;
            }
            write.element = resolved->element;
            write.offset = resolved->offset;
            if (resolved->width == 0U) {
                return;
            }
            const auto bits = extract_value(resolved->value, resolved->offset,
                resolved->width);
            const auto& container = containers_[pending.target];
            if (container.storage != StaticKernelContainerStorage::elements) {
                // One write of the slot whether it was queued as the slot
                // write it is (compiled code's nonblocking queue entry,
                // emit_mem_write) or as an element write (the reference's,
                // and compiled code's helper path).
                const auto element_width
                    = static_cast<std::uint32_t>(container.type.element_width);
                const bool packed
                    = container.storage == StaticKernelContainerStorage::packed_signal;
                const auto slot = packed ? container.packed_slot
                                         : container.element_slots[write.element];
                const auto base = packed
                    ? slots_[slot].width
                        - static_cast<std::uint32_t>(write.element + 1U) * element_width
                    : 0U;
                out.emplace_back(slot, base + write.offset,
                    bits.promoted_to_logic9().to_msb_string());
                return;
            }
            write.value = bits.to_msb_string();
        } catch (const std::exception& error) {
            // The commit fails with this error.
            write.error = error.what();
        }
        merged.elements.push_back(std::move(write));
    };
    for (std::size_t index = first; index < writes_.count; ++index) {
        const auto& entry = writes_.data[index];
        switch (entry.kind) {
        case 0U:
        case 4U:
            out.emplace_back(entry.slot, entry.offset,
                uword_value({ entry.a, entry.b }, entry.unknown, entry.width,
                    ValueKind::logic9, weak_possible_.value_or(false) ? entry.weak : 0U)
                    .to_msb_string());
            break;
        case 3U: {
            const auto codes = net_constant_codes(entry);
            const auto plane = [&](const std::uint64_t& word) {
                return std::span<const std::uint64_t> { &word, 1U };
            };
            out.emplace_back(entry.slot, entry.offset,
                PackedLogic4::from_logic9_word_planes(entry.width, plane(codes.p0),
                    plane(codes.p1), plane(codes.p2), plane(codes.p3))
                    .to_msb_string());
            break;
        }
        case 1U: {
            const auto& pending = pending_generic_[entry.member];
            switch (pending.kind) {
            case PendingKind::whole:
            case PendingKind::slice:
                out.emplace_back(slot_of_signal_[pending.target], pending.offset,
                    pending.null != 0U
                        ? std::string(pending.value.width(),
                              static_cast<char>(pending.null == 1U
                                      ? projected_null_bus
                                      : projected_null_register))
                        : pending.value.promoted_to_logic9().to_msb_string());
                break;
            case PendingKind::element:
            case PendingKind::element_part:
                // `target` names a kernel memory (write_element).
                element_write(pending);
                break;
            case PendingKind::host:
            case PendingKind::host_slice:
                // A host signal's update: the shadow's host writes compare it
                // (shadow_host_write).
                break;
            case PendingKind::host_task:
                // A host event (`->>`, a string's update): the generic
                // operation that queued it ran once, recorded for the replay.
                break;
            }
            break;
        }
        case 2U:
            // A memory element write (push_element_write): `member` indexes
            // nba_.
            element_write(element_pending(nba_[entry.member]));
            break;
        default:
            throw std::logic_error { "FSIM_KERNEL_VERIFY: write of unknown kind "
                + std::to_string(entry.kind) };
        }
    }
    // A wide store writes 64-bit chunks: adjacent writes to one slot
    // compare as the one write they make up.
    for (auto& write : out) {
        if (!merged.slots.empty()) {
            auto& [slot, offset, value] = merged.slots.back();
            if (slot == std::get<0>(write)
                && offset + value.size() == std::get<1>(write)) {
                value = std::get<2>(write) + value;
                continue;
            }
        }
        merged.slots.push_back(std::move(write));
    }
    return merged;
}

// The words of every resolved slot's blocks and pending flag: a VHDL
// assignment resolves into them as it is made, in compiled and reference code
// alike.
std::vector<std::pair<std::uint32_t, std::vector<std::uint64_t>>>
Interpreter::Impl::StaticKernel::verify_net_image()
{
    std::vector<std::pair<std::uint32_t, std::vector<std::uint64_t>>> out;
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        const auto& slot = slots_[index];
        if (slot.resolved) {
            const auto* const first = arena_.data() + slot.offset;
            out.emplace_back(index, std::vector<std::uint64_t>(first,
                first + 2U * net_block_words(slot) + 1U));
        }
    }
    return out;
}

// The registers of a compiled body as Logic9 strings (empty for an unused
// one).
std::vector<std::string>
Interpreter::Impl::StaticKernel::verify_register_images(const CompiledBody& body)
{
    std::vector<std::string> compiled_registers;
    for (std::size_t reg = 0U; reg < body.registers.size(); ++reg) {
        const auto width = body.register_widths[reg];
        const bool shadowed = body.shadow_base != 0U && reg < body.tracked.size()
            && body.tracked[reg] != 0U;
        const auto unknown = shadowed ? body.registers[body.shadow_base + reg].a : 0U;
        const auto weak = shadowed && body.weak != 0U
            ? body.registers[body.shadow_base + reg].b : 0U;
        compiled_registers.push_back(width == 0U ? std::string { }
                : width > 64U && reg < body.wide_base.size() && body.wide_base[reg] != 0U
                ? wide_value(body, body.registers.data(),
                      static_cast<std::uint32_t>(reg), ValueKind::logic9)
                      .to_msb_string()
                : width > 64U ? (reg < body.wide_registers.size()
                                       ? Impl::coerce_value_kind(
                                             body.wide_registers[reg],
                                             ValueKind::logic9)
                                             .to_msb_string()
                                       : std::string { })
                              : uword_value(body.registers[reg], unknown, width,
                                    ValueKind::logic9, weak)
                                    .to_msb_string());
    }
    return compiled_registers;
}

// Compares the effect of two runs' writes (what commit_writes makes of them);
// the empty string when they agree. `marks` is write_marks_ before the run.
std::string Interpreter::Impl::StaticKernel::verify_effect_mismatch(
    const VerifyWrites& compiled_writes, const VerifyWrites& reference_writes,
    const std::vector<std::uint32_t>& marks)
{
    // What commit_writes makes of a run's writes: the last value queued
    // for each (slot, bit), since a later assignment in the run replaces
    // an earlier one.
    // A four-state slot holds a queued value through the logic mapping
    // ('H' as 1, 'U', 'W' and '-' as X), as it commits.
    const auto effect = [&](const auto& list) {
        std::map<std::pair<std::uint32_t, std::uint32_t>, char> out;
        for (const auto& [slot, offset, value] : list) {
            const bool four_state = slot < slots_.size() && slots_[slot].planes == 2U;
            for (std::size_t index = 0U; index < value.size(); ++index) {
                auto code = value[index];
                if (four_state) {
                    code = code == 'H' ? '1'
                        : code == 'L'  ? '0'
                        : code == 'U' || code == 'W' || code == '-' ? 'X'
                                       : code;
                }
                out[{ slot,
                    offset + static_cast<std::uint32_t>(value.size() - 1U - index) }]
                    = code;
            }
        }
        return out;
    };
    const auto compiled_effect = effect(compiled_writes.slots);
    const auto reference_effect = effect(reference_writes.slots);
    std::map<std::uint32_t, std::string> current;
    // A reference write the compiled body did not queue is one
    // emit_unchanged_write_skip left out: no write was queued for its slot
    // this round before the run, and it leaves the field as it is.
    const auto skipped = [&](const std::uint32_t slot, const std::uint32_t bit,
                             const char value) {
        if (slot >= marks.size() || marks[slot] == write_round_) {
            return false;
        }
        auto [entry, inserted] = current.try_emplace(slot);
        if (inserted) {
            entry->second = slot_value(slot).promoted_to_logic9().to_msb_string();
        }
        const auto& field = entry->second;
        return bit < field.size() && field[field.size() - 1U - bit] == value;
    };
    std::string mismatch;
    const auto describe = [&](const std::uint32_t slot, const std::uint32_t bit,
                              const auto& image) {
        const auto found = image.find({ slot, bit });
        return impl_.get_signal_cold(slots_[slot].signal).name + " bit "
            + std::to_string(bit) + "="
            + (found == image.end() ? std::string { "<none>" }
                                    : std::string(1U, found->second));
    };
    for (const auto& [key, value] : reference_effect) {
        const auto found = compiled_effect.find(key);
        if (found == compiled_effect.end() ? !skipped(key.first, key.second, value)
                                           : found->second != value) {
            mismatch = "writes: compiled "
                + describe(key.first, key.second, compiled_effect) + " reference "
                + describe(key.first, key.second, reference_effect);
            break;
        }
    }
    for (const auto& [key, value] : compiled_effect) {
        if (!mismatch.empty()) {
            break;
        }
        if (!reference_effect.contains(key)) {
            mismatch = "writes: compiled "
                + describe(key.first, key.second, compiled_effect) + " reference "
                + describe(key.first, key.second, reference_effect);
        }
    }
    if (!mismatch.empty()) {
        return mismatch;
    }
    // Memory element writes: the last value queued for each (memory,
    // element, bit), and the commit errors in order.
    const auto element_effect = [](const std::vector<VerifyElementWrite>& list) {
        std::pair<std::map<std::tuple<std::uint32_t, std::size_t, std::uint32_t>, char>,
            std::vector<std::string>> out;
        for (const auto& write : list) {
            if (!write.error.empty()) {
                out.second.push_back(write.error);
                continue;
            }
            for (std::size_t index = 0U; index < write.value.size(); ++index) {
                out.first[{ write.container, write.element,
                    write.offset
                        + static_cast<std::uint32_t>(write.value.size() - 1U - index) }]
                    = write.value[index];
            }
        }
        return out;
    };
    const auto compiled_elements = element_effect(compiled_writes.elements);
    const auto reference_elements = element_effect(reference_writes.elements);
    if (compiled_elements.second != reference_elements.second) {
        return "element write errors: compiled "
            + std::to_string(compiled_elements.second.size()) + " reference "
            + std::to_string(reference_elements.second.size())
            + (compiled_elements.second.empty() ? std::string { }
                                                : " (" + compiled_elements.second.front() + ")");
    }
    const auto describe_element = [&](const auto& key, const auto& image) {
        const auto found = image.find(key);
        return "memory " + std::to_string(containers_[std::get<0>(key)].object)
            + " element " + std::to_string(std::get<1>(key)) + " bit "
            + std::to_string(std::get<2>(key)) + "="
            + (found == image.end() ? std::string { "<none>" }
                                    : std::string(1U, found->second));
    };
    if (compiled_elements.first != reference_elements.first) {
        auto compiled = compiled_elements.first.begin();
        auto reference = reference_elements.first.begin();
        while (compiled != compiled_elements.first.end()
            && reference != reference_elements.first.end()
            && *compiled == *reference) {
            ++compiled;
            ++reference;
        }
        const auto key = compiled == compiled_elements.first.end() ? reference->first
            : reference == reference_elements.first.end()           ? compiled->first
                                                          : std::min(compiled->first,
                                                              reference->first);
        return "element writes: compiled "
            + describe_element(key, compiled_elements.first) + " reference "
            + describe_element(key, reference_elements.first);
    }
    return mismatch;
}

const std::vector<std::uint64_t>&
Interpreter::Impl::StaticKernel::verify_operation_liveness(
    const std::uint32_t member_index)
{
    verify_operation_live_.resize(members_.size());
    auto& entry = verify_operation_live_[member_index];
    if (!entry) {
        std::vector<std::uint8_t> skip(
            members_[member_index].operations().size(), 0U);
        std::vector<std::uint64_t> live;
        prune_operations(member_index, skip, live);
        entry = std::move(live);
    }
    return *entry;
}

Interpreter::Impl::StaticKernel::NativeContainerValues
Interpreter::Impl::StaticKernel::native_container_values(const Member& member) const
{
    NativeContainerValues out;
    for (std::size_t id = 0U; id < member.container_registers.size(); ++id) {
        const auto index = member.container_registers[id];
        if (index < containers_.size()
            && containers_[index].storage == StaticKernelContainerStorage::dynamic) {
            out.emplace_back(static_cast<ContainerRegisterId>(id),
                static_kernel_detail::dynamic_value(
                    dynamic_headers_[containers_[index].dynamic_header],
                    containers_[index].type));
        }
    }
    return out;
}

Interpreter::Impl::StaticKernel::NativeObjectValues
Interpreter::Impl::StaticKernel::native_object_values(const Member& member) const
{
    NativeObjectValues out;
    const auto add = [&](const ContainerObjectId object) {
        if (const auto index = reference_of(object); index != no_container) {
            const auto entry = index | reference_entry_bit;
            if (std::ranges::none_of(out, [&](const auto& item) { return item.first == entry; })) {
                out.emplace_back(entry, *references_[index]);
            }
            return;
        }
        if (object >= container_of_object_.size()
            || container_of_object_[object] == no_container) {
            return;
        }
        const auto index = container_of_object_[object];
        if (containers_[index].storage != StaticKernelContainerStorage::dynamic
            || std::ranges::any_of(out, [&](const auto& entry) { return entry.first == index; })) {
            return;
        }
        out.emplace_back(index, static_kernel_detail::dynamic_value(
            dynamic_headers_[containers_[index].dynamic_header], containers_[index].type));
    };
    for (const auto& operation : member.operations()) {
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, ReadContainerObject>
                || std::is_same_v<T, WriteContainerObject>
                || std::is_same_v<T, WriteContainerObjectElement>) {
                // (A program's slot: the running activation's object.)
                if constexpr (std::is_same_v<std::decay_t<decltype(op.object)>,
                                  ContainerRef>) {
                    if (op.object.is_slot()) {
                        const auto slot = op.object.slot_index().index;
                        if (slot < member.bound_containers.size()) {
                            add(member.bound_containers[slot]);
                        }
                        return;
                    }
                }
                add(design_object(op.object));
            }
        }, operation);
    }
    return out;
}

ContainerValue Interpreter::Impl::StaticKernel::dynamic_object_value(
    const std::uint32_t container) const
{
    if (verify_objects_ != nullptr) {
        for (const auto& [index, value] : *verify_objects_) {
            if (index == container) {
                return value;
            }
        }
    }
    return static_kernel_detail::dynamic_value(
        dynamic_headers_[containers_[container].dynamic_header], containers_[container].type);
}

void Interpreter::Impl::StaticKernel::set_dynamic_object_value(
    const std::uint32_t container, const ContainerValue& value)
{
    if (verify_objects_ != nullptr) {
        for (auto& [index, replay] : *verify_objects_) {
            if (index == container) {
                replay = value;
                return;
            }
        }
    }
    static_kernel_detail::assign_dynamic_value(
        dynamic_headers_[containers_[container].dynamic_header], value);
    publish_dynamic_object(container);
}

Interpreter::Impl::StaticKernel::ReferenceContainerScope::ReferenceContainerScope(
    StaticKernel& kernel, Member& owner, const NativeContainerValues& values)
    : member { owner }
    , active { !values.empty() }
    , changes { kernel.loan_changes_ }
    , changes_before { kernel.loan_changes_.size() }
{
    if (!active) {
        return;
    }
    // The replay runs on these values: a reference run inside it (a VHDL
    // member's run_generic_from) borrows nothing from the kernel, whose
    // containers hold the compiled run's results.
    lent_before = std::exchange(member.kernel_dynamic_lent, true);
    if (member.dynamic_containers.size() < member.container_registers.size()) {
        member.dynamic_containers.resize(member.container_registers.size());
    }
    for (const auto& [id, value] : values) {
        member.dynamic_containers[id] = std::make_shared<ContainerValue>(value);
    }
}

Interpreter::Impl::StaticKernel::ReferenceContainerScope::~ReferenceContainerScope()
{
    if (!active) {
        return;
    }
    member.kernel_dynamic_lent = lent_before;
    changes.resize(std::min(changes.size(), changes_before));
    bool kept = false;
    for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
        if (member.reference_container(static_cast<ContainerRegisterId>(id))) {
            kept = true;
        } else {
            member.dynamic_containers[id].reset();
        }
    }
    if (!kept) {
        member.dynamic_containers.clear();
    }
}

Interpreter::Impl::StaticKernel::ReferenceStringScope::ReferenceStringScope(
    Member& owner, const std::vector<KernelString>& values)
    : member { owner }
    , compiled { owner.strings }
{
    // Assigned in place: compiled code holds the elements' addresses.
    for (std::size_t id = 0U; id < member.strings.size() && id < values.size(); ++id) {
        member.strings[id] = values[id];
    }
}

Interpreter::Impl::StaticKernel::ReferenceStringScope::~ReferenceStringScope()
{
    for (std::size_t id = 0U; id < member.strings.size() && id < compiled.size(); ++id) {
        member.strings[id] = std::move(compiled[id]);
    }
}

std::string Interpreter::Impl::StaticKernel::ReferenceStringScope::mismatch() const
{
    for (std::size_t id = 0U; id < member.strings.size() && id < compiled.size(); ++id) {
        if (member.strings[id] != compiled[id]) {
            return "string register " + std::to_string(id) + " compiled \""
                + compiled[id].str() + "\" reference \"" + member.strings[id].str() + "\"";
        }
    }
    return { };
}

std::string Interpreter::Impl::StaticKernel::native_container_mismatch(
    const Member& member, const NativeContainerValues& values) const
{
    for (const auto& entry : values) {
        const auto id = entry.first;
        const auto& container = containers_[member.container_registers[id]];
        // A register that is a design object's storage is checked as the
        // object (verify_thread_activation).
        if (container.object != no_container_object) {
            continue;
        }
        const auto compiled = static_kernel_detail::dynamic_value(
            dynamic_headers_[container.dynamic_header], container.type);
        if (!member.dynamic_container(id)) {
            return "container register " + std::to_string(id)
                + " has no reference value";
        }
        const auto& reference = *member.dynamic_containers[id];
        if (compiled == reference) {
            continue;
        }
        auto mismatch = "container register " + std::to_string(id) + " compiled "
            + std::to_string(compiled.elements.size()) + " elements, reference "
            + std::to_string(reference.elements.size());
        for (std::size_t element = 0U; element < compiled.elements.size()
             && element < reference.elements.size(); ++element) {
            if (!(compiled.elements[element] == reference.elements[element])) {
                mismatch += "; element " + std::to_string(element) + " compiled "
                    + compiled.elements[element].to_msb_string() + " reference "
                    + reference.elements[element].to_msb_string();
                break;
            }
        }
        return mismatch;
    }
    return { };
}

void Interpreter::Impl::StaticKernel::verify_run(const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    const auto registers = body.registers;
    const auto wide = body.wide_registers;
    const auto stack = member.call_stack;
    const auto nba_size = writes_.count;
    const auto generic_size = pending_generic_.size();
    const auto element_count = nba_.size();
    const auto arena = arena_;
    const auto marks = write_marks_;
    // The compiled run's host and projected writes are recorded (the effects
    // outside the slots); the replay below records its own and does not make
    // them (VerifyShadow).
    VerifyShadow verify_shadow;
    // A member that runs inside another member's verified run (a call
    // the replay makes) gives the outer run its shadow back.
    struct ShadowReset {
        VerifyShadow*& pointer;
        VerifyShadow* const saved;
        ~ShadowReset() { pointer = saved; }
    } const shadow_reset { shadow_, shadow_ };
    shadow_ = &verify_shadow;
    // The replay runs the reference's operations on the kernel's queues and
    // dynamic arrays as they were before the compiled run.
    const auto native_containers = native_container_values(member);
    // The replay draws the compiled run's random numbers again (KOp::random).
    auto* const random_stream = random_state_table()[member_index];
    const auto random_before = *random_stream;
    const auto seed_before = impl_.system_random_seed;
    const auto time_format_before = impl_.time_format;
    run_compiled(member_index);
    const auto compiled_random = *random_stream;
    const auto compiled_seed = impl_.system_random_seed;
    verify_activation_mirrors(verify_shadow.compiled_host);
    const auto compiled_writes = verify_writes(nba_size);
    const auto compiled_nets = verify_net_image();
    const auto compiled_registers = verify_register_images(body);
    if (member.generic_mode) {
        return;
    }
    // Replay from the same state on the reference evaluator.
    *random_stream = random_before;
    impl_.system_random_seed = seed_before;
    impl_.time_format = time_format_before;
    writes_.count = static_cast<std::uint32_t>(nba_size);
    pending_generic_.resize(generic_size);
    nba_.resize(element_count);
    // The sampled state the compiled run left (its clock edges' appends,
    // which the replay's slot_changed does not make) is the run's.
    const std::vector<std::uint64_t> sampled_after(
        arena_.begin() + sampled_.region_begin, arena_.begin() + sampled_.region_end);
    arena_ = arena;
    write_marks_ = marks;
    member.call_stack = stack;
    body.registers = registers;
    body.wide_registers = wide;
    // The registers as the compiled run started: exact values, with the 'U'
    // and weak masks of a VHDL body's tracked registers (a variable of a
    // std_ulogic type starts at 'U', IEEE 1076-2019 6.4.2.4), as a thread's
    // replay starts (verify_thread_activation).
    for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
        auto value = exact_register(body, member_index, static_cast<RegisterId>(reg));
        if (!value) {
            continue;
        }
        member.registers[reg] = body.register_widths[reg] > 64U
            ? std::move(*value)
            : Impl::coerce_value_kind(std::move(*value),
                  reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                     : ValueKind::logic4);
    }
    const ReferenceContainerScope reference_containers { *this, member, native_containers };
    std::string replay_mismatch;
    {
        // The compiled run emitted the run's reports; the replay's are the
        // same messages (a difference shows in the writes or registers).
        const InterpretingScope scope { *this, InterpretedCause::verify };
        replaying_ = true;
        verify_shadow.reference = true;
        try {
            if (member.vhdl) {
                run_generic_from(member_index, member.body_begin);
            } else {
                // A SystemVerilog member's generic-bridge operations ran
                // once in the compiled run (its output, files, strings,
                // foreign calls): the replay takes their recorded results,
                // as a thread's replay does; one that runs only while a
                // library binds the attempt-start callback is skipped
                // without a record.
                std::vector<std::uint8_t> optional_generic(
                    member.operations().size(), 0U);
                for (const auto& inst : body.code) {
                    // An assertion report's row (KOp::sva_report) is the
                    // compiled run's; the replay does not make it again.
                    if (((inst.op == KOp::generic && inst.aux == 2U)
                            || inst.op == KOp::sva_report)
                        && inst.x < optional_generic.size()) {
                        optional_generic[inst.x] = 1U;
                    }
                }
                std::uint32_t pc = member.body_begin;
                std::size_t steps = 0U;
                while (pc != member.body_end && replay_mismatch.empty()) {
                    if (++steps > run_step_limit) {
                        fail(member_index, pc,
                            "static kernel member did not terminate");
                    }
                    if (pc >= member.operations().size()) {
                        fail(member_index, pc,
                            "static kernel member left its operation stream");
                    }
                    if (replay_generic_record(member_index, pc, replay_mismatch)) {
                        ++pc;
                    } else if (optional_generic[pc] != 0U) {
                        ++pc;
                    } else {
                        pc = step_generic(member_index, pc);
                    }
                }
            }
        } catch (...) {
            replaying_ = false;
            verify_shadow.reference = false;
            throw;
        }
        replaying_ = false;
        verify_shadow.reference = false;
    }
    std::ranges::copy(sampled_after, arena_.begin() + sampled_.region_begin);
    const auto reference_writes = verify_writes(nba_size);
    std::string mismatch = !replay_mismatch.empty() ? replay_mismatch
        : verify_effect_mismatch(compiled_writes, reference_writes, marks);
    if (mismatch.empty()
        && (*random_stream != compiled_random || impl_.system_random_seed != compiled_seed)) {
        mismatch = "random state: compiled " + std::to_string(compiled_random) + "/"
            + std::to_string(compiled_seed) + " reference " + std::to_string(*random_stream)
            + "/" + std::to_string(impl_.system_random_seed);
    }
    if (mismatch.empty() && !member.vhdl
        && verify_shadow.consumed != verify_shadow.generic.size()) {
        mismatch = "generic operations: compiled ran "
            + std::to_string(verify_shadow.generic.size())
            + " reference reached " + std::to_string(verify_shadow.consumed);
    }
    if (mismatch.empty()
        && verify_shadow.compiled_host != verify_shadow.reference_host) {
        mismatch = "host or projected writes: compiled "
            + std::to_string(verify_shadow.compiled_host.size()) + " reference "
            + std::to_string(verify_shadow.reference_host.size());
        for (std::size_t index = 0U; index < verify_shadow.compiled_host.size()
             && index < verify_shadow.reference_host.size(); ++index) {
            if (!(verify_shadow.compiled_host[index]
                    == verify_shadow.reference_host[index])) {
                mismatch = "write " + std::to_string(index) + " of "
                    + impl_.get_signal_cold(verify_shadow.compiled_host[index].signal).name
                    + " compiled " + verify_shadow.compiled_host[index].value
                    + " reference " + verify_shadow.reference_host[index].value;
                break;
            }
        }
    }
    if (mismatch.empty()) {
        const auto reference_nets = verify_net_image();
        for (std::size_t index = 0U; index < compiled_nets.size(); ++index) {
            if (compiled_nets[index] != reference_nets[index]) {
                mismatch = "resolved net "
                    + impl_.get_signal_cold(
                          slots_[compiled_nets[index].first].signal).name
                    + " blocks differ";
                break;
            }
        }
    }
    if (mismatch.empty()) {
        mismatch = native_container_mismatch(member, native_containers);
    }
    // Compiled SystemVerilog bodies keep no liveness (live_at_entry is
    // VHDL's): the operations' register liveness decides which registers
    // carry a value into the next activation; the others are temporaries
    // the compiled code may keep anywhere.
    const std::vector<std::uint64_t>* operation_live = member.vhdl
        ? nullptr : &verify_operation_liveness(member_index);
    for (std::size_t reg = 0U; reg < member.registers.size() && mismatch.empty();
         ++reg) {
        const auto width = body.register_widths[reg];
        const bool live = operation_live != nullptr
            ? reg / 64U < operation_live->size()
                && ((*operation_live)[reg / 64U] >> (reg % 64U) & 1U) != 0U
            : body.live_at_entry.empty()
                || (reg / 64U < body.live_at_entry.size()
                    && (body.live_at_entry[reg / 64U] >> (reg % 64U) & 1U) != 0U);
        if (width == 0U || compiled_registers[reg].empty() || !live) {
            continue;
        }
        const auto reference = Impl::coerce_value_kind(member.registers[reg],
            ValueKind::logic9).to_msb_string();
        if (compiled_registers[reg] != reference) {
            mismatch = "register " + std::to_string(reg) + " compiled "
                + compiled_registers[reg] + " reference " + reference;
        }
    }
    // Self-test of this check: FSIM_KERNEL_VERIFY_INJECT=member reports the
    // first replayed activation as a mismatch.
    static bool inject = [] {
        const char* text = std::getenv("FSIM_KERNEL_VERIFY_INJECT");
        return text != nullptr && std::string_view { text } == "member";
    }();
    if (mismatch.empty() && std::exchange(inject, false)) {
        mismatch = "injected mismatch";
    }
    if (!mismatch.empty()) {
        // A difference is a kernel bug: report it and fail the run.
        std::cerr << "fsim-kernel-verify: t=" << kernel_now() << ' '
                  << impl_.processes.program_view(member.process).name() << ' '
                  << mismatch << '\n';
        for (const auto* list : { &compiled_writes, &reference_writes }) {
            std::cerr << (list == &compiled_writes ? "  compiled:" : "  reference:");
            for (const auto& [slot, offset, value] : list->slots) {
                std::cerr << ' ' << impl_.get_signal_cold(slots_[slot].signal).name
                          << '[' << offset << "]=" << value;
            }
            std::cerr << '\n';
        }
        for (std::size_t reg = 0U; reg < registers.size(); ++reg) {
            if (body.register_widths[reg] != 0U && body.register_widths[reg] <= 64U) {
                // With the 'U' and weak masks, as the replay started.
                const auto value = exact_register(body, member_index,
                    static_cast<RegisterId>(reg), registers.data());
                std::cerr << "  start r" << reg << '='
                          << (value ? Impl::coerce_value_kind(*value,
                                          ValueKind::logic9).to_msb_string()
                                    : std::string { })
                          << '\n';
            }
        }
        throw std::runtime_error("FSIM_KERNEL_VERIFY: compiled member "
            + std::string { impl_.processes.program_view(member.process).name() }
            + " differs from the reference evaluator");
    }
    ++verified_member_runs_;
    sync_compiled_registers(member_index);
}

void Interpreter::Impl::StaticKernel::sync_compiled_registers(
    const std::uint32_t member_index, const bool all_live)
{
    auto& member = members_[member_index];
    auto& body = *member.compiled;
    for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
        const auto& value = member.registers[reg];
        const auto width = body.register_widths[reg];
        if (value.width() == 0U || width == 0U) {
            continue;
        }
        // Only registers read before written in the next activation need
        // exact values.
        const auto live = [&] {
            return all_live || body.live_at_entry.empty()
                || (reg / 64U < body.live_at_entry.size()
                    && (body.live_at_entry[reg / 64U] >> (reg % 64U) & 1U) != 0U);
        };
        if (width > 64U) {
            if (reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
                set_wide_value(body, body.registers.data(),
                    static_cast<std::uint32_t>(reg), value);
            } else if (reg < body.wide_registers.size()) {
                body.wide_registers[reg] = value;
            }
            continue;
        }
        const auto uword = value.width() == width ? exact_uword(value)
                                                  : std::nullopt;
        const bool tracked = body.shadow_base != 0U && reg < body.tracked.size()
            && body.tracked[reg] != 0U;
        if (uword && ((uword->unknown | uword->weak) == 0U || tracked)) {
            body.registers[reg] = uword->value;
            if (tracked) {
                body.registers[body.shadow_base + reg] = { uword->unknown,
                    body.weak != 0U ? uword->weak : 0U };
            }
            continue;
        }
        if (live()) {
            member.generic_mode = true;
            return;
        }
    }
    member.generic_mode = false;
    if (member.native.two_state) {
        member.registers_known = registers_known(body);
    }
}

void Interpreter::Impl::StaticKernel::run_generic(const std::uint32_t member_index)
{
    const auto& member = members_[member_index];
    std::uint32_t pc = member.body_begin;
    std::size_t steps = 0U;
    if (member.vhdl) {
        // The first run starts at operation 0; later ones resume after the
        // wait.
        if (std::exchange(members_[member_index].fresh, false)) {
            pc = 0U;
        }
        run_generic_from(member_index, pc);
        return;
    }
    if (const auto stopped = run_operation_tier(member_index, pc, false)) {
        pc = *stopped;
    }
    // A family expansion's appended operations (family_expansion_begin) are
    // part of the body.
    while (pc >= member.body_begin
        && (pc < member.body_end
            || (member.family_expansion_begin != 0U
                && pc >= member.family_expansion_begin))) {
        if (++steps > run_step_limit) {
            fail(member_index, pc, "static kernel member did not terminate");
        }
        pc = step_generic(member_index, pc);
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::run_generic_from(
    const std::uint32_t member_index, std::uint32_t pc, const std::uint32_t until)
{
    const HeldContainerLoan held_containers { *this, member_index };
    // Subprogram bodies may lie anywhere; the run ends at the wait (or the
    // halt of a process without sensitivity), or at `until`.
    const auto& member = members_[member_index];
    const auto size = member.operations().size();
    if (until == no_slot) {
        // Native code from `pc`; the reference loop below only finishes a
        // run the operation tier could not (no code, an unexpected stop).
        if (const auto stopped = run_operation_tier(member_index, pc, false)) {
            pc = *stopped;
        }
    }
    std::size_t steps = 0U;
    while (pc != member.body_end && pc != until) {
        if (++steps > run_step_limit) {
            fail(member_index, pc, "static kernel member did not terminate");
        }
        if (pc >= size) {
            fail(member_index, pc,
                "static kernel member left its operation stream");
        }
        pc = step_generic(member_index, pc);
    }
    return pc;
}

std::uint32_t Interpreter::Impl::StaticKernel::step_generic(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    if (profile_) {
        profile_operations_ += 1U;
        profile_pc_step(member_index, pc);
    }
    ++interpreted_operations_;
    if (member_index < member_interpreted_steps_.size()) {
        ++member_interpreted_steps_[member_index];
    }
    ++interpreted_by_cause_[static_cast<std::size_t>(interpreting_)];
    // The writes of the statements before reach a watching observer
    // (CompiledBody::statement_starts).
    if (debug_write_flag_ != 0U && members_[member_index].statement_start(pc))
        [[unlikely]] {
        flush_debug_writes();
    }
    const auto next = visit_operation([&](const auto& op) {
        return step_operation(member_index, pc, op);
    }, std::as_const(members_[member_index]).operations()[pc]);
    if (reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, pc);
    }
    return next;
}

template <typename Op>
std::uint32_t Interpreter::Impl::StaticKernel::step_operation_at(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    if (debug_write_flag_ != 0U && members_[member_index].statement_start(pc))
        [[unlikely]] {
        flush_debug_writes();
    }
    const auto next = step_operation(member_index, pc,
        operation_get<Op>(members_[member_index].operations()[pc]));
    if (reference_stores_reported()) [[unlikely]] {
        note_reference_store(member_index, pc);
    }
    return next;
}

const std::array<Interpreter::Impl::StaticKernel::OperationStep,
    operation_kind_count>&
Interpreter::Impl::StaticKernel::operation_steps()
{
    static constexpr auto steps = []<std::size_t... K>(
                                      std::index_sequence<K...>) {
        return std::array<OperationStep, operation_kind_count> {
            &StaticKernel::step_operation_at<OperationKindAt<K>>...
        };
    }(std::make_index_sequence<operation_kind_count>());
    return steps;
}

template <typename Op>
std::uint32_t Interpreter::Impl::StaticKernel::step_operation(
    const std::uint32_t member_index, const std::uint32_t pc, const Op& op)
{
    auto& member = members_[member_index];
    auto& registers = member.registers;
    const auto reg = [&](const RegisterId id,
                         const InstructionIndex at) -> PackedLogic4& {
        if (id >= registers.size()) {
            fail(member_index, at, "invalid register ID");
        }
        return registers[id];
    };
    const auto kind_of = [&](const RegisterId id) {
        return id < member.register_kinds.size() ? member.register_kinds[id]
                                                 : ValueKind::logic4;
    };
    {
        const auto& operation = std::as_const(member).operations()[pc];
        (void)operation;
        std::uint32_t next = pc + 1U;
        const auto signal_write = [&](const SignalId signal, PackedLogic4 value,
                                      const std::optional<std::uint32_t> offset,
                                      const bool blocking,
                                      const SignalUpdateDomain domain) {
            if (!owned(signal)) {
                write_host(member_index, signal, std::move(value), offset,
                    blocking, domain);
                return;
            }
            if (member.vhdl) {
                if (slot_of_signal_[signal] == no_slot) {
                    fail(member_index, pc,
                        "static kernel VHDL write targets an aggregate proxy");
                }
                if (blocking) {
                    write_slot_immediate(slot_of_signal_[signal],
                        std::move(value), offset, member_index, pc);
                    return;
                }
                // Applied in the round's update phase (commit_round).
                Pending pending;
                pending.kind = offset ? PendingKind::slice : PendingKind::whole;
                pending.member = member_index;
                pending.instruction = pc;
                pending.target = signal;
                pending.offset = offset.value_or(0U);
                pending.value = std::move(value);
                push_generic_pending(std::move(pending));
                return;
            }
            if (!blocking && domain == SignalUpdateDomain::systemverilog_nba) {
                Pending pending;
                pending.kind = offset ? PendingKind::slice : PendingKind::whole;
                pending.member = member_index;
                pending.instruction = pc;
                pending.target = signal;
                pending.offset = offset.value_or(0U);
                pending.value = std::move(value);
                push_generic_pending(std::move(pending));
                return;
            }
            write_signal_owned(signal, std::move(value), offset, member_index,
                pc);
        };
        const auto dynamic_offset = [&](const DynamicIndex& selection) {
            try {
                return dynamic_index_offset(
                    reg(selection.index, pc), selection);
            } catch (const std::invalid_argument& error) {
                fail(member_index, pc, error.what());
            }
        };
        // A SystemVerilog write through an unknown or out-of-range index
        // does nothing (IEEE 1800-2017 11.5.1); a VHDL index is checked.
        const auto written_offset = [&](const DynamicIndex& selection)
            -> std::optional<std::uint32_t> {
            try {
                return dynamic_index_offset(
                    reg(selection.index, pc), selection);
            } catch (const std::invalid_argument& error) {
                if (selection.strict) {
                    fail(member_index, pc, error.what());
                }
                return std::nullopt;
            }
        };
        const auto container_at = [&](const ContainerRegisterId id)
            -> const Container& {
            if (id >= member.container_registers.size()
                || member.container_registers[id] == no_container) {
                fail(member_index, pc,
                    "static kernel container register is unbound");
            }
            return containers_[member.container_registers[id]];
        };
        [&] {
            using T = Op;
            if constexpr (std::is_same_v<T, DebugPoint>) {
            } else if constexpr (static_kernel_reference_container_operation<T>) {
                // A delta-mode VHDL member's kernel arrays, lent in reference
                // format for the run (REPLAN R7 S1c).
                if (!reference_container_step(member_index, pc)) {
                    fail(member_index, pc,
                        "static kernel member contains an unsupported operation");
                }
            } else if constexpr (std::is_same_v<T, SvaOperation>) {
                if (op.kind != SvaKind::control) {
                    fail(member_index, pc,
                        "static kernel member contains an unsupported "
                        "operation");
                }
                // An assertion control read (IEEE 1800-2023 20.11), as the
                // compiled body's sva_sampled_load with aux 8 makes it: the
                // word of site `site` of the member's process.
                const auto index = std::size_t {
                    member_index < sva_control_base_.size()
                        ? sva_control_base_[member_index]
                        : 0U } + op.site;
                const std::uint64_t word = index < impl_.assertion_controls.size()
                    ? static_cast<std::uint64_t>(
                          static_cast<std::uint32_t>(
                              impl_.assertion_controls[index]))
                    : static_cast<std::uint64_t>(
                          static_cast<std::uint32_t>(
                              semantic::sva::control_default));
                const std::uint64_t known { };
                reg(op.result, pc) = Impl::coerce_value_kind(
                    PackedLogic4::from_word_planes(32U,
                        std::span { &word, 1U }, std::span { &known, 1U }),
                    kind_of(op.result));
            } else if constexpr (std::is_same_v<T, LoadConstant>) {
                reg(op.destination, pc) = Impl::coerce_value_kind(
                    op.value, kind_of(op.destination));
            } else if constexpr (std::is_same_v<T, CopyRegister>) {
                reg(op.destination, pc) = Impl::coerce_value_kind(
                    reg(op.source, pc), kind_of(op.destination));
            } else if constexpr (std::is_same_v<T, ConvertToTwoState>) {
                const auto& source = reg(op.source, pc);
                auto converted = PackedLogic4(source.width(), Logic4::zero);
                for (std::size_t bit = 0; bit < source.width(); ++bit) {
                    if (to_logic4(source.get_logic9(bit)) == Logic4::one) {
                        converted.set(bit, Logic4::one);
                    }
                }
                reg(op.destination, pc) = std::move(converted);
            } else if constexpr (std::is_same_v<T, ReadSignal>) {
                // A SystemVerilog member reads a host signal in its four
                // values ('H' as 1, 'L' as 0, 'U', 'W' and '-' as x; IEEE
                // 1800-2023 21.2.1.3), whatever the register's kind: the
                // compiled body's load_host does the same, and case equality
                // (===) then sees the value an SV process reads.
                // (A contextual program's slot: the activation's actual,
                // REPLAN R3 step 4a.)
                const auto slot = pc < member.read_slots.size()
                    ? member.read_slots[pc] : no_slot;
                const auto signal = slot != no_slot ? member.bound_signals[slot]
                                                    : op.signal.id();
                if (signal == no_signal_binding) {
                    // A slot's 'LAST_VALUE whose actual has no kernel
                    // history (a host signal): the host's (step 4b).
                    const auto& entry = member.contextual_derived.at(
                        slot - member.contextual_representatives.size());
                    try {
                        reg(op.destination, pc) = Impl::coerce_value_kind(
                            impl_.signal_last_value_attribute(
                                member.bound_signals[entry.slot], entry.selection),
                            kind_of(op.destination));
                    } catch (const std::invalid_argument& error) {
                        fail(member_index, pc, error.what());
                    }
                    return;
                }
                reg(op.destination, pc) = Impl::coerce_value_kind(
                    read_signal(signal),
                    !member.vhdl && !owned(signal) ? ValueKind::logic4
                                                   : kind_of(op.destination));
            } else if constexpr (std::is_same_v<T, UnaryNot>) {
                reg(op.destination, pc) = unary_not(reg(op.source, pc));
            } else if constexpr (std::is_same_v<T, LogicalNot>) {
                reg(op.destination, pc) = logical_not(reg(op.source, pc));
            } else if constexpr (std::is_same_v<T, LogicalBinary>) {
                reg(op.destination, pc) = logical_binary(
                    op.operation, reg(op.lhs, pc), reg(op.rhs, pc));
            } else if constexpr (std::is_same_v<T, Reduction>) {
                // E2 F7: a std_logic operand into a std_logic result is the
                // nine-valued reduction (std_logic_1164-body :509-576).
                reg(op.destination, pc)
                    = kernel_word::reduces_nine_valued(op.operation)
                        && kind_of(op.destination) == ValueKind::logic9
                        && kind_of(op.source) == ValueKind::logic9
                    ? kernel_word::reduce_logic9_value(
                          op.operation, reg(op.source, pc))
                    : reduce_value(op.operation, reg(op.source, pc));
            } else if constexpr (std::is_same_v<T, CountOnes>) {
                // $countones and $countbits (IEEE 1800-2023 20.9).
                reg(op.destination, pc) = count_ones_value(reg(op.source, pc));
            } else if constexpr (std::is_same_v<T, CountBits>) {
                reg(op.destination, pc)
                    = count_bits_value(reg(op.source, pc), op.state_mask);
            } else if constexpr (std::is_same_v<T, Shift>) {
                reg(op.destination, pc) = shift_value(op.operation,
                    reg(op.value, pc), reg(op.amount, pc), op.signed_amount);
            } else if constexpr (std::is_same_v<T, Extract>) {
                try {
                    reg(op.destination, pc)
                        = extract_value(reg(op.source, pc), op.offset, op.width);
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, DynamicExtract>) {
                const auto& source = reg(op.source, pc);
                try {
                    reg(op.destination, pc) = extract_value(source,
                        dynamic_index_offset(
                            reg(op.selection.index, pc), op.selection),
                        1);
                } catch (const std::invalid_argument& error) {
                    if (op.selection.strict) {
                        fail(member_index, pc, error.what());
                    }
                    auto invalid = PackedLogic4(1, Logic4::x);
                    if (source.is_logic9()) {
                        invalid = invalid.promoted_to_logic9();
                    }
                    reg(op.destination, pc) = std::move(invalid);
                }
            } else if constexpr (std::is_same_v<T, DynamicPartSelect>) {
                // Word-level fast path for a known base selecting an in-range
                // run whose source offsets increase with the result bit; the
                // reference function handles every other case.
                const auto& source = reg(op.source, pc);
                const auto& base = reg(op.base, pc);
                if (!source.is_logic9() && base.width() == 32U
                    && op.width != 0U) {
                    if (const auto known = base.known_signed_value()) {
                        const auto signed_base = static_cast<std::int64_t>(
                            static_cast<std::int32_t>(*known));
                        const auto edge = static_cast<std::int64_t>(op.width - 1U);
                        const auto selected_right = op.increasing
                            ? signed_base + (op.source_descending ? 0 : edge)
                            : signed_base - (op.source_descending ? edge : 0);
                        const auto selected_last = selected_right
                            + (op.source_descending ? edge : -edge);
                        const auto low = std::min(selected_right, selected_last);
                        const auto high = std::max(selected_right, selected_last);
                        const bool in_range = low >= std::min(op.left, op.right)
                            && high <= std::max(op.left, op.right);
                        const bool increasing = op.source_descending
                            ? low >= op.right : high <= op.right;
                        if (in_range && increasing) {
                            const auto first = selected_right >= op.right
                                ? selected_right - op.right
                                : op.right - selected_right;
                            const auto offset = static_cast<std::uint64_t>(first)
                                + op.base_offset;
                            if (offset + op.width <= source.width()) {
                                reg(op.destination, pc) = extract_value(source,
                                    static_cast<std::size_t>(offset), op.width);
                                return;
                            }
                        }
                    }
                }
                try {
                    reg(op.destination, pc) = dynamic_part_select_value(
                        reg(op.source, pc), reg(op.base, pc), op.left, op.right,
                        op.base_offset, op.width, op.increasing,
                        op.source_descending, op.two_state);
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, Insert>) {
                try {
                    // An element write to a register updates it in place.
                    if (op.destination == op.target) {
                        reg(op.target, pc).insert_bits(
                            reg(op.source, pc), op.offset);
                    } else {
                        reg(op.destination, pc) = insert_value(
                            reg(op.target, pc), reg(op.source, pc),
                            op.offset);
                    }
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, DynamicInsert>) {
                try {
                    const auto offset = dynamic_index_offset(
                        reg(op.selection.index, pc), op.selection);
                    if (op.destination == op.target) {
                        reg(op.target, pc).insert_bits(
                            reg(op.source, pc), offset);
                    } else {
                        reg(op.destination, pc) = insert_value(
                            reg(op.target, pc), reg(op.source, pc), offset);
                    }
                } catch (const std::invalid_argument& error) {
                    if (op.selection.strict) {
                        fail(member_index, pc, error.what());
                    }
                    reg(op.destination, pc) = reg(op.target, pc);
                }
            } else if constexpr (std::is_same_v<T, DynamicPartInsert>) {
                try {
                    if (op.destination == op.target) {
                        const auto write = dynamic_part_write_value(
                            reg(op.source, pc), reg(op.selection.base, pc),
                            op.selection);
                        if (write) {
                            reg(op.target, pc).insert_bits(
                                write->value, write->offset);
                        }
                    } else {
                        reg(op.destination, pc) = dynamic_part_insert_value(
                            reg(op.target, pc), reg(op.source, pc),
                            reg(op.selection.base, pc), op.selection);
                    }
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, Concatenate>) {
                std::vector<PackedLogic4> operands;
                operands.reserve(op.operands.size());
                for (const auto operand : op.operands) {
                    operands.push_back(reg(operand, pc));
                }
                try {
                    reg(op.destination, pc)
                        = concatenate_values(operands, op.width);
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, Binary>) {
                try {
                    reg(op.destination, pc) = binary_value(
                        op.operation, reg(op.lhs, pc), reg(op.rhs, pc));
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                try {
                    reg(op.destination, pc) = conditional_value(
                        reg(op.condition, pc), reg(op.when_true, pc),
                        reg(op.when_false, pc));
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, Jump>) {
                next = op.target;
            } else if constexpr (std::is_same_v<T, Branch>) {
                const auto& condition = reg(op.condition, pc);
                if (condition.width() != 1U) {
                    fail(member_index, pc, "branch condition must be scalar");
                }
                const auto value = condition.get(0);
                if (value == Logic4::one) {
                    next = op.when_true;
                } else if (value == Logic4::zero
                    || op.unknown_policy == UnknownBranchPolicy::when_false) {
                    next = op.when_false;
                } else {
                    fail(member_index, pc,
                        "branch condition is unknown or high impedance");
                }
            } else if constexpr (std::is_same_v<T, WriteBlocking>) {
                signal_write(op.signal.id(), reg(op.source, pc), std::nullopt, true,
                    SignalUpdateDomain::systemverilog_active);
            } else if constexpr (std::is_same_v<T, WriteBlockingSlice>) {
                signal_write(op.signal.id(), reg(op.source, pc), op.offset, true,
                    SignalUpdateDomain::systemverilog_active);
            } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>) {
                if (const auto offset = written_offset(op.selection)) {
                    auto value = reg(op.source, pc);
                    signal_write(op.signal.id(), std::move(value), *offset, true,
                        SignalUpdateDomain::systemverilog_active);
                }
            } else if constexpr (std::is_same_v<T, WriteBlockingDynamicPartSlice>) {
                std::optional<DynamicPartWrite> write;
                try {
                    write = dynamic_part_write_value(reg(op.source, pc),
                        reg(op.selection.base, pc), op.selection);
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
                if (write) {
                    signal_write(op.signal.id(), std::move(write->value),
                        static_cast<std::uint32_t>(write->offset), true,
                        SignalUpdateDomain::systemverilog_active);
                }
            } else if constexpr (std::is_same_v<T, WriteUpdate>) {
                signal_write(op.signal.id(), reg(op.source, pc), std::nullopt, false,
                    op.domain);
            } else if constexpr (std::is_same_v<T, WriteUpdateSlice>) {
                signal_write(op.signal.id(), reg(op.source, pc), op.offset, false,
                    op.domain);
            } else if constexpr (std::is_same_v<T, WriteUpdateDynamicSlice>) {
                if (const auto offset = written_offset(op.selection)) {
                    auto value = reg(op.source, pc);
                    signal_write(op.signal.id(), std::move(value), *offset, false,
                        op.domain);
                }
            } else if constexpr (std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                std::optional<DynamicPartWrite> write;
                try {
                    write = dynamic_part_write_value(reg(op.source, pc),
                        reg(op.selection.base, pc), op.selection);
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
                if (write) {
                    signal_write(op.signal.id(), std::move(write->value),
                        static_cast<std::uint32_t>(write->offset), false,
                        op.domain);
                }
            } else if constexpr (std::is_same_v<T, SignalEvent>
                || std::is_same_v<T, SignalActive>
                || std::is_same_v<T, SignalLastValue>
                || std::is_same_v<T, SignalLastEvent>
                || std::is_same_v<T, SignalLastActive>) {
                // Attributes of a host signal (static_kernel_host_signal)
                // from the host's history; the kernel's rounds are host
                // cycles (vhdl_host_cycles_), so the current one is the
                // host's (IEEE 1076-2019 16.2.4).
                // A contextual program's query of a slot asks the
                // activation's actual (REPLAN R3 step 4b).
                SignalId queried = op.signal.id();
                if (const auto found = member.attribute_slots.find(pc);
                    found != member.attribute_slots.end()
                    && found->second < member.bound_signals.size()) {
                    queried = member.bound_signals[found->second];
                }
                if (owned(queried)) {
                    // A kernel signal's history is the kernel's (build_histories).
                    const auto history = history_index(queried, op.selection);
                    if (history == no_slot) {
                        fail(member_index, pc,
                            "static kernel attribute of a kernel signal");
                    }
                    if constexpr (std::is_same_v<T, SignalEvent>
                        || std::is_same_v<T, SignalActive>) {
                        const auto value = std::is_same_v<T, SignalEvent>
                            ? history_event_now(history) : history_active_now(history);
                        reg(op.destination, pc) = PackedLogic4(
                            1, value ? Logic4::one : Logic4::zero);
                    } else if constexpr (std::is_same_v<T, SignalLastValue>) {
                        // build_histories rewrote it to a read.
                        fail(member_index, pc,
                            "static kernel attribute of a kernel signal");
                    } else {
                        reg(op.destination, pc) = PackedLogic4::from_aval_bval(
                            64, history_elapsed(history,
                                    std::is_same_v<T, SignalLastActive>),
                            0);
                    }
                } else {
                    try {
                        if constexpr (std::is_same_v<T, SignalEvent>
                            || std::is_same_v<T, SignalActive>) {
                            const auto value = std::is_same_v<T, SignalEvent>
                                ? impl_.signal_event_attribute(queried, op.selection)
                                : impl_.signal_active_attribute(queried, op.selection);
                            reg(op.destination, pc) = PackedLogic4(
                                1, value ? Logic4::one : Logic4::zero);
                        } else if constexpr (std::is_same_v<T, SignalLastValue>) {
                            reg(op.destination, pc) = Impl::coerce_value_kind(
                                impl_.signal_last_value_attribute(
                                    queried, op.selection),
                                kind_of(op.destination));
                        } else {
                            const auto elapsed = std::is_same_v<T, SignalLastEvent>
                                ? impl_.signal_last_event_attribute(
                                      queried, op.selection)
                                : impl_.signal_last_active_attribute(
                                      queried, op.selection);
                            reg(op.destination, pc)
                                = PackedLogic4::from_aval_bval(64, elapsed, 0);
                        }
                    } catch (const std::invalid_argument& error) {
                        fail(member_index, pc, error.what());
                    }
                }
            } else if constexpr (std::is_same_v<T, SignalDriving>
                || std::is_same_v<T, SignalDrivingValue>) {
                // 'DRIVING and 'DRIVING_VALUE of the member's driver of a
                // host signal (static_kernel_host_signal), whose projected
                // writes the host holds (IEEE 1076-2019 16.2.4).
                if (owned(op.signal.id())) {
                    fail(member_index, pc,
                        "static kernel attribute of a kernel signal");
                }
                if constexpr (std::is_same_v<T, SignalDriving>) {
                    reg(op.destination, pc)
                        = impl_.signal_driving(member.process, op);
                } else {
                    auto value = impl_.signal_driving_value(member.process, op);
                    if (!value) {
                        fail(member_index, pc,
                            "VHDL 'driving_value queried a signal without a driver");
                    }
                    reg(op.destination, pc) = Impl::coerce_value_kind(
                        std::move(*value), kind_of(op.destination));
                }
            } else if constexpr (std::is_same_v<T, ForceSignalSlice>
                || std::is_same_v<T, ReleaseSignalSlice>) {
                // The host's force or release of a host signal
                // (static_kernel_host_signal): a SystemVerilog one at once
                // (IEEE 1800-2023 10.6.2), visible to the kernel's readers
                // like a blocking write; a VHDL one in the host's update
                // phase (1076-2019 10.5.2.1), like a projected write.
                if (owned(op.signal.id())) {
                    fail(member_index, pc, "static kernel force of a kernel signal");
                }
                const auto offset = op.selection
                    ? dynamic_offset(*op.selection) : op.offset;
                try {
                    if constexpr (std::is_same_v<T, ForceSignalSlice>) {
                        impl_.force_slice_from_process(member.process, op.signal.id(),
                            reg(op.source, pc), offset, op.driving_value,
                            op.port_segment);
                    } else {
                        impl_.release_slice_from_process(member.process,
                            op.signal.id(), offset, op.width, op.driving_value,
                            op.port_segment);
                    }
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
                if (!member.vhdl) {
                    if (const auto input = input_of_signal_[op.signal.id()];
                        input != no_slot) {
                        (void)refresh_input(inputs_[input]);
                    }
                }
            } else if constexpr (std::is_same_v<T, WriteProjected>
                || std::is_same_v<T, WriteProjectedSlice>
                || std::is_same_v<T, WriteProjectedDynamicSlice>
                || std::is_same_v<T, WriteProjectedWaveform>
                || std::is_same_v<T, WriteProjectedWaveformSlice>
                || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                // A signal assignment (IEEE 1076-2019 10.5.2.2): the driver's
                // projected output waveform, the kernel's for a kernel-owned
                // target and the host's for a host signal.
                projected_operation(member_index, pc,
                    [&](const RegisterId register_id) {
                        return reg(register_id, pc);
                    });
            } else if constexpr (std::is_same_v<T, IntegerUnary>) {
                try {
                    reg(op.destination, pc)
                        = integer_unary_value(op.operation, reg(op.source, pc));
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, IntegerBinary>) {
                try {
                    reg(op.destination, pc) = integer_binary_value(
                        op.operation, reg(op.lhs, pc), reg(op.rhs, pc));
                } catch (const std::invalid_argument& error) {
                    fail(member_index, pc, error.what());
                }
            } else if constexpr (std::is_same_v<T, IntegerCheck>) {
                try {
                    check_integer_range(
                        reg(op.source, pc), op.lower, op.upper, op.check);
                } catch (const std::invalid_argument& error) {
                    auto message = std::string { error.what() };
                    if (message
                        == "VHDL integer operand contains an unknown or high-impedance value") {
                        const auto& value = reg(op.source, pc);
                        auto bits = value.to_msb_string();
                        constexpr std::size_t maximum_bits { 128U };
                        if (bits.size() > maximum_bits) {
                            bits = bits.substr(0U, maximum_bits) + "...";
                        }
                        message += " [process="
                            + impl_.processes.program_view(member.process).name()
                            + ", register=" + std::to_string(op.source)
                            + ", width=" + std::to_string(value.width())
                            + ", value=" + bits + ", range="
                            + std::to_string(op.lower) + ".."
                            + std::to_string(op.upper) + "]";
                    }
                    fail(member_index, pc, message);
                }
            } else if constexpr (std::is_same_v<T, Assert>) {
                check_assert(member_index, pc, op, reg(op.condition, pc));
            } else if constexpr (std::is_same_v<T, Display>
                || std::is_same_v<T, HostRequest>
                || std::is_same_v<T, FormatDisplay>
                || std::is_same_v<T, TimeDisplay>
                || std::is_same_v<T, SystemVerilogMath>
                || std::is_same_v<T, SystemVerilogScalarBinary>) {
                // A sequential member's immediate output, host requests, time queries and
                // real-number operations: the behavioral tier's semantics, on
                // the member's registers.
                (void)(this->*behavioral_operation_steps()[operation_kind_of<T>])(
                    member_index, pc);
            } else if constexpr (std::is_same_v<T, Report>) {
                // IEEE 1076-2019 10.9 (E2 K2: one implementation with
                // KOp::string_report, run_report).
                run_report(member_index, pc, op);
            } else if constexpr (std::is_same_v<T, CodeCoverageHit>) {
                // The member's expanded operation carries its instance's
                // counter; the update rules are the reference evaluator's.
                // A verify replay repeats a run the compiled body counted.
                if (replaying_) {
                    return;
                }
                record_coverage(member_index, pc, op.counter);
            } else if constexpr (std::is_same_v<T, CodeCoverageToggle>) {
                if (replaying_) {
                    return;
                }
                record_code_coverage_toggles(reg(op.previous, pc),
                    reg(op.current, pc), op,
                    [&](const CodeCoverageCounterId counter) {
                        record_coverage(member_index, pc, counter);
                    });
            } else if constexpr (std::is_same_v<T, Call>) {
                const auto size = member.operations().size();
                if (op.stack.capacity == 0U) {
                    if (op.stack.pointer != 0U || op.stack.entries != 0U) {
                        fail(member_index, pc,
                            "dynamic call stack has fixed-register metadata");
                    }
                    if (member.call_stack.size() >= maximum_container_storage_bytes
                            / sizeof(InstructionIndex)) {
                        fail(member_index, pc,
                            "dynamic call stack exceeds its owning-storage budget");
                    }
                    if (op.target >= size || op.return_target >= size) {
                        fail(member_index, pc,
                            "call target is outside the operation stream");
                    }
                    member.call_stack.push_back(op.return_target);
                    next = op.target;
                    return;
                }
                const auto pointer = reg(op.stack.pointer, pc).low_word();
                if (pointer.bval != 0U) {
                    fail(member_index, pc, "call-stack pointer is unknown");
                }
                if (pointer.aval >= op.stack.capacity) {
                    fail(member_index, pc, "call-stack capacity is exhausted");
                }
                if (op.target >= size || op.return_target >= size) {
                    fail(member_index, pc,
                        "call target is outside the operation stream");
                }
                reg(static_cast<RegisterId>(op.stack.entries + pointer.aval), pc)
                    = PackedLogic4::from_aval_bval(32, op.return_target, 0);
                reg(op.stack.pointer, pc)
                    = PackedLogic4::from_aval_bval(32, pointer.aval + 1U, 0);
                next = op.target;
            } else if constexpr (std::is_same_v<T, Return>) {
                const auto size = member.operations().size();
                if (op.stack.capacity == 0U) {
                    if (op.stack.pointer != 0U || op.stack.entries != 0U) {
                        fail(member_index, pc,
                            "dynamic call stack has fixed-register metadata");
                    }
                    if (member.call_stack.empty()) {
                        fail(member_index, pc, "call-stack underflow");
                    }
                    const auto target = member.call_stack.back();
                    member.call_stack.pop_back();
                    if (target >= size) {
                        fail(member_index, pc,
                            "call-stack return target is invalid");
                    }
                    next = target;
                    return;
                }
                const auto pointer = reg(op.stack.pointer, pc).low_word();
                if (pointer.bval != 0U) {
                    fail(member_index, pc, "call-stack pointer is unknown");
                }
                if (pointer.aval == 0U || pointer.aval > op.stack.capacity) {
                    fail(member_index, pc, "call-stack underflow");
                }
                const auto next_pointer = pointer.aval - 1U;
                const auto target = reg(
                    static_cast<RegisterId>(op.stack.entries + next_pointer), pc)
                                        .low_word();
                if (target.bval != 0U || target.aval >= size) {
                    fail(member_index, pc, "call-stack return target is invalid");
                }
                reg(op.stack.pointer, pc)
                    = PackedLogic4::from_aval_bval(32, next_pointer, 0);
                next = static_cast<std::uint32_t>(target.aval);
            } else if constexpr (std::is_same_v<T, CallableFramePush>) {
                if (member.frames_elided) {
                    return;
                }
                if (op.identity == 0U) {
                    fail(member_index, pc,
                        "automatic callable frame identity is zero");
                }
                Member::Frame frame;
                frame.identity = op.identity;
                frame.ids.assign(op.packed.begin(), op.packed.end());
                frame.values.reserve(frame.ids.size());
                for (const auto id : frame.ids) {
                    const auto& value = reg(id, pc);
                    frame.bytes += sizeof(PackedLogic4)
                        + value.aval_words().size_bytes()
                        + value.bval_words().size_bytes()
                            * (value.is_logic9() ? 3U : 1U);
                    frame.values.push_back(value);
                }
                if (frame.bytes > maximum_container_storage_bytes
                        - std::min(member.frame_bytes,
                            maximum_container_storage_bytes)) {
                    fail(member_index, pc,
                        "automatic callable frames exceed their owning-storage budget");
                }
                member.frame_bytes += frame.bytes;
                member.frames.push_back(std::move(frame));
            } else if constexpr (std::is_same_v<T, CallableFramePop>) {
                if (member.frames_elided) {
                    return;
                }
                if (member.frames.empty()
                    || member.frames.back().identity != op.identity) {
                    fail(member_index, pc,
                        "automatic callable frame stack mismatch");
                }
                std::vector<PackedLogic4> preserved;
                preserved.reserve(op.preserve_packed.size());
                for (const auto id : op.preserve_packed) {
                    preserved.push_back(reg(id, pc));
                }
                auto frame = std::move(member.frames.back());
                member.frames.pop_back();
                for (std::size_t index = 0U; index < frame.ids.size(); ++index) {
                    reg(frame.ids[index], pc) = std::move(frame.values[index]);
                }
                member.frame_bytes -= frame.bytes;
                std::size_t index = 0U;
                for (const auto id : op.preserve_packed) {
                    reg(id, pc) = std::move(preserved[index++]);
                }
            } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
                if (op.destination >= member.container_registers.size()
                    || container_object_of(member, op.object) >= container_of_object_.size()
                    || container_of_object_[container_object_of(member, op.object)] == no_container) {
                    fail(member_index, pc,
                        "static kernel container is not kernel-owned");
                }
                const auto object = container_of_object_[container_object_of(member, op.object)];
                if (op.destination < member.copy_storage.size()
                    && member.copy_storage[op.destination] != no_container) {
                    // The register is the reference's copy of the memory
                    // (an element write follows): the binding copies it.
                    const auto copy = member.copy_storage[op.destination];
                    copy_container(copy, object, member_index, pc);
                    member.container_registers[op.destination] = copy;
                } else {
                    member.container_registers[op.destination] = object;
                }
            } else if constexpr (std::is_same_v<T, ContainerRead>) {
                const auto& container = container_at(op.source);
                const auto& type = container.type;
                const auto& index_value = reg(op.index, pc);
                const auto unknown = [&] {
                    return PackedLogic4(type.element_width,
                        type.two_state ? Logic4::zero : Logic4::x);
                };
                const auto index = index_value.known_signed_value();
                if (op.linear_index) {
                    reg(op.destination, pc) = !index || *index < 0
                            || static_cast<std::uint64_t>(*index)
                                >= container.count
                        ? unknown()
                        : container_element(container,
                              static_cast<std::size_t>(*index));
                } else {
                    const auto low = std::min(type.index_left, type.index_right);
                    const auto high = std::max(type.index_left, type.index_right);
                    reg(op.destination, pc) = !index || *index < low
                            || *index > high
                        ? unknown()
                        : container_element(container,
                              fixed_offset(type,
                                  static_cast<std::int32_t>(*index)));
                }
            } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                // A blocking element write of a private array, or of the
                // object a register aliases (Member::object_aliases).
                if (op.target >= member.container_registers.size()
                    || member.container_registers[op.target] == no_container
                    || (containers_[member.container_registers[op.target]].object
                            != no_container_object
                        && !member.object_alias(op.target))
                    || op.string_index) {
                    fail(member_index, pc,
                        "static kernel container register is not private");
                }
                Pending pending;
                pending.kind = PendingKind::element;
                pending.member = member_index;
                pending.instruction = pc;
                pending.target = member.container_registers[op.target];
                pending.value = reg(op.source, pc);
                pending.index = reg(op.index, pc);
                pending.signed_index = op.signed_index;
                pending.linear_index = op.linear_index;
                write_element(pending);
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                if (member.dynamic_container(op.destination)) {
                    // Lent kernel arrays (REPLAN R7 S1c).
                    if (!reference_container_step(member_index, pc)) {
                        fail(member_index, pc,
                            "static kernel member contains an unsupported operation");
                    }
                    return;
                }
                // A whole-array copy between private registers of one shape.
                const auto destination = op.destination
                        < member.container_registers.size()
                    ? member.container_registers[op.destination] : no_container;
                const auto source = op.source < member.container_registers.size()
                    ? member.container_registers[op.source] : no_container;
                if (destination == no_container || source == no_container) {
                    fail(member_index, pc,
                        "static kernel container register is not private");
                }
                copy_container(destination, source, member_index, pc);
            } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                if (op.object >= container_of_object_.size()
                    || container_of_object_[op.object] == no_container) {
                    fail(member_index, pc,
                        "static kernel container is not kernel-owned");
                }
                if (!op.levels.empty()) {
                    fail(member_index, pc,
                        "static kernel cannot write nested container elements");
                }
                Pending pending;
                pending.kind = op.dynamic_part ? PendingKind::element_part
                                               : PendingKind::element;
                pending.member = member_index;
                pending.instruction = pc;
                pending.target = container_of_object_[op.object];
                pending.value = reg(op.source, pc);
                pending.index = reg(op.index, pc);
                pending.signed_index = op.signed_index;
                pending.linear_index = op.linear_index;
                if (op.dynamic_part) {
                    pending.base = reg(op.dynamic_part->base, pc);
                    pending.part = *op.dynamic_part;
                }
                if (op.nonblocking) {
                    push_generic_pending(std::move(pending));
                } else {
                    write_element(pending);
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
                // An interconnect delay (IEEE 1364-2005 16.2.4), as the
                // compiled body makes it.
                net_delay_write(member_index, pc, op, reg(op.source, pc));
            } else if constexpr (std::is_same_v<T, VitalDelay>
                || std::is_same_v<T, VitalTimingCheck>
                || std::is_same_v<T, VitalMemoryDeclare>) {
                // E2 K1: a VITAL call, as the compiled body's KOp::vital_*
                // makes it (the shared VITAL core).
                run_dedicated_reference(member_index, pc);
            } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                // A delta-mode VHDL member's invocation of a program that
                // returns in the step (the planner's delta_invocation,
                // REPLAN R7 S6a) on the member's reference registers, as a
                // thread's (invoke_boundary): run_activation refuses one that
                // suspends.
                auto& results = depth_vectors(activation_results_);
                static_cast<void>(run_activation(member_index, no_slot, pc, op, results));
                store_activation_results(member_index, op, results);
            } else {
                fail(member_index, pc,
                    "static kernel member contains an unsupported operation");
            }
        }();
        return next;
    }
}

bool Interpreter::Impl::StaticKernel::nettype_slot(
    const std::uint32_t slot_index) const
{
    if (!slots_[slot_index].user) {
        return false;
    }
    const auto found = impl_.vhdl_resolvers.find(slots_[slot_index].signal);
    return found != impl_.vhdl_resolvers.end()
        && found->second.systemverilog_nettype;
}

void Interpreter::Impl::StaticKernel::queue_nettype_resolution(
    const std::uint32_t slot_index)
{
    // Members of a parallel batch may drive nettype nets.
    const std::lock_guard lock { nettype_mutex_ };
    if (nettype_queued_.size() != slots_.size()) {
        nettype_queued_.assign(slots_.size(), 0U);
    }
    if (nettype_queued_[slot_index] == 0U) {
        nettype_queued_[slot_index] = 1U;
        nettype_pending_.push_back(slot_index);
    }
}

bool Interpreter::Impl::StaticKernel::drain_nettype_resolutions()
{
    std::vector<std::uint32_t> pending;
    {
        const std::lock_guard lock { nettype_mutex_ };
        if (nettype_pending_.empty()) {
            return false;
        }
        pending.swap(nettype_pending_);
        for (const auto slot : pending) {
            nettype_queued_[slot] = 0U;
        }
    }
    // One canonical order for what IEEE 1800-2023 4.7 leaves unspecified.
    std::ranges::sort(pending);
    for (const auto slot_index : pending) {
        const auto& slot = slots_[slot_index];
        const WordSnapshot before(
            arena_.data() + slot.offset, slot.planes * slot.words);
        resolve_user_slot(slot_index);
        // A forced net keeps its forced bits: the resolution reaches the
        // host's stored layer and the held bits come back before any
        // reader hears of a change (IEEE 1800-2023 10.6.2).
        if (overrides_active_ != 0U && slot_index < slot_override_.size()
            && slot_override_[slot_index] != 0U) {
            (void)restore_override(slot_index, 0U, 0U, before.data());
        }
        if (!std::equal(before.begin(), before.end(),
                arena_.begin() + slot.offset)) {
            slot_changed(slot_index, 0U, before.data());
        }
    }
    return true;
}

void Interpreter::Impl::StaticKernel::settle()
{
    // The nettype nets' updates follow the Active region's ready threads,
    // as the reference's update commit follows its processes (IEEE
    // 1800-2023 4.7, 6.6.7): a procedure that starts at time zero waits on
    // the net before its first resolution (finish_nettype_resolutions).
    settle_members();
    while ((!behavioral_ || ready_threads_.empty())
        && drain_nettype_resolutions()) {
        settle_members();
    }
}

bool Interpreter::Impl::StaticKernel::finish_nettype_resolutions()
{
    // The Active region would end: the resolutions the ready threads left
    // pending run now, and what they wake runs in the region.
    if (!drain_nettype_resolutions()) {
        return false;
    }
    settle_members();
    return true;
}

void Interpreter::Impl::StaticKernel::settle_members()
{
    const MtPhaseTimer timer { mt_stats_, 0U };
    std::size_t evaluations = 0U;
    const auto limit = members_.size() * 64U + 1'000'000U;
    // FSIM_PROFILE_KERNEL_BATCHES: one batch per level snapshot.
    const bool batches = batch_profile_.enabled;
    const auto batch_runs = [&] {
        return profile_runs_[0] + profile_runs_[1] + profile_runs_[2]
            + profile_partition_runs_;
    };
    if (!parallel_planned_) {
        build_parallel_plan();
    }
    if (!domains_.empty() && queued_count_ != 0U && !batches
        && settle_domains(evaluations, limit)) {
        return;
    }
    while (queued_count_ != 0U) {
        while (buckets_[scan_level_].count == 0U) {
            ++scan_level_;
        }
        // A pass runs a snapshot of the level: every unit queued there now,
        // in ascending order (members by index, then partitions). Units
        // queued while it runs, at this level or a lower one, wait for a
        // later pass. This is one canonical order for what IEEE 1800-2023
        // 4.7 leaves unspecified, independent of the order units were woken
        // and of how many threads run the snapshot.
        auto& queue = buckets_[scan_level_];
        batch_.clear();
        auto remaining = queue.count;
        queued_count_ -= remaining;
        queue.count = 0U;
        for (auto word_index = queue.cursor; remaining != 0U; ++word_index) {
            auto word = queue.bits[word_index];
            if (word == 0U) {
                continue;
            }
            queue.bits[word_index] = 0U;
            remaining -= static_cast<std::uint32_t>(std::popcount(word));
            for (; word != 0U; word &= word - 1U) {
                batch_.push_back(queue.entries[word_index * 64U
                    + static_cast<std::uint32_t>(std::countr_zero(word))]);
            }
        }
        queue.cursor = static_cast<std::uint32_t>(queue.bits.size());
        for (const auto entry : batch_) {
            if ((entry & partition_tag) != 0U) {
                partition_queued_[entry & ~partition_tag] = 0U;
            } else {
                member_schedule_[entry].queued = false;
            }
        }
        const auto first_run = batches ? batch_runs() : 0U;
        const auto pass_started = batches ? std::chrono::steady_clock::now()
                                          : std::chrono::steady_clock::time_point { };
        // With domains the snapshot runs serially: a domain's level batches
        // cost more in replay than they save.
        if (pool_ == nullptr || !domains_.empty()
            || !run_parallel_batch(BatchPhase::settle, evaluations, limit)) {
            for (const auto entry : batch_) {
                run_settle_entry(entry, evaluations, limit);
            }
        }
        if (batches) {
            const auto elapsed = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - pass_started).count());
            const auto runs = batch_runs() - first_run;
            if (runs == 1U && batch_.size() == 1U
                && (batch_.front() & partition_tag) == 0U
                && batch_.front() < profile_names_.size()) {
                // FSIM_PROFILE_KERNEL_SINGLES_EXACT keeps the digits.
                static const bool exact
                    = std::getenv("FSIM_PROFILE_KERNEL_SINGLES_EXACT") != nullptr;
                std::string name;
                for (const auto character : profile_names_[batch_.front()]) {
                    if (exact || std::isdigit(static_cast<unsigned char>(character)) == 0) {
                        name += character;
                    } else if (name.empty() || name.back() != 'N') {
                        name += 'N';
                    }
                }
                auto& single = batch_profile_.singles[name];
                ++single.first;
                single.second += elapsed;
            }
            if (runs != 0U) {
                batch_profile_.record(runs, elapsed, true);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::run_settle_entry(const std::uint32_t entry,
    std::size_t& evaluations, const std::size_t limit)
{
    if ((entry & partition_tag) != 0U) {
        const auto partition = entry & ~partition_tag;
        if (++evaluations > limit) {
            const auto member = partitions_[partition].members.front();
            fail_unsettled(member);
        }
        run_partition(partition);
        return;
    }
    if (++evaluations > limit) {
        fail_unsettled(entry);
    }
    // A combinational member does not wake on its own writes.
    scratch().running_member = entry;
    run(entry);
    scratch().running_member = no_slot;
}

void Interpreter::Impl::StaticKernel::check_owned_edges()
{
    for (const auto slot_index : trigger_queue_) {
        auto& slot = slots_[slot_index];
        slot.trigger_pending = false;
        const auto before = slot.edge_seen;
        const auto after = slot_edge_bit(slot_index);
        slot.edge_seen = after;
        for (const auto& reader : slot.edges) {
            if (edge_matches(reader.edge, before, after)) {
                schedule_edge(reader.member);
            }
        }
    }
    trigger_queue_.clear();
}

void Interpreter::Impl::StaticKernel::commit_pending()
{
    // NBA region: apply the queued writes in execution order, each one
    // notifying its readers as it lands.
    materialize_private_writes();
    const auto count = writes_.count;
    writes_.count = 0U;
    host_nba_staged_ = false;
    static_kernel_detail::QueueDrain<NbaEntry> drained_elements(
        nba_, nba_spare_);
    auto& elements = drained_elements.items();
    static_kernel_detail::QueueDrain<Pending> drained_generic(
        pending_generic_, pending_generic_spare_);
    auto& generic = drained_generic.items();
    // Each NBA update is its own update event (IEEE 1800-2023 4.4.2.2): an
    // output that another update of this region already changed hands that
    // value to the host before the next one lands, so its observers see
    // every change.
    // (A wide assignment arrives as word writes; every word after the first is
    // marked write_continues and continues the update of the word before it.
    // Separate nonblocking assignments, even adjacent ones, are update events
    // of their own: IEEE 1800-2023 4.4.2.2, 10.4.2.)
    // Under a debugger plan the earlier updates of every output land before
    // the next update does, in their order (flush_debug_writes). Otherwise
    // the outputs land when the region ends, in the order they first
    // changed, which is their updates' order unless an update changes an
    // output again: then every output changed before it lands first, in
    // that order (IEEE 1800-2023 4.6 b)), so `x <= 1; y <= 2; x <= 6;` is
    // heard as x, y, x. A batch that changes each output once publishes
    // nothing here.
    const auto publish_earlier = [&](const std::uint32_t slot_index) {
        flush_debug_writes();
        if (slot_index != no_slot && slots_[slot_index].output
            && slots_[slot_index].output_pending) {
            publish(true);
        }
    };
    for (std::uint32_t index = 0U; index < count; ++index) {
        const auto item = writes_.data[index];
        switch (item.kind) {
        case 0U:
            if (const auto* const before = index != 0U ? &writes_.data[index - 1U] : nullptr;
                before == nullptr || before->kind != 0U || before->slot != item.slot
                || before->member != item.member
                || (item.instruction & write_continues) == 0U) {
                publish_earlier(item.slot);
            }
            write_slot_word(item.slot, { item.a, item.b }, item.offset,
                item.width, item.member);
            continue;
        case 2U:
            publish_earlier(no_slot);
            write_element_entry(elements[item.member]);
            continue;
        default:
            break;
        }
        auto& entry = generic[item.member];
        if (entry.kind == PendingKind::whole || entry.kind == PendingKind::slice) {
            publish_earlier(entry.target < slot_of_signal_.size()
                    ? slot_of_signal_[entry.target]
                    : no_slot);
        } else if (!host_pending(entry.kind)) {
            publish_earlier(no_slot);
        }
        switch (entry.kind) {
        case PendingKind::whole:
            write_signal_owned(entry.target, std::move(entry.value),
                std::nullopt, entry.member, entry.instruction);
            break;
        case PendingKind::slice:
            write_signal_owned(entry.target, std::move(entry.value),
                entry.offset, entry.member, entry.instruction);
            break;
        case PendingKind::element:
        case PendingKind::element_part:
            write_element(entry);
            break;
        case PendingKind::host:
        case PendingKind::host_slice:
        case PendingKind::host_task:
            // A host signal's update (queue_host_update) or a host event
            // (queue_host_task), in its place.
            commit_host_update(entry);
            break;
        }
    }
    // The region's last update.
    flush_debug_writes();
}

void Interpreter::Impl::StaticKernel::publish_pending_outputs()
{
    if (!output_queue_.empty()) {
        publish(true);
    }
}

void Interpreter::Impl::StaticKernel::note_debug_write(
    const std::uint32_t slot_index)
{
    if (debug_write_pending_.size() < slots_.size()) {
        debug_write_pending_.resize(slots_.size(), 0U);
    }
    if (std::exchange(debug_write_pending_[slot_index], std::uint8_t { 1 })
        == 0U) {
        debug_writes_.push_back(slot_index);
    }
    debug_write_flag_ = 1U;
}

void Interpreter::Impl::StaticKernel::drain_debug_writes()
{
    // An observer the publish runs may make the kernel write again (a
    // foreign put is not noted, but the drain stays re-entrant).
    static_kernel_detail::QueueDrain<std::uint32_t> drained(
        debug_writes_, debug_writes_spare_);
    for (const auto slot_index : drained.items()) {
        debug_write_pending_[slot_index] = 0U;
        publish_slot(slot_index, true, false);
    }
}

void Interpreter::Impl::StaticKernel::publish(
    const bool immediate, const bool ending)
{
    // The activation's last writes under a debugger plan land first, in
    // their order (the outputs below that they changed are then current).
    flush_debug_writes();
    if (ending) {
        for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
            if (slots_[index].output && !slots_[index].output_pending) {
                slots_[index].output_pending = true;
                output_queue_.push_back(index);
            }
        }
    }
    static_kernel_detail::QueueDrain<std::uint32_t> drained(
        output_queue_, output_queue_spare_);
    for (const auto slot_index : drained.items()) {
        slots_[slot_index].output_pending = false;
        publish_slot(slot_index, immediate, ending);
    }
}

void Interpreter::Impl::StaticKernel::publish_slot(
    const std::uint32_t slot_index, const bool immediate, const bool ending)
{
    // The commits below are the kernel's own: the host must not import them
    // back (import_static_kernel_write). Staged updates commit later with the
    // slot's value, which an import finds equal.
    struct PublishingScope {
        bool& flag;
        bool saved;
        explicit PublishingScope(bool& value) noexcept
            : flag(value)
            , saved(value)
        {
            flag = true;
        }
        ~PublishingScope() { flag = saved; }
        PublishingScope(const PublishingScope&) = delete;
        PublishingScope& operator=(const PublishingScope&) = delete;
    } publishing { impl_.static_kernel_publishing };
    auto& slot = slots_[slot_index];
    // A value changed before this activation's NBA commit (a blocking
    // write, such as a clock edge) belongs to the Active region; one
    // changed by or after the commit to the NBA region.
    const auto domain = slot.vhdl_written ? SignalUpdateDomain::generic
        : slot.publish_nba ? SignalUpdateDomain::systemverilog_nba
                           : SignalUpdateDomain::systemverilog_active;
    if (!ending
        && std::equal(arena_.begin() + slot.offset,
            arena_.begin() + slot.offset + slot.planes * slot.words,
            published_.begin() + slot.published)) {
        return;
    }
    if (profile_) {
        profile_publishes_ += 1U;
    }
    const auto value = slot_value(slot_index);
    // A blocking Active-region write of an initializing member commits
    // at once, as the reference process does, so that the host
    // processes that start after it observe the value (IEEE 1800-2023
    // 6.8 and 10.5: declaration initializers take effect before any
    // initial or always procedure starts).
    const bool commit_now = slot.split_mirror
        || (immediate
            && (ending || domain == SignalUpdateDomain::systemverilog_active));
    if (slot.resolved && slot.driving_slot == no_slot) {
        // Each source as its driver: the host resolves the same value, or
        // takes this one for a nettype net (published_nettype_value).
        std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
            published_.begin() + slot.published);
        publish_net_sources(slot_index,
            commit_now ? std::nullopt : std::optional { domain });
    } else if (slot.disjoint_writers && !slot.writers.empty()) {
        for (const auto& writer : slot.writers) {
            if (writer.offset == 0U && writer.width == slot.width) {
                if (commit_now) {
                    impl_.commit_driver(writer.process, slot.signal, value);
                } else {
                    impl_.stage_update(writer.process, slot.signal, value,
                        domain);
                }
            } else if (commit_now) {
                impl_.commit_driver_slice(writer.process, slot.signal,
                    extract_value(value, writer.offset, writer.width),
                    writer.offset);
            } else {
                impl_.stage_update_slice(writer.process, slot.signal,
                    extract_value(value, writer.offset, writer.width),
                    writer.offset, domain);
            }
        }
    } else if (commit_now) {
        impl_.commit_driver(last_writer_[slot_index], slot.signal, value);
    } else {
        impl_.stage_update(last_writer_[slot_index], slot.signal, value, domain);
    }
    std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
        published_.begin() + slot.published);
}

void Interpreter::Impl::StaticKernel::initialize()
{
    initialized_ = true;
    // The guaranteed time-zero call of each nettype's resolution function
    // (IEEE 1800-2023 6.7.3) runs with the first round's resolutions.
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        if (slots_[index].user && nettype_slot(index)) {
            queue_nettype_resolution(index);
        }
    }
    // From now on the host lists the inputs whose revision changes.
    impl_.static_kernel_input_marks.assign(
        impl_.signal_value_revisions.size(), 0U);
    impl_.static_kernel_dirty_inputs.clear();
    for (auto& input : inputs_) {
        impl_.static_kernel_input_marks[input.signal] = 1U;
        input.revision = impl_.signal_value_revisions[input.signal];
        input.event_seen = impl_.signal_events[input.signal];
        input.transaction_seen = impl_.signal_transactions[input.signal];
        // The mirror starts at the host's value.
        const auto take = [&](PackedLogic4 value) {
            input.cached = vhdl_ ? std::move(value)
                                 : Impl::coerce_value_kind(value, ValueKind::logic4);
            write_mirror(input);
        };
        const bool history = input.mirror != no_slot && input.mirror < slot_history_.size()
            && slot_history_[input.mirror] != no_slot;
        // Until its first event a signal's last value is its current one,
        // that of its drivers' initial values (IEEE 1076-2019 14.7.3.4,
        // 16.2.4); an event before this activation left its own.
        if (history && input.event_seen) {
            take(impl_.logical_signal_last_value(input.signal));
            history_sync(input.mirror);
        }
        take(impl_.logical_signal_value(input.signal));
        if (history) {
            if (input.event_seen) {
                history_event(input.mirror, nullptr);
            } else {
                history_sync(input.mirror);
            }
        }
    }
    // The mirrors of split formals follow the other outputs, the innermost
    // formal's first (the order the update commit computes them in).
    std::vector<std::uint32_t> initial_order;
    initial_order.reserve(slots_.size());
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        if (!slots_[index].split_mirror) {
            initial_order.push_back(index);
        }
    }
    const auto plain = initial_order.size();
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        if (slots_[index].split_mirror) {
            initial_order.push_back(index);
        }
    }
    std::stable_sort(initial_order.begin() + static_cast<std::ptrdiff_t>(plain),
        initial_order.end(), [&](const std::uint32_t left, const std::uint32_t right) {
            return slots_[left].level > slots_[right].level;
        });
    for (const auto index : initial_order) {
        auto& slot = slots_[index];
        if (!slot.output) {
            continue;
        }
        if (slot.split_mirror) {
            // The host's copy of a mirror keeps its default until the
            // mirror first changes (the host's own initial publication of
            // the formal's driving value is no event): what the kernel
            // settled is the published value.
            std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
                published_.begin() + slot.published);
            continue;
        }
        // Publish whatever differs from the scheduler's initial value.
        const auto host = Impl::coerce_value_kind(
            impl_.logical_signal_value(slot.signal),
            slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
        for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
            const auto words = value_plane(host, plane);
            for (std::uint32_t word = 0U; word < slot.words; ++word) {
                published_[slot.published + plane * slot.words + word]
                    = word < words.size() ? words[word] : 0U;
            }
        }
        if (!slot.output_pending) {
            slot.output_pending = true;
            output_queue_.push_back(index);
        }
    }
    // An always_comb or always_latch starts after every initial and always
    // procedure has started (IEEE 1800-2023 9.2.2.2.2); such members run
    // once the threads and hosted procedures have (start_after_procedures).
    const auto after_procedures = [&](const Member& member) {
        return member.after_procedures && !member.vhdl
            && (behavioral_ || (has_hosted_ && !mixed_))
            && ((member.kind == StaticKernelMemberKind::combinational
                    && member.run_at_start)
                || member.kind == StaticKernelMemberKind::once);
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        if (after_procedures(member)) {
            after_procedure_members_.push_back(index);
            continue;
        }
        if (member.run_at_start
            && (member.kind == StaticKernelMemberKind::combinational
                || (member.vhdl && member.kind == StaticKernelMemberKind::sequential))) {
            schedule(index);
        }
    }
    if (behavioral_) {
        prepare_behavioral();
    }
    // A static variable's declaration initializer runs before every
    // procedure starts or is armed (IEEE 1800-2023 6.8, 6.21, 10.5): the
    // thread members among them, then the once members, in process order.
    // Their writes are initialization, no transaction and no event
    // (settle_declaration_initializer_write); a process armed at its wait
    // afterwards takes their values as its baseline.
    std::vector<bool> initializer_ran;
    {
        const InitializationWriteScope initialization { impl_ };
        if (behavioral_) {
            run_behavioral_initializers();
        }
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            if (members_[index].kind == StaticKernelMemberKind::once
                && !members_[index].vhdl
                && member_program(index).startup_phase()
                    == ProcessStartupPhase::declaration_initializer) {
                initializer_ran.resize(members_.size(), false);
                initializer_ran[index] = true;
                run(index);
            }
        }
    }
    if (behavioral_) {
        arm_behavioral();
    }
    // The reference queues time zero's ordinary processes in stable order
    // (Interpreter::start; IEEE 1800-2023 4.7). A once member (an initial
    // procedure that never waits) that triggers a named event runs at its
    // place among the threads and hosted procedures (run_merged_active): a
    // trigger is no lasting value, so it wakes exactly the procedures before
    // it that wait (15.5.1). The others run here, ahead of them; what they
    // write persists for the procedures that read it.
    const bool ordered_once = (behavioral_ || has_hosted_) && !vhdl_ && !mixed_;
    const auto triggers_event = [&](const Member& member) {
        return member.any_operation<WriteBlocking>([&](const WriteBlocking& write) {
            return impl_.get_signal(write.signal.id()).event_variable;
        });
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (members_[index].kind == StaticKernelMemberKind::once) {
            if (index < initializer_ran.size() && initializer_ran[index]) {
                continue;
            }
            if (after_procedures(members_[index])) {
                continue;
            }
            if (ordered_once && triggers_event(members_[index])) {
                start_once_.push_back(index);
                continue;
            }
            if (mixed_ && members_[index].vhdl) {
                // Its assignments belong to the first VHDL round.
                auto& state = member_schedule_[index];
                if (!state.round) {
                    state.round = true;
                    next_round_.push_back(index);
                }
                continue;
            }
            run(index);
        }
    }
    std::ranges::stable_sort(start_once_, std::less { },
        [&](const std::uint32_t member) { return members_[member].process; });
    // Initializing members have run to completion; later host processes
    // read what they wrote.
    publish(true);
    if (behavioral_) {
        start_behavioral();
    }
}

void Interpreter::Impl::StaticKernel::write_mirror(const Input& input)
{
    write_mirror(input, input.cached);
}

void Interpreter::Impl::StaticKernel::write_mirror(const Input& input,
    const PackedLogic4& source)
{
    if (input.mirror == no_slot) {
        return;
    }
    const auto& slot = slots_[input.mirror];
    const auto value = Impl::coerce_value_kind(source,
        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
        const auto words = value_plane(value, plane);
        for (std::uint32_t word = 0U; word < slot.words; ++word) {
            arena_[slot.offset + plane * slot.words + word]
                = word < words.size() ? words[word] : 0U;
        }
    }
}

bool Interpreter::Impl::StaticKernel::scan_inputs(const bool all)
{
    if (initialized_ && !switch_wakes_.empty()) {
        resume_switch_readers();
    }
    if (initialized_ && !yield_wakes_.empty()) {
        resume_yielded();
    }
    if (initialized_ && !transaction_inputs_.empty()) {
        wake_transaction_waiters();
    }
    bool changed = false;
    // Inputs no process writes change only between activations; within one
    // only the others are scanned.
    if (check_inputs_ || !initialized_) {
        const auto count = all ? inputs_.size() : written_inputs_.size();
        for (std::size_t position = 0U; position < count; ++position) {
            changed = refresh_input(
                          inputs_[all ? position : written_inputs_[position]])
                || changed;
        }
        return changed;
    }
    // Only the inputs whose revision changed (Impl::note_signal_revision),
    // in input order as a full scan visits them.
    auto& dirty = impl_.static_kernel_dirty_inputs;
    if (dirty.empty()) {
        return false;
    }
    std::vector<std::uint32_t> order;
    order.swap(scan_order_);
    order.clear();
    std::size_t kept = 0U;
    for (const auto signal : dirty) {
        const auto input = input_of_signal_[signal];
        if (deposited_now(inputs_[input])) {
            // Still this delta's deposit: the next delta's scan reads it.
            // The host process may be queued for a same-delta activation,
            // which drops host_deposit's request; each scan that keeps it
            // asks again.
            impl_.queue_next_delta(host_process_);
            dirty[kept++] = signal;
            continue;
        }
        if (!all && inputs_[input].unwritten) {
            dirty[kept++] = signal;
            continue;
        }
        impl_.static_kernel_input_marks[signal] = 1U;
        order.push_back(input);
    }
    dirty.resize(kept);
    std::ranges::sort(order);
    for (const auto input : order) {
        changed = refresh_input(inputs_[input]) || changed;
    }
    order.swap(scan_order_);
    return changed;
}

Interpreter::Impl::StaticKernel::InitializationWriteScope::
    InitializationWriteScope(Interpreter::Impl& impl) noexcept
    : impl_ { impl }
    , previous_ { std::exchange(impl.declaration_initialization_active, true) }
{
}

Interpreter::Impl::StaticKernel::InitializationWriteScope::
    ~InitializationWriteScope()
{
    impl_.declaration_initialization_active = previous_;
}

Interpreter::Impl::StaticKernel::HostWakeScope::HostWakeScope(
    StaticKernel& kernel, const SignalId signal)
    : kernel_ { kernel }
{
    // An event the previous delta's update phase made, or SystemVerilog work
    // of this delta (stamped for this one), wakes VHDL work in this delta.
    // An event of the next delta waits for it, unless the update phase that
    // precedes that delta made it (a host write the scheduler applies there,
    // such as a VHPI propagating deposit): its readers resume in the cycle
    // of the update (IEEE 1076-2019 14.7.5.3 c), d)), the next activation.
    const auto& impl = kernel.impl_;
    const auto event = signal < impl.signal_events.size()
        ? impl.signal_events[signal]
        : std::nullopt;
    const auto now = impl.scheduler.now();
    const auto delta = impl.scheduler.delta();
    hold_ = kernel.mixed_ && kernel.host_boundary_ && event
        && *event == std::pair { now, delta + 1U }
        && impl.scheduler.current_phase() != SchedulerPhase::update;
    members_ = kernel.next_round_.size();
    threads_ = kernel.vhdl_ready_threads_.size();
    const bool systemverilog = kernel.mixed_ && event
        && *event == std::pair { now, delta }
        && impl.signal_event_scheduling_stamps[signal].origin.process_domain
            == ProcessSchedulingDomain::systemverilog;
    draining_ = std::exchange(kernel.sv_draining_,
        kernel.sv_draining_ || systemverilog);
}

Interpreter::Impl::StaticKernel::HostWakeScope::~HostWakeScope()
{
    kernel_.sv_draining_ = draining_;
    if (hold_) {
        kernel_.hold_woken(members_, threads_);
    }
}

bool Interpreter::Impl::StaticKernel::deposited_now(const Input& input) const
{
    return input.deposited
        && *input.deposited
        == std::pair { impl_.scheduler.now(), impl_.scheduler.delta() };
}

void Interpreter::Impl::StaticKernel::host_deposit(const SignalId signal)
{
    if (signal < input_of_signal_.size()) {
        if (const auto input = input_of_signal_[signal]; input != no_slot) {
            inputs_[input].deposited
                = std::pair { impl_.scheduler.now(), impl_.scheduler.delta() };
            // The scan of the next delta reads it.
            impl_.queue_next_delta(host_process_);
            if (trace_) {
                std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+"
                          << impl_.scheduler.delta() << " input "
                          << impl_.get_signal_cold(signal).name
                          << " deposited\n";
            }
        }
    }
}

bool Interpreter::Impl::StaticKernel::refresh_input(Input& input)
{
    if (!verify_ || input.mirror == no_slot) {
        return refresh_input_from_host(input);
    }
    // FSIM_KERNEL_VERIFY: a refresh that reads a commit of the host (a new
    // revision) leaves the mirror holding the host's value. A mirror ahead
    // by a sole writer's update (verify_mirror_ahead_) held, before this
    // refresh, the value the host has now committed, once the host holds
    // no further update of the signal.
    const auto index = static_cast<std::uint32_t>(&input - inputs_.data());
    const auto revision = input.revision;
    const auto ahead = verify_mirror_ahead_.find(index);
    if (ahead != verify_mirror_ahead_.end() && ahead->second && input.sole_writer
        && !deposited_now(input)
        && impl_.signal_value_revisions[input.signal] != revision
        && !host_update_pending(input.signal)) {
        verify_mirror(input, impl_.logical_signal_value(input.signal),
            "when the host commits the update it mirrored at once");
    }
    const bool changed = refresh_input_from_host(input);
    if (input.revision != revision) {
        verify_mirror_ahead_.erase(index);
        verify_mirror(input, impl_.logical_signal_value(input.signal),
            "after the host's commit");
    }
    return changed;
}

bool Interpreter::Impl::StaticKernel::refresh_input_from_host(Input& input)
{
    if (deposited_now(input)) {
        // The next delta's scan reads it (see scan_inputs).
        impl_.queue_next_delta(host_process_);
        return false;
    }
    input.deposited.reset();
    // Every committed host value change bumps the signal's revision.
    const auto revision = impl_.signal_value_revisions[input.signal];
    if (revision == input.revision && !check_inputs_) {
        return false;
    }
    const auto& current = impl_.logical_signal_value(input.signal);
    if (check_inputs_ && revision == input.revision
        && !(current == input.cached)
        && !(Impl::coerce_value_kind(current, ValueKind::logic4)
            == input.cached)) {
        std::cerr << "fsim-kernel-check: input "
                  << impl_.get_signal_cold(input.signal).name
                  << " changed without a revision bump\n";
    }
    const bool bumped = revision != input.revision;
    input.revision = revision;
    // The host committed the sole writer's updates the kernel mirrored at
    // once (deliver_host_write).
    const bool mirrored_ahead = std::exchange(input.mirrored_ahead, false);
    const auto seen = std::exchange(
        input.event_seen, impl_.signal_events[input.signal]);
    const HostWakeScope wakes { *this, input.signal };
    if (bumped && current == input.cached && !vhdl_
        && impl_.get_signal(input.signal).event_variable) {
        // A trigger of a named event the kernel waits on (its value stays
        // 1): every trigger is an event (IEEE 1800-2023 15.5.1), including
        // a member's own, which the host committed before this refresh.
        if (trace_) {
            std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                      << " input " << impl_.get_signal_cold(input.signal).name
                      << " triggered\n";
        }
        auto same = current;
        apply_input(input, std::move(same), true);
        return true;
    }
    if (current == input.cached) {
        // A VHDL signal can change and return to the scanned value inside one
        // update phase (two force assignments of one cycle apply one after
        // the other). Each applied change is an event (IEEE 1076-2019
        // 14.7.3.1, 14.7.5.3: processes sensitive to the signal resume), so
        // the readers wake although the net change is empty.
        // A SystemVerilog signal the host commits at once more than once
        // between scans (deposits, as the class services toggle
        // $sv_class_heap_change; blocking writes of hosted processes) moves
        // its revision with every change: each one is an event (IEEE
        // 1800-2023 4.3, 9.4.2).
        // Only a signal no member writes: the host's publication of a
        // member's own write is already in the cached value and is no new
        // event for the members.
        const bool events = vhdl_
            ? input.event_seen && input.event_seen != seen
            : bumped && !mirrored_ahead;
        if (!events
            || (input.signal < slot_of_signal_.size()
                && slot_of_signal_[input.signal] != no_slot)) {
            return false;
        }
        if (trace_) {
            std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                      << " input " << impl_.get_signal_cold(input.signal).name
                      << " event without net change\n";
        }
        auto same = current;
        apply_input(input, std::move(same), true);
        return true;
    }
    auto value = vhdl_ ? current
                       : Impl::coerce_value_kind(current, ValueKind::logic4);
    if (profile_) {
        profile_input_changes_ += 1U;
    }
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                  << " input " << impl_.get_signal_cold(input.signal).name
                  << " " << input.cached.to_msb_string() << " -> "
                  << value.to_msb_string() << '\n';
    }
    apply_input(input, std::move(value));
    return true;
}

void Interpreter::Impl::StaticKernel::apply_input(
    Input& input, PackedLogic4 value, const bool event)
{
    const auto before = std::exchange(input.cached, std::move(value));
    write_mirror(input);
    if (behavioral_) {
        const auto input_index = static_cast<std::size_t>(&input - inputs_.data());
        if (input_index < input_waiters_.size()
            && !input_waiters_[input_index].empty()) {
            WaitChange change;
            change.before = edge_bit(before);
            change.after = edge_bit(input.cached);
            change.input_before = &before;
            change.input_after = &input.cached;
            change.event = event;
            wake_waiters(input_waiters_[input_index], change);
        }
    }
    for (const auto& reader : input.readers) {
        bool differs = event || reader.width == 0U
            || before.width() != input.cached.width()
            || reader.offset + reader.width > input.cached.width();
        if (!differs) {
            differs = packed_range_differs(before, input.cached, reader.offset,
                reader.width, vhdl_);
        }
        if (differs) {
            schedule(reader.member);
        }
    }
    if (!input.edges.empty()) {
        const auto old_bit = edge_bit(before);
        const auto new_bit = edge_bit(input.cached);
        for (const auto& reader : input.edges) {
            if (edge_matches(reader.edge, old_bit, new_bit)) {
                schedule_edge(reader.member);
            }
        }
    }
}

bool Interpreter::Impl::StaticKernel::start_after_procedures()
{
    if (after_procedure_members_.empty()) {
        return false;
    }
    auto members = std::move(after_procedure_members_);
    after_procedure_members_.clear();
    for (const auto index : members) {
        if (members_[index].kind == StaticKernelMemberKind::once) {
            run(index);
        } else {
            schedule(index);
        }
    }
    return true;
}

bool Interpreter::Impl::StaticKernel::activate()
{
    host_active_staged_ = false;
    const auto activation_started = profile_ ? std::chrono::steady_clock::now()
                                  : std::chrono::steady_clock::time_point { };
    struct ActivationTimer {
        StaticKernel& kernel;
        std::chrono::steady_clock::time_point started;
        ~ActivationTimer()
        {
            if (kernel.profile_) {
                kernel.profile_activation_ns_ += static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - started)
                        .count());
            }
        }
    } timer { *this, activation_started };
    warp_time_.reset();
    warp_stopped_ = false;
    nonblocking_committed_ = false;
    yield_requested_ = false;
    if (profile_) {
        profile_activations_ += 1U;
    }
    if (unknown_census_.stride != 0U) {
        sample_unknown_census();
    }
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+"
                  << impl_.scheduler.delta() << " activate phase="
                  << (impl_.scheduler.current_phase()
                             ? static_cast<int>(*impl_.scheduler.current_phase()) : -1)
                  << '\n';
    }
    // Watches asked for inside the last activation (a foreign callback that a
    // member's host operation ran) take effect before anything runs.
    apply_watches();
    pin_members();
    // Hosted wakes during this activation wait for its drain loop instead of
    // waking the host process again.
    struct HostedActivation {
        StaticKernel& kernel;
        explicit HostedActivation(StaticKernel& owner) : kernel(owner)
        {
            kernel.in_activation_ = kernel.has_hosted_;
            kernel.activating_ = true;
        }
        ~HostedActivation()
        {
            kernel.activating_ = false;
            kernel.in_activation_ = false;
            kernel.hosted_inactive_task_ = false;
            kernel.hosted_inactive_region_ = false;
        }
    } hosted_activation { *this };
    if (std::exchange(debug_stopped_, false)) {
        // The run continues after a debugger stop.
        stopped_ = false;
    }
    if (paused_thread_ != no_slot) {
        // The run continues after a $stop: the pausing thread resumes first.
        stopped_ = false;
        const auto paused = std::exchange(paused_thread_, no_slot);
        if (threads_[paused].alive) {
            ready_thread(paused);
            // It resumes ahead of the threads the stop left ready.
            auto& queue = members_[threads_[paused].member].vhdl
                ? vhdl_ready_threads_ : ready_threads_;
            if (queue.size() > 1U && queue.back() == paused) {
                std::rotate(queue.begin(), queue.end() - 1, queue.end());
            }
        }
    }
    const bool first_activation = !initialized_;
    if (first_activation) {
        initialization_round_ = vhdl_;
        if (vhdl_) {
            // An assignment of a value a signal holds is a transaction of the
            // first simulation cycle too (IEEE 1076-2019 14.7.3.1, 14.7.5.2):
            // a library registers for it before that cycle's update phase,
            // after this round has run, so the round queues every write.
            for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
                mark_write(slot);
            }
        }
        if (has_hosted_) {
            run_hosted_initializers();
        }
        initialize();
        // Two-state members whose registers hold known values once the
        // kernel is initialized may run their two-state code from their
        // first run or call (a program call from generated code reads the
        // flag: StaticKernelProgramSite::registers_known); every later
        // write of an X or 'U' value clears it.
        for (auto& member : members_) {
            if (member.compiled && member.native.two_state && !member.registers_known
                && !member.two_state_off) {
                member.registers_known = registers_known(*member.compiled);
            }
        }
    } else {
        (void)scan_inputs();
    }
    if (in_host_nonblocking_region_ && std::exchange(nonblocking_after_host_, false)) {
        // The host has applied this time's NBA-region updates, the members'
        // included (scan_inputs woke their readers): the kernel's own land
        // with them, before anything that either wakes runs.
        host_nba_staged_ = false;
        if (nba_pending()) {
            nonblocking_region_ = false;
            nonblocking_committed_ = true;
            commit_pending();
        }
    }
    if (late_start_armed_
        && (late_start_due_
            || (!first_activation && !initial_update_running_
                && (mixed_ || vhdl_)))) {
        // The delta after time zero: continuous assignments and event
        // controls of time zero have settled (see start_behavioral).
        start_late_members();
    }
    activate_step();
    // An initialization that assigned nothing has no update to wait for.
    initialization_round_ = false;
    if (vhdl_ && !mixed_) {
        activate_vhdl_warp();
    }
    // A closed kernel (no host process, output or host-written input) whose
    // next event is its own timer, with nothing else pending on the host up
    // to that time, runs its next time steps itself instead of handing each
    // one to the host scheduler. Nothing outside the kernel can observe the
    // steps in between; time and $finish are kept at their exact values.
    // Writes staged to host signals (a real variable's update, say) belong
    // to this time step's regions, which only the host scheduler runs. An
    // execution-point hook (a library client's) sees every statement and may
    // stop the run at it, where the scheduler's time must be the statement's.
    const bool observed = static_cast<bool>(impl_.signal_change_hook)
        || static_cast<bool>(impl_.stored_signal_change_hook)
        || static_cast<bool>(impl_.scalar_signal_change_hook)
        || static_cast<bool>(impl_.driver_change_hook)
        || static_cast<bool>(impl_.container_object_change_hook)
        || static_cast<bool>(impl_.container_element_change_hook)
        || static_cast<bool>(impl_.execution_point_hook);
    for (std::size_t step = 0U; time_warp_ && closed_ && !has_hosted_
         && !observed && behavioral_
         && !vhdl_threads_ && !stopped_ && !nonblocking_deferred_
         && !yield_requested_ && !late_start_armed_
         && !initial_update_pending_ && !initial_update_running_
         && !host_active_staged_
         && !(host_nba_staged_ && host_nba_time_ == impl_.scheduler.now())
         && impl_.vcd_begins_pending == 0U
         && step < max_warp_steps; ++step) {
        const auto next = next_timer();
        if (!next) {
            break;
        }
        // Host events still pending in this time step (a foreign library's
        // zero-delay write in the update region, say) run before any later
        // time step.
        const auto host_next = impl_.scheduler.next_pending_time();
        if ((host_next && *host_next <= *next)
            || impl_.scheduler.has_pending_activity_now()) {
            break;
        }
        warp_time_ = *next;
        warp_delta_ = 0U;
        impl_.scheduler.note_warped_cycles(1U);
        nonblocking_committed_ = false;
        if (profile_) {
            profile_warps_ += 1U;
        }
        if (unknown_census_.stride != 0U) {
            sample_unknown_census();
        }
        // The warped time slot's Preponed values (IEEE 1800-2023 4.4.2.1).
        sampled_slot_start();
        activate_step();
    }
    if (behavioral_) {
        arm_timer();
        if (vhdl_threads_) {
            arm_vhdl_timer();
        }
    }
    if ((!behavioral_ || !vhdl_threads_) && !projected_sites_.empty()) {
        // A member's projected transactions (IEEE 1076-2019 10.5.2.2) mature
        // through the same doorbell as a thread's wait.
        arm_vhdl_timer();
    }
    if (!behavioral_ && warp_time_ && !next_vhdl_timer()) {
        // (A behavioral kernel's arm_timer does this.)
        arm_warp_end();
    }
    // The initializing activation runs the time-zero Active work of the
    // processes it replaces (declaration initializers, continuous
    // assignments), whose blocking writes host processes that start after
    // it see (IEEE 1800-2023 6.8, 10.3, 4.7): commit them at once.
    // In the host's NBA region (the deferred commit) the kernel's updates
    // belong to that region and apply with the host's own (IEEE 1800-2023
    // 4.5), before the processes they wake run.
    // The first cycle's update phase (schedule_initial_update) commits the
    // initialization's updates there, at once.
    publish((first_activation && !warp_time_) || initial_update_running_
        || in_host_nonblocking_region_);
    if (has_hosted_) {
        // After the publication: its commits may wake hosted processes.
        finish_hosted();
    }
    if (const auto order = std::exchange(host_batch_resume_, std::nullopt)) {
        // The round resumes in the running batch, after the host's tasks
        // ahead of its next process.
        host_active_yield_ = false;
        queue_batch_resume(*order);
    } else if (std::exchange(host_active_yield_, false)) {
        requeue_host_active();
    }
    return yield_requested_;
}

bool Interpreter::Impl::StaticKernel::vhdl_warp_allowed() const noexcept
{
    // As the time warp (activate): a closed VHDL kernel (no host process,
    // output or host-written input) that nothing observes between steps,
    // outside initialization and its first cycle; the host's pending work
    // Scheduler::warp_delta and activate_vhdl_warp check.
    return time_warp_ && closed_ && vhdl_ && !mixed_ && !has_hosted_
        && !host_boundary_ && !stopped_ && !late_start_armed_
        && !initial_update_pending_ && !initial_update_running_
        && !initialization_round_ && !initial_commit_due_ && !host_active_staged_
        && !nonblocking_deferred_ && impl_.vcd_begins_pending == 0U
        && !impl_.signal_change_hook && !impl_.stored_signal_change_hook
        && !impl_.scalar_signal_change_hook && !impl_.driver_change_hook
        && !impl_.container_object_change_hook
        && !impl_.container_element_change_hook && !impl_.execution_point_hook;
}

void Interpreter::Impl::StaticKernel::activate_vhdl_warp()
{
    // A closed VHDL kernel whose activation ended quiescent and whose next
    // event is its own VHDL timer, with nothing else on the host at or
    // before that time and nothing left in this time slot (its postponed
    // region and end-of-slot work included: they belong to this time
    // step), runs that time step itself: the update phase that matures the
    // projected transactions due then and expires the waits (vhdl_timer_due,
    // delta 0) and its delta cycles from delta 1 (IEEE 1076-2019 14.7.5.3).
    // Time, deltas and cycles are the kernel's (kernel_now, kernel_delta,
    // Scheduler::note_warped_cycles); the host sees the steps' effects only
    // through the kernel's next armed event or arm_warp_end.
    if (region_members_ || !timers_.empty()) {
        return;
    }
    for (std::size_t step = 0U; step < max_warp_steps && vhdl_warp_allowed()
         && !yield_requested_ && hosted_active_.empty()
         && !(host_nba_staged_ && host_nba_time_ == impl_.scheduler.now());
         ++step) {
        const auto next = next_vhdl_timer();
        if (!next) {
            break;
        }
        const auto host_next = impl_.scheduler.next_pending_time();
        if ((host_next && *host_next <= *next)
            || impl_.scheduler.has_pending_slot_work()) {
            break;
        }
        warp_time_ = *next;
        warp_delta_ = 0U;
        impl_.scheduler.note_warped_cycles(1U);
        if (profile_) {
            profile_warps_ += 1U;
        }
        if (unknown_census_.stride != 0U) {
            sample_unknown_census();
        }
        vhdl_timers_released_ = true;
        begin_update_cycle();
        mature_projected_due();
        // The processes the update phase resumes run in the next delta.
        warp_delta_ = 1U;
        impl_.scheduler.note_warped_cycles(1U);
        activate_step();
    }
}

void Interpreter::Impl::StaticKernel::activate_step()
{
    const MtPhaseTimer timer { mt_stats_, 2U };
    if (behavioral_) {
        collect_timers();
    }
    if (has_hosted_) {
        collect_hosted();
    }
    if (mixed_) {
        activate_mixed();
        return;
    }
    // VHDL deltas this activation ran itself (delta_warp_allowed).
    std::size_t warped_deltas = 0U;
    for (std::size_t iteration = 0U;; ++iteration) {
        if (iteration - warped_deltas > edge_iteration_limit) {
            fail(0U, 0U, "static kernel edge iteration limit exceeded");
        }
        settle();
        check_owned_edges();
        if (vhdl_ && std::exchange(initial_commit_due_, false)) {
            // The first simulation cycle's update phase: the
            // initialization's assignments update their signals before any
            // process of the cycle resumes (IEEE 1076-2019 14.7.5.2,
            // 14.7.5.3); the processes run in the next activation.
            commit_round();
            if (yield_requested_ || queued_count_ != 0U || !triggered_.empty()
                || !trigger_queue_.empty() || !vhdl_ready_threads_.empty()
                || !hosted_active_.empty()) {
                yield_requested_ = true;
                break;
            }
            continue;
        }
        if (vhdl_) {
            if (!triggered_.empty() || writes_.count != 0U
                || !vhdl_ready_threads_.empty() || !hosted_active_.empty()) {
                run_triggered();
                // Behavioral processes resumed for this delta run with the
                // members (1076-2019 14.7.5.3); their assignments commit
                // with the round.
                (void)run_vhdl_threads();
                if (has_hosted_) {
                    // Hosted VHDL processes resumed for this delta run with
                    // the members; their assignments are the host's staged
                    // updates, applied in this delta's update phase (S25a).
                    (void)run_hosted_active();
                    if (impl_.scheduler.stop_requested()) {
                        break;
                    }
                }
                if (stopped_) {
                    break;
                }
                if (std::exchange(initialization_round_, false)) {
                    // The initialization phase ends here; the first
                    // simulation cycle's update phase commits the round.
                    schedule_initial_update();
                    break;
                }
                commit_round();
                // A round whose members staged updates of host signals the
                // kernel reads (write_host) also ends here: those updates
                // apply in the host's update phase before the next delta's
                // round.
                if (yield_requested_ || queued_count_ != 0U || !triggered_.empty()
                    || !trigger_queue_.empty()
                    || !vhdl_ready_threads_.empty()
                    || !hosted_active_.empty()) {
                    // One round is one VHDL delta. A closed kernel with
                    // nothing else pending in this time slot begins the next
                    // delta itself (its update cycle keys and signal history
                    // read the scheduler's delta, which advances); otherwise
                    // it resumes in the host's next delta so host processes
                    // see and drive each delta at its reference position.
                    // A time step the kernel warped to is past the
                    // scheduler's: all its deltas run here (activate_vhdl_warp
                    // checked the conditions before it began the step).
                    if (warp_time_) {
                        if (yield_requested_ || !hosted_active_.empty()) {
                            // Host work inside a step the host has not
                            // reached: activate_vhdl_warp's conditions rule
                            // it out.
                            fail(0U, 0U, "static kernel: a warped VHDL time "
                                "step yields to the host");
                        }
                        if (warp_delta_ + 1U >= impl_.scheduler.max_delta_cycles()) {
                            impl_.scheduler.throw_delta_limit(*warp_time_,
                                { StableOrder { host_process_ } });
                        }
                        ++warp_delta_;
                        impl_.scheduler.note_warped_cycles(1U);
                        ++warped_deltas;
                        if (profile_) {
                            ++profile_delta_warps_;
                        }
                        continue;
                    }
                    if (!yield_requested_ && hosted_active_.empty()
                        && warped_deltas < max_warp_steps && vhdl_warp_allowed()
                        && impl_.scheduler.warp_delta()) {
                        ++warped_deltas;
                        if (profile_) {
                            ++profile_delta_warps_;
                        }
                        continue;
                    }
                    yield_requested_ = true;
                    break;
                }
                continue;
            }
        } else {
            bool active = false;
            bool ran_hosted = false;
            if (!triggered_.empty()) {
                run_triggered();
                active = true;
            }
            // A host task of the running Active batch ahead of a ready
            // thread (a delayed gate or continuous update maturing in this
            // time step) runs before it (IEEE 1800-2023 4.7): the threads
            // then run in order with the host's tasks.
            const auto threads_behind_host = [&] {
                if (!behavioral_ || ready_threads_.empty()) {
                    return false;
                }
                auto last = threads_[ready_threads_.front()].order;
                for (const auto thread : ready_threads_) {
                    last = std::max(last, threads_[thread].order);
                }
                return host_batch_ahead(StableOrder { last });
            };
            // A member's delayed write matures as a host task at the
            // writer's stable order, among the kernel's threads of its time
            // step (IEEE 1800-2023 4.7, 10.3.3): their round runs in order
            // with the host's batch, as with hosted processes.
            if ((has_hosted_ || host_delayed_writes_ || start_once_pending())
                && !in_host_nonblocking_region_
                && !hosted_inactive_task_
                && (!batch_hosted_.empty() || !batch_threads_.empty()
                    || start_once_pending()
                    || (behavioral_ && !ready_threads_.empty()
                        && !hosted_active_.empty())
                    || threads_behind_host())) {
                // Hosted and native processes ready in the same round run
                // in process order (IEEE 1800-2023 6.8: declaration
                // initializers before any procedure).
                run_merged_active();
                if (impl_.scheduler.stop_requested() || stopped_
                    || host_batch_resume_) {
                    break;
                }
                (void)start_after_procedures();
                if (yield_to_host_active()) {
                    break;
                }
                continue;
            }
            if (has_hosted_) {
                // Hosted processes run in the Active region with the members
                // and threads; what they wake runs in the next iteration.
                // They read the host's copy of the kernel's outputs, so the
                // blocking and continuous updates the members made before
                // them commit first (IEEE 1800-2023 4.7, 6.8: declaration
                // initializers before any procedure); NBA-region values
                // stay staged.
                if (!hosted_active_.empty() && !output_queue_.empty()) {
                    publish(true);
                }
                if (run_hosted_active()) {
                    active = true;
                    ran_hosted = true;
                    // Their blocking writes are events now: the threads and
                    // members that run next, or wait next, see the new
                    // values (IEEE 1800-2023 4.7, 9.4.2), not a later edge.
                    (void)scan_inputs(false);
                }
                if (impl_.scheduler.stop_requested() || host_batch_resume_) {
                    break;
                }
            }
            if (behavioral_) {
                active = run_ready_threads() || active;
                if (stopped_) {
                    break;
                }
            }
            active = start_after_procedures() || active;
            // What the round's hosted processes queued, and the zero-delay
            // updates its members' delayed writes mature (10.3.3, 28.16),
            // run before the processes the round woke (4.5, 4.7).
            if ((ran_hosted || (host_delayed_writes_ && active))
                && yield_to_host_active()) {
                break;
            }
            // The Active region drains (combinational settling included)
            // before #0 resumptions (Inactive) and before the NBA region.
            if (active || finish_nettype_resolutions()) {
                continue;
            }
            if (!inactive_threads_.empty() || !hosted_inactive_.empty()) {
                // The Inactive region follows every Active event, including
                // the host's, and precedes the NBA region (IEEE 1800-2023
                // 4.4, 4.5). While the host still has Active events (staged
                // updates, the processes changed outputs wake, queued
                // processes) a host task of the Inactive region activates
                // the kernel again to resume the #0 threads and hosted
                // processes; otherwise the Inactive region starts now.
                if (!hosted_inactive_region_) {
                    if (scan_inputs(false)) {
                        continue;
                    }
                    if (has_hosted_ || host_active_staged_
                        || !output_queue_.empty()
                        || impl_.scheduler.systemverilog_active_work_pending()) {
                        defer_hosted_inactive();
                        break;
                    }
                }
                hosted_inactive_region_ = false;
                for (const auto thread : inactive_threads_) {
                    ready_thread(thread);
                }
                inactive_threads_.clear();
                if (!hosted_inactive_.empty() && !output_queue_.empty()) {
                    publish(true);
                }
                if (run_hosted_inactive()) {
                    (void)scan_inputs(false);
                }
                if (impl_.scheduler.stop_requested()) {
                    break;
                }
                // The limit guards the Active region's settling; a thread
                // may pass through #0 any number of times in one time slot.
                iteration = 0U;
                continue;
            }
            if (nba_pending()) {
                if (defer_nonblocking()) {
                    break;
                }
                nonblocking_committed_ = true;
                if (!commit_domains()) {
                    commit_pending();
                }
                continue;
            }
            if (active) {
                continue;
            }
        }
        // Blocking commits to host-owned signals the kernel also reads are
        // visible immediately; a process never wakes on its own writes.
        if (!scan_inputs(false)) {
            break;
        }
    }
}

bool Interpreter::Impl::StaticKernel::defer_nonblocking()
{
    // The kernel runs the Active, NBA and following Active iterations of an
    // activation in one host callback. Its NBA region begins only after the
    // host's same-time Active and Inactive events, including the processes
    // this activation's outputs and staged updates wake (IEEE 1800-2023 4.5),
    // or host processes would observe the writes that follow the commit.
    if (std::exchange(nonblocking_region_, false)) {
        return false;
    }
    static const bool enabled = [] {
        const char* value = std::getenv("FSIM_STATIC_KERNEL_NBA_DEFER");
        return value == nullptr || std::string_view { value } != "0";
    }();
    // Members staged NBA-region events to the host (a Reactive member's
    // `->>` or string update, a host entry committed inside an activation):
    // the host applies them in its NBA region, which the kernel's commit
    // joins last.
    const bool after_host
        = host_nba_staged_ && host_nba_time_ == impl_.scheduler.now();
    // Host updates already in the NBA region executed before this batch's
    // statements finished: the batch lands after them (IEEE 1800-2023 4.6
    // b)), not ahead of them in the kernel's own commit.
    // A queued host entry (a host signal's update, `->>`, a string's
    // update) commits in the host's NBA region too, where it lands at once,
    // in order with the batch's outputs (commit_host_update).
    if (!enabled || closed_ || warp_time_
        || (!after_host && !host_active_staged_ && output_queue_.empty()
            && hosted_active_.empty()
            && !impl_.scheduler.systemverilog_active_work_pending()
            && !impl_.scheduler.systemverilog_nonblocking_work_pending()
            && !host_updates_queued())) {
        return false;
    }
    publish();
    nonblocking_after_host_ = nonblocking_after_host_ || after_host;
    if (nonblocking_deferred_) {
        return true;
    }
    nonblocking_deferred_ = true;
    struct KernelNonblockingTask {
        Interpreter::Impl* owner { };
        ProcessId host { };
        /// The batch's updates at their execution-order key; the other task
        /// settles the kernel after every update of the region.
        bool commit { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelNonblockingTask,
        +[](Scheduler&, const KernelNonblockingTask& scheduled) {
            auto& kernel = *scheduled.owner->static_kernel;
            if (scheduled.commit) {
                kernel.commit_nonblocking_at_key();
                return;
            }
            kernel.nonblocking_deferred_ = false;
            kernel.nonblocking_region_ = true;
            kernel.in_host_nonblocking_region_ = true;
            bool yielded { };
            try {
                yielded = kernel.activate();
            } catch (...) {
                kernel.nonblocking_region_ = false;
                kernel.in_host_nonblocking_region_ = false;
                throw;
            }
            kernel.nonblocking_region_ = false;
            kernel.in_host_nonblocking_region_ = false;
            if (yielded) {
                scheduled.owner->queue_next_delta(scheduled.host);
            }
        }>(KernelNonblockingTask { &impl_, host_process_, false });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.nonblocking", task.invoke), true);
    static_cast<void>(registered_kind);
    // One execution-order key orders the NBA region (IEEE 1800-2023 4.6 b)):
    // the batch's updates take theirs here, at the end of the activation
    // that executed their statements, among the host's updates by the
    // scheduler's insertion sequence (nonblocking_region_last aside, every
    // stable order of the region is one class). The kernel then settles once
    // every update of the region has landed, as the reference runs the
    // processes the updates wake (4.5). A batch that waits for the host's
    // own NBA updates (nonblocking_after_host_) commits when it settles.
    if (!nonblocking_after_host_) {
        // The same kind, its payload marked as the commit.
        auto commit = task;
        const KernelNonblockingTask committing { &impl_, host_process_, true };
        std::memcpy(commit.payload.data(), &committing, sizeof committing);
        impl_.scheduler.schedule_internal_systemverilog_at(
            impl_.scheduler.now(), SchedulerPhase::update,
            StableOrder { host_process_ }, commit);
    }
    impl_.scheduler.schedule_internal_systemverilog_at(impl_.scheduler.now(),
        SchedulerPhase::update, nonblocking_region_last, task);
    return true;
}

void Interpreter::Impl::StaticKernel::commit_nonblocking_at_key()
{
    // The batch's updates land at their execution-order key, after the
    // host's updates whose statements executed before them and before those
    // that executed after (IEEE 1800-2023 4.6 b)); the settling task after
    // every update of the region runs what they wake. A later activation
    // that staged updates of host signals moved the commit behind the
    // host's updates (nonblocking_after_host_): the settling task commits.
    if (nonblocking_after_host_ || !nba_pending()) {
        return;
    }
    // As the deferred commit of an activation does: the updates are the
    // NBA region's, their outputs reach the host at once, and the hosted
    // processes they wake wait for the settling activation.
    struct CommitScope {
        StaticKernel& kernel;
        explicit CommitScope(StaticKernel& owner) : kernel(owner)
        {
            kernel.in_activation_ = kernel.has_hosted_;
            kernel.activating_ = true;
            kernel.in_host_nonblocking_region_ = true;
            kernel.nonblocking_committed_ = true;
        }
        ~CommitScope()
        {
            kernel.nonblocking_committed_ = false;
            kernel.in_host_nonblocking_region_ = false;
            kernel.activating_ = false;
            kernel.in_activation_ = false;
        }
        CommitScope(const CommitScope&) = delete;
        CommitScope& operator=(const CommitScope&) = delete;
    } scope { *this };
    commit_pending();
    publish(true);
}

bool Interpreter::Impl::StaticKernel::vhdl_round_waits_for_host() const
{
    // The reference runs a delta's VHDL processes in its generic Active
    // queue, after the SystemVerilog work pending when that queue starts
    // (the dispatcher drains the SystemVerilog regions before each generic
    // phase) but ahead of the work the queue's own batch queues, and
    // commits their updates in its generic update phase after all of the
    // delta's SystemVerilog regions up to Postponed (S16): nothing VHDL
    // reads through a signal sees a SystemVerilog value that work replaces
    // in the same delta. An activation outside a task of a generic queue (a
    // SystemVerilog batch's, say) runs ahead of SystemVerilog work the
    // reference runs before the round (this activation's staged and
    // unpublished updates, host and hosted SystemVerilog processes, their
    // nonblocking updates), so the round waits for that work while a
    // generic phase of the delta that starts after it is left
    // (vhdl_update_waits_for_host); a round in a task of a generic queue
    // runs at once and only its update phase waits (activate_mixed). Once
    // a round or its update is queued for a later phase, every activation
    // before it leaves the round to it. With no such phase left the
    // delta's VHDL work has already run in the reference without the
    // SystemVerilog work queued after it, so the round does not wait for
    // that work.
    return host_boundary_ && !vhdl_round_task_
        && (vhdl_round_deferred_ || vhdl_update_waits_for_host());
}

bool Interpreter::Impl::StaticKernel::vhdl_update_waits_for_host() const
{
    // Host SystemVerilog work of the delta is pending (this activation's
    // staged and unpublished updates, host and hosted SystemVerilog
    // processes, their nonblocking updates) and a generic phase of the
    // delta that starts after it is left: the delta's VHDL update phase
    // follows that work (vhdl_round_waits_for_host).
    return host_boundary_ && impl_.scheduler.generic_phase_after_systemverilog()
        && (host_active_staged_ || !output_queue_.empty()
            || hosted_systemverilog_pending()
            || impl_.scheduler.systemverilog_work_pending());
}

void Interpreter::Impl::StaticKernel::schedule_initial_update()
{
    // The update phase of the first simulation cycle is the host's update
    // commit (interp.update_commit, one task per delta), which runs
    // run_initial_update ahead of the host's own updates, as a round's
    // commit is in later cycles.
    initial_update_pending_ = true;
    impl_.schedule_update_commit();
}

void Interpreter::Impl::StaticKernel::run_initial_update()
{
    if (!std::exchange(initial_update_pending_, false)) {
        return;
    }
    initial_update_running_ = true;
    initial_commit_due_ = true;
    bool yielded { };
    try {
        yielded = activate();
    } catch (...) {
        initial_update_running_ = false;
        throw;
    }
    initial_update_running_ = false;
    if (yielded) {
        impl_.queue_next_delta(host_process_);
    }
}

void Interpreter::Impl::StaticKernel::debug_local_hooks_changed()
{
    // The members whose variables the debug interface forces or watches
    // (IEEE 1076-2019 22.5.2, 21.3.2.2): their executors report variable
    // stores (note_variable_store).
    variable_hook_members_.assign(members_.size(), 0U);
    variable_hooks_active_ = false;
    environment_revision_ = stale_environment;
    member_pinned_.resize(members_.size(), 0U);
    for (const auto& hook : impl_.debug_local_hooks) {
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            if (members_[member].process == hook.owner) {
                variable_hook_members_[member] = 1U;
                variable_hooks_active_ = true;
                if (member_pinned_[member] == 0U) {
                    pending_pins_.push_back(member);
                }
            }
        }
    }
    // Between activations at once, otherwise when the running one ends;
    // the hooks the stores report through before any hooked member runs
    // again (a thread stopped in it resumes in this activation).
    if (!activating_) {
        pin_members();
    } else if (variable_hooks_active_) {
        observe_pending_ = true;
        for (auto& fast : fast_runs_) {
            fast.entry = nullptr;
        }
    }
}

void Interpreter::Impl::StaticKernel::write_exact_register(CompiledBody& body,
    Word* registers, const RegisterId reg, const PackedLogic4& value)
{
    if (registers == nullptr) {
        registers = body.registers.data();
    }
    const auto width
        = reg < body.register_widths.size() ? body.register_widths[reg] : 0U;
    if (width == 0U || value.width() != width) {
        return;
    }
    if (width > 64U) {
        if (reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
            set_wide_value(body, registers, reg, value);
        } else if (reg < body.wide_registers.size()) {
            body.wide_registers[reg] = value;
        }
        return;
    }
    const auto uword = exact_uword(value);
    if (!uword) {
        return;
    }
    registers[reg] = uword->value;
    if (body.shadow_base != 0U && reg < body.tracked.size()
        && body.tracked[reg] != 0U) {
        registers[body.shadow_base + reg]
            = { uword->unknown, body.weak != 0U ? uword->weak : 0U };
    }
}

bool Interpreter::Impl::StaticKernel::note_variable_store(
    const std::uint32_t member_index, const RegisterId reg, Word* registers)
{
    // FSIM_KERNEL_VERIFY's replay: the store leaves what it left in the
    // compiled run, whose interface callbacks ran once and may have forced
    // or deposited the variable or others of the member; they do not run
    // again.
    if (shadow_ != nullptr && shadow_->reference) {
        replay_variable_store(member_index, reg, registers);
        return false;
    }
    if (member_index >= variable_hook_members_.size()
        || variable_hook_members_[member_index] == 0U) {
        return false;
    }
    auto& member = members_[member_index];
    const auto owner = member.process;
    auto* const body = registers != nullptr && member.compiled
        ? &*member.compiled : nullptr;
    const auto read = [&](const RegisterId id) -> std::optional<PackedLogic4> {
        if (body != nullptr) {
            return exact_register(*body, member_index, id, registers);
        }
        if (id < member.registers.size()) {
            return member.registers[id];
        }
        return std::nullopt;
    };
    // FSIM_KERNEL_VERIFY: every reported store has its journal entry, in
    // order, also a store of a variable no hook names (the replay reports
    // it too, and a callback may hook the variable later in the run).
    std::optional<std::size_t> journal;
    if (shadow_ != nullptr) {
        journal = shadow_->variable_stores.size();
        shadow_->variable_stores.push_back({ member_index, reg, { } });
    }
    std::size_t width { };
    bool hooked { };
    for (const auto& hook : impl_.debug_local_hooks) {
        if (hook.owner == owner && hook.reg == reg) {
            width = hook.forced.width();
            hooked = true;
            break;
        }
    }
    if (!hooked) {
        return false;
    }
    std::optional<PackedLogic4> value = read(reg);
    if (!value || value->width() != width) {
        return false;
    }
    // An assignment does not update the forced elements (22.5.2): the
    // store put back their forced values.
    if (impl_.apply_debug_local_forces(owner, reg, *value)) {
        if (body != nullptr) {
            write_exact_register(*body, registers, reg, *value);
            // Two-state code assumes known registers; recheck before using
            // it.
            member.registers_known = false;
        } else {
            member.registers[reg] = Impl::coerce_value_kind(*value,
                reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                   : ValueKind::logic4);
        }
    }
    bool unknown { };
    if (body != nullptr && width <= 64U) {
        const auto word = exact_uword(*value);
        unknown = word && (word->unknown | word->value.b) != 0U;
    }
    // FSIM_KERNEL_VERIFY: the member's variables before the interface's
    // callbacks, which may deposit or force any of them (21.3.2.2, 22.5.2,
    // 23.28); the journal keeps those they changed.
    std::vector<std::pair<RegisterId, std::optional<PackedLogic4>>> variables;
    if (journal) {
        const auto* const original = debug_program(owner);
        const auto program = original != nullptr
            ? ProcessProgramView { *original }
            : impl_.processes.program_view(owner);
        for (const auto& local : program.debug_locals()) {
            if (local.storage == DebugLocalStorage::packed
                && local.register_id != reg) {
                variables.emplace_back(local.register_id, read(local.register_id));
            }
        }
    }
    impl_.report_debug_local_value(owner, reg, *value);
    if (journal) {
        // The value the store leaves after the interface's callbacks, and
        // the other variables they changed.
        auto& left = shadow_->variable_stores[*journal].left;
        left.emplace_back(reg, read(reg).value_or(*value));
        for (const auto& [id, before] : variables) {
            auto after = read(id);
            if (after && !(before && *before == *after)) {
                left.emplace_back(id, std::move(*after));
            }
        }
    }
    return unknown;
}

void Interpreter::Impl::StaticKernel::replay_variable_store(
    const std::uint32_t member_index, const RegisterId reg, Word* registers)
{
    // The compiled run reported the same stores in the same order; one it
    // did not report (its run ended its hooks) has no entry.
    const auto& journal = shadow_->variable_stores;
    if (shadow_->variable_stores_consumed >= journal.size()) {
        return;
    }
    const auto& entry = journal[shadow_->variable_stores_consumed];
    if (entry.member != member_index || entry.reg != reg) {
        return;
    }
    ++shadow_->variable_stores_consumed;
    auto& member = members_[member_index];
    auto* const body = registers != nullptr && member.compiled
        ? &*member.compiled : nullptr;
    for (const auto& [id, value] : entry.left) {
        if (body != nullptr) {
            write_exact_register(*body, registers, id, value);
            member.registers_known = false;
        } else if (id < member.registers.size()) {
            member.registers[id] = Impl::coerce_value_kind(value,
                id < member.register_kinds.size() ? member.register_kinds[id]
                                                  : ValueKind::logic4);
        }
    }
}

void Interpreter::Impl::StaticKernel::note_reference_store(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    const bool replay = shadow_ != nullptr && shadow_->reference
        && shadow_->variable_stores_consumed < shadow_->variable_stores.size();
    if (!replay
        && (member_index >= variable_hook_members_.size()
            || variable_hook_members_[member_index] == 0U)) {
        return;
    }
    // A compiled member's reference reports the stores its compiled body
    // reports (FSIM_KERNEL_VERIFY's journal is in that order). A VHDL body
    // is compiled whole: its instruction `pc` is operation `pc`
    // (CompiledBody::variable_stores).
    const auto& member = members_[member_index];
    if (member.compiled) {
        const auto& stores = member.compiled->variable_stores;
        if (pc < stores.size() && stores[pc] != no_variable_store) {
            (void)note_variable_store(member_index, stores[pc], nullptr);
        }
        return;
    }
    // Every hooked variable of the member: the operation stored at most
    // one of them, and the others are unchanged (their report is none).
    const auto owner = members_[member_index].process;
    for (std::size_t index = 0U; index < impl_.debug_local_hooks.size(); ++index) {
        if (impl_.debug_local_hooks[index].owner == owner) {
            (void)note_variable_store(
                member_index, impl_.debug_local_hooks[index].reg, nullptr);
        }
    }
}

void Interpreter::Impl::StaticKernel::native_flush_writes(
    StaticKernelNativeFrame* frame)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::flush_writes);
    try {
        kernel.flush_debug_writes();
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_container_publish(
    StaticKernelNativeFrame* frame, const std::uint32_t container)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::container_publish);
    try {
        kernel.publish_dynamic_object(container);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::watch_dynamic_object(const ContainerObjectId object)
{
    // A shared-value object an observer follows is the host's from now on:
    // its writes then reach the observer as any host object's.
    release_reference(object);
    if (object >= container_of_object_.size()
        || container_of_object_[object] == no_container) {
        return;
    }
    const auto container = container_of_object_[object];
    if (containers_[container].storage != StaticKernelContainerStorage::dynamic) {
        return;
    }
    if (observed_containers_.size() <= container) {
        observed_containers_.resize(containers_.size(), 0U);
    }
    if (std::exchange(observed_containers_[container], 1U) != 0U) {
        return;
    }
    dynamic_observed_ = true;
    // Sites trading an object's header publish nothing at the swap back:
    // the helper runs them from now on (it writes the object back).
    for (auto* const site : std::exchange(object_swap_sites_, { })) {
        site->state = 2U;
    }
    // The host copy starts from the kernel's value.
    publish_dynamic_object(container);
    // The object's writers report each write from their next run on.
    if (!activating_) {
        observe_units();
    } else {
        observe_pending_ = true;
        for (auto& fast : fast_runs_) {
            fast.entry = nullptr;
        }
    }
}

void Interpreter::Impl::StaticKernel::publish_dynamic_object(const std::uint32_t container)
{
    if (verify_objects_ != nullptr || container >= observed_containers_.size()
        || observed_containers_[container] == 0U) {
        return;
    }
    const auto object = containers_[container].object;
    impl_.get_container_object(object).initial_value = static_kernel_detail::dynamic_value(
        dynamic_headers_[containers_[container].dynamic_header], containers_[container].type);
    if (impl_.container_object_change_hook) {
        impl_.container_object_change_hook(object, impl_.scheduler.now());
    }
}

bool Interpreter::Impl::StaticKernel::member_publishes_observed(
    const std::uint32_t index) const
{
    const auto& compiled = members_[index].compiled;
    return compiled && std::ranges::any_of(compiled->container_publishes,
        [&](const std::uint32_t container) {
            return container < observed_containers_.size()
                && observed_containers_[container] != 0U;
        });
}

std::uint32_t Interpreter::Impl::StaticKernel::native_variable_store(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t reg)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::variable_store);
    try {
        return kernel.note_variable_store(frame->member, reg, registers) ? 1U : 0U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 0U;
    }
}

void Interpreter::Impl::StaticKernel::defer_vhdl_round()
{
    if (std::exchange(vhdl_round_deferred_, true)) {
        return;
    }
    struct KernelVhdlRoundTask {
        Interpreter::Impl* owner { };
        ProcessId host { };
    };
    const auto task = fsim::runtime::detail::make_scheduler_task_descriptor<
        KernelVhdlRoundTask,
        +[](Scheduler&, const KernelVhdlRoundTask& scheduled) {
            auto& kernel = *scheduled.owner->static_kernel;
            kernel.vhdl_round_deferred_ = false;
            kernel.vhdl_round_task_ = true;
            bool yielded { };
            try {
                yielded = kernel.activate();
            } catch (...) {
                kernel.vhdl_round_task_ = false;
                throw;
            }
            kernel.vhdl_round_task_ = false;
            if (yielded) {
                scheduled.owner->queue_next_delta(scheduled.host);
            }
        }>(KernelVhdlRoundTask { &impl_, host_process_ });
    // The kernel re-arms this event when it is restored (#128), so a save
    // leaves it out; the first scheduling registers the kind.
    static const bool registered_kind = (register_derived_scheduler_event_kind(
        "kernel.vhdl_round", task.invoke), true);
    static_cast<void>(registered_kind);
    // The generic Active queue of the delta, or its Inactive queue while
    // the Active one is executing (a task queued there would run in the
    // same batch, ahead of the SystemVerilog work the round or its update
    // waits for). A restored kernel re-arms the round outside any
    // callback: Active.
    impl_.scheduler.schedule_internal(
        impl_.scheduler.generic_phase_after_systemverilog().value_or(
            SchedulerPhase::active),
        host_process_, task);
}

void Interpreter::Impl::StaticKernel::swap_write_queues()
{
    std::swap(writes_, parked_writes_);
    std::swap(write_storage_, parked_storage_);
    std::swap(pending_generic_, parked_pending_);
}

bool Interpreter::Impl::StaticKernel::run_sv_woken_vhdl()
{
    const bool hosted = hosted_vhdl_pending();
    if (sv_woken_round_.empty() && sv_woken_threads_.empty() && !hosted) {
        return false;
    }
    // Their writes join the round's queue, which commit_round commits as the
    // update phase of this delta. What they wake themselves (a `wait for
    // 0 ns`, say) is not SystemVerilog work: it waits for the next delta.
    const auto draining = std::exchange(sv_draining_, false);
    swap_write_queues();
    std::vector<std::uint32_t> members;
    members.swap(sv_woken_round_);
    std::ranges::sort(members);
    for (const auto member : members) {
        member_schedule_[member].round = false;
        run(member);
    }
    std::vector<std::uint32_t> threads;
    threads.swap(sv_woken_threads_);
    for (const auto thread : threads) {
        if (take_ready(thread)) {
            run_thread(thread);
        }
    }
    if (hosted) {
        (void)run_hosted_active_domain(false);
    }
    swap_write_queues();
    sv_draining_ = draining;
    sv_woken_writes_ = true;
    return true;
}

bool Interpreter::Impl::StaticKernel::hosted_vhdl_pending() const
{
    // The round ran the hosted VHDL processes ready before the drain; the
    // ones ready now were woken by its SystemVerilog writes.
    return has_hosted_ && !in_host_nonblocking_region_ && !hosted_inactive_task_
        && std::ranges::any_of(hosted_active_, [&](const HostedReady& ready) {
               return !hosted_systemverilog(ready.process);
           });
}

void Interpreter::Impl::StaticKernel::sv_drain()
{
    struct Draining {
        bool& flag;
        bool previous;
        ~Draining() { flag = previous; }
    } draining { sv_draining_, std::exchange(sv_draining_, mixed_) };
    // SystemVerilog regions of one delta: Active (combinational settling,
    // edge-triggered members, ready threads), Inactive (#0), NBA. VHDL work
    // that SystemVerilog writes wake runs in the Active region (S16).
    for (std::size_t iteration = 0U;; ++iteration) {
        if (iteration > edge_iteration_limit) {
            fail(0U, 0U, "static kernel edge iteration limit exceeded");
        }
        settle();
        check_owned_edges();
        bool active = false;
        if (!triggered_.empty()) {
            run_triggered();
            active = true;
        }
        if (has_hosted_ && hosted_systemverilog_pending()) {
            // Hosted SystemVerilog-domain processes run in the Active region,
            // before the delta's VHDL work, as the reference runs them. They
            // read the host's copy of the kernel's outputs, so the members'
            // Active writes commit first; their own blocking writes are
            // events for what runs next.
            if (!output_queue_.empty()) {
                publish(true);
            }
            if (behavioral_ && !ready_threads_.empty()) {
                // With threads ready too, the round runs them all in stable
                // order (IEEE 1800-2023 4.7), as the reference round does.
                run_merged_active();
                if (stopped_) {
                    return;
                }
            } else if (run_hosted_active_domain(true)) {
                (void)scan_inputs(false);
            }
            if (impl_.scheduler.stop_requested()) {
                return;
            }
            continue;
        }
        if (behavioral_) {
            active = run_ready_threads() || active;
            if (stopped_) {
                return;
            }
            active = start_after_procedures() || active;
            if (active) {
                continue;
            }
        }
        if (finish_nettype_resolutions()) {
            continue;
        }
        if (run_sv_woken_vhdl()) {
            if (stopped_) {
                return;
            }
            continue;
        }
        if (!inactive_threads_.empty() || !hosted_inactive_.empty()) {
            // The Inactive region (#0) of the kernel's threads and hosted
            // processes follows the Active region (IEEE 1800-2023 4.4.2.3),
            // the host's Active events included (4.5). While the host still
            // has some (the kernel's staged updates and outputs, and what
            // they wake), a host task of this delta's Inactive region
            // resumes the #0 work after them (defer_hosted_inactive), as the
            // reference resumes a #0 (queue_zero_delay_resume): in the same
            // delta, before its NBA region and before the delta's VHDL work
            // and update phase (S16), not in the next delta.
            if (!hosted_inactive_region_
                && (host_active_staged_ || !output_queue_.empty())) {
                publish();
                defer_hosted_inactive();
                return;
            }
            hosted_inactive_region_ = false;
            for (const auto thread : inactive_threads_) {
                ready_thread(thread);
            }
            inactive_threads_.clear();
            if (run_hosted_inactive()) {
                (void)scan_inputs(false);
            }
            if (impl_.scheduler.stop_requested()) {
                return;
            }
            // The limit guards the Active region's settling; a thread may
            // pass through #0 any number of times in one time slot.
            iteration = 0U;
            continue;
        }
        if (nba_pending()) {
            nonblocking_committed_ = true;
            commit_pending();
            continue;
        }
        if (active) {
            continue;
        }
        return;
    }
}

void Interpreter::Impl::StaticKernel::activate_mixed()
{
    // One iteration is one delta, as the reference scheduler interleaves
    // them: VHDL members of the round run (their assignments deferred),
    // SystemVerilog regions drain, then the round commits. SystemVerilog work
    // woken by a commit and VHDL members woken by anything run in the next
    // delta. With host processes at the boundary each delta is a host delta;
    // without, the host still sees a delta every few hundred rounds, so its
    // delta limit stops a design that never settles.
    constexpr std::size_t rounds_per_host_delta = 256U;
    std::size_t rounds = 0U;
    bool merge_round = sv_drain_outside_round();
    while (!stopped_) {
        if (sv_woken_writes_ && !merge_round) {
            // A drain outside a round ran VHDL work SystemVerilog writes
            // woke: its writes are this delta's update phase, before the
            // next round (the next delta) runs. With VHDL work ready for
            // this delta too (woken by the previous update phase), the
            // round below runs it and commits both in one update phase.
            // The update phase follows the delta's SystemVerilog work, the
            // host's included (vhdl_round_waits_for_host).
            if (vhdl_round_waits_for_host()) {
                defer_vhdl_round();
                break;
            }
            swap_write_queues();
            committing_round_ = true;
            sv_woken_writes_ = false;
            commit_round();
            check_owned_edges();
            committing_round_ = false;
            swap_write_queues();
            if (host_boundary_
                && (!next_round_.empty() || !deferred_targets_.empty()
                    || !deferred_threads_.empty()
                    || !vhdl_ready_threads_.empty() || !hosted_active_.empty())) {
                yield_requested_ = true;
                break;
            }
            continue;
        }
        if (next_round_.empty() && deferred_targets_.empty()
            && deferred_threads_.empty() && vhdl_ready_threads_.empty()
            && hosted_active_.empty()) {
            if (!scan_inputs(false)) {
                break;
            }
            merge_round = sv_drain_outside_round();
            continue;
        }
        if (trace_) {
            std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                      << " round-check boundary=" << host_boundary_
                      << " task=" << vhdl_round_task_
                      << " staged=" << host_active_staged_
                      << " outputs=" << output_queue_.size() << " sv-work="
                      << impl_.scheduler.systemverilog_work_pending()
                      << '\n';
        }
        if (vhdl_round_waits_for_host()
            && (vhdl_round_deferred_
                || !impl_.scheduler.generic_queue_executing())) {
            defer_vhdl_round();
            break;
        }
        // Running in a task of the delta's generic queue, the round's VHDL
        // processes run now, as the reference runs them in that queue's
        // batch, ahead of the SystemVerilog work the batch queued (the host's
        // nonblocking updates of this activation's SystemVerilog members
        // among it). A VHDL signal those updates write is read here with
        // the value it had before them (IEEE 1076-2019 14.7.5.3: the
        // processes resumed in a simulation cycle read the signal values of
        // its start). Only the round's update phase waits for that work
        // (vhdl_update_waits_for_host, below).
        for (const auto thread : deferred_threads_) {
            ready_threads_.push_back(thread);
        }
        deferred_threads_.clear();
        deferred_buffer_.swap(deferred_targets_);
        deferred_targets_.clear();
        for (const auto& target : deferred_buffer_) {
            if ((target.id & partition_tag) == 0U) {
                member_schedule_[target.id].deferred = false;
                schedule(target.id);
            } else {
                schedule_target(target);
            }
        }
        round_.swap(next_round_);
        next_round_.clear();
        sort_round();
        swap_write_queues();
        for (const auto member : round_) {
            member_schedule_[member].round = false;
            run(member);
        }
        // VHDL behavioral processes resumed for this delta run with the
        // round's members, their assignments in the round's queue.
        (void)run_vhdl_threads();
        if (has_hosted_) {
            // Hosted VHDL processes resumed for this delta (S25a); the
            // SystemVerilog-domain ones ran in the delta's SystemVerilog
            // regions (sv_drain).
            (void)run_hosted_active_domain(false);
            if (impl_.scheduler.stop_requested()) {
                swap_write_queues();
                break;
            }
        }
        swap_write_queues();
        if (late_start_armed_) {
            // The reference starts its late SystemVerilog processes in the
            // generic pass of the first delta, with that delta's VHDL
            // processes (Interpreter::start): they run in this round's
            // SystemVerilog drain, after time zero's Active work.
            start_late_members();
        }
        sv_drain();
        if (stopped_) {
            break;
        }
        // The initialization phase ends with the first round: its update
        // phase follows all of the delta's SystemVerilog regions, in the
        // delta's generic phase after the library callbacks that open the
        // simulation (IEEE 1076-2019 14.7.5.2, 14.7.5.3, 21.3.7.5, 21.3.7.6).
        const bool initialization = std::exchange(initialization_round_, false);
        if (initialization || hosted_inactive_deferred_
            || vhdl_update_waits_for_host()) {
            // The delta's SystemVerilog Inactive work waits for the host's
            // Active work (sv_drain), or host SystemVerilog work of the
            // delta is pending (the round ran ahead of it in the generic
            // queue's batch). The round's update phase follows all of the
            // delta's SystemVerilog regions (S16; IEEE 1076-2019 14.7.5.3,
            // IEEE 1800-2023 4.5): its writes stay queued with those of the
            // VHDL work SystemVerilog writes wake, and the activation that
            // finds the SystemVerilog work drained commits them (the
            // sv_woken_writes_ path above): the host Inactive task, or the
            // round task in the delta's next generic phase.
            sv_woken_writes_ = true;
            merge_round = false;
            if (!hosted_inactive_deferred_) {
                defer_vhdl_round();
            }
            break;
        }
        swap_write_queues();
        committing_round_ = true;
        sv_woken_writes_ = false;
        merge_round = false;
        commit_round();
        check_owned_edges();
        committing_round_ = false;
        swap_write_queues();
        if ((host_boundary_ || ++rounds == rounds_per_host_delta)
            && (!next_round_.empty() || !deferred_targets_.empty()
                || !deferred_threads_.empty()
                || !vhdl_ready_threads_.empty() || !hosted_active_.empty())) {
            yield_requested_ = true;
            break;
        }
    }
    // Held wakes belong to the next delta: a round deferred to this delta's
    // VHDL work (defer_vhdl_round) runs without them, then requeues them.
    if (!vhdl_round_deferred_
        && (!held_round_.empty() || !held_threads_.empty())) {
        next_round_.insert(next_round_.end(), held_round_.begin(), held_round_.end());
        vhdl_ready_threads_.insert(vhdl_ready_threads_.end(),
            held_threads_.begin(), held_threads_.end());
        held_round_.clear();
        held_threads_.clear();
        yield_requested_ = yield_requested_ || !stopped_;
    }
}

bool Interpreter::Impl::StaticKernel::sv_drain_outside_round()
{
    // SystemVerilog work outside a round (pending at activation, or woken by
    // inputs after a round settled) runs in the current host delta, and a
    // VHDL process woken by its writes runs in the next delta (1076-2019
    // 14.7.5.3, S16). Without a host boundary the next loop iteration is
    // that delta. With one, every round is a host delta: the hosted VHDL
    // processes the same writes wake resume in the next host delta
    // (queue_next_delta), so the members and threads woken here wait for it
    // too, not for the next iteration of this activation. So do they when
    // VHDL work was ready for this delta before the drain: that round runs
    // now, with the drain's SystemVerilog-woken VHDL writes (activate_mixed).
    const auto members = next_round_.size();
    const auto threads = vhdl_ready_threads_.size();
    const bool round_ready = members != 0U || threads != 0U
        || !deferred_targets_.empty() || !deferred_threads_.empty()
        || !hosted_active_.empty();
    sv_drain();
    if (host_boundary_ || (sv_woken_writes_ && round_ready)) {
        hold_woken(members, threads);
    }
    return round_ready;
}

void Interpreter::Impl::StaticKernel::hold_woken(
    const std::size_t members, const std::size_t threads)
{
    // The VHDL members and threads woken past these marks run in the next
    // delta (activate_mixed requeues them).
    held_round_.insert(held_round_.end(),
        next_round_.begin() + static_cast<std::ptrdiff_t>(members), next_round_.end());
    next_round_.resize(members);
    held_threads_.insert(held_threads_.end(),
        vhdl_ready_threads_.begin() + static_cast<std::ptrdiff_t>(threads),
        vhdl_ready_threads_.end());
    vhdl_ready_threads_.resize(threads);
}

void Interpreter::Impl::StaticKernel::sort_round()
{
    // Members run in index order. A round holds each member once, so a large
    // one sorts through a bitmap of member indices instead of comparisons.
    if (round_.size() <= 32U) {
        std::ranges::sort(round_);
        return;
    }
    round_bits_.resize((members_.size() + 63U) / 64U);
    std::uint32_t first = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t last = 0U;
    for (const auto member : round_) {
        round_bits_[member / 64U] |= std::uint64_t { 1 } << (member % 64U);
        first = std::min(first, member / 64U);
        last = std::max(last, member / 64U);
    }
    round_.clear();
    for (auto word = first; word <= last; ++word) {
        for (auto bits = std::exchange(round_bits_[word], 0U); bits != 0U;
             bits &= bits - 1U) {
            round_.push_back(word * 64U
                + static_cast<std::uint32_t>(std::countr_zero(bits)));
        }
    }
}

void Interpreter::Impl::StaticKernel::materialize(const SignalId signal)
{
    if (const auto family = family_of_signal_[signal]; family != no_slot) {
        for (const auto& leaf : families_[family].leaves) {
            materialize(slots_[leaf.slot].signal);
        }
        return;
    }
    const auto slot_index = slot_of_signal_[signal];
    if (slot_index == no_slot) {
        return;
    }
    const auto& slot = slots_[slot_index];
    if (slot.output) {
        return;
    }
    if (!slot.lazy_writers.empty()) {
        ++lazy_epoch_;
        refresh_lazy(slot_index);
    }
    const auto value = slot_value(slot_index);
    if (slot.resolved && slot.driving_slot == no_slot) {
        // The host holds the nine-value net; its sources resolve to it.
        if (Impl::coerce_value_kind(impl_.logical_signal_value(signal),
                slot.nine() ? ValueKind::logic9 : ValueKind::logic4)
            != value) {
            publish_net_sources(slot_index, std::nullopt);
            if (slot.user) {
                // The host runs a user resolution function only in its
                // update phase (drain_vhdl_resolutions), so an observer
                // between two would read the last one. The kernel's value
                // is that function over the same sources (IEEE 1076-2019
                // 14.7.3.2).
                impl_.vhdl_resolved_values.insert_or_assign(signal, value);
                impl_.commit(signal, impl_.apply_force(signal, value));
            }
        }
        return;
    }
    if (impl_.logical_signal_value(signal) == value) {
        return;
    }
    if (slot.disjoint_writers && !slot.writers.empty()) {
        for (const auto& writer : slot.writers) {
            if (writer.offset == 0U && writer.width == slot.width) {
                impl_.commit_driver(writer.process, signal, value);
            } else {
                impl_.commit_driver_slice(writer.process, signal,
                    extract_value(value, writer.offset, writer.width),
                    writer.offset);
            }
        }
    } else {
        impl_.commit_driver(last_writer_[slot_index], signal, value);
    }
}

void Interpreter::Impl::StaticKernel::resync_watched_outputs()
{
    // The restored host holds the saved copies: current for a signal the
    // saved run watched, the last materialized value for one it did not. An
    // output this run's watches added publishes from now on, so the host's
    // copy must be the restored slot value, as when the watch materialized it
    // (apply_watches); a copy that already is needs no write.
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        const auto& slot = slots_[index];
        if (!slot.output || slot.published == no_slot
            || slot.published < published_design_) {
            continue;
        }
        const auto host = Impl::coerce_value_kind(
            impl_.logical_signal_value(slot.signal),
            slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
        bool current = true;
        for (std::uint32_t plane = 0U; plane < slot.planes && current; ++plane) {
            const auto words = value_plane(host, plane);
            for (std::uint32_t word = 0U; word < slot.words; ++word) {
                if (arena_[slot.offset + plane * slot.words + word]
                    != (word < words.size() ? words[word] : 0U)) {
                    current = false;
                    break;
                }
            }
        }
        if (!current) {
            // Commits the slot value to the host and records it as
            // published.
            publish_slot(index, true, true);
            continue;
        }
        std::copy_n(arena_.begin() + slot.offset, slot.planes * slot.words,
            published_.begin() + slot.published);
    }
}

void Interpreter::Impl::StaticKernel::refresh_lazy(const std::uint32_t slot)
{
    // The lazy members form no cycle (the planner keeps members on one
    // live), so the recursion ends.
    for (const auto writer : slots_[slot].lazy_writers) {
        auto& member = members_[writer];
        if (member.lazy_stamp == lazy_epoch_) {
            continue;
        }
        member.lazy_stamp = lazy_epoch_;
        for (const auto input : member.lazy_inputs) {
            if (!slots_[input].lazy_writers.empty()) {
                refresh_lazy(input);
            }
        }
        run(writer);
    }
}

void Interpreter::Impl::StaticKernel::watch(const std::span<const SignalId> requested)
{
    pending_watches_.insert(pending_watches_.end(), requested.begin(), requested.end());
    if (!activating_) {
        apply_watches();
    }
}

void Interpreter::Impl::StaticKernel::watch_transactions(
    const std::span<const SignalId> requested)
{
    watch(requested);
    const auto add = [&](const std::uint32_t slot) {
        const auto at = std::ranges::lower_bound(transaction_slots_, slot);
        if (at == transaction_slots_.end() || *at != slot) {
            transaction_slots_.insert(at, slot);
        }
    };
    for (const auto signal : requested) {
        if (signal >= slot_of_signal_.size()) {
            continue;
        }
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            for (const auto& leaf : families_[family].leaves) {
                add(leaf.slot);
            }
        } else if (slot_of_signal_[signal] != no_slot) {
            add(slot_of_signal_[signal]);
        }
    }
    mark_transaction_slots();
}

void Interpreter::Impl::StaticKernel::open_boundary()
{
    boundary_requested_ = true;
    if (!activating_) {
        apply_watches();
    }
}

void Interpreter::Impl::StaticKernel::override_changed(
    const SignalId signal, const SignalChangeOrigin origin)
{
    if (signal >= slot_of_signal_.size()
        || family_of_signal_[signal] != no_slot
        || slot_of_signal_[signal] == no_slot) {
        return;
    }
    const auto slot_index = slot_of_signal_[signal];
    const bool overridden = signal < impl_.forced_values.size()
        && impl_.forced_values[signal] != nullptr;
    if (slot_override_.size() < slots_.size()) {
        slot_override_.resize(slots_.size(), 0U);
    }
    if ((slot_override_[slot_index] != 0U) != overridden) {
        slot_override_[slot_index] = overridden ? 1U : 0U;
        if (overridden) {
            ++overrides_active_;
        } else {
            --overrides_active_;
        }
    }
    // The slot takes the host's effective value, the overridden bits over
    // the stored ones, before the signal is watched (the host's copy is
    // current when the watch materializes it).
    import_host_write(signal, origin);
    if (overridden && !slots_[slot_index].output) {
        const SignalId watched[] { signal };
        watch(watched);
    }
}

void Interpreter::Impl::StaticKernel::rerun_writers(const SignalId signal)
{
    if (signal >= slot_of_signal_.size()
        || family_of_signal_[signal] != no_slot
        || slot_of_signal_[signal] == no_slot) {
        return;
    }
    const auto slot_index = slot_of_signal_[signal];
    const auto& resolved_slot = slots_[slot_index];
    if (resolved_slot.resolved && initialized_
        && (slot_index >= slot_override_.size()
            || slot_override_[slot_index] == 0U)) {
        // A resolved net keeps each source's contribution beside its value
        // (a foreign deposit wrote the value alone): the value resolves
        // over them again, whatever kind of member wrote them.
        const auto size = resolved_slot.planes * resolved_slot.words;
        import_before_.assign(arena_.begin() + resolved_slot.offset,
            arena_.begin() + resolved_slot.offset + size);
        resolve_net_words(slot_index, 0U, resolved_slot.words - 1U);
        if (net_pending(resolved_slot) != 0U) {
            resolve_net_words(slot_index, 0U, resolved_slot.words - 1U, true);
        }
        if (!std::equal(import_before_.begin(), import_before_.end(),
                arena_.begin() + resolved_slot.offset)) {
            slot_changed(slot_index, 0U, import_before_.data());
            if (!in_activation_) {
                impl_.queue_next_delta(host_process_,
                    SignalChangeOrigin { ProcessSchedulingDomain::systemverilog,
                        SchedulerPhase::active });
            }
        }
    }
    if (slots_[slot_index].writers.empty()) {
        return;
    }
    if (member_of_process_.empty()) {
        member_of_process_.reserve(members_.size());
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            member_of_process_.emplace_back(members_[member].process, member);
        }
        std::ranges::sort(member_of_process_);
    }
    bool woken = false;
    for (const auto& writer : slots_[slot_index].writers) {
        for (auto it = std::ranges::lower_bound(member_of_process_,
                 std::pair { writer.process, std::uint32_t { 0U } });
             it != member_of_process_.end() && it->first == writer.process; ++it) {
            const auto& member = members_[it->second];
            if (member.kind != StaticKernelMemberKind::combinational
                || member.vhdl) {
                continue;
            }
            if (member.partition != no_slot
                && member.partition < dissolved_.size()
                && dissolved_[member.partition]) {
                // A member gated since the foreign write runs only when due.
                dissolved_[member.partition]->due[member.position] = 1U;
            }
            schedule(it->second);
            woken = true;
        }
    }
    if (woken && !in_activation_) {
        impl_.queue_next_delta(host_process_,
            SignalChangeOrigin { ProcessSchedulingDomain::systemverilog,
                SchedulerPhase::active });
    }
}

void Interpreter::Impl::StaticKernel::note_external_write(const SignalId signal)
{
    if (signal >= slot_of_signal_.size()) {
        return;
    }
    if (const auto input = input_of_signal_[signal]; input != no_slot) {
        auto& state = inputs_[input];
        // The host commits a foreign value or force: scan it from now on,
        // and wake its readers only when the host commits.
        if (std::exchange(state.unwritten, false)) {
            written_inputs_.insert(
                std::ranges::lower_bound(written_inputs_, input), input);
        }
        state.sole_writer = false;
    }
    // A host commit to a kernel-owned signal lands in its slot.
    impl_.static_kernel_import_enabled = true;
    if (const auto family = family_of_signal_[signal]; family != no_slot) {
        for (const auto& leaf : families_[family].leaves) {
            pending_revivals_.push_back(leaf.slot);
            dissolve_writers(leaf.slot);
        }
    } else if (slot_of_signal_[signal] != no_slot) {
        pending_revivals_.push_back(slot_of_signal_[signal]);
        dissolve_writers(slot_of_signal_[signal]);
    }
    open_boundary();
}

void Interpreter::Impl::StaticKernel::dissolve_writers(const std::uint32_t slot)
{
    // A partition pass runs every member, so a member whose inputs did not
    // change would overwrite the foreign value before anything it is
    // sensitive to changes (IEEE 1800-2023 38.34, 9.2.2.2): the members
    // that write the slot run only when due from now on.
    if (partitions_.empty()) {
        return;
    }
    if (dissolve_checked_.empty()) {
        dissolve_checked_.assign(slots_.size(), 0U);
    }
    if (std::exchange(dissolve_checked_[slot], 1U) != 0U
        || slots_[slot].writers.empty()) {
        return;
    }
    if (member_of_process_.empty()) {
        member_of_process_.reserve(members_.size());
        for (std::uint32_t member = 0U; member < members_.size(); ++member) {
            member_of_process_.emplace_back(members_[member].process, member);
        }
        std::ranges::sort(member_of_process_);
    }
    for (const auto& writer : slots_[slot].writers) {
        for (auto it = std::ranges::lower_bound(member_of_process_,
                 std::pair { writer.process, std::uint32_t { 0U } });
             it != member_of_process_.end() && it->first == writer.process; ++it) {
            if (members_[it->second].partition != no_slot) {
                dissolve_member(it->second);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::dissolve_member(const std::uint32_t member)
{
    const auto partition = members_[member].partition;
    const auto position = members_[member].position;
    auto& state = partitions_[partition];
    if (dissolved_.size() < partitions_.size()) {
        dissolved_.resize(partitions_.size());
    }
    auto& dissolved = dissolved_[partition];
    if (!dissolved) {
        // Each member's sensitivity, by position: slot readers, then inputs.
        dissolved = std::make_unique<DissolvedPartition>();
        const auto count = static_cast<std::uint32_t>(state.members.size());
        std::vector<std::vector<Reader>> by_position(count);
        for (std::size_t index = 0U; index < partition_readers_.size(); ++index) {
            const auto& reader = partition_readers_[index];
            if (const auto& reading = members_[reader.member];
                reading.partition == partition) {
                by_position[reading.position].push_back(
                    { partition_reader_slots_[index], reader.offset, reader.width });
            }
        }
        for (std::uint32_t input = 0U; input < inputs_.size(); ++input) {
            for (const auto& reader : inputs_[input].readers) {
                if (const auto& reading = members_[reader.member];
                    reading.partition == partition) {
                    by_position[reading.position].push_back(
                        { input | partition_tag, reader.offset, reader.width });
                }
            }
        }
        dissolved->begin.reserve(count + 1U);
        for (const auto& readers : by_position) {
            dissolved->begin.push_back(
                static_cast<std::uint32_t>(dissolved->readers.size()));
            dissolved->readers.insert(
                dissolved->readers.end(), readers.begin(), readers.end());
        }
        dissolved->begin.push_back(static_cast<std::uint32_t>(dissolved->readers.size()));
        dissolved->seen.resize(dissolved->readers.size());
        dissolved->due.assign(count, 0U);
        dissolved->gated.assign(count, 0U);
    }
    if (dissolved->gated[position] != 0U) {
        return;
    }
    if (scratch().running_partition == partition) {
        // run_partition gates it once the pass ends.
        if (std::ranges::find(pending_dissolves_, member) == pending_dissolves_.end()) {
            pending_dissolves_.push_back(member);
        }
        return;
    }
    dissolved->gated[position] = 1U;
    for (auto index = dissolved->begin[position]; index < dissolved->begin[position + 1U];
         ++index) {
        const auto source = dissolved->readers[index].member;
        dissolved->seen[index] = (source & partition_tag) != 0U
            ? inputs_[source & ~partition_tag].cached
            : slot_value(source);
    }
    // A queued partition may hold a change the member has not seen.
    dissolved->due[position] = partition_queued_[partition];
    // The member's mark skips to the next member's unless it is due. A
    // load forwarded from one of its stores reads the arena again: the
    // register is stale when the member does not run. The template gets
    // the same changes at the same instructions (bindings for slots and
    // marks); its store of the slot names the load's binding.
    auto& code = state.program.code;
    const auto size = static_cast<std::uint32_t>(code.size());
    std::uint32_t begin = size;
    for (std::uint32_t at = 0U; at < size; ++at) {
        if (code[at].op == KOp::mark && code[at].d == position) {
            begin = at;
            break;
        }
    }
    if (begin == size) {
        throw std::logic_error("static kernel partition member has no mark");
    }
    auto end = begin + 1U;
    while (end < size && code[end].op != KOp::mark) {
        ++end;
    }
    const auto gate = [&](CompiledBody& body, const bool instance) {
        body.code[begin].sub = 1U;
        body.code[begin].aux = end;
        for (std::size_t at = 0U; at + 1U < state.forwarded.size(); at += 2U) {
            auto& load = body.code[state.forwarded[at]];
            const auto offset = state.forwarded[at + 1U];
            if (load.op != KOp::copy) {
                continue;
            }
            for (auto store = begin; store < end; ++store) {
                const auto& written = code[store];
                if (written.op == KOp::store_slot && written.sub < 2U
                    && written.x == load.x
                    && slots_[written.d].offset == offset) {
                    load.op = KOp::load_slot;
                    load.x = instance ? offset : body.code[store].d;
                    break;
                }
            }
        }
    };
    auto& native = state.native;
    if (native.program != nullptr && codegen_ != nullptr) {
        auto body = std::make_unique<CompiledBody>(*native.program);
        gate(*body, false);
        const auto found = std::ranges::find_if(templates_,
            [&](const auto& entry) { return entry.get() == native.program; });
        auto derived = template_codes_[static_cast<std::size_t>(found - templates_.begin())];
        derived.body = body.get();
        derived.two_state = false;
        derived.resume_points = nullptr;
        templates_.push_back(std::move(body));
        template_codes_.push_back(derived);
        const auto entries = codegen_->compile(
            std::span<const StaticKernelTemplate> { &derived, 1U }, native_helpers_);
        if (native.lazy_template != no_slot) {
            std::erase(lazy_templates_[native.lazy_template].units, &native);
            native.lazy_template = no_slot;
        }
        if (native.full_template != no_slot) {
            std::erase(full_templates_[native.full_template].units, &native);
            native.full_template = no_slot;
        }
        native.program = derived.body;
        native.entry = entries.front();
        native.two_state = false;
        native.full_entry = nullptr;
        invalidate_program_sites();
    }
    // The instance program last: gate() reads its stores.
    gate(state.program, true);
    // The member's gate reads kernel state: the partition runs on the
    // leader.
    if (const auto unit = members_.size() + partition; unit < unit_parallel_.size()) {
        unit_parallel_[unit] = 0U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_member_due(
    StaticKernelNativeFrame* frame, const std::uint32_t position)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::member_due);
    try {
        return kernel.dissolved_member_due(kernel.scratch().running_partition, position)
            ? 1U : 0U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 0U;
    }
}

bool Interpreter::Impl::StaticKernel::dissolved_member_due(
    const std::uint32_t partition, const std::uint32_t position)
{
    auto& dissolved = *dissolved_[partition];
    bool due = std::exchange(dissolved.due[position], 0U) != 0U;
    for (auto index = dissolved.begin[position]; index < dissolved.begin[position + 1U];
         ++index) {
        const auto& reader = dissolved.readers[index];
        auto now = (reader.member & partition_tag) != 0U
            ? inputs_[reader.member & ~partition_tag].cached
            : slot_value(reader.member);
        auto& seen = dissolved.seen[index];
        if (!due) {
            due = now.width() != seen.width()
                || reader.offset + reader.width > now.width()
                || packed_range_differs(seen, now, reader.offset,
                    reader.width == 0U ? static_cast<std::uint32_t>(now.width())
                                       : reader.width,
                    vhdl_);
        }
        seen = std::move(now);
    }
    if (!dissolved.retired.empty() && dissolved.retired[position] != 0U) {
        // split_gate_delay moved the member out of the pass: when its inputs
        // change it runs as a member of its own, at the level after the
        // partition's.
        if (due) {
            schedule(partitions_[partition].members[position]);
        }
        return false;
    }
    return due;
}

void Interpreter::Impl::StaticKernel::apply_watches()
{
    if (pending_watches_.empty() && pending_revivals_.empty()
        && !boundary_requested_) {
        return;
    }
    const auto requested = std::exchange(pending_watches_, { });
    if (!requested.empty() && !std::exchange(watch_writes_, true)) {
        // An observer hears each write of an output (note_debug_write); a
        // worker lane's writes reach the leader only as the value its batch
        // leaves, so every unit runs on the leader from now on.
        std::ranges::fill(unit_parallel_, std::uint8_t { 0U });
        // Every frame's watch_writes from now on (refresh_environment).
        environment_revision_ = stale_environment;
    }
    std::vector<std::uint32_t> watched;
    // Every slot an observer watches, outputs too: their writers get code
    // with the observer hooks (observe_units).
    watched_slot_.resize(slots_.size(), 0U);
    for (const auto signal : requested) {
        if (signal >= slot_of_signal_.size()) {
            continue;
        }
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            for (const auto& leaf : families_[family].leaves) {
                watched.push_back(leaf.slot);
                watched_slot_[leaf.slot] = 1U;
            }
        } else if (slot_of_signal_[signal] != no_slot) {
            auto slot = slot_of_signal_[signal];
            watched_slot_[slot] = 1U;
            // A split formal's host copy follows its actual's: the actual is
            // watched (a chain of formals leads back to the resolved one).
            for (bool followed = true; followed
                 && slots_[slot].driving_slot != no_slot;) {
                followed = false;
                for (const auto& wire : wires_) {
                    if (wire.target == slot
                        && wire.target_source
                            == std::numeric_limits<std::uint32_t>::max()) {
                        slot = wire.source;
                        followed = true;
                        break;
                    }
                }
            }
            watched.push_back(slot);
            watched_slot_[slot] = 1U;
        }
    }
    std::erase_if(watched, [&](const std::uint32_t slot) { return slots_[slot].output; });
    // Outputs and foreign writes are host deltas: the kernel no longer runs
    // delta rounds, or time steps, the host does not see.
    if (std::exchange(boundary_requested_, false) || !watched.empty()) {
        boundary_opened_ = true;
        host_boundary_ = true;
        closed_ = false;
        if (std::exchange(collapse_enabled_, false)) {
            for (auto& state : member_schedule_) {
                state.collapse = false;
                state.collapse_level = 0U;
            }
            collapse_buckets_.clear();
            collapse_low_ = 0U;
            member_guard_.clear();
            guard_groups_.clear();
        }
    }
    std::vector<std::uint8_t> unsilenced;
    const auto unsilence = [&](const std::uint32_t index) {
        if (std::exchange(slots_[index].silent, false)) {
            unsilenced.resize(slots_.size(), 0U);
            unsilenced[index] = 1U;
        }
        // Changes take the general path, which also reaches the leader from
        // a domain lane.
        if (2U * index < fast_notify_.size()) {
            fast_notify_[2U * index] = static_kernel_no_fast_notify;
        }
        if (index < slot_logged_.size()) {
            slot_logged_[index] = 1U;
        }
    };
    // Dead logic writing a watched or foreign-written slot runs from now on:
    // its members wake on their inputs (lazy_inputs, their whole
    // sensitivity) as live combinational members do, and so do the dead
    // members writing those.
    auto revivals = std::exchange(pending_revivals_, { });
    revivals.insert(revivals.end(), watched.begin(), watched.end());
    std::vector<std::uint32_t> revive;
    for (const auto slot : revivals) {
        revive.insert(revive.end(), slots_[slot].lazy_writers.begin(),
            slots_[slot].lazy_writers.end());
    }
    bool revived = false;
    while (!revive.empty()) {
        const auto index = revive.back();
        revive.pop_back();
        auto& member = members_[index];
        if (!member.lazy) {
            continue;
        }
        member.lazy = false;
        member.run_at_start = !initialized_
            && member.kind == StaticKernelMemberKind::combinational;
        revived = true;
        for (const auto input : member.lazy_inputs) {
            auto& slot = slots_[input];
            slot.targets.push_back({ index, 0U });
            if (input < slot_notify_.size()) {
                // The slot's targets, this member's last, at the end of the
                // shared table.
                auto& notify = slot_notify_[input];
                const auto begin = static_cast<std::uint32_t>(notify_targets_.size());
                for (auto at = notify.begin; at < notify.end; ++at) {
                    notify_targets_.push_back(notify_targets_[at]);
                }
                notify_targets_.push_back({ index, 0U });
                notify.begin = begin;
                notify.end = static_cast<std::uint32_t>(notify_targets_.size());
            }
            unsilence(input);
            revive.insert(revive.end(), slot.lazy_writers.begin(), slot.lazy_writers.end());
        }
    }
    if (revived && initialized_) {
        // The revived members' values are current before anything reads them.
        ++lazy_epoch_;
        for (const auto slot : revivals) {
            refresh_lazy(slot);
        }
    }
    for (const auto slot : watched) {
        unsilence(slot);
        if (initialized_) {
            // The host's copy is current first, so publication reports only
            // later changes.
            impl_.materialize_static_kernel_signal(slots_[slot].signal);
        }
    }
    if (revived) {
        for (auto& slot : slots_) {
            std::erase_if(slot.lazy_writers, [&](const std::uint32_t member) {
                return !members_[member].lazy;
            });
        }
    }
    for (const auto index : watched) {
        auto& slot = slots_[index];
        slot.output = true;
        slot.published = static_cast<std::uint32_t>(published_.size());
        published_.insert(published_.end(), arena_.begin() + slot.offset,
            arena_.begin() + slot.offset + slot.planes * slot.words);
        if (index < slot_notify_.size()) {
            slot_notify_[index].general = true;
        }
    }
    if (!unsilenced.empty()) {
        // Container element stores test the containers' silent flags.
        for (std::size_t index = 0U; index < container_info_.size(); ++index) {
            auto& info = container_info_[index];
            std::span<const std::uint32_t> element_slots;
            if (info.storage == 1U) {
                element_slots = containers_[index].element_slots;
            } else if (info.storage == 2U) {
                element_slots = std::span { &info.slot, 1U };
            } else {
                continue;
            }
            info.flags = (info.flags & ~12U) | container_store_flags(element_slots);
        }
        respecialize_silent(unsilenced);
    }
    // The watched slots' writers report each write (after the rebinds above).
    observe_units();
}

std::uint32_t Interpreter::Impl::StaticKernel::import_slot(const SignalId signal)
{
    if (signal >= slot_of_signal_.size()) {
        return no_slot;
    }
    // Aggregate proxies have no slot: their leaves are separate owned signals
    // that the host commits (and this hook imports) on their own.
    const auto slot_index = slot_of_signal_[signal];
    if (slot_index == no_slot) {
        return no_slot;
    }
    auto& slot = slots_[slot_index];
    if (!store_slot(slot_index, impl_.logical_signal_value(signal))) {
        // The kernel's own publication arriving (or a write of the value the
        // slot already holds): nothing changed.
        return no_slot;
    }
    const auto size = slot.planes * slot.words;
    if (slot.output) {
        // The host holds this value now; do not publish it back.
        std::copy_n(arena_.begin() + slot.offset, size,
            published_.begin() + slot.published);
    }
    return slot_index;
}

bool Interpreter::Impl::StaticKernel::store_slot(
    const std::uint32_t slot_index, const PackedLogic4& stored)
{
    const auto& slot = slots_[slot_index];
    const auto value = Impl::coerce_value_kind(stored,
        slot.planes == 4U ? ValueKind::logic9 : ValueKind::logic4);
    if (value.width() != slot.width) {
        return false;
    }
    const auto size = slot.planes * slot.words;
    import_before_.assign(arena_.begin() + slot.offset,
        arena_.begin() + slot.offset + size);
    for (std::uint32_t plane = 0U; plane < slot.planes; ++plane) {
        const auto words = value_plane(value, plane);
        for (std::uint32_t word = 0U; word < slot.words; ++word) {
            arena_[slot.offset + plane * slot.words + word]
                = word < words.size() ? words[word] : 0U;
        }
    }
    if (slot.resolved && net_pending(slot) != 0U) {
        // The update phase resolves the next block's value over its sources
        // only where an assignment landed: elsewhere it holds this value.
        std::copy_n(arena_.data() + slot.offset, size,
            arena_.data() + slot.offset + net_block_words(slot));
    }
    return !std::equal(import_before_.begin(), import_before_.end(),
        arena_.begin() + slot.offset);
}

std::uint32_t Interpreter::Impl::StaticKernel::sole_owned_slot(
    const SignalId signal) const
{
    if (signal >= slot_of_signal_.size()
        || family_of_signal_[signal] != no_slot) {
        return no_slot;
    }
    const auto slot_index = slot_of_signal_[signal];
    // An output's value is published to the scheduler, a lazily computed
    // one is the result of its writers: both stay with the host path.
    if (slot_index == no_slot || slots_[slot_index].output
        || !slots_[slot_index].lazy_writers.empty()) {
        return no_slot;
    }
    return slot_index;
}

void Interpreter::Impl::StaticKernel::note_host_transaction(const SignalId signal)
{
    if (!initialized_ || quiet_commit_ || signal >= slot_of_signal_.size()) {
        return;
    }
    const auto slot = slot_of_signal_[signal];
    if (slot != no_slot && slot < slot_history_.size()
        && slot_history_[slot] != no_slot) {
        if (!in_activation_) {
            begin_import_cycle();
        }
        history_transaction(slot, 0U, slots_[slot].width);
    }
}

bool Interpreter::Impl::StaticKernel::deposit_owned(
    const SignalId signal, const PackedLogic4& value)
{
    const auto slot_index = sole_owned_slot(signal);
    if (slot_index == no_slot
        || value.width() != slots_[slot_index].width) {
        return false;
    }
    // A foreign write revives a slot the kernel had silenced and ends the
    // rounds the scheduler does not see (note_external_write).
    pending_revivals_.push_back(slot_index);
    dissolve_writers(slot_index);
    open_boundary();
    // A deposit makes the signal active, whether or not it changes the value
    // (IEEE 1076-2019 14.7.3.1), before the event it may cause.
    note_host_transaction(signal);
    if (!store_slot(slot_index, value)) {
        return true;
    }
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+"
                  << impl_.scheduler.delta() << " deposit "
                  << impl_.get_signal_cold(signal).name << " "
                  << value.to_msb_string() << '\n';
    }
    if (!initialized_) {
        // initialize() evaluates every member from the slots.
        return true;
    }
    {
        // A foreign put is SystemVerilog work: the VHDL work it wakes runs
        // in the next drain's Active region (S16).
        const auto draining = std::exchange(sv_draining_, sv_draining_ || mixed_);
        slot_changed(slot_index, 0U, import_before_.data());
        sv_draining_ = draining;
    }
    if (!in_activation_) {
        // An update event of this time step: its readers run in the
        // kernel's next round (IEEE 1800-2023 4.4.2.2, 38.34).
        impl_.queue_next_delta(host_process_,
            SignalChangeOrigin { ProcessSchedulingDomain::systemverilog,
                SchedulerPhase::active });
    }
    return true;
}

std::optional<PackedLogic4>
Interpreter::Impl::StaticKernel::published_nettype_value(
    const SignalId signal) const
{
    if (signal >= slot_of_signal_.size() || slot_of_signal_[signal] == no_slot) {
        return std::nullopt;
    }
    const auto& slot = slots_[slot_of_signal_[signal]];
    if (!slot.output || slot.published == no_slot
        || !nettype_slot(slot_of_signal_[signal])) {
        return std::nullopt;
    }
    const auto plane = [&](const std::uint32_t index) {
        return std::span<const std::uint64_t> {
            published_.data() + slot.published + index * slot.words, slot.words
        };
    };
    if (slot.planes == 4U) {
        return PackedLogic4::from_logic9_word_planes(slot.width, plane(0U),
            plane(1U), plane(2U), plane(3U));
    }
    return PackedLogic4::from_word_planes(slot.width, plane(0U), plane(1U));
}

std::optional<PackedLogic4> Interpreter::Impl::StaticKernel::owned_value(
    const SignalId signal)
{
    const auto slot_index = sole_owned_slot(signal);
    if (slot_index == no_slot) {
        // An output the running activation changed in the Active region and
        // the host has not heard of yet: the slot is the current value.
        if (signal < slot_of_signal_.size()
            && family_of_signal_[signal] == no_slot
            && slot_of_signal_[signal] != no_slot) {
            const auto& slot = slots_[slot_of_signal_[signal]];
            if (slot.output && slot.output_pending && !slot.publish_nba
                && slot.lazy_writers.empty()) {
                return slot_value(slot_of_signal_[signal]);
            }
        }
        return std::nullopt;
    }
    return slot_value(slot_index);
}

void Interpreter::Impl::StaticKernel::import_host_write(
    const SignalId signal, const SignalChangeOrigin origin)
{
    const auto slot_index = import_slot(signal);
    if (slot_index == no_slot) {
        return;
    }
    if (!initialized_) {
        // Before the first activation every member is evaluated from the
        // slots anyway (initialize()); nothing is waiting to be woken.
        return;
    }
    if (trace_) {
        std::cerr << "fsim-kernel-trace: t=" << impl_.scheduler.now() << "+" << impl_.scheduler.delta()
                  << " import " << impl_.get_signal_cold(signal).name << " "
                  << impl_.logical_signal_value(signal).to_msb_string() << '\n';
    }
    if (!in_activation_) {
        begin_import_cycle();
    }
    {
        // Its VHDL readers wake as an input's do (refresh_input_from_host):
        // a VPI put of a port nothing in the design drives (owned since it
        // is undriven) wakes them before the delta's nonblocking updates.
        const HostWakeScope wakes { *this, signal };
        slot_changed(slot_index, 0U, import_before_.data());
    }
    if (in_activation_) {
        // A hosted process wrote it inside an activation: the running loop
        // settles the members it wakes.
        return;
    }
    // The change is an update event; the members it wakes are evaluation
    // events of the same time step's Active region (IEEE 1800-2023 4.4.2.2,
    // 4.5), so the host process that runs the kernel is queued like any
    // process a signal change wakes. It is a no-op if already queued.
    impl_.queue_next_delta(host_process_, origin);
}

void Interpreter::Impl::StaticKernel::settle_host_write(const SignalId signal)
{
    if (!initialized_) {
        // The first activation takes the slots and inputs as they are.
        return;
    }
    if (signal < impl_.static_kernel_owned_signal.size()
        && impl_.static_kernel_owned_signal[signal] != 0U) {
        const auto slot_index = import_slot(signal);
        if (slot_index != no_slot && slot_index < slot_history_.size()
            && slot_history_[slot_index] != no_slot) {
            history_sync(slot_index);
        }
        return;
    }
    if (signal >= input_of_signal_.size()) {
        return;
    }
    const auto index = input_of_signal_[signal];
    if (index == no_slot) {
        return;
    }
    // The input holds the value and revision a scan would read, so no scan
    // takes the change for an event.
    auto& input = inputs_[index];
    const auto& current = impl_.logical_signal_value(signal);
    input.cached = vhdl_ ? current
                         : Impl::coerce_value_kind(current, ValueKind::logic4);
    input.revision = impl_.signal_value_revisions[signal];
    write_mirror(input);
    if (input.mirror != no_slot && input.mirror < slot_history_.size()
        && slot_history_[input.mirror] != no_slot) {
        history_sync(input.mirror);
    }
}

namespace {

class StaticKernelExecutor final : public ProcessExecutor {
public:
    explicit StaticKernelExecutor(std::function<bool()> activate)
        : activate_(std::move(activate))
    {
    }

    // The host stub has no registers: the kernel's sections hold its state.
    [[nodiscard]] bool run_state_free() const noexcept override { return true; }

    ProcessResumeResult resume(
        ProcessExecutionContext&, InstructionIndex) override
    {
        // The host stub is [WaitSensitivity, Jump 0, Yield, Jump 0].
        return activate_() ? ProcessResumeResult { 2U, 3U }
                           : ProcessResumeResult { 0U, 1U };
    }

private:
    std::function<bool()> activate_;
};

} // namespace

void Interpreter::Impl::materialize_static_kernel_signal(const SignalId signal)
{
    if (!static_kernel) {
        return;
    }
    static_kernel_materializing = true;
    try {
        static_kernel->materialize(signal);
    } catch (...) {
        static_kernel_materializing = false;
        throw;
    }
    static_kernel_materializing = false;
}

void Interpreter::Impl::watch_static_kernel_signals(
    const std::span<const SignalId> watched)
{
    if (static_kernel) {
        static_kernel->watch(watched);
    }
    // Kept for a reset's twin (replay_plan_onto): only the signals not
    // watched before, since a watch lasts for the rest of the run. Every
    // watch is kept, the one a public value reference makes too
    // (expose_signal_value_reference): a watch opens the kernel's host
    // boundary, which the twin's plan has to share, or the restored kernel
    // would run closed under the run's observers.
    if (!replaying_plan) {
        PlanStep step;
        step.kind = PlanStep::Kind::watch_changes;
        step.after_start = started;
        for (const auto signal : watched) {
            if (plan_watched.insert(signal).second) {
                step.signals.push_back(signal);
            }
        }
        if (!step.signals.empty()) {
            plan_journal.push_back(std::move(step));
        }
    }
}

void Interpreter::watch_signal_changes(const std::span<const SignalId> signals)
{
    for (const auto signal : signals) {
        (void)impl_->get_signal(signal);
    }
    impl_->watch_static_kernel_signals(signals);
}

void Interpreter::watch_container_object_changes(
    const ContainerObjectId object)
{
    const auto signals = impl_->container_alias_signals(object);
    if (!signals.empty()) {
        watch_signal_changes(signals);
    }
    impl_->watched_container_objects.insert(object);
    if (impl_->static_kernel) {
        impl_->static_kernel->watch_dynamic_object(object);
    }
}

void Interpreter::watch_signal_transactions(
    const std::span<const SignalId> signals)
{
    watch_signal_changes(signals);
    if (!impl_->replaying_plan) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::watch_transactions;
        step.after_start = impl_->started;
        for (const auto signal : signals) {
            if (impl_->plan_transactions.insert(signal).second) {
                step.signals.push_back(signal);
            }
        }
        if (!step.signals.empty()) {
            impl_->plan_journal.push_back(std::move(step));
        }
    }
    if (impl_->static_kernel) {
        impl_->static_kernel->watch_transactions(signals);
    }
}

bool Interpreter::signal_kernel_owned(const SignalId signal) const noexcept
{
    return signal < impl_->static_kernel_owned_signal.size()
        && impl_->static_kernel_owned_signal[signal] != 0U;
}

std::vector<SimulationTick> Interpreter::pending_times() const
{
    auto times = scheduler().pending_times();
    if (impl_->static_kernel) {
        impl_->static_kernel->append_timer_times(times);
    }
    std::ranges::sort(times);
    times.erase(std::ranges::unique(times).begin(), times.end());
    return times;
}

SimulationTick Interpreter::Impl::current_time() const noexcept
{
    if (static_kernel) {
        if (const auto warped = static_kernel->warped_now()) {
            return *warped;
        }
    }
    return scheduler.now();
}

std::uint64_t Interpreter::Impl::current_delta() const noexcept
{
    // The delta the kernel runs in its warped time step.
    if (static_kernel) {
        if (const auto warped = static_kernel->warped_delta()) {
            return *warped;
        }
        return std::max(scheduler.delta(),
            static_kernel->stopped_warp_delta(scheduler.now()));
    }
    return scheduler.delta();
}

SimulationTick Interpreter::current_time() const noexcept
{
    return impl_->current_time();
}

std::uint64_t Interpreter::current_delta() const noexcept
{
    return impl_->current_delta();
}

void Interpreter::open_external_observation()
{
    if (impl_->static_kernel) {
        impl_->static_kernel->open_boundary();
    }
    if (!impl_->replaying_plan && !impl_->plan_boundary_open) {
        impl_->plan_boundary_open = true;
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::open_boundary;
        step.after_start = impl_->started;
        impl_->plan_journal.push_back(std::move(step));
    }
}

bool Interpreter::Impl::deposit_kernel_owned(
    const SignalId signal, const PackedLogic4& value)
{
    if (!static_kernel || !started
        || signal >= static_kernel_owned_signal.size()
        || static_kernel_owned_signal[signal] == 0U
        || (signal < forced_values.size() && forced_values[signal])
        || switch_network_member(signal)) {
        return false;
    }
    return static_kernel->deposit_owned(
        signal, normalize_signal_value(signal, value));
}

bool Interpreter::deposit_kernel_signal(
    const SignalId signal, const PackedLogic4& value)
{
    const auto delayed_before = foreign_net_delay_before(signal);
    const bool deposited = impl_->deposit_kernel_owned(signal, value);
    if (deposited) {
        foreign_net_delay_after(signal, ForeignNetDelayKind::deposit,
            delayed_before, 0U, value.width());
    }
    return deposited;
}

std::optional<PackedLogic4> Interpreter::kernel_signal_value(
    const SignalId signal) const
{
    auto& impl = *impl_;
    if (!impl.static_kernel || !impl.started
        || signal >= impl.static_kernel_owned_signal.size()
        || impl.static_kernel_owned_signal[signal] == 0U
        || (signal < impl.forced_values.size() && impl.forced_values[signal])) {
        return std::nullopt;
    }
    return impl.static_kernel->owned_value(signal);
}

std::optional<ContainerValue> Interpreter::kernel_container_object_value(
    const ContainerObjectId object) const
{
    auto& impl = *impl_;
    if (!impl.static_kernel || !impl.started) {
        return std::nullopt;
    }
    const auto& target = impl.get_container_object(object);
    if (target.slice_alias
        || (object < impl.container_aggregate_signal_aliases.size()
            && impl.container_aggregate_signal_aliases[object])) {
        return std::nullopt;
    }
    // The host object gives the shape; its elements may be stale.
    ContainerValue value = target.initial_value;
    if (object < impl.container_signal_aliases.size()
        && impl.container_signal_aliases[object]) {
        const auto packed = kernel_signal_value(
            impl.container_signal_aliases[object]->signal);
        if (!packed) {
            return std::nullopt;
        }
        unpack_container_signal_value(value, *packed);
        return value;
    }
    const auto& elements = impl.container_element_signal_aliases.at(object);
    if (std::ranges::any_of(
            elements, [](const auto& alias) { return alias.has_value(); })) {
        if (elements.size() != value.elements.size()) {
            return std::nullopt;
        }
        for (std::size_t ordinal = 0U; ordinal < elements.size(); ++ordinal) {
            auto element = elements[ordinal]
                ? kernel_signal_value(elements[ordinal]->signal)
                : std::nullopt;
            if (!element) {
                return std::nullopt;
            }
            value.elements[ordinal] = std::move(*element);
        }
        return value;
    }
    if (!impl.static_kernel->read_owned_container_object(object, value)) {
        return std::nullopt;
    }
    return value;
}

std::optional<PackedLogic4> Interpreter::kernel_container_object_element(
    const ContainerObjectId object, const std::size_t ordinal) const
{
    auto& impl = *impl_;
    if (!impl.static_kernel || !impl.started) {
        return std::nullopt;
    }
    const auto& target = impl.get_container_object(object);
    if (target.slice_alias
        || (object < impl.container_aggregate_signal_aliases.size()
            && impl.container_aggregate_signal_aliases[object])
        || (object < impl.container_signal_aliases.size()
            && impl.container_signal_aliases[object])
        || std::ranges::any_of(impl.container_element_signal_aliases.at(object),
            [](const auto& alias) { return alias.has_value(); })) {
        return std::nullopt;
    }
    return impl.static_kernel->owned_container_element(object, ordinal);
}

void Interpreter::note_external_signal_write(const SignalId signal)
{
    (void)impl_->get_signal(signal);
    if (impl_->static_kernel) {
        impl_->static_kernel->note_external_write(signal);
    }
    // The first foreign write of a signal revives and dissolves what writes
    // it; a twin needs that plan to have the values of the run it replaces.
    if (!impl_->replaying_plan && impl_->plan_written.insert(signal).second) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::external_write;
        step.after_start = impl_->started;
        step.signals.push_back(signal);
        impl_->plan_journal.push_back(std::move(step));
    }
}

void Interpreter::Impl::import_static_kernel_write(
    const SignalId signal, const SignalChangeOrigin origin)
{
    if (!static_kernel || static_kernel_materializing || static_kernel_publishing
        || signal >= static_kernel_owned_signal.size()
        || static_kernel_owned_signal[signal] == 0U) {
        return;
    }
    static_kernel->import_host_write(signal, origin);
}

void Interpreter::Impl::static_kernel_override_changed(
    const SignalId signal, const SignalChangeOrigin origin)
{
    if (!static_kernel || static_kernel_materializing || static_kernel_publishing
        || signal >= static_kernel_owned_signal.size()
        || static_kernel_owned_signal[signal] == 0U) {
        return;
    }
    static_kernel->override_changed(signal, origin);
}

void Interpreter::rerun_kernel_drivers(const SignalId signal)
{
    if (impl_->static_kernel && impl_->started
        && signal < impl_->static_kernel_owned_signal.size()
        && impl_->static_kernel_owned_signal[signal] != 0U) {
        impl_->static_kernel->rerun_writers(signal);
    }
}

void InterpreterProgramAccess::set_static_kernel_time_warp(
    Interpreter& interpreter, const bool allowed)
{
    auto& impl = *interpreter.impl_;
    if (impl.static_kernel) {
        impl.static_kernel->set_time_warp(allowed);
    }
}

InterpretationCounts InterpreterProgramAccess::interpretation_counts(
    const Interpreter& interpreter)
{
    const auto& impl = *interpreter.impl_;
    auto counts = impl.static_kernel ? impl.static_kernel->interpretation_counts()
                                     : InterpretationCounts { };
    counts.executes = impl.interpreted_executes;
    counts.constant_drivers = impl.constant_driver_executes;
    for (const auto& [process, count] : impl.interpreted_programs) {
        counts.executed_programs.emplace_back(
            std::string { impl.processes.program_view(process).name() }, count);
    }
    for (std::size_t id { }; id < impl.subprograms.size(); ++id) {
        if (!impl.subprograms[id]) {
            continue;
        }
        const auto operations = impl.subprograms[id]->operations.size();
        ++counts.subprogram_programs;
        counts.subprogram_operations += operations;
        if (id < impl.invoked_subprogram_programs.size()
            && impl.invoked_subprogram_programs[id] != 0U) {
            ++counts.invoked_subprogram_programs;
            counts.invoked_subprogram_operations += operations;
        }
    }
    return counts;
}

void InterpreterProgramAccess::install_static_kernel(
    Interpreter& interpreter, StaticKernelRuntimeSpec spec)
{
    auto& impl = *interpreter.impl_;
    if (impl.started) {
        throw std::logic_error(
            "the static kernel must be installed before simulation starts");
    }
    if (impl.static_kernel) {
        throw std::logic_error("a static kernel is already installed");
    }
    if (impl.fusion_dormant_process.size() != impl.processes.size()) {
        impl.fusion_dormant_process.assign(impl.processes.size(), 0U);
    }
    // The host was added with its stub in place of the host member's
    // program: the histories that member's sampled reads need are
    // registered from its original.
    impl.record_sampled_dependencies(ProcessProgramView { spec.host_original });
    for (const auto& member : spec.members) {
        if (member.process >= impl.processes.size()) {
            throw std::out_of_range("static kernel member is not installed");
        }
        // Members never run on the scheduler; the host is driven by the
        // kernel executor rather than a native process executor.
        // 1 marks an inert member (no sensitivity, never initialized or
        // final on the host); 2 the host, which runs the kernel.
        impl.fusion_dormant_process[member.process]
            = member.process == spec.host ? 2U : 1U;
        // Installed without their sensitivity, members still drive the
        // signals the host's time-zero start treats as settling.
        if (!member.sensitivity.empty()) {
            if (impl.static_kernel_event_driven_process.size()
                != impl.processes.size()) {
                impl.static_kernel_event_driven_process.assign(
                    impl.processes.size(), 0U);
            }
            impl.static_kernel_event_driven_process[member.process] = 1U;
        }
    }
    impl.static_kernel_import_enabled = spec.import_host_writes;
    impl.static_kernel_owned_signal.assign(impl.signals.size(), 0U);
    for (const auto signal : spec.owned_signals) {
        if (signal >= impl.signals.size()) {
            throw std::out_of_range("static kernel signal is not declared");
        }
        impl.static_kernel_owned_signal[signal] = 1U;
    }
    for (const auto& family : spec.families) {
        if (family.proxy >= impl.signals.size()) {
            throw std::out_of_range("static kernel proxy is not declared");
        }
        impl.static_kernel_owned_signal[family.proxy] = 1U;
    }
    const auto host = spec.host;
    auto kernel = std::make_shared<Interpreter::Impl::StaticKernel>(
        impl, std::move(spec));
    impl.static_kernel = kernel;
    for (const auto object : impl.watched_container_objects) {
        kernel->watch_dynamic_object(object);
    }
    interpreter.set_process_executor(host,
        std::make_unique<StaticKernelExecutor>(
            [kernel = std::move(kernel)] { return kernel->activate(); }));
}

namespace {

/// Calls visit(signal) for each signal an operation reads or waits on: the
/// ones a graft renames when a load reads a delayed copy of a net.
template <typename Visit>
void visit_read_signals(Operation& operation, Visit&& visit)
{
    visit_operation([&](auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, ReadSignal>) {
            visit(op.signal);
            if (op.clock) {
                visit(*op.clock);
            }
            if (op.gate) {
                visit(*op.gate);
            }
        } else if constexpr (std::is_same_v<T, WaitOn>
            || std::is_same_v<T, InvokeSubprogram>) {
            // An invocation's signals bind a contextual program's slots,
            // which it reads (REPLAN R3: in formals only).
            for (auto& signal : op.signals) {
                visit(signal);
            }
        } else if constexpr (std::is_same_v<T, SignalEvent>
            || std::is_same_v<T, SignalLastValue>
            || std::is_same_v<T, SignalLastEvent>
            || std::is_same_v<T, SignalActive>
            || std::is_same_v<T, SignalLastActive>
            || std::is_same_v<T, SignalDriving>
            || std::is_same_v<T, SignalDrivingValue>) {
            visit(op.signal);
        }
    }, operation);
}

} // namespace

ReplanResult Interpreter::Impl::StaticKernel::replan_at_safe_point(
    const ReplanRequest& request)
{
    switch (request.kind) {
    case ReplanRequest::Kind::graft_net_delay:
        return graft_net_delay(request.graft);
    case ReplanRequest::Kind::split_gate_delay:
        return split_gate_delay(request.gate_process, request.gate_program,
            request.gate_dry_run);
    }
    return { false, "unknown kernel re-plan" };
}

const Process* Interpreter::Impl::StaticKernel::sensitive_program(
    const ProcessId process)
{
    if (const auto found = sensitive_programs_.find(process);
        found != sensitive_programs_.end()) {
        return &found->second;
    }
    if (is_host(process) || process >= impl_.processes.size()) {
        return nullptr;
    }
    std::uint32_t member = no_slot;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (members_[index].process == process) {
            member = index;
            break;
        }
    }
    const auto& base = impl_.processes.public_program(process);
    if (member == no_slot || !base.static_sensitivity.empty()) {
        return nullptr;
    }
    // The members' sensitivity lives in the slots' readers, targets and
    // edges, the partitions' readers and the inputs'; a behavioral member
    // keeps its list.
    std::vector<Sensitivity> list = members_[member].wait_sensitivity;
    const auto in_group = [&](const std::uint32_t id) {
        if ((id & dispatch_group_tag) == 0U) {
            return id == member;
        }
        const auto& members = dispatch_groups_[id & ~dispatch_group_tag].members;
        return std::ranges::find(members, member) != members.end();
    };
    const bool partitioned = members_[member].partition != no_slot;
    for (const auto& slot : slots_) {
        if (!partitioned) {
            for (const auto& target : slot.targets) {
                if ((target.id & partition_tag) == 0U && target.id == member) {
                    list.push_back({ slot.signal, EdgeKind::any, 0U, 0U });
                }
            }
            for (const auto& reader : slot.readers) {
                if (reader.member == member) {
                    list.push_back({ slot.signal, EdgeKind::any, reader.offset,
                        reader.width });
                }
            }
        }
        for (const auto& edge : slot.edges) {
            if (in_group(edge.member)) {
                list.push_back({ slot.signal, edge.edge, 0U, 0U });
            }
        }
    }
    if (partitioned) {
        for (std::size_t index = 0U; index < partition_readers_.size(); ++index) {
            if (partition_readers_[index].member == member) {
                list.push_back({ slots_[partition_reader_slots_[index]].signal,
                    EdgeKind::any, partition_readers_[index].offset,
                    partition_readers_[index].width });
            }
        }
    }
    for (const auto& input : inputs_) {
        for (const auto& reader : input.readers) {
            if (reader.member == member) {
                list.push_back({ input.signal, EdgeKind::any, reader.offset,
                    reader.width });
            }
        }
        for (const auto& edge : input.edges) {
            if (in_group(edge.member)) {
                list.push_back({ input.signal, edge.edge, 0U, 0U });
            }
        }
    }
    if (list.empty()) {
        return nullptr;
    }
    auto restored = base;
    restored.static_sensitivity = std::move(list);
    return &sensitive_programs_.emplace(process, std::move(restored)).first->second;
}

void Interpreter::Impl::StaticKernel::unsilence_slots(
    const std::vector<std::uint32_t>& slots)
{
    std::vector<std::uint8_t> unsilenced;
    for (const auto index : slots) {
        if (std::exchange(slots_[index].silent, false)) {
            unsilenced.resize(slots_.size(), 0U);
            unsilenced[index] = 1U;
        }
        // Changes take the general path, which also reaches the leader from
        // a domain lane.
        if (2U * index < fast_notify_.size()) {
            fast_notify_[2U * index] = static_kernel_no_fast_notify;
        }
        if (index < slot_logged_.size()) {
            slot_logged_[index] = 1U;
        }
    }
    if (unsilenced.empty()) {
        return;
    }
    // Container element stores test the containers' silent flags.
    for (std::size_t index = 0U; index < container_info_.size(); ++index) {
        auto& info = container_info_[index];
        std::span<const std::uint32_t> element_slots;
        if (info.storage == 1U) {
            element_slots = containers_[index].element_slots;
        } else if (info.storage == 2U) {
            element_slots = std::span { &info.slot, 1U };
        } else {
            continue;
        }
        info.flags = (info.flags & ~12U) | container_store_flags(element_slots);
    }
    respecialize_silent(unsilenced);
}

void Interpreter::Impl::StaticKernel::graft_move_loads(const GraftCopy& copy,
    std::vector<std::uint32_t>& groups)
{
    const auto net = copy.net_slot;
    const auto to = copy.copy_slot;
    const auto moved = [&](const std::uint32_t member) {
        return std::ranges::binary_search(copy.loads, member);
    };
    // The loads' operations read the copy, and their waits name it.
    bool waits = false;
    for (const auto load : copy.loads) {
        auto& member = members_[load];
        for (auto& operation : member.edit_operations()) {
            visit_read_signals(operation, signal_field_rewrite([&](SignalId& signal) {
                if (signal == copy.net_signal) {
                    signal = copy.copy_signal;
                }
            }));
            if (const auto* wait = operation_get_if<WaitOn>(&operation)) {
                const auto ids = signal_ids(wait->signals);
                waits = waits
                    || std::ranges::find(ids, copy.copy_signal) != ids.end();
            }
        }
        // The operations are no longer the program's shared body.
        member.body_identity = nullptr;
        for (auto& entry : member.wait_sensitivity) {
            if (entry.signal == copy.net_signal) {
                entry.signal = copy.copy_signal;
            }
            waits = waits || entry.signal == copy.copy_signal;
        }
    }
    // Partition members: their readers of the net, and what the partition's
    // whole-slot target of the net still stands for.
    struct Reach {
        std::optional<std::uint32_t> kept;
        std::optional<std::uint32_t> moved;
        bool touched { };
    };
    std::map<std::uint32_t, Reach> reach;
    for (std::size_t index = 0U; index < partition_readers_.size(); ++index) {
        if (partition_reader_slots_[index] != net) {
            continue;
        }
        const auto& reader = partition_readers_[index];
        const auto& reading = members_[reader.member];
        const auto owner = reading.partition != no_slot ? reading.partition
                                                         : reading.retired_partition;
        auto& entry = reach[owner];
        const bool moving = moved(reader.member);
        if (moving) {
            partition_reader_slots_[index] = to;
            entry.touched = true;
        }
        if (reader.width == 0U) {
            auto& least = moving ? entry.moved : entry.kept;
            least = std::min(least.value_or(reading.position), reading.position);
        }
    }
    // Whole-slot targets.
    std::vector<ScheduleTarget> kept_targets;
    for (const auto& target : slots_[net].targets) {
        if ((target.id & partition_tag) != 0U) {
            const auto found = reach.find(target.id & ~partition_tag);
            if (found != reach.end() && found->second.touched) {
                if (found->second.kept) {
                    kept_targets.push_back({ target.id, *found->second.kept });
                }
                if (found->second.moved) {
                    slots_[to].targets.push_back({ target.id, *found->second.moved });
                }
                continue;
            }
        } else if (moved(target.id)) {
            slots_[to].targets.push_back(target);
            continue;
        }
        kept_targets.push_back(target);
    }
    slots_[net].targets = std::move(kept_targets);
    // Ranged readers.
    std::vector<Reader> kept_ranged;
    std::vector<Reader> moved_ranged;
    for (const auto& reader : slots_[net].readers) {
        (moved(reader.member) ? moved_ranged : kept_ranged).push_back(reader);
    }
    group_ranged_readers(slots_[net], std::move(kept_ranged));
    group_ranged_readers(slots_[to], std::move(moved_ranged));
    // Members that run on their own edges.
    std::vector<EdgeReader> kept_edges;
    for (const auto& edge : slots_[net].edges) {
        if ((edge.member & dispatch_group_tag) == 0U && moved(edge.member)) {
            slots_[to].edges.push_back(edge);
        } else {
            kept_edges.push_back(edge);
        }
    }
    slots_[net].edges = std::move(kept_edges);
    // Dispatch groups: members with the same edge sensitivities. The members
    // that move leave their group for a group of their own (or plain edges);
    // a group that moves whole follows.
    struct Site {
        bool input { };
        std::uint32_t list { };
        EdgeKind edge { };
    };
    const auto list_of = [&](const bool input, const std::uint32_t list)
        -> std::vector<EdgeReader>& {
        return input ? inputs_[list].edges : slots_[list].edges;
    };
    const auto group_count = static_cast<std::uint32_t>(dispatch_groups_.size());
    for (std::uint32_t id = 0U; id < group_count; ++id) {
        std::vector<std::uint32_t> leaving;
        std::vector<std::uint32_t> staying;
        for (const auto member : dispatch_groups_[id].members) {
            (moved(member) ? leaving : staying).push_back(member);
        }
        if (leaving.empty()) {
            continue;
        }
        const bool fused = dispatch_groups_[id].fused;
        const auto tagged = id | dispatch_group_tag;
        std::vector<Site> sites;
        for (std::uint32_t list = 0U; list < slots_.size(); ++list) {
            for (const auto& edge : slots_[list].edges) {
                if (edge.member == tagged) {
                    sites.push_back({ false, list, edge.edge });
                }
            }
        }
        for (std::uint32_t list = 0U; list < inputs_.size(); ++list) {
            for (const auto& edge : inputs_[list].edges) {
                if (edge.member == tagged) {
                    sites.push_back({ true, list, edge.edge });
                }
            }
        }
        const auto forget = [&](const Site& site) {
            std::erase_if(list_of(site.input, site.list),
                [&](const EdgeReader& edge) {
                    return edge.member == tagged && edge.edge == site.edge;
                });
        };
        const auto onto = [&](const Site& site) -> std::vector<EdgeReader>& {
            return list_of(site.input, !site.input && site.list == net ? to : site.list);
        };
        groups.push_back(id);
        if (staying.empty()) {
            // The group's reads of the net move to the copy.
            for (const auto& site : sites) {
                if (!site.input && site.list == net) {
                    forget(site);
                    onto(site).push_back({ tagged, site.edge });
                }
            }
            continue;
        }
        if (leaving.size() >= 2U) {
            const auto fresh = static_cast<std::uint32_t>(dispatch_groups_.size());
            dispatch_groups_.emplace_back();
            dispatch_groups_.back().members = leaving;
            dispatch_groups_.back().fused = fused;
            for (const auto& site : sites) {
                onto(site).push_back({ fresh | dispatch_group_tag, site.edge });
            }
            groups.push_back(fresh);
        } else {
            for (const auto& site : sites) {
                onto(site).push_back({ leaving.front(), site.edge });
            }
        }
        dispatch_groups_[id].members = staying;
        if (staying.size() == 1U) {
            // A group of one member is plain edges.
            for (const auto& site : sites) {
                forget(site);
                list_of(site.input, site.list).push_back({ staying.front(), site.edge });
            }
            dispatch_groups_[id].members.clear();
            dispatch_groups_[id].fused = false;
        }
    }
    // Gated partition members: the sensitivity they are gated on.
    for (std::uint32_t partition = 0U; partition < dissolved_.size(); ++partition) {
        auto& dissolved = dissolved_[partition];
        if (!dissolved) {
            continue;
        }
        for (const auto load : copy.loads) {
            const auto& member = members_[load];
            if (member.partition != partition && member.retired_partition != partition) {
                continue;
            }
            for (auto index = dissolved->begin[member.position];
                 index < dissolved->begin[member.position + 1U]; ++index) {
                if (dissolved->readers[index].member == net) {
                    dissolved->readers[index].member = to;
                    dissolved->seen[index] = slot_value(to);
                }
            }
        }
    }
    // Threads that wait on the net: their wait follows the loads to the copy
    // (same epoch).
    if (net < slot_waiters_.size()) {
        std::vector<Waiter> kept;
        for (const auto& waiter : slot_waiters_[net]) {
            if (waiter.thread < threads_.size() && moved(threads_[waiter.thread].member)) {
                slot_waiters_[to].push_back(waiter);
                waits = true;
            } else {
                kept.push_back(waiter);
            }
        }
        slot_waiters_[net] = std::move(kept);
    }
    if (waits) {
        slot_waitable_.resize(slots_.size(), 0U);
        slot_waitable_[to] = 1U;
        slot_wait_seen_.resize(slots_.size(), Logic4::x);
        slot_wait_seen_[to] = slot_edge_bit(to);
        slot_waiters_.resize(slots_.size());
    }
}

ReplanResult Interpreter::Impl::StaticKernel::graft_net_delay(const NetDelayGraft& graft)
{
    const auto refuse = [](std::string reason) {
        return ReplanResult { false, std::move(reason) };
    };
    if (graft.signals.empty() || graft.processes.empty()) {
        return refuse("the graft adds no delayed copy or no driver");
    }
    // A debugger plan keeps the net a kernel slot (its debug points stay at
    // their positions: the members' operations are rewritten in place).
    if (vhdl_ && !mixed_) {
        return refuse("a VHDL kernel keeps the kernel's plan");
    }
    if (activating_ || worker_lane_ != nullptr
        || (!impl_.replaying_plan && !impl_.restoring_plan
            && (queued_count_ != 0U || !triggered_.empty()))
        || !pending_dissolves_.empty() || committing_round_) {
        return refuse("the kernel is not at a safe point");
    }
    const auto first_signal = static_cast<SignalId>(impl_.signals.size());
    const auto first_process = static_cast<ProcessId>(impl_.processes.size());
    for (std::size_t index = 0U; index < graft.processes.size(); ++index) {
        if (graft.processes[index].id != first_process + index) {
            return refuse("the graft's process ids do not follow the run's");
        }
    }
    // Each added process is the driver of one delayed copy: it reads the net
    // (ReadSignal), may select bits, writes the copy (WriteNetDelay, or a
    // WriteUpdateSlice of a run without delay) and waits on the net.
    struct Driver {
        SignalId net { };
        SignalId copy { };
        std::uint32_t wait { };
        bool net_delay { };
        bool active_update { };
    };
    std::vector<Driver> drivers(graft.processes.size());
    for (std::size_t index = 0U; index < drivers.size(); ++index) {
        const auto& process = graft.processes[index];
        auto& driver = drivers[index];
        const auto count = process.operations.size();
        bool has_net = false;
        bool has_copy = false;
        std::optional<std::size_t> wait;
        bool fits = process.scheduling_domain == ProcessSchedulingDomain::systemverilog
            && count >= 3U;
        for (std::size_t at = 0U; fits && at < count; ++at) {
            auto operation = process.operations.expanded(at);
            fits = visit_operation([&](auto& op) -> bool {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    if (op.clock || op.gate || (has_net && driver.net != op.signal.id())) {
                        return false;
                    }
                    driver.net = op.signal.id();
                    has_net = true;
                    return true;
                } else if constexpr (std::is_same_v<T, WriteNetDelay>
                    || std::is_same_v<T, WriteUpdateSlice>) {
                    if constexpr (std::is_same_v<T, WriteNetDelay>) {
                        driver.net_delay = true;
                    } else {
                        driver.active_update = driver.active_update
                            || op.domain == SignalUpdateDomain::systemverilog_active;
                    }
                    if (has_copy && driver.copy != op.signal.id()) {
                        return false;
                    }
                    driver.copy = op.signal.id();
                    has_copy = true;
                    return true;
                } else if constexpr (std::is_same_v<T, WaitSensitivity>) {
                    if (wait) {
                        return false;
                    }
                    wait = at;
                    return true;
                } else if constexpr (std::is_same_v<T, Jump>) {
                    return at + 1U == count && op.target == 0U;
                } else if constexpr (std::is_same_v<T, Extract>) {
                    return true;
                } else {
                    return false;
                }
            }, operation);
        }
        fits = fits && wait && *wait + 2U == count && has_net && has_copy
            && driver.net < first_signal && driver.copy >= first_signal
            && driver.copy - first_signal < graft.signals.size()
            && process.static_sensitivity.size() == 1U
            && process.static_sensitivity.front().signal == driver.net
            && process.static_sensitivity.front().edge == EdgeKind::any
            && process.static_sensitivity.front().offset == 0U
            && process.static_sensitivity.front().width == 0U
            && std::ranges::all_of(process.register_value_kinds,
                [](const ValueKind kind) { return kind == ValueKind::logic4; });
        if (!fits) {
            return refuse("a copy's driver is not a net delay driver the kernel can add");
        }
        driver.wait = static_cast<std::uint32_t>(*wait);
    }
    const auto member_base = static_cast<std::uint32_t>(members_.size());
    std::vector<GraftCopy> copies;
    for (std::size_t each = 0U; each < graft.signals.size(); ++each) {
        GraftCopy copy;
        copy.copy_signal = first_signal + static_cast<SignalId>(each);
        bool driven = false;
        for (std::size_t index = 0U; index < drivers.size(); ++index) {
            if (drivers[index].copy != copy.copy_signal) {
                continue;
            }
            if (driven && copy.net_signal != drivers[index].net) {
                return refuse("the drivers of a copy follow different nets");
            }
            driven = true;
            copy.net_signal = drivers[index].net;
            copy.drivers.push_back(member_base + static_cast<std::uint32_t>(index));
        }
        if (!driven) {
            return refuse("a delayed copy has no driver");
        }
        if (copy.net_signal >= slot_of_signal_.size()
            || slot_of_signal_[copy.net_signal] == no_slot
            || family_of_signal_[copy.net_signal] != no_slot) {
            return refuse("the net is not a plain slot of the kernel");
        }
        copy.net_slot = slot_of_signal_[copy.net_signal];
        // Dead logic writing the net ends the way a foreign write ends it
        // (apply_watches, as split_gate_delay does): its writers run on
        // their inputs from now on, so the copy follows the net.
        if (!slots_[copy.net_slot].lazy_writers.empty()) {
            pending_revivals_.push_back(copy.net_slot);
            open_boundary();
        }
        const auto& net = slots_[copy.net_slot];
        if (net.planes != 2U || net.mirror || !net.lazy_writers.empty()
            || static_cast<std::uint32_t>(graft.signals[each].initial_value.width())
                != net.width) {
            return refuse("the net does not fit a delayed copy");
        }
        copies.push_back(std::move(copy));
    }
    // The load processes: members that read the copy in place of the net.
    std::vector<std::uint32_t> loaded;
    for (const auto& [process_id, rewritten] : graft.rewritten) {
        std::uint32_t found = no_slot;
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            if (members_[index].process == process_id) {
                found = index;
                break;
            }
        }
        if (found == no_slot || is_host(process_id)
            || std::ranges::find(loaded, found) != loaded.end()) {
            return refuse("a load process is not a member of the kernel");
        }
        if (members_[found].lazy) {
            // A dead load runs on its inputs from now on, as the net's
            // writers above.
            for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
                if (std::ranges::find(slots_[slot].lazy_writers, found)
                    != slots_[slot].lazy_writers.end()) {
                    pending_revivals_.push_back(slot);
                }
            }
            open_boundary();
        }
        const auto& member = members_[found];
        if (member.vhdl || member.lazy || member.collapse || member.conversion
            || member.resolver || member.final_block || member.package_startup) {
            return refuse("a load member is a kind the graft does not move");
        }
        loaded.push_back(found);
        for (auto& copy : copies) {
            bool reads_copy = false;
            bool reads_net = false;
            const auto note = [&](const SignalId signal) {
                reads_copy = reads_copy || signal == copy.copy_signal;
                reads_net = reads_net || signal == copy.net_signal;
            };
            for (std::size_t at = 0U; at < rewritten.operations.size(); ++at) {
                auto operation = rewritten.operations.expanded(at);
                visit_read_signals(operation, signal_field_rewrite([&](SignalId& signal) { note(signal); }));
            }
            for (const auto& sensitivity : rewritten.static_sensitivity) {
                note(sensitivity.signal);
            }
            if (reads_copy && reads_net) {
                return refuse("a load process keeps reads of the net");
            }
            if (reads_copy) {
                copy.loads.push_back(found);
            }
        }
    }
    for (auto& copy : copies) {
        std::ranges::sort(copy.loads);
    }

    sensitive_programs_.clear();
    // The graft is taken from here: the run's signal and process tables
    // grow first (the kernel validated the graft above).
    for (std::size_t each = 0U; each < graft.signals.size(); ++each) {
        if (impl_.push_signal_late(graft.signals[each])
            != first_signal + static_cast<SignalId>(each)) {
            throw std::logic_error("static kernel graft: a signal id moved");
        }
    }
    for (const auto& process : graft.processes) {
        impl_.push_process_late(process, true);
    }
    const auto signal_total = impl_.signals.size();
    slot_of_signal_.resize(signal_total, no_slot);
    family_of_signal_.resize(signal_total, no_slot);
    input_of_signal_.resize(signal_total, no_slot);
    mirror_of_signal_.resize(signal_total, no_slot);

    // The copies' slots: the net's value now, the planes of a resolved
    // slot's sources (build_fresh) at that value.
    std::vector<WriterRegion> ordered_writers;
    for (auto& copy : copies) {
        const auto net_slot = copy.net_slot;
        const auto net_offset = slots_[net_slot].offset;
        const auto& signal = impl_.get_signal(copy.copy_signal);
        std::vector<ProcessId> sources;
        bool net_delayed = false;
        for (const auto driver : copy.drivers) {
            sources.push_back(graft.processes[driver - member_base].id);
            net_delayed = net_delayed || drivers[driver - member_base].net_delay;
        }
        Slot slot;
        slot.signal = copy.copy_signal;
        slot.width = slots_[net_slot].width;
        slot.words = slots_[net_slot].words;
        slot.planes = 2U;
        slot.edge_seen = slots_[net_slot].edge_seen;
        slot.resolved = net_delayed && sources.size() > 1U
            && signal.resolution == ResolutionKind::sv_wire
            && signal.value_kind == ValueKind::logic4;
        slot.offset = static_cast<std::uint32_t>(arena_.size());
        arena_.resize(arena_.size() + 2U * slot.words, 0U);
        std::copy_n(arena_.data() + net_offset, 2U * slot.words,
            arena_.data() + slot.offset);
        if (slot.resolved) {
            // Each source drives the net's current value on its own bits and
            // nothing (z) on the others, as an elaboration-time split's
            // drivers do after their first run.
            const auto net_value = slot_value(net_slot);
            for (const auto driver : copy.drivers) {
                const auto& source = graft.processes[driver - member_base];
                PackedLogic4 driven(slot.width, Logic4::z);
                for (const auto& region : source.driver_regions) {
                    if (region.signal != copy.copy_signal) {
                        continue;
                    }
                    const auto begin = region.whole ? 0U : region.offset;
                    const auto end = region.whole
                        ? slot.width
                        : std::min<std::size_t>(slot.width,
                            static_cast<std::size_t>(region.offset)
                                + region.width);
                    for (std::size_t bit = begin; bit < end; ++bit) {
                        driven.set(bit, net_value.get(bit));
                    }
                }
                const auto codes
                    = Impl::coerce_value_kind(driven, ValueKind::logic9);
                const auto process = source.id;
                slot.net_processes.push_back(process);
                const auto base = arena_.size();
                arena_.resize(base + 4U * slot.words, 0U);
                for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                    copy_bits(arena_.data() + base + plane * slot.words, 0U,
                        codes.logic9_plane_words(plane), slot.width);
                }
            }
            // The next block starts as the current one, and the pending
            // flag after it is clear (Slot::net_processes).
            const auto block = arena_.size() - slot.offset;
            arena_.resize(slot.offset + 2U * block + 1U, 0U);
            std::copy_n(arena_.data() + slot.offset, block,
                arena_.data() + slot.offset + block);
        }
        for (const auto driver : copy.drivers) {
            const auto& process = graft.processes[driver - member_base];
            for (const auto& region : process.driver_regions) {
                if (region.signal == copy.copy_signal) {
                    slot.writers.push_back({ process.id,
                        region.whole ? 0U : region.offset,
                        region.whole ? slot.width : region.width });
                }
            }
        }
        classify_writers(slot, ordered_writers);
        copy.copy_slot = static_cast<std::uint32_t>(slots_.size());
        slot_of_signal_[copy.copy_signal] = copy.copy_slot;
        slots_.push_back(std::move(slot));
    }
    const auto slot_total = slots_.size();
    if (!slot_history_.empty()) {
        slot_history_.resize(slot_total, no_slot);
    }
    if (!slot_waitable_.empty()) {
        slot_waitable_.resize(slot_total, 0U);
    }
    if (!slot_wait_seen_.empty()) {
        slot_wait_seen_.resize(slot_total, Logic4::x);
    }
    if (!slot_waiters_.empty()) {
        slot_waiters_.resize(slot_total);
    }
    if (!write_marks_.empty()) {
        write_marks_.resize(slot_total, 0U);
    }
    if (!slot_conversions_.empty()) {
        slot_conversions_.resize(slot_total);
    }
    if (!slot_wires_.empty()) {
        slot_wires_.resize(slot_total, std::pair<std::uint32_t, std::uint32_t> { 0U, 0U });
    }
    if (!dissolve_checked_.empty()) {
        dissolve_checked_.resize(slot_total, 0U);
    }
    if (!slot_override_.empty()) {
        slot_override_.resize(slot_total, 0U);
    }
    if (!profile_slot_change_counts_.empty()) {
        profile_slot_change_counts_.resize(slot_total, 0U);
    }

    // The nets are read by the drivers now: a net that only members of its
    // writer's partition read had silent stores.
    {
        std::vector<std::uint32_t> nets;
        for (const auto& copy : copies) {
            nets.push_back(copy.net_slot);
        }
        unsilence_slots(nets);
    }

    // The drivers: combinational members that wait on the net and write the
    // copy after the delay, one level past the net's writers.
    Operation scratch;
    for (std::size_t index = 0U; index < graft.processes.size(); ++index) {
        const auto& process = graft.processes[index];
        const auto member_index = static_cast<std::uint32_t>(members_.size());
        const ProcessProgramView program = impl_.processes.program_view(process.id);
        Member member;
        member.process = process.id;
        member.kind = StaticKernelMemberKind::combinational;
        member.phase = process_execution_phase(
            program.observed(), program.reactive(), program.postponed());
        member.body_begin = 0U;
        member.prologue_end = 0U;
        member.body_end = drivers[index].wait;
        member.exit_alt = drivers[index].wait + 1U;
        member.partition_key = no_slot;
        const auto stripped = copy_member_operations(program.operations(),
            debug_points_, member.edit_operations(), scratch, member.stripped_origin);
        if (!stripped.empty()) {
            member.body_end = stripped_pc(stripped, member.body_end);
            member.exit_alt = stripped_pc(stripped, member.exit_alt);
        }
        member.body_identity = program.operations().body_identity();
        member.registers.assign(program.register_count(), PackedLogic4 { });
        member.container_registers.assign(
            program.container_register_count(), no_container);
        std::uint32_t level = 0U;
        for (const auto& writer : slots_[slot_of_signal_[drivers[index].net]].writers) {
            for (std::uint32_t other = 0U; other < member_index; ++other) {
                if (members_[other].process == writer.process) {
                    level = std::max(level,
                        (members_[other].partition != no_slot
                                ? partitions_[members_[other].partition].level
                                : members_[other].level)
                            + 1U);
                }
            }
        }
        member.level = level;
        members_.push_back(std::move(member));
        // The member tables of every frame grow with it (refresh_environment).
        environment_revision_ = stale_environment;
        member_process_.push_back(process.id);
        fast_runs_.push_back(FastRun { });
        MemberSchedule state;
        state.level = level;
        state.kind = StaticKernelMemberKind::combinational;
        member_schedule_.push_back(state);
        self_waking_.push_back(drivers[index].active_update ? 1U : 0U);
        if (drivers[index].active_update) {
            update_writers_.push_back(member_index);
        }
        not_compiled_reason_.push_back(nullptr);
        if (!operation_tiers_.empty()) {
            operation_tiers_.resize(members_.size());
        }
        if (!profile_member_runs_.empty()) {
            profile_member_runs_.resize(members_.size(), 0U);
        }
        if (!profile_member_deopts_.empty()) {
            profile_member_deopts_.resize(members_.size(), 0U);
        }
        if (!profile_names_.empty()) {
            profile_names_.push_back(program.name());
        }
        if (!member_of_process_.empty()) {
            // The new process ids follow every id there is.
            member_of_process_.emplace_back(process.id, member_index);
        }
        if (!conversion_queued_.empty()) {
            conversion_queued_.resize(members_.size(), 0U);
        }
        if (!member_guard_.empty()) {
            member_guard_.resize(members_.size(), 0U);
        }
        try {
            spill_resident_stack(static_cast<std::uint32_t>(member_index));
            members_[member_index].compiled = compile(member_index);
            // (Members moved: every program-call site is planned again.)
            reset_program_sites();
        } catch (...) {
            throw std::logic_error("static kernel graft: a driver does not compile");
        }
        if (members_[member_index].compiled) {
            ++compiled_members_;
        }
    }
    for (const auto& copy : copies) {
        auto& targets = slots_[copy.net_slot].targets;
        for (const auto driver : copy.drivers) {
            targets.push_back({ driver, 0U });
        }
    }

    // The loads read the copies; native bindings, partitions and groups
    // follow.
    std::vector<std::uint32_t> groups;
    for (const auto& copy : copies) {
        graft_move_loads(copy, groups);
    }
    std::ranges::sort(groups);
    groups.erase(std::unique(groups.begin(), groups.end()), groups.end());
    graft_rebind_native(copies, groups);

    // What derives from the plan: the level queues over the members (the
    // queues are empty at a safe point), the notify tables, the fast runs.
    build_level_queues();
    rebuild_notify_tables();
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        refresh_fast_run(index);
    }
    // A multithreaded kernel plans its batches and domains again over the
    // new units.
    if (parallel_planned_ && pool_ != nullptr) {
        parallel_planned_ = false;
        build_parallel_plan();
    }
    return { true, { } };
}

void Interpreter::Impl::StaticKernel::note_late_signals()
{
    const auto total = impl_.signals.size();
    slot_of_signal_.resize(total, no_slot);
    family_of_signal_.resize(total, no_slot);
    input_of_signal_.resize(total, no_slot);
    mirror_of_signal_.resize(total, no_slot);
}

ReplanResult Interpreter::Impl::StaticKernel::split_gate_delay(
    const ProcessId process, const Process& rewritten, const bool dry_run)
{
    const auto refuse = [](std::string reason) {
        return ReplanResult { false, std::move(reason) };
    };
    // A gate is a SystemVerilog member: a VHDL-only kernel has none. A
    // debugger plan keeps the debug points at their positions, so the
    // operation positions the split keeps are the member's own.
    if (vhdl_ && !mixed_) {
        return refuse("the design has no SystemVerilog gate driver");
    }
    // A reset's twin has its members queued for time zero and has run none
    // (Interpreter::replay_plan_onto): the body is rewritten before it runs.
    if (!dry_run && (activating_ || worker_lane_ != nullptr
            || (!impl_.replaying_plan && !impl_.restoring_plan
                && (queued_count_ != 0U || !triggered_.empty()))
            || !pending_dissolves_.empty() || committing_round_)) {
        return refuse("the kernel is not at a safe point");
    }
    std::uint32_t found = no_slot;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (members_[index].process == process) {
            found = index;
            break;
        }
    }
    // The host process may itself be the gate's member (the kernel's
    // activation runs on it); its member program is the original, so the
    // body is rewritten as any member's.
    if (found == no_slot) {
        return refuse("the gate's driver is not a member of the kernel");
    }
    auto& member = members_[found];
    // The kinds of member that are no gate's continuous driver: VHDL
    // processes, a VHDL port conversion or update-commit program (IEEE
    // 1076-2008 14.7.3.3), a final procedure, a package initializer and the
    // processes of a program. A gate driver is an ordinary combinational
    // SystemVerilog member; dead logic (lazy) and delta collapsing are
    // reversed below, as a foreign write reverses them (apply_watches).
    if (member.kind != StaticKernelMemberKind::combinational || member.vhdl
        || member.conversion || member.resolver || member.final_block
        || member.package_startup || member.program_owner) {
        return refuse("the gate's driver is not an ordinary combinational "
                      "SystemVerilog member");
    }
    if (rewritten.operations.size() != member.operations().size()) {
        return refuse("the rewritten driver differs in shape from the running one");
    }
    // The changes: a delay-free write of the gate's output becomes a
    // WriteNetDelay at the same position, with the same signal, source and
    // select, so the registers and jump targets of the body stay valid.
    struct Change {
        std::uint32_t pc { };
        Operation operation;
    };
    std::vector<Change> changes;
    // The slots the output runs live in: a plain slot, the leaves of a
    // family proxy (a bit run of a vector alias lies in one leaf), none for
    // a signal the host owns (its delayed write is the host's, and a
    // mirror of it follows the host's commit).
    std::vector<std::uint32_t> slots;
    for (std::uint32_t pc = 0U; pc < member.operations().size(); ++pc) {
        Operation scratch;
        const auto& next = rewritten.operations.expanded_ref(pc, scratch);
        const auto* const delayed = operation_get_if<WriteNetDelay>(&next);
        if (delayed == nullptr) {
            continue;
        }
        const auto& old = member.operations()[pc];
        const auto* const update = operation_get_if<WriteUpdate>(&old);
        const auto* const slice = operation_get_if<WriteUpdateSlice>(&old);
        const bool same = update != nullptr
            ? update->signal == delayed->signal && update->source == delayed->source
                && !delayed->offset
            : slice != nullptr && slice->signal == delayed->signal
                && slice->source == delayed->source && delayed->offset
                && *delayed->offset == slice->offset;
        if (!same || delayed->table.size() != 36U) {
            return refuse("the rewritten driver changes more than the gate's output write");
        }
        const auto signal = delayed->signal.id();
        if (signal >= slot_of_signal_.size()) {
            return refuse("the gate's output is not a signal of the design");
        }
        const auto check_slot = [&](const std::uint32_t slot) {
            // A resolved net keeps the writer's own source
            // (net_delay_driver_value). A nine-valued slot (planes == 4: a
            // net with VHDL or weak drivers) takes the delayed gate value as
            // a strong one, stored over its four planes
            // (net_delay_mature, write_slot_immediate).
            return slots_[slot].planes == 2U || slots_[slot].planes == 4U;
        };
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            for (const auto& leaf : families_[family].leaves) {
                if (!check_slot(leaf.slot)) {
                    return refuse("the gate's output slot does not take a delayed write");
                }
                slots.push_back(leaf.slot);
            }
        } else if (const auto slot = slot_of_signal_[signal]; slot != no_slot) {
            if (!check_slot(slot)) {
                return refuse("the gate's output slot does not take a delayed write");
            }
            slots.push_back(slot);
        }
        changes.push_back({ pc, next });
    }
    if (changes.empty()) {
        return refuse("the driver writes its output in no way the split rewrites");
    }
    if (dry_run) {
        return { true, { } };
    }
    // Dead logic and delta collapsing end the way a foreign write ends
    // them (apply_watches): the slots the gate writes are revived, so that
    // the gate and the dead members writing its inputs run on their inputs
    // from now on, and a boundary closes the collapse of the rounds.
    if (member.lazy || collapse_enabled_) {
        for (const auto slot : slots) {
            pending_revivals_.push_back(slot);
        }
        open_boundary();
        if (member.lazy) {
            return refuse("the gate's driver is dead logic that could not be made live");
        }
    }
    // Try the body with its delayed writes first: a refusal leaves it as it
    // was.
    std::vector<Operation> saved = member.operations();
    const auto* const saved_identity = member.body_identity;
    for (const auto& change : changes) {
        member.edit_operations()[change.pc] = change.operation;
    }
    member.body_identity = nullptr;
    std::optional<CompiledBody> compiled;
    try {
        compiled = compile(found);
    } catch (...) {
        member.replace_operations(std::move(saved));
        member.body_identity = saved_identity;
        return refuse("the gate's driver does not compile with a delayed write");
    }
    // A bit run of a family proxy over several leaves writes each leaf's
    // part (net_delay_write), as a delay-free write does.
    sensitive_programs_.clear();
    // A member a partition fused leaves its pass: gated since this moment
    // as a foreign write gates it, and run on its own (a level after the
    // partition's, so that a partition pass that finds it due can queue it).
    if (member.partition != no_slot) {
        const auto partition = member.partition;
        const auto position = member.position;
        dissolve_member(found);
        auto& dissolved = *dissolved_[partition];
        if (dissolved.retired.size() < dissolved.gated.size()) {
            dissolved.retired.resize(dissolved.gated.size(), 0U);
        }
        dissolved.retired[position] = 1U;
        dissolved.due[position] = 0U;
        const auto level = partition_level_[partition] + 1U;
        member_schedule_[found].partition = no_slot;
        member_schedule_[found].level = level;
        member.level = level;
        member.retired_partition = partition;
        member.partition = no_slot;
        build_level_queues();
    }
    if (member.compiled && !compiled) {
        --compiled_members_;
    } else if (!member.compiled && compiled) {
        ++compiled_members_;
    }
    spill_resident_stack(static_cast<std::uint32_t>(found));
    member.compiled = std::move(compiled);
    reset_program_sites();
    // The member's own native unit over the new body.
    detach_native_unit(member.native);
    member.native = NativeUnit { };
    if (member.compiled) {
        std::unordered_map<std::uint32_t, std::uint32_t> slot_of_offset;
        slot_of_offset.reserve(slots_.size());
        for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
            slot_of_offset.emplace(slots_[slot].offset, slot);
        }
        std::unique_ptr<CompiledBody> canonical;
        std::vector<std::uint32_t> bindings;
        std::unordered_map<std::uint64_t, std::uint32_t> binding_of;
        canonicalize_unit(*member.compiled, slot_of_offset, canonical, bindings,
            binding_of);
        bind_native_unit(member.native, std::move(canonical), std::move(bindings),
            false);
        // (A contextual program's running activation keeps its table.)
        install_native_binding(member);
    }
    // The output is written by the kernel's timers from now on, so the
    // members that read it have to hear its changes.
    std::ranges::sort(slots);
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    unsilence_slots(slots);
    build_level_queues();
    rebuild_notify_tables();
    refresh_fast_run(found);
    observe_units();
    if (parallel_planned_ && pool_ != nullptr) {
        parallel_planned_ = false;
        build_parallel_plan();
    }
    return { true, { } };
}


// Kernel-owned sampled state (IEEE 1800-2023 4.4.2.1, 16.5.1, 16.9.3).

void Interpreter::Impl::StaticKernel::plan_sampled_state()
{
    sampled_ = SampledState { };
    const auto signal_count = impl_.signals.size();
    std::vector<SignalId> sampled_signals;
    std::vector<std::uint8_t> wanted(signal_count, 0U);
    std::vector<Impl::SampledHistoryKey> keys;
    // Each key's ring holds the deepest history its kernel readers need;
    // the host's plan sees only its own programs' reads.
    std::map<Impl::SampledHistoryKey, std::size_t> capacity_of;
    const auto want = [&](const SignalId signal) {
        if (signal < signal_count && wanted[signal] == 0U) {
            wanted[signal] = 1U;
            sampled_signals.push_back(signal);
        }
    };
    // The sampled reads of the SystemVerilog members, in member order: a
    // read's signal and gate have Preponed values; a clocked history read
    // ($sampled, $rose, $fell, $stable, $changed, $past of a clocking
    // event) has its key's ring.
    for (const auto& member : members_) {
        if (member.vhdl) {
            continue;
        }
        for (const auto& operation : member.operations()) {
            const auto* read = operation_get_if<ReadSignal>(&operation);
            if (read == nullptr || read->kind == SignalReadKind::future
                || (read->kind == SignalReadKind::current && read->ticks == 1U
                    && !read->clock && !read->gate)) {
                continue;
            }
            want(read->signal.id());
            if (read->gate) {
                want(read->gate->id());
            }
            bool history = false;
            switch (read->kind) {
            case SignalReadKind::sampled:
            case SignalReadKind::rose:
            case SignalReadKind::fell:
            case SignalReadKind::stable:
            case SignalReadKind::changed:
            case SignalReadKind::past:
                history = true;
                break;
            case SignalReadKind::current:
            case SignalReadKind::future:
            case SignalReadKind::rising:
            case SignalReadKind::falling:
            case SignalReadKind::steady:
            case SignalReadKind::changing:
                break;
            }
            if (!history || !read->clock || read->ticks == 0U
                || read->clock->id() >= signal_count) {
                continue;
            }
            // Keyed as the host's ring plan keys it: by the reading
            // program's scheduling domain (Impl::sampled_ring_plan).
            const Impl::SampledHistoryKey key { read->signal.id(), runtime::simir::optional_signal_id(read->clock),
                read->clock_edge, runtime::simir::optional_signal_id(read->gate),
                impl_.processes.program_view(member.process)
                    .scheduling_domain() };
            if (std::ranges::find(keys, key) == keys.end()) {
                keys.push_back(key);
            }
            auto& capacity = capacity_of[key];
            capacity = std::max(capacity, Impl::sampled_history_capacity(*read));
        }
    }
    if (sampled_signals.empty()) {
        return;
    }
    sampled_.region_begin = static_cast<std::uint32_t>(arena_.size());
    // A signal that samples an object's property is the host's: the host
    // evaluates its chain at the slot start (Impl::refresh_sampled_properties,
    // IEEE 1800-2023 16.5.1).
    std::vector<std::uint8_t> property_sample(signal_count, 0U);
    for (const auto& site : impl_.sampled_properties) {
        if (site.signal < signal_count) {
            property_sample[site.signal] = 1U;
        }
    }
    // A signal the kernel owns in a two-plane slot is the kernel's to
    // sample; any other is the host's, whose sampled words it copies.
    const auto owned_sampled_slot = [&](const SignalId signal) {
        if (property_sample[signal] != 0U
            || signal >= slot_of_signal_.size() || slot_of_signal_[signal] == no_slot
            || signal >= impl_.static_kernel_owned_signal.size()
            || impl_.static_kernel_owned_signal[signal] == 0U) {
            return no_slot;
        }
        const auto slot = slot_of_signal_[signal];
        if (slots_[slot].mirror) {
            return no_slot;
        }
        if (slots_[slot].planes != 2U) {
            throw std::logic_error { "static kernel sampled signal "
                + impl_.get_signal_cold(signal).name + " has a nine-value slot" };
        }
        return slot;
    };
    impl_.ensure_sampled_value_word_layout();
    sampled_.value_of_signal.assign(signal_count, no_slot);
    for (const auto signal : sampled_signals) {
        const auto& initial = impl_.get_signal(signal).initial_value;
        const auto width = static_cast<std::uint32_t>(initial.width());
        if (width == 0U) {
            continue;
        }
        SampledValueEntry entry;
        entry.signal = signal;
        entry.slot = owned_sampled_slot(signal);
        entry.width = width;
        entry.words = (width + 63U) / 64U;
        if (entry.slot == no_slot) {
            if (signal >= impl_.sampled_value_word_offsets.size()
                || impl_.sampled_value_word_offsets[signal]
                    == Impl::no_sampled_value_words) {
                // Neither the kernel's nor sampled by the host: the
                // members read it through the host's service.
                continue;
            }
            entry.host_offset = impl_.sampled_value_word_offsets[signal];
        }
        entry.offset = static_cast<std::uint32_t>(arena_.size());
        arena_.resize(arena_.size() + 2U * entry.words, 0U);
        // The value before the first time slot: the signal's value at the
        // start of simulation (16.5.1).
        if (entry.slot != no_slot) {
            std::copy_n(arena_.data() + slots_[entry.slot].offset, 2U * entry.words,
                arena_.data() + entry.offset);
        } else {
            const auto value = Impl::coerce_value_kind(initial, ValueKind::logic4);
            const auto aval = value.aval_words();
            const auto bval = value.bval_words();
            for (std::uint32_t word = 0U; word < entry.words; ++word) {
                arena_[entry.offset + word] = word < aval.size() ? aval[word] : 0U;
                arena_[entry.offset + entry.words + word]
                    = word < bval.size() ? bval[word] : 0U;
            }
        }
        sampled_.value_of_signal[signal]
            = static_cast<std::uint32_t>(sampled_.values.size());
        sampled_.values.push_back(entry);
    }
    // A key host programs read too holds the deepest history of either.
    for (const auto& planned : impl_.sampled_ring_plan()) {
        if (const auto found = capacity_of.find(planned.key);
            found != capacity_of.end()) {
            found->second = std::max(found->second, planned.capacity);
        }
    }
    std::map<std::uint32_t, std::uint32_t> seen_of_slot;
    for (const auto& key : keys) {
        const auto value = sampled_.value_of_signal[key.signal];
        if (value == no_slot) {
            continue;
        }
        const auto capacity = capacity_of.find(key);
        SampledRingEntry ring;
        ring.key = key;
        ring.value = value;
        ring.kernel_sourced = sampled_.values[value].slot != no_slot;
        ring.gate = key.gate ? sampled_.value_of_signal[*key.gate] : no_slot;
        ring.clock_slot = owned_sampled_slot(*key.clock);
        if (ring.clock_slot != no_slot) {
            const auto [seen, inserted] = seen_of_slot.try_emplace(ring.clock_slot,
                static_cast<std::uint32_t>(arena_.size()));
            if (inserted) {
                const auto words = 2U * slots_[ring.clock_slot].words;
                arena_.resize(arena_.size() + words, 0U);
                std::copy_n(arena_.data() + slots_[ring.clock_slot].offset, words,
                    arena_.data() + seen->second);
            }
            ring.seen = seen->second;
        }
        const auto& shape = impl_.get_signal(key.signal).initial_value;
        const auto ring_shape = ring.kernel_sourced
            ? Impl::coerce_value_kind(shape, ValueKind::logic4) : shape;
        ring.offset = static_cast<std::uint32_t>(arena_.size());
        arena_.resize(arena_.size()
                + Impl::sampled_ring_size(ring_shape.width(), ring_shape.is_logic9(),
                    capacity->second),
            0U);
        Impl::init_sampled_ring(arena_.data() + ring.offset, ring_shape,
            capacity->second);
        sampled_.rings.push_back(std::move(ring));
    }
    // The rings by clock: kernel slots, and host signals.
    const auto by_clock = [&](std::vector<std::uint32_t>& begin,
                           std::vector<std::uint32_t>& members, const std::size_t size,
                           const auto& clock_of) {
        begin.assign(size + 1U, 0U);
        for (const auto& ring : sampled_.rings) {
            if (const auto clock = clock_of(ring); clock != no_slot) {
                ++begin[clock + 1U];
            }
        }
        for (std::size_t at = 0U; at < size; ++at) {
            begin[at + 1U] += begin[at];
        }
        members.assign(begin.back(), 0U);
        auto fill = begin;
        for (std::uint32_t at = 0U; at < sampled_.rings.size(); ++at) {
            if (const auto clock = clock_of(sampled_.rings[at]); clock != no_slot) {
                members[fill[clock]++] = at;
            }
        }
        if (members.empty()) {
            begin.clear();
        }
    };
    by_clock(sampled_.slot_ring_begin, sampled_.slot_rings, slots_.size(),
        [](const SampledRingEntry& ring) { return ring.clock_slot; });
    by_clock(sampled_.clock_ring_begin, sampled_.clock_rings, signal_count,
        [](const SampledRingEntry& ring) {
            return ring.clock_slot == no_slot
                ? static_cast<std::uint32_t>(*ring.key.clock) : no_slot;
        });
    // A clock slot's every change reaches slot_changed (the general
    // notification), on the leader.
    slot_waitable_.resize(slots_.size(), 0U);
    for (const auto& ring : sampled_.rings) {
        if (ring.clock_slot != no_slot) {
            slot_waitable_[ring.clock_slot] = 1U;
        }
    }
    sampled_.stamp = static_cast<std::uint32_t>(arena_.size());
    arena_.push_back(0U);
    sampled_.region_end = static_cast<std::uint32_t>(arena_.size());
    // The snapshot unit: the Preponed copy of each kernel signal.
    for (const auto& entry : sampled_.values) {
        if (entry.slot == no_slot) {
            continue;
        }
        KInst inst;
        inst.op = KOp::sampled_snapshot;
        inst.width = entry.width;
        inst.x = slots_[entry.slot].offset;
        inst.y = entry.offset;
        inst.z = entry.words;
        sampled_.snapshot.code.push_back(inst);
    }
}

void Interpreter::Impl::StaticKernel::bind_sampled_state(
    StaticKernelCodegen* const codegen)
{
    impl_.sampled_kernel_owned.assign(impl_.signals.size(), 0U);
    for (const auto& entry : sampled_.values) {
        if (entry.slot != no_slot) {
            impl_.sampled_kernel_owned[entry.signal] = 1U;
        }
    }
    sampled_check_ = std::getenv("FSIM_KERNEL_SVA_CHECK") != nullptr;
    reset_sampled_check();
    sampled_snapshot_entry_ = nullptr;
    if (codegen != nullptr && !sampled_.snapshot.code.empty()) {
        StaticKernelTemplate unit;
        unit.body = &sampled_.snapshot;
        // It runs at every time slot's start.
        unit.tier = 2U;
        const std::array units { unit };
        const auto entries = codegen->compile(units, native_helpers_);
        if (!entries.empty()) {
            sampled_snapshot_entry_ = entries.front();
        }
    }
}

void Interpreter::Impl::StaticKernel::reset_sampled_check()
{
    sampled_check_rings_.clear();
    if (!sampled_check_) {
        return;
    }
    for (const auto& ring : sampled_.rings) {
        const auto* const words = arena_.data() + ring.offset;
        sampled_check_rings_.emplace_back(words,
            words + Impl::sampled_ring_size(words[Impl::SampledRing::width],
                words[Impl::SampledRing::shape] != 0U,
                words[Impl::SampledRing::capacity]));
    }
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::sampled_words_offset(
    const SignalId signal) const
{
    if (signal >= sampled_.value_of_signal.size()
        || sampled_.value_of_signal[signal] == no_slot) {
        return std::nullopt;
    }
    return sampled_.values[sampled_.value_of_signal[signal]].offset;
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::sampled_ring_offset(
    const Impl::SampledHistoryKey& key) const
{
    for (const auto& ring : sampled_.rings) {
        if (ring.key == key) {
            return ring.offset;
        }
    }
    return std::nullopt;
}

const std::uint64_t* Interpreter::Impl::StaticKernel::sampled_ring(
    const Impl::SampledHistoryKey& key) const
{
    const auto offset = sampled_ring_offset(key);
    return offset ? arena_.data() + *offset : nullptr;
}

PackedLogic4 Interpreter::Impl::StaticKernel::sampled_entry_value(
    const std::uint32_t entry) const
{
    const auto& value = sampled_.values[entry];
    const auto* const words = arena_.data() + value.offset;
    return PackedLogic4::from_word_planes(value.width,
        std::span<const std::uint64_t> { words, value.words },
        std::span<const std::uint64_t> { words + value.words, value.words });
}

PackedLogic4 Interpreter::Impl::StaticKernel::sampled_current_value(
    const SignalId signal) const
{
    return Impl::coerce_value_kind(slot_value(slot_of_signal_[signal]),
        ValueKind::logic4);
}

void Interpreter::Impl::StaticKernel::sampled_slot_start(const bool force)
{
    if (sampled_.values.empty()) {
        return;
    }
    auto& stamp = arena_[sampled_.stamp];
    const auto now = static_cast<std::uint64_t>(sampled_time());
    if (!force) {
        // Once per time step: a host slot start of a step the kernel's
        // time warp already ran (its end) samples nothing again.
        if (stamp == now + 1U) {
            return;
        }
        stamp = now + 1U;
    }
    // The host's samples of objects' properties at this slot's start (a
    // time step the kernel's time warp runs has no host slot start), before
    // their words are copied below (IEEE 1800-2023 16.5.1).
    impl_.refresh_sampled_properties(now);
    run_sampled_snapshot();
    for (const auto& entry : sampled_.values) {
        if (entry.slot != no_slot) {
            if (sampled_check_) {
                // FSIM_KERNEL_SVA_CHECK: the snapshot is the slot's value
                // read as the host reads it.
                const auto host = Impl::coerce_value_kind(slot_value(entry.slot),
                    ValueKind::logic4);
                if (host != sampled_entry_value(
                        sampled_.value_of_signal[entry.signal])) {
                    throw std::runtime_error { "FSIM_KERNEL_SVA_CHECK: the kernel's "
                        "Preponed value of " + impl_.get_signal_cold(entry.signal).name
                        + " differs from its value at the slot start" };
                }
            }
            continue;
        }
        // A host signal: the host's sampled words of this slot.
        if (entry.host_offset + 2U * entry.words <= impl_.sampled_value_words.size()) {
            std::copy_n(impl_.sampled_value_words.data() + entry.host_offset,
                2U * entry.words, arena_.data() + entry.offset);
        }
        if (sampled_check_ && entry.signal < impl_.sampled_values.size()
            && impl_.sampled_values[entry.signal].width() == entry.width
            && Impl::coerce_value_kind(impl_.sampled_values[entry.signal],
                   ValueKind::logic4)
                != sampled_entry_value(sampled_.value_of_signal[entry.signal])) {
            // FSIM_KERNEL_SVA_CHECK: the copy is the host's sampled value
            // of this slot (a sampled property's chain included).
            throw std::runtime_error { "FSIM_KERNEL_SVA_CHECK: the kernel's "
                "Preponed copy of " + impl_.get_signal_cold(entry.signal).name
                + " differs from the host's sampled value" };
        }
    }
}

void Interpreter::Impl::StaticKernel::run_sampled_snapshot()
{
    if (sampled_.snapshot.code.empty()) {
        return;
    }
    if (sampled_snapshot_entry_ != nullptr) {
        StaticKernelNativeFrame frame;
        frame.arena = arena_.data();
        frame.kernel = this;
        frame.program = &sampled_.snapshot;
        frame.instance = &sampled_.snapshot;
        frame.writes = &write_queue();
        frame.containers = container_info_.data();
        frame.position = 0U;
        frame.status = 0U;
        const auto status = sampled_snapshot_entry_(&frame,
            sampled_.snapshot.registers.data());
        if (status != 0U || frame.status != 0U) {
            throw std::logic_error { "static kernel sampled snapshot unit stopped" };
        }
        return;
    }
    // The bytecode tier.
    for (const auto& inst : sampled_.snapshot.code) {
        std::copy_n(arena_.data() + inst.x, 2U * static_cast<std::size_t>(inst.z),
            arena_.data() + inst.y);
    }
}

void Interpreter::Impl::StaticKernel::sampled_clock_changed(const std::uint32_t slot)
{
    const auto begin = sampled_.slot_ring_begin[slot];
    const auto end = sampled_.slot_ring_begin[slot + 1U];
    const auto& state = slots_[slot];
    const auto words = 2U * state.words;
    auto* const seen = arena_.data() + sampled_.rings[sampled_.slot_rings[begin]].seen;
    const auto* const now_words = arena_.data() + state.offset;
    if (std::equal(now_words, now_words + words, seen)) {
        // A notice of a value the edge test has seen: no event.
        return;
    }
    const auto previous = kernel_word::bit(Word { seen[0], seen[state.words] }, 0U);
    const auto current
        = kernel_word::bit(Word { now_words[0], now_words[state.words] }, 0U);
    std::copy_n(now_words, words, seen);
    if (impl_.declaration_initialization_active) {
        // A declaration initializer's write is no event (IEEE 1800-2023
        // 6.8).
        return;
    }
    for (auto at = begin; at < end; ++at) {
        const auto ring = sampled_.slot_rings[at];
        const auto edge = sampled_.rings[ring].key.edge;
        if (edge == SampledClockEdge::any
            || edge_matches(edge == SampledClockEdge::positive ? EdgeKind::posedge
                                                               : EdgeKind::negedge,
                previous, current)) {
            sampled_append(ring);
        }
    }
}

void Interpreter::Impl::StaticKernel::sampled_host_clock_event(const SignalId clock,
    const PackedLogic4& previous, const PackedLogic4& current)
{
    const auto begin = sampled_.clock_ring_begin[clock];
    const auto end = sampled_.clock_ring_begin[clock + 1U];
    for (auto at = begin; at < end; ++at) {
        const auto ring = sampled_.clock_rings[at];
        const auto edge = sampled_.rings[ring].key.edge;
        if (edge == SampledClockEdge::any
            || edge_matches(edge == SampledClockEdge::positive ? EdgeKind::posedge
                                                               : EdgeKind::negedge,
                previous.get(0U), current.get(0U))) {
            sampled_append(ring);
        }
    }
}

void Interpreter::Impl::StaticKernel::sampled_append(const std::uint32_t index)
{
    const auto& entry = sampled_.rings[index];
    // A gated clock samples only when the gate's sampled value is 1.
    if (entry.gate != no_slot) {
        const auto& gate = sampled_.values[entry.gate];
        if (kernel_word::bit(Word { arena_[gate.offset], arena_[gate.offset + gate.words] },
                0U)
            != Logic4::one) {
            return;
        }
    } else if (entry.key.gate) {
        const auto gate = *entry.key.gate;
        if (gate >= impl_.sampled_values.size()
            || impl_.sampled_values[gate].width() == 0U
            || impl_.sampled_values[gate].get(0U) != Logic4::one) {
            return;
        }
    }
    auto* const ring = arena_.data() + entry.offset;
    const auto slot = Impl::make_sampled_history_slot(sampled_time(),
        ProcessSchedulingDomain::systemverilog, SignalChangeOrigin { }, 0U);
    if (Impl::same_sampled_history_slot(ring, slot)) {
        return;
    }
    const auto value = entry.kernel_sourced ? sampled_entry_value(entry.value)
                                            : impl_.sampled_values[entry.key.signal];
    Impl::append_sampled_ring(ring, slot, value);
    if (sampled_check_) {
        // FSIM_KERNEL_SVA_CHECK: the host's append rule on the reference.
        auto& reference = sampled_check_rings_[index];
        if (!Impl::same_sampled_history_slot(reference.data(), slot)) {
            Impl::append_sampled_ring(reference.data(), slot, value);
        }
        if (!std::equal(reference.begin(), reference.end(), ring)) {
            throw std::runtime_error { "FSIM_KERNEL_SVA_CHECK: the kernel's sampled "
                "history of " + impl_.get_signal_cold(entry.key.signal).name
                + " differs from the host's" };
        }
    }
}

PackedLogic4 Interpreter::Impl::kernel_sampled_value(const SignalId signal) const
{
    return static_kernel->sampled_value(signal);
}

std::optional<PackedLogic4> Interpreter::Impl::kernel_owned_value(const SignalId signal)
{
    // A forced signal's value is the host's (Interpreter::kernel_signal_value).
    if (!static_kernel || !started || signal >= static_kernel_owned_signal.size()
        || static_kernel_owned_signal[signal] == 0U
        || (signal < forced_values.size() && forced_values[signal])) {
        return std::nullopt;
    }
    return static_kernel->owned_value(signal);
}

PackedLogic4 Interpreter::Impl::kernel_current_value(const SignalId signal) const
{
    return static_kernel->sampled_current_value(signal);
}

const std::uint64_t* Interpreter::Impl::kernel_sampled_ring(
    const SampledHistoryKey& key) const
{
    return static_kernel->sampled_ring(key);
}

SimulationTick Interpreter::Impl::kernel_sampled_now() const
{
    return static_kernel->sampled_time();
}

void Interpreter::Impl::kernel_sampled_slot_start()
{
    static_kernel->sampled_slot_start();
}

void Interpreter::Impl::kernel_sampled_clock_event(const SignalId clock,
    const PackedLogic4& previous, const PackedLogic4& current)
{
    if (static_kernel->has_host_sampled_clock(clock)) {
        static_kernel->sampled_host_clock_event(clock, previous, current);
    }
}

} // namespace fsim::runtime::simir
