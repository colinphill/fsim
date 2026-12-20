// SPDX-License-Identifier: Apache-2.0
//
// KIR execution of the engine v4 static kernel: the interpreter tier,
// deoptimization, the generic bridge and the slow instruction semantics.
#include "simir_static_kernel_compiled_internal.hpp"
#include "fsim/runtime/file_scanning.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/semantic/sva_plan.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/sva_storage.hpp"
#include "simir_container_helpers.hpp"
#include "simir_internal.hpp"
#include "simir_kernel_word_ops.hpp"
#include "simir_operation_kinds.hpp"
#include "simir_static_kernel.hpp"
#include "simir_static_kernel_ir.hpp"
#include "simir_static_kernel_native.hpp"
#include "simir_static_kernel_state.hpp"

#include <algorithm>
#include <string_view>
#include <array>
#include <bit>
#include <cfenv>
#include <cctype>
#include <cstdlib>
#include <cxxabi.h>
#include <limits>
#include <map>
#include <typeinfo>
#include <utility>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace fsim::runtime::simir {

using namespace static_kernel_detail;
using namespace static_kernel_compiled_detail;
namespace kw = kernel_word;

namespace {

/// Bits offset .. offset + width - 1 (width 1 to 64) of the wide register
/// at storage index `base` with `chunks` chunks, and their 'U' and weak
/// masks when it has masks (packed_field: X past its chunks).
[[nodiscard]] kw::UWord wide_field(const kw::Word* registers,
    const std::uint32_t base, const std::uint32_t chunks, const bool unknown,
    const std::uint32_t offset, const std::uint32_t width) noexcept
{
    const auto word = offset / 64U;
    const auto shift = offset % 64U;
    if (word >= chunks) {
        return { kw::all_x(width), 0U, 0U };
    }
    const auto low = registers[base + word];
    kw::Word value { low.a >> shift, low.b >> shift };
    std::uint64_t mask = unknown ? registers[base + chunks + word].a >> shift : 0U;
    std::uint64_t weak = unknown ? registers[base + chunks + word].b >> shift : 0U;
    if (shift != 0U && shift + width > 64U && word + 1U < chunks) {
        const auto high = registers[base + word + 1U];
        value.a |= high.a << (64U - shift);
        value.b |= high.b << (64U - shift);
        if (unknown) {
            mask |= registers[base + chunks + word + 1U].a << (64U - shift);
            weak |= registers[base + chunks + word + 1U].b << (64U - shift);
        }
    }
    const auto m = kw::mask(width);
    return { { value.a & m, value.b & m }, mask & m, weak & m };
}

} // namespace

void Interpreter::Impl::StaticKernel::execute(
    CompiledBody& body, std::uint32_t member_index)
{
    ++interpreted_bytecode_runs_;
    if (profile_) {
        note_bytecode_run(member_index, "execute");
    }
    const InterpretingScope scope { *this, InterpretedCause::bytecode };
    if (members_[member_index].vhdl) {
        try {
            execute_body(body, member_index);
        } catch (const KernelDeopt& deopt) {
            handle_deopt(member_index, body, deopt);
        }
        return;
    }
    execute_body(body, member_index);
}

void Interpreter::Impl::StaticKernel::execute_body(
    CompiledBody& body, std::uint32_t member_index)
{
    const Member* current = &members_[member_index];
    auto* registers = body.registers.data();
    const auto& code = body.code;
    const auto size = static_cast<std::uint32_t>(code.size());
    // A behavioral body starts at the thread's resume point and runs until it
    // reaches a suspension, however long the thread computes before that.
    const bool behavioral = !body.resume_entries.empty();
    std::uint32_t pc = behavioral ? behavioral_entry_ : body.entry;
    std::size_t steps = 0U;
    struct StepRecord {
        std::size_t& steps;
        std::size_t& into;
        ~StepRecord() { into = steps; }
    } step_record { steps, executed_steps_ };
    // Loop entry: a VHDL thread whose native code is not ready when this run
    // starts reports its work as it goes (each 4096th backward jump), so
    // the template compiles during a long run, and stops at a loop header
    // once the code is installed; run_behavioral_code goes on there in
    // native code (same registers, same activation).
    static const bool loop_entry_enabled = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_LOOP_ENTRY");
        return text == nullptr || std::string_view { text } != "0";
    }();
    const bool loop_entry = std::exchange(loop_entry_allowed_, false) && loop_entry_enabled
        && behavioral && current->vhdl && current->subprogram == no_slot
        && current->native.entry == nullptr
        && current->native.lazy_template != no_slot && !current->native.two_state;
    std::uint32_t back_edges = 0U;
    std::size_t reported = 0U;
    if (loop_entry) {
        loop_entry_.reset();
        loop_entry_reported_ = 0U;
    }
    const auto enter_native = [&](const std::uint32_t target, const std::uint32_t from) {
        if (target > from || (++back_edges & 4095U) != 0U) {
            return false;
        }
        note_lazy_work(current->native.lazy_template, steps - reported);
        reported = steps;
        loop_entry_reported_ = reported;
        if (current->native.entry == nullptr
            || !std::ranges::binary_search(body.resume_entries, target)) {
            return false;
        }
        loop_entry_ = target;
        return true;
    };
    // SimIR operation index of instruction 0.
    const auto origin = current->vhdl ? 0U : current->body_begin;
    const auto fail_at = [&](const std::uint32_t at, const std::string& message) {
        fail(member_index, origin + at, message);
    };
    std::uint32_t executing = pc;
    // 'U' shadows (VHDL).
    const auto shadow_base = body.shadow_base;
    const auto unknown = [&](const std::uint32_t reg) -> std::uint64_t {
        return shadow_base != 0U && reg < shadow_base && body.tracked[reg] != 0U
            ? registers[shadow_base + reg].a : 0U;
    };
    // The weak mask: the shadow word's `b`, only in a design with weak
    // elements (CompiledBody::weak).
    const bool weak_body = body.weak != 0U;
    const auto weak = [&](const std::uint32_t reg) -> std::uint64_t {
        return weak_body && shadow_base != 0U && reg < shadow_base
                && body.tracked[reg] != 0U
            ? registers[shadow_base + reg].b : 0U;
    };
    const auto set_unknown = [&](const std::uint32_t reg, const std::uint64_t value,
                                 const std::uint64_t weak_value = 0U) {
        if (shadow_base != 0U && reg < shadow_base && body.tracked[reg] != 0U) {
            registers[shadow_base + reg] = { value, weak_value };
        }
    };
    // The instruction before this one, when it stored a VHDL variable a
    // hook names (note_variable_store).
    std::uint32_t stored_variable = no_variable_store;
    // The observed kernel dynamic object the last instruction wrote.
    std::uint32_t written_object = no_variable_store;
    KInst bound_inst;
    try {
    while (pc < size) {
        if (written_object != no_variable_store) [[unlikely]] {
            publish_dynamic_object(std::exchange(written_object, no_variable_store));
        }
        if (stored_variable != no_variable_store) [[unlikely]] {
            (void)note_variable_store(
                static_cast<std::uint32_t>(current - members_.data()),
                std::exchange(stored_variable, no_variable_store), registers);
        }
        if (++steps > run_step_limit && !behavioral) {
            fail_at(pc, "static kernel member did not terminate");
        }
        // A contextual program's slot operand: the running activation's
        // actual (REPLAN R3 step 4a).
        const KInst* fetched = &code[pc];
        if (!body.bound_fields.empty() && body.bound_fields[pc] != 0U) [[unlikely]] {
            bound_inst = with_bound_slots(code[pc], body.bound_fields[pc],
                current->bound_slots.data());
            fetched = &bound_inst;
        }
        const auto& inst = *fetched;
        const auto at = pc;
        executing = at;
        if (variable_hooks_active_ && at < body.variable_stores.size()) [[unlikely]] {
            stored_variable = body.variable_stores[at];
        }
        if (dynamic_observed_ && at < body.container_publishes.size()) [[unlikely]] {
            written_object = body.container_publishes[at];
        }
        ++pc;
        const auto mode = body.shadow_base != 0U ? body.u_mode[at]
                                                 : std::uint8_t { 0 };
        if ((mode & u_check) != 0U) {
            for (auto index = body.u_operand_begin[at];
                 index < body.u_operand_begin[at + 1U]; ++index) {
                if (unknown(body.u_operands[index]) != 0U) {
                    throw KernelDeopt { at, false };
                }
            }
        }
        // 'U' mask of the result, from the operands before the instruction
        // overwrites one of them.
        std::uint64_t result_unknown = 0U;
        // The weak mask of the result: the copy-like operations carry it,
        // the logic operations produce none (their tables give 0, 1, X
        // and U only).
        std::uint64_t result_weak = 0U;
        if ((mode & u_aware) != 0U) {
            switch (inst.op) {
            case KOp::constant:
                result_unknown = constant_unknown(inst.offset, inst.aux);
                result_weak = constant_weak(inst.x, inst.y);
                break;
            case KOp::copy:
                result_unknown = unknown(inst.x);
                result_weak = weak(inst.x);
                break;
            case KOp::extract:
                result_unknown = inst.sub >= 2U ? 0U
                    : (unknown(inst.x) >> inst.offset) & kw::mask(inst.width);
                result_weak = inst.sub >= 2U ? 0U
                    : (weak(inst.x) >> inst.offset) & kw::mask(inst.width);
                break;
            case KOp::insert: {
                const auto field = kw::mask(inst.width) << inst.offset;
                result_unknown = (unknown(inst.x) & ~field)
                    | ((unknown(inst.y) << inst.offset) & field);
                result_weak = (weak(inst.x) & ~field)
                    | ((weak(inst.y) << inst.offset) & field);
                break;
            }
            case KOp::concat: {
                std::uint32_t offset = 0U;
                for (std::uint32_t index = inst.x; index-- > 0U;) {
                    const auto& operand = body.concat[inst.aux + index];
                    result_unknown |= (unknown(operand.reg)
                                          & kw::mask(operand.width))
                        << offset;
                    result_weak |= (weak(operand.reg) & kw::mask(operand.width))
                        << offset;
                    offset += operand.width;
                }
                break;
            }
            case KOp::binary: {
                const auto m = kw::mask(inst.width);
                const auto left = unknown(inst.x);
                const auto right = unknown(inst.y);
                switch (static_cast<BinaryOperator>(inst.sub)) {
                case BinaryOperator::bit_and:
                    result_unknown = kw::unknown_and(registers[inst.x], left,
                                         registers[inst.y], right) & m;
                    break;
                case BinaryOperator::bit_or:
                    result_unknown = kw::unknown_or(registers[inst.x], left,
                                         registers[inst.y], right) & m;
                    break;
                case BinaryOperator::vhdl_match_equal:
                    result_unknown = kw::vhdl_match_equal9(registers[inst.x], left,
                        weak(inst.x), registers[inst.y], right, weak(inst.y),
                        inst.width).unknown;
                    break;
                default:
                    result_unknown = (left | right) & m;
                    break;
                }
                break;
            }
            case KOp::unary_not:
                result_unknown = unknown(inst.x);
                break;
            case KOp::reduce:
                // E2 F7: 'U' when the nine-valued table gives it
                // (std_logic_1164-body :509-576).
                result_unknown = kw::reduce9(static_cast<ReductionOperator>(inst.sub),
                    registers[inst.x], unknown(inst.x), inst.width).unknown;
                break;
            case KOp::shift: {
                // The weak elements move with their words; the mask shifts
                // as a word of its own (an unknown amount gives all X: no
                // weak element).
                const auto moved = kw::shift(static_cast<ShiftOperator>(inst.sub),
                    { weak(inst.x), 0U }, inst.width, registers[inst.y],
                    inst.offset, (inst.flags & flag_signed) != 0U);
                result_weak = moved.a & ~moved.b & kw::mask(inst.width);
                const auto moved_unknown = kw::shift(
                    static_cast<ShiftOperator>(inst.sub), { unknown(inst.x), 0U },
                    inst.width, registers[inst.y], inst.offset,
                    (inst.flags & flag_signed) != 0U);
                result_unknown = moved_unknown.a & ~moved_unknown.b
                    & kw::mask(inst.width);
                break;
            }
            case KOp::conditional: {
                const auto condition = registers[inst.x];
                if ((condition.b & 1U) == 0U) {
                    result_unknown = (condition.a & 1U) != 0U ? unknown(inst.y)
                                                              : unknown(inst.z);
                    result_weak = (condition.a & 1U) != 0U ? weak(inst.y)
                                                           : weak(inst.z);
                }
                break;
            }
            case KOp::dynamic_insert: {
                const auto target = unknown(inst.x);
                const auto source = unknown(inst.y);
                const auto target_weak = weak(inst.x);
                const auto source_weak = weak(inst.y);
                if ((target | source | target_weak | source_weak) == 0U) {
                    break;
                }
                const auto offset = kw::dynamic_index(registers[inst.z],
                    body.indices[inst.aux]);
                if (offset && *offset <= inst.width
                    && inst.offset <= inst.width - *offset) {
                    const auto field = kw::mask(inst.offset) << *offset;
                    result_unknown = (target & ~field)
                        | ((source & kw::mask(inst.offset)) << *offset);
                    result_weak = (target_weak & ~field)
                        | ((source_weak & kw::mask(inst.offset)) << *offset);
                } else if ((inst.flags & flag_strict) != 0U) {
                    throw KernelDeopt { at, false };
                } else {
                    result_unknown = target;
                    result_weak = target_weak;
                }
                break;
            }
            case KOp::dynamic_part_insert: {
                const auto target = unknown(inst.x);
                const auto source = unknown(inst.y);
                const auto target_weak = weak(inst.x);
                const auto source_weak = weak(inst.y);
                if ((target | source | target_weak | source_weak) == 0U) {
                    break;
                }
                const auto& part = body.parts[inst.aux];
                const auto write = kw::dynamic_part_write({ source, source_weak },
                    registers[inst.z], part);
                if (!write.valid) {
                    throw KernelDeopt { at, false };
                }
                if (!write.write) {
                    result_unknown = target;
                    result_weak = target_weak;
                    break;
                }
                if (write.write->offset > inst.width
                    || write.write->width > inst.width - write.write->offset) {
                    throw KernelDeopt { at, false };
                }
                const auto field = kw::mask(write.write->width)
                    << write.write->offset;
                result_unknown = (target & ~field)
                    | ((write.write->value.a & kw::mask(write.write->width))
                        << write.write->offset);
                result_weak = (target_weak & ~field)
                    | ((write.write->value.b & kw::mask(write.write->width))
                        << write.write->offset);
                break;
            }
            default:
                break;
            }
        }
        if (profile_) {
            profile_operations_ += 1U;
            if (profile_pcs_) [[unlikely]] {
                ++profile_pc_counts_[(std::uint64_t { member_index } << 32U) | (origin + at)];
            }
        }
        switch (inst.op) {
        case KOp::nop:
            if (inst.aux == static_kernel_detail::test_deopt_marker) [[unlikely]] {
                // FSIM_STATIC_KERNEL_TEST_DEOPT=N (elide_container_round_trips):
                // at the N-th marked write-back run, the reference evaluator
                // runs it instead.
                static const std::uint64_t target = [] {
                    const char* text = std::getenv("FSIM_STATIC_KERNEL_TEST_DEOPT");
                    return text != nullptr ? std::strtoull(text, nullptr, 10) : 0U;
                }();
                if (++test_deopt_seen_ == target) {
                    throw KernelDeopt { at, false };
                }
            }
            break;
        case KOp::mem_bind:
            break;
        case KOp::mark:
            // A gated member of a partition runs only when due
            // (dissolve_member); aux is the next member's mark.
            if (inst.sub != 0U
                && !dissolved_member_due(scratch().running_partition, inst.d)) {
                pc = inst.aux;
                break;
            }
            scratch().running_position = inst.d;
            member_index = inst.x;
            current = &members_[member_index];
            break;
        case KOp::generic:
            // aux 2: an attempt-start report (Display::inert) that does
            // nothing until a library binds cbAssertionStart.
            if (inst.aux == 2U && !impl_.assertion_starts_bound) {
                break;
            }
            execute_generic(body, registers, inst, member_index);
            break;
        // E2 K2: the operation's own helper (behavioral.cpp).
        case KOp::file:
            (void)execute_file(body, registers, inst, member_index);
            break;
        case KOp::string_report:
            if (inst.sub == string_report_constant) {
                execute_report(inst, member_index);
            } else {
                (void)execute_string_report(body, registers, inst, member_index);
            }
            break;
        case KOp::net_delay:
            execute_net_delay(body, registers, inst, member_index);
            break;
        // E2 K1: the dedicated instructions, each its own routine.
        case KOp::vital_delay:
            execute_dedicated<KOp::vital_delay>(body, registers, inst, member_index);
            break;
        case KOp::vital_check:
            execute_dedicated<KOp::vital_check>(body, registers, inst, member_index);
            break;
        case KOp::vital_memory:
            execute_dedicated<KOp::vital_memory>(body, registers, inst, member_index);
            break;
        case KOp::vhdl_assert:
            execute_dedicated<KOp::vhdl_assert>(body, registers, inst, member_index);
            break;
        case KOp::host_attribute:
            execute_dedicated<KOp::host_attribute>(body, registers, inst, member_index);
            break;
        case KOp::shaped:
            execute_shaped(body, registers, inst, member_index);
            break;
        case KOp::sva_tick:
            execute_sva_tick(body, registers, inst, member_index);
            break;
        case KOp::sva_outcome:
            execute_sva_outcome(registers, inst, member_index);
            break;
        case KOp::sva_report:
            execute_sva_report(inst, member_index);
            break;
        case KOp::sva_sampled_load:
            if (inst.aux == 4U && inst.sub == 2U && std::fegetround() != FE_TONEAREST) {
                // $realtime's division is defined in the nearest rounding
                // mode only (systemverilog_time_function).
                fail_at(at, "SystemVerilog time query failed (error "
                        + std::to_string(static_cast<unsigned>(
                            SystemVerilogScalarError::UnsupportedRoundingMode))
                        + ")");
            }
            execute_sva_sampled_load(body, registers, inst, member_index);
            break;
        case KOp::constant:
            registers[inst.d] = { inst.imm_a, inst.imm_b };
            break;
        case KOp::copy:
            registers[inst.d] = registers[inst.x];
            if (weak_body && (mode & u_aware) == 0U) {
                // A Logic4 destination reads '-' (the word Z) as X.
                registers[inst.d] = kw::coerce_weak(registers[inst.x], weak(inst.x));
            }
            break;
        case KOp::load_slot:
            registers[inst.d] = { arena_[inst.x], arena_[inst.x + 1U] };
            break;
        case KOp::load_field:
            registers[inst.d] = read_field(inst.x, inst.offset, inst.width);
            break;
        case KOp::load_host:
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, { }, { }, { }, inst.x, &body.wide_registers);
            break;
        case KOp::binary:
            registers[inst.d] = kw::binary(static_cast<BinaryOperator>(inst.sub),
                registers[inst.x], registers[inst.y], inst.width);
            if (static_cast<BinaryOperator>(inst.sub) == BinaryOperator::vhdl_match_equal) {
                // 'U' elements and the weak '-' take part (kernel_word).
                registers[inst.d] = kw::vhdl_match_equal9(registers[inst.x],
                    unknown(inst.x), weak(inst.x), registers[inst.y], unknown(inst.y),
                    weak(inst.y), inst.width).value;
            }
            // 'U' and X differ only in the 'U' mask.
            // A weak element differs from the strong one its word holds
            // (the enumeration compare of std_ulogic values).
            if (static_cast<BinaryOperator>(inst.sub) == BinaryOperator::case_equal
                && (unknown(inst.x) != unknown(inst.y)
                    || weak(inst.x) != weak(inst.y))) {
                registers[inst.d] = { };
            }
            break;
        case KOp::reduce:
            registers[inst.d] = inst.aux == reduce_nine_valued
                ? kw::reduce9(static_cast<ReductionOperator>(inst.sub),
                      registers[inst.x], unknown(inst.x), inst.width).value
                : kw::reduce_sub(inst.sub, registers[inst.x], inst.width);
            break;
        case KOp::unary_not:
            registers[inst.d] = kw::unary_not(registers[inst.x], inst.width);
            break;
        case KOp::logical_not:
            registers[inst.d] = kw::logical_not(registers[inst.x]);
            break;
        case KOp::logical_binary:
            registers[inst.d] = kw::logical_binary(
                static_cast<LogicalBinaryOperator>(inst.sub), registers[inst.x],
                registers[inst.y]);
            break;
        case KOp::shift:
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, registers[inst.x], registers[inst.y], { },
                0U, &body.wide_registers);
            scratch().last_unknown = result_unknown;
            scratch().last_weak = result_weak;
            break;
        case KOp::extract:
            if (inst.sub == 3U) {
                // A wide register's chunks.
                const auto field = wide_field(registers, inst.x,
                    static_cast<std::uint32_t>(inst.imm_b), inst.imm_a != 0U,
                    inst.offset, inst.width);
                scratch().last_unknown = field.unknown;
                scratch().last_weak = field.weak;
                registers[inst.d] = field.value;
                break;
            }
            registers[inst.d] = inst.sub == 2U
                ? evaluate_slow(body, inst, at, member_index, origin, { }, { }, { },
                      0U, &body.wide_registers)
                : kw::extract(registers[inst.x], inst.offset, inst.width);
            break;
        case KOp::insert:
            registers[inst.d] = kw::insert(registers[inst.x], registers[inst.y],
                inst.offset, inst.width);
            break;
        case KOp::concat: {
            Word result { };
            std::uint32_t offset = 0U;
            for (std::uint32_t index = inst.x; index-- > 0U;) {
                const auto& operand = body.concat[inst.aux + index];
                result = kw::insert(result, registers[operand.reg], offset,
                    operand.width);
                offset += operand.width;
            }
            registers[inst.d] = result;
            break;
        }
        case KOp::conditional:
            registers[inst.d] = kw::conditional(registers[inst.x],
                registers[inst.y], registers[inst.z], inst.width);
            break;
        case KOp::two_state:
            registers[inst.d] = kw::to_two_state(registers[inst.x]);
            break;
        case KOp::dynamic_extract:
        case KOp::dynamic_part_select:
            scratch().wide_file = registers;
            registers[inst.d] = inst.sub == 1U
                ? evaluate_slow(body, inst, at, member_index,
                      origin, { }, registers[inst.y], { }, inst.x,
                      &body.wide_registers)
                : evaluate_slow(body, inst, at, member_index,
                      origin,
                      inst.sub >= 2U ? Word { } : registers[inst.x],
                      registers[inst.y],
                      inst.sub >= 2U ? Word { }
                                     : Word { unknown(inst.x), weak(inst.x) },
                      0U, &body.wide_registers);
            break;
        case KOp::wide_load:
        case KOp::wide_copy:
        case KOp::wide_const:
        case KOp::wide_concat:
        case KOp::wide_store:
            // A host signal's dynamic write (wide_store sub 3) takes its
            // index or part base from register y.
            execute_wide(body, registers, inst, at, member_index, origin,
                inst.op == KOp::wide_store && inst.sub == 3U && inst.imm_a != 0U
                    ? registers[inst.y] : Word { },
                Word { }, { }, inst.op == KOp::wide_load ? inst.x : inst.d);
            break;
        case KOp::wide_part_insert:
            execute_wide(body, registers, inst, at, member_index, origin,
                registers[inst.y], Word { unknown(inst.y), weak(inst.y) },
                registers[inst.z], 0U);
            break;
        case KOp::wide_alu:
            if (const char* message = execute_wide_alu(body, registers, inst)) {
                fail_at(at, message);
            }
            break;
        case KOp::dynamic_insert:
        case KOp::dynamic_part_insert:
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, registers[inst.x], registers[inst.y],
                registers[inst.z], 0U, &body.wide_registers);
            break;
        case KOp::jump:
            pc = inst.d;
            if (loop_entry && enter_native(pc, at)) [[unlikely]] {
                return;
            }
            break;
        case KOp::branch: {
            const auto value = kw::bit(inst.sub == 2U
                    ? evaluate_slow(body, inst, at, member_index, origin, { }, { },
                          { }, 0U, &body.wide_registers)
                    : registers[inst.x],
                0U);
            if (value == Logic4::one) {
                pc = inst.y;
            } else if (value == Logic4::zero
                || (inst.flags & flag_linear) != 0U) {
                pc = inst.z;
            } else {
                fail_at(at, "branch condition is unknown or high impedance");
            }
            if (loop_entry && enter_native(pc, at)) [[unlikely]] {
                return;
            }
            break;
        }
        case KOp::store_slot:
            write_slot_word(inst.d, registers[inst.x], inst.offset, inst.width,
                member_index);
            break;
        case KOp::store_slot_nba:
        case KOp::store_slot_dynamic:
        case KOp::store_slot_part:
        case KOp::store_host:
            effect_slow(body, inst, at, member_index, origin,
                registers[inst.x],
                inst.op == KOp::store_slot_nba
                        || (inst.op == KOp::store_host && inst.aux == 0U)
                    ? Word { } : registers[inst.y],
                inst.op == KOp::store_host || inst.op == KOp::store_slot_part
                        || inst.op == KOp::store_slot_dynamic
                    ? Word { unknown(inst.x), weak(inst.x) } : Word { },
                inst.d);
            break;
        case KOp::mem_read:
            if (inst.sub == 2U) {
                // A part of an element in place (H5-E); no masks.
                scratch().last_unknown = 0U;
                scratch().last_weak = 0U;
                if (!read_part_in_place(body, registers, inst)) {
                    throw KernelDeopt { at, false };
                }
                break;
            }
            if (inst.sub == 1U) {
                // An element of more than 64 bits (execute_wide).
                execute_wide(body, registers, inst, at, member_index, origin,
                    registers[inst.y], Word { }, { }, inst.x);
                break;
            }
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, { }, registers[inst.y], { }, inst.x,
                &body.wide_registers);
            break;
        case KOp::mem_write:
            if (inst.sub == 2U) {
                if (!write_part_in_place(body, registers, inst,
                        (inst.imm_b & 1U) != 0U ? Word { unknown(inst.x), weak(inst.x) }
                                                : Word { })) {
                    throw KernelDeopt { at, false };
                }
                break;
            }
            if (inst.sub == 1U) {
                execute_wide(body, registers, inst, at, member_index, origin,
                    registers[inst.y], Word { },
                    inst.aux != 0U ? registers[inst.z] : Word { }, inst.d);
                break;
            }
            // z: the part's base, or a four-plane element's masks.
            effect_slow(body, inst, at, member_index, origin,
                registers[inst.x], registers[inst.y],
                inst.aux != 0U ? registers[inst.z]
                    : (inst.imm_b & static_kernel_detail::mem_nine_valued) != 0U
                    ? Word { unknown(inst.x), weak(inst.x) }
                    : Word { },
                inst.d);
            break;
        case KOp::mem_copy:
            effect_slow(body, inst, at, member_index, origin, { inst.x, 0U },
                { }, { }, inst.d);
            break;
        case KOp::dyn: {
            auto& header = dynamic_headers_[containers_[inst.aux].dynamic_header];
            const auto sub = static_cast<static_kernel_detail::DynOp>(inst.sub);
            if (sub == static_kernel_detail::DynOp::aggregate_unpack
                || sub == static_kernel_detail::DynOp::aggregate_pack) {
                aggregate_slot_transfer(body, inst, member_index);
                break;
            }
            if (sub == static_kernel_detail::DynOp::aggregate_element_read
                || sub == static_kernel_detail::DynOp::aggregate_element_write) {
                const auto failure = static_kernel_detail::execute_dyn_aggregate_element(inst,
                    sub == static_kernel_detail::DynOp::aggregate_element_read
                        ? dynamic_headers_[containers_[inst.z].dynamic_header] : header,
                    sub == static_kernel_detail::DynOp::aggregate_element_read
                        ? header : dynamic_headers_[containers_[inst.z].dynamic_header],
                    registers, body.predicate_words.data()
                        + static_cast<std::size_t>(inst.x)
                            * static_kernel_detail::dyn_graph_node_words);
                if (static_kernel_detail::dyn_warning(failure)) {
                    warn(member_index, static_kernel_detail::dyn_fail_message(failure));
                } else if (failure != static_kernel_detail::DynFailure::none) {
                    fail_at(at, static_kernel_detail::dyn_fail_message(failure));
                }
                break;
            }
            if (static_kernel_detail::dyn_stream(sub)) {
                const bool paired = inst.z != no_container;
                static_kernel_detail::execute_dyn_stream(inst, header, containers_[inst.aux].type,
                    paired ? &dynamic_headers_[containers_[inst.z].dynamic_header] : nullptr,
                    paired ? &containers_[inst.z].type : nullptr, registers,
                    members_[member_index].process,
                    members_[member_index].original_instruction(origin + at));
                break;
            }
            if (static_kernel_detail::dyn_whole(sub)) {
                const auto* other = inst.z == no_container ? nullptr
                    : &dynamic_headers_[containers_[inst.z].dynamic_header];
                const auto* third = static_kernel_detail::dyn_third_container(sub)
                    ? &dynamic_headers_[containers_[inst.y].dynamic_header]
                    : nullptr;
                static_kernel_detail::execute_dyn_whole(inst, body, header,
                    containers_[inst.aux].type, other,
                    inst.z == no_container ? nullptr : &containers_[inst.z].type, third,
                    registers, [&] { return next_member_random(member_index); });
                break;
            }
            const bool string_file = static_kernel_detail::dyn_uses_string_file(inst);
            const auto* other = inst.z == no_container || string_file ? nullptr
                : &dynamic_headers_[containers_[inst.z].dynamic_header];
            auto* strings = string_file
                ? members_[containers_[inst.z].string_member].strings.data()
                : nullptr;
            const auto failure = static_kernel_detail::execute_dyn(inst, header,
                other, registers, strings);
            if (static_kernel_detail::dyn_warning(failure)) {
                warn(member_index, static_kernel_detail::dyn_fail_message(failure));
            } else if (failure != static_kernel_detail::DynFailure::none) {
                fail_at(at, static_kernel_detail::dyn_fail_message(failure));
            }
            break;
        }
        case KOp::random: {
            // The reference's draw (Impl::random_value) from the stream
            // generated code draws from.
            std::optional<PackedLogic4> maximum;
            std::optional<PackedLogic4> minimum;
            if ((inst.imm_a & 1U) != 0U) {
                maximum = PackedLogic4::from_aval_bval(
                    static_cast<std::size_t>(inst.imm_b & 0xFFFF'FFFFU), registers[inst.x].a,
                    registers[inst.x].b);
            }
            if ((inst.imm_a & 2U) != 0U) {
                minimum = PackedLogic4::from_aval_bval(static_cast<std::size_t>(inst.imm_b >> 32U),
                    registers[inst.y].a, registers[inst.y].b);
            }
            const auto value = impl_.random_value(*random_state_table()[member_index],
                static_cast<RandomKind>(inst.sub), maximum, minimum);
            const auto low = value.low_word();
            registers[inst.d] = Word { low.aval, low.bval };
            break;
        }
        case KOp::scalar:
            if (const auto failure = static_kernel_detail::execute_scalar(inst, registers)) {
                fail_at(at, *failure);
            }
            break;
        case KOp::coverage: {
            // The reference's updates (CodeCoverageHit, and
            // record_code_coverage_toggles over the known bits, ascending).
            const auto base = static_cast<std::uint32_t>(inst.imm_a);
            if ((inst.sub & static_kernel_detail::coverage_toggle) == 0U) {
                record_coverage(member_index, inst.aux, CodeCoverageCounterId { base });
                break;
            }
            const auto bits = static_cast<std::uint32_t>(inst.imm_b);
            const auto chunks = (inst.sub & static_kernel_detail::coverage_wide) != 0U
                ? static_kernel_detail::wide_chunks(bits) : 1U;
            for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                const auto left = bits - 64U * chunk;
                const auto mask = left >= 64U ? ~std::uint64_t { 0 }
                                              : (std::uint64_t { 1 } << left) - 1U;
                const auto& before = registers[inst.x + chunk];
                const auto& after = registers[inst.y + chunk];
                const auto known = ~before.b & ~after.b & mask;
                const auto rise = known & ~before.a & after.a;
                const auto fall = known & before.a & ~after.a;
                for (auto changed = rise | fall; changed != 0U; changed &= changed - 1U) {
                    const auto bit = 64U * chunk
                        + static_cast<std::uint32_t>(std::countr_zero(changed));
                    const bool rose = ((rise >> (bit % 64U)) & 1U) != 0U;
                    record_coverage(member_index, inst.aux,
                        CodeCoverageCounterId {
                            body.coverage_counters[base + 2U * bit + (rose ? 0U : 1U)] });
                }
            }
            break;
        }
        case KOp::str: {
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::plusarg) {
                if (inst.imm_a == 2U) {
                    // $reset_count and $reset_value (IEEE 1800-2023 D.8).
                    registers[inst.d] = { static_cast<std::uint32_t>(inst.imm_b == 1U
                                              ? impl_.reset_count_result
                                              : impl_.reset_value_result),
                        0U };
                    break;
                }
                auto& strings = members_[containers_[inst.aux].string_member].strings;
                const auto selected
                    = select_plusarg(impl_.plusargs, strings[inst.z].view(), false);
                if (inst.imm_a == 1U) {
                    strings[inst.offset] = selected.value_or(std::string_view { });
                }
                registers[inst.d] = { selected ? 1U : 0U, 0U };
                break;
            }
            auto& strings = members_[containers_[inst.aux].string_member].strings;
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::read_object) {
                strings[inst.offset] = impl_.string_object_storage(
                    static_cast<StringObjectId>(inst.imm_a));
                break;
            }
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::write_object) {
                store_string_object(member_index,
                    static_cast<StringObjectId>(inst.imm_a), strings[inst.z].view());
                break;
            }
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::write_object_nba) {
                queue_string_update(member_index,
                    static_cast<StringObjectId>(inst.imm_a), strings[inst.z].str());
                break;
            }
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::format) {
                try {
                    const auto* record = body.string_formats.data() + inst.imm_a;
                    const auto kind = static_kernel_detail::string_format_value_kind(record);
                    const auto value = inst.width == 0U ? PackedLogic4 { 1, Logic4::zero }
                        : (inst.flags & static_kernel_detail::str_format_wide) != 0U
                        ? wide_value_at(registers,
                              inst.x
                                  | ((inst.flags & static_kernel_detail::str_format_masks) != 0U
                                          ? static_kernel_detail::wide_unknown_flag
                                          : 0U),
                              inst.width, kind)
                        : static_kernel_detail::uword_value(registers[inst.x], unknown(inst.x),
                              inst.width, kind, weak(inst.x));
                    const auto field_width = inst.imm_b == 0U
                        ? PackedLogic4 { 1, Logic4::zero }
                        : static_kernel_detail::uword_value(registers[inst.y], unknown(inst.y),
                              static_cast<std::uint32_t>(inst.imm_b),
                              static_kernel_detail::string_format_width_kind(record),
                              weak(inst.y));
                    static_kernel_detail::append_str_format(record, strings[inst.offset], value,
                        strings[inst.z].view(), field_width, kernel_now(), impl_.time_format);
                } catch (const std::exception& error) {
                    fail_at(at, error.what());
                }
                break;
            }
            if (static_cast<static_kernel_detail::StrOp>(inst.sub)
                == static_kernel_detail::StrOp::method) {
                try {
                    const auto flags = inst.flags;
                    const auto value = static_kernel_detail::execute_str_method(inst.imm_a, flags,
                        strings[inst.z],
                        (flags & static_kernel_detail::str_method_argument) != 0U
                            ? strings[static_cast<std::size_t>(inst.imm_b)].view()
                            : std::string_view { },
                        (flags & static_kernel_detail::str_method_first) != 0U
                            ? registers[inst.x] : Word { },
                        (flags & static_kernel_detail::str_method_second) != 0U
                            ? registers[inst.y] : Word { },
                        (flags & static_kernel_detail::str_method_string) != 0U
                            ? &strings[inst.offset] : nullptr,
                        time_resolution_ != 0U
                            ? time_resolution_ : impl_.time_format.resolution_femtoseconds);
                    if ((flags & static_kernel_detail::str_method_scalar) != 0U) {
                        registers[inst.d] = { value, 0U };
                    }
                } catch (const std::exception& error) {
                    fail_at(at, error.what());
                }
                break;
            }
            const auto failure = static_kernel_detail::execute_str(inst, body, strings.data(),
                registers);
            if (failure != static_kernel_detail::DynFailure::none) {
                fail_at(at, static_kernel_detail::dyn_fail_message(failure));
            }
            break;
        }
        case KOp::wide_move:
            effect_slow(body, inst, at, member_index, origin, { inst.x, 0U },
                inst.sub == 1U ? registers[inst.y] : Word { }, { }, inst.d);
            break;
        case KOp::load_field9:
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, { }, { }, { }, inst.x, &body.wide_registers);
            break;
        case KOp::load_slot9:
            // x is the slot (passed as the resolved binding), not a register.
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, { }, { }, { }, inst.x, &body.wide_registers);
            break;
        case KOp::integer_binary:
        case KOp::integer_unary:
            registers[inst.d] = evaluate_slow(body, inst, at, member_index,
                origin, registers[inst.x],
                inst.op == KOp::integer_binary ? registers[inst.y] : Word { },
                { }, inst.x, &body.wide_registers);
            break;
        case KOp::store_vhdl:
            effect_slow(body, inst, at, member_index, origin, registers[inst.x],
                inst.sub == 1U || inst.sub == 3U ? registers[inst.y] : Word { },
                { unknown(inst.x), weak(inst.x) }, inst.d);
            break;
        case KOp::integer_check:
        case KOp::assert_check:
            effect_slow(body, inst, at, member_index, origin, registers[inst.x],
                { }, { }, 0U);
            break;
        case KOp::call: {
            if (inst.z == 0U) {
                effect_slow(body, inst, at, member_index, origin, { }, { }, { },
                    0U);
                pc = inst.d;
                break;
            }
            const auto pointer = registers[inst.x];
            if ((pointer.b & kw::mask(32U)) != 0U) {
                fail_at(at, "call-stack pointer is unknown");
            }
            const auto depth = pointer.a & kw::mask(32U);
            if ((inst.flags & flag_linear) != 0U) {
                // The body's growable stack.
                grow_call_stack(body.call_entries, depth, member_index, origin + at);
                body.call_entries.entries[depth] = inst.imm_a;
                registers[inst.x] = { depth + 1U, 0U };
                pc = inst.d;
                break;
            }
            if (depth >= inst.z) {
                fail_at(at, "call-stack capacity is exhausted");
            }
            registers[inst.y + depth] = { inst.imm_a, 0U };
            registers[inst.x] = { depth + 1U, 0U };
            pc = inst.d;
            break;
        }
        case KOp::ret: {
            if (inst.z == 0U) {
                const auto target = evaluate_slow(body, inst, at, member_index,
                    origin, { }, { }, { }, 0U, &body.wide_registers);
                pc = target.a == current->body_end
                    ? size : static_cast<std::uint32_t>(target.a);
                break;
            }
            const auto pointer = registers[inst.x];
            if ((pointer.b & kw::mask(32U)) != 0U) {
                fail_at(at, "call-stack pointer is unknown");
            }
            const auto depth = pointer.a & kw::mask(32U);
            if ((inst.flags & flag_linear) != 0U) {
                if (depth == 0U) {
                    fail_at(at, "call-stack underflow");
                }
                const auto linear_target = body.call_entries.entries[depth - 1U];
                if (linear_target >= current->operations().size()) {
                    fail_at(at, "call-stack return target is invalid");
                }
                registers[inst.x] = { depth - 1U, 0U };
                pc = linear_target == current->body_end
                    ? size : static_cast<std::uint32_t>(linear_target);
                break;
            }
            if (depth == 0U || depth > inst.z) {
                fail_at(at, "call-stack underflow");
            }
            const auto target = registers[inst.y + depth - 1U];
            if (target.b != 0U || target.a >= current->operations().size()) {
                fail_at(at, "call-stack return target is invalid");
            }
            registers[inst.x] = { depth - 1U, 0U };
            // VHDL bodies map SimIR operation n to instruction n; the wait
            // is the exit.
            pc = target.a == current->body_end ? size
                                               : static_cast<std::uint32_t>(target.a);
            break;
        }
        case KOp::frame_push: {
            const auto& save = body.frame_saves[inst.aux];
            const auto depth = registers[inst.x].a & kw::mask(32U);
            grow_frame_stack(body.frame_entries, depth, save.pairs, member_index,
                origin + at);
            auto* base = body.frame_entries.entries + 2U * depth;
            base[0] = save.identity;
            base[1] = 0U;
            for (auto item = save.item_begin; item < save.item_end; ++item) {
                const auto& entry = body.frame_items[item];
                for (std::uint32_t pair = 0U; pair < entry.count; ++pair) {
                    base[2U * (1U + entry.offset + pair)]
                        = registers[entry.index + pair].a;
                    base[2U * (1U + entry.offset + pair) + 1U]
                        = registers[entry.index + pair].b;
                }
            }
            registers[inst.x] = { depth + save.pairs, 0U };
            if (inst.sub != 0U) {
                // The frame's strings, containers and private arrays.
                frame_storage(member_index, inst.y, true, &body, &body, inst.aux);
            }
            break;
        }
        case KOp::frame_pop: {
            const auto& save = body.frame_saves[inst.aux];
            const auto depth = registers[inst.x].a & kw::mask(32U);
            if (depth < save.pairs
                || body.frame_entries.entries[2U * (depth - save.pairs)]
                    != save.identity) {
                fail_at(at, "automatic callable frame stack mismatch");
            }
            const auto top = depth - save.pairs;
            const auto* base = body.frame_entries.entries + 2U * top;
            for (auto item = save.item_begin; item < save.item_end; ++item) {
                const auto& entry = body.frame_items[item];
                for (std::uint32_t pair = 0U; pair < entry.count; ++pair) {
                    registers[entry.index + pair]
                        = { base[2U * (1U + entry.offset + pair)],
                              base[2U * (1U + entry.offset + pair) + 1U] };
                }
            }
            registers[inst.x] = { top, 0U };
            if (inst.sub != 0U) {
                frame_storage(member_index, inst.y, false, &body, &body, inst.aux);
            }
            break;
        }
        case KOp::suspend:
            behavioral_suspended_ = inst.x;
            return;
        case KOp::step:
            // Operation-tier bodies run only as native code.
            throw std::logic_error { "static kernel bytecode met an operation-tier step" };
        case KOp::sampled_snapshot:
            // The Preponed copy (IEEE 1800-2023 4.4.2.1; run_sampled_snapshot).
            std::copy_n(arena_.data() + inst.x, 2U * static_cast<std::size_t>(inst.z),
                arena_.data() + inst.y);
            break;
        }
        if (mode == 0U) {
            continue;
        }
        if ((mode & u_clear) != 0U) {
            set_unknown(inst.d, 0U);
        } else if ((mode & u_aware) != 0U) {
            switch (inst.op) {
            case KOp::load_slot9:
            case KOp::load_field9:
            case KOp::load_host:
            case KOp::dynamic_extract:
            case KOp::dynamic_part_select:
            case KOp::shift:
            // A four-plane element's masks (mem_nine_valued).
            case KOp::mem_read:
                set_unknown(inst.d, scratch().last_unknown, scratch().last_weak);
                break;
            case KOp::extract:
                if (inst.sub >= 2U) {
                    set_unknown(inst.d, scratch().last_unknown, scratch().last_weak);
                } else {
                    set_unknown(inst.d, result_unknown, result_weak);
                }
                break;
            case KOp::store_vhdl:
            case KOp::generic:
            // E2 K2: the helper stores its results with their masks.
            case KOp::file:
            case KOp::string_report:
            case KOp::net_delay:
            // E2 K1: generic_store_results writes the masks.
            case KOp::vital_delay:
            case KOp::vital_check:
            case KOp::vital_memory:
            case KOp::host_attribute:
            case KOp::vhdl_assert:
            // Writes its result's masks itself.
            case KOp::shaped:
            // A format writes a string (u_aware only as StrOp::format).
            case KOp::str:
            // Wide registers hold their own 'U' masks.
            case KOp::wide_load:
            case KOp::wide_copy:
            case KOp::wide_const:
            case KOp::wide_concat:
            case KOp::wide_store:
            case KOp::wide_part_insert:
            case KOp::wide_alu:
            // Define no register: `d` is no destination (a coverage
            // instruction's is 0, a slot store's names the slot), so the
            // masks of the register it numbers stay as they are.
            case KOp::coverage:
            case KOp::store_slot_part:
            case KOp::store_slot_dynamic:
            // Stores its source's masks in the element (d the container).
            case KOp::mem_write:
                break;
            default:
                set_unknown(inst.d, result_unknown, result_weak);
                break;
            }
        }
    }
    } catch (KernelDeopt& deopt) {
        if (deopt.resume == 0xffffffffU) {
            deopt.resume = executing;
        }
        throw;
    }
}

void Interpreter::Impl::StaticKernel::handle_deopt(const std::uint32_t member_index,
    CompiledBody& body, const KernelDeopt& deopt)
{
    ++interpreted_deopts_;
    auto& member = members_[member_index];
    if (profile_) {
        ++profile_deopts_;
        profile_member_deopts_.resize(members_.size(), 0U);
        ++profile_member_deopts_[member_index];
        if (member_index < profile_names_.size()
            && deopt.resume < member.operations().size()) {
            std::string key = profile_names_[member_index];
            std::erase_if(key, [](const char c) {
                return std::isdigit(static_cast<unsigned char>(c)) != 0;
            });
            visit_operation([&](const auto& op) {
                int status = 0;
                char* name = abi::__cxa_demangle(typeid(op).name(), nullptr,
                    nullptr, &status);
                std::string text = name != nullptr ? name : "?";
                std::free(name);
                key += " @" + std::to_string(deopt.resume)
                    + (deopt.executed ? "x " : " ")
                    + text.substr(text.rfind(':') + 1U);
            }, member.operations()[deopt.resume]);
            ++profile_generic_ops_["deopt " + key];
        }
    }
    for (std::size_t reg = 0U; reg < member.registers.size(); ++reg) {
        const auto width = body.register_widths[reg];
        if (reg == deopt.keep || width == 0U) {
            continue;
        }
        const auto kind = reg < member.register_kinds.size()
            ? member.register_kinds[reg] : ValueKind::logic4;
        if (width > 64U) {
            if (reg < body.wide_base.size() && body.wide_base[reg] != 0U) {
                member.registers[reg] = wide_value(body, body.registers.data(),
                    static_cast<std::uint32_t>(reg), kind);
            } else if (reg < body.wide_registers.size()) {
                member.registers[reg] = body.wide_registers[reg];
            }
            continue;
        }
        const bool shadowed = body.shadow_base != 0U && body.tracked[reg] != 0U;
        const auto unknown = shadowed ? body.registers[body.shadow_base + reg].a : 0U;
        const auto weak = shadowed && body.weak != 0U
            ? body.registers[body.shadow_base + reg].b : 0U;
        member.registers[reg] = uword_value(body.registers[reg], unknown,
            width, kind, weak);
    }
    for (const auto& [reg, container] : body.elided_loads) {
        if (reg != deopt.keep && reg < member.registers.size() && container < containers_.size()) {
            member.registers[reg] = container_element(containers_[container], 0U);
        }
    }
    if (body.call_stack_base != 0U) {
        // The compiled stack's live entries continue on the runtime stack.
        const auto depth = body.registers[body.call_stack_base].a;
        member.call_stack.clear();
        for (std::uint64_t entry = 0U; entry < depth; ++entry) {
            member.call_stack.push_back(
                static_cast<InstructionIndex>(body.call_entries.entries[entry]));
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
        body.registers[body.call_stack_base] = { };
    }
    const InterpretingScope scope { *this, InterpretedCause::deopt };
    run_generic_from(member_index, deopt.executed ? deopt.resume + 1U
                                                  : deopt.resume);
    sync_compiled_registers(member_index);
}

bool Interpreter::Impl::StaticKernel::wide_part_insert(CompiledBody& body,
    const Word* registers, const DynamicPartInsert& insert,
    const std::uint32_t base, const bool logic9_source)
{
    // A narrow, known field written into a wide register in place (the
    // reference path copies the whole value twice). A field without
    // unknown ('U'-tracked) bits holds its Logic4 value, which insert_word
    // promotes into a Logic9 target as the reference operand would be.
    // Anything else - unknown bits, mixed kinds, a write outside the
    // target - takes that path.
    const auto destination = base + insert.destination;
    const auto target = base + insert.target;
    const auto source = base + insert.source;
    const auto index = base + insert.selection.base;
    const auto& widths = body.register_widths;
    // A field with 'U' or weak elements takes the reference path (the
    // wide target's Logic9 planes are the reference's).
    const auto unknown = [&](const std::uint32_t reg) -> std::uint64_t {
        return body.shadow_base != 0U && reg < body.tracked.size()
                && body.tracked[reg] != 0U
            ? registers[body.shadow_base + reg].a
                | (body.weak != 0U ? registers[body.shadow_base + reg].b : 0U)
            : 0U;
    };
    const auto chunked = [&](const std::uint32_t reg) {
        return reg < body.wide_base.size() && body.wide_base[reg] != 0U;
    };
    if (destination >= widths.size() || target >= widths.size()
        || source >= widths.size() || index >= widths.size()
        || chunked(destination) || chunked(target)
        || widths[destination] <= 64U || widths[target] != widths[destination]
        || widths[source] > 64U || widths[source] != insert.selection.width
        || widths[index] != 32U || unknown(source) != 0U
        || unknown(index) != 0U
        || body.wide_registers[target].is_logic9() != logic9_source) {
        return false;
    }
    const auto write = kw::dynamic_part_write(registers[source],
        registers[index], insert.selection);
    // The bound is the target value's own width: a register without a fixed
    // width (polymorphic) has none in register_widths.
    const auto target_width = body.wide_registers[target].width();
    if (!write.valid
        || (write.write
            && (write.write->offset > target_width
                || write.write->width > target_width - write.write->offset))) {
        return false;
    }
    if (destination != target) {
        body.wide_registers[destination] = body.wide_registers[target];
    }
    if (write.write) {
        body.wide_registers[destination].insert_word(
            Logic4Word { write.write->width, write.write->value.a,
                write.write->value.b },
            write.write->offset);
    }
    return true;
}

PackedLogic4 Interpreter::Impl::StaticKernel::register_operand(
    const CompiledBody& body, const Word* registers,
    const std::uint32_t member_index, const std::uint32_t base,
    const RegisterId reg) const
{
    const auto& member = members_[member_index];
    const auto index = base + reg;
    const auto width = body.register_widths[index];
    if (width == 0U) {
        // A null array's value has no element (IEEE 1076-2008 5.3.2.2).
        PackedLogic4 null;
        return reg < member.register_kinds.size()
                && member.register_kinds[reg] == ValueKind::logic9
            ? null.promoted_to_logic9() : null;
    }
    if (width <= 64U) {
        const auto kind = reg < member.register_kinds.size()
            ? member.register_kinds[reg] : ValueKind::logic4;
        const bool shadowed = body.shadow_base != 0U
            && index < body.tracked.size() && body.tracked[index] != 0U;
        const auto unknown = shadowed ? registers[body.shadow_base + index].a : 0U;
        const auto weak = shadowed && body.weak != 0U
            ? registers[body.shadow_base + index].b : 0U;
        return uword_value(registers[index], unknown, width, kind, weak);
    }
    if (index < body.wide_base.size() && body.wide_base[index] != 0U) {
        const auto kind = reg < member.register_kinds.size()
            ? member.register_kinds[reg] : ValueKind::logic4;
        return wide_value(body, registers, index, kind);
    }
    return body.wide_registers[index];
}

void Interpreter::Impl::StaticKernel::generic_load_operands(CompiledBody& body,
    const Word* registers, const KInst& inst, const std::uint32_t member_index,
    const std::vector<RegisterId>& reads)
{
    auto& member = members_[member_index];
    for (const auto reg : reads) {
        member.registers[reg]
            = register_operand(body, registers, member_index, inst.y, reg);
    }
}

void Interpreter::Impl::StaticKernel::execute_projected_write(
    const CompiledBody& body, const Word* registers, const KInst& inst,
    const std::uint32_t member_index)
{
    // KOp::net_delay, sub 1: y the operation. The operation's registers
    // (sources, run-time delays, a dynamic index) are in the register file.
    projected_operation(member_index, inst.y,
        [&](const RegisterId reg) {
            return register_operand(body, registers, member_index, 0U, reg);
        });
}

void Interpreter::Impl::StaticKernel::generic_load_written(CompiledBody& body,
    const Word* registers, const KInst& inst, const std::uint32_t member_index,
    const std::vector<RegisterId>& reads, const std::vector<WrittenRegister>& writes)
{
    // An operation with several results (a file scan's targets and success,
    // a line read's target) may leave some of them as they are: they take the
    // compiled register's value first, so that storing every result back
    // changes nothing it did not write.
    if (writes.size() < 2U) {
        return;
    }
    auto& member = members_[member_index];
    for (const auto& written : writes) {
        if (std::ranges::find(reads, written.reg) != reads.end()) {
            continue;
        }
        member.registers[written.reg]
            = register_operand(body, registers, member_index, inst.y, written.reg);
    }
}

void Interpreter::Impl::StaticKernel::execute_net_delay(
    const CompiledBody& body, const Word* registers, const KInst& inst,
    const std::uint32_t member_index)
{
    // KOp::net_delay: x the source register, y the operation. The kernel's
    // delayed write holds its pending changes as timers.
    if (inst.sub == 1U) {
        // A VHDL projected assignment (IEEE 1076-2019 10.5.2.2).
        execute_projected_write(body, registers, inst, member_index);
        return;
    }
    auto value = register_operand(body, registers, member_index, 0U, inst.x);
    if (auto* const lane = worker_lane_; lane != nullptr) {
        // A worker's write waits for the leader's replay (emit_lane_output),
        // which schedules it at the member's place in the serial order.
        LaneOutput output;
        output.kind = LaneOutput::Kind::net_delay;
        output.member = member_index;
        output.pc = inst.y;
        output.value = std::move(value);
        lane->outputs.push_back(std::move(output));
        return;
    }
    net_delay_write(member_index, inst.y,
        operation_get<WriteNetDelay>(members_[member_index].operations()[inst.y]),
        value);
}


bool Interpreter::Impl::StaticKernel::generic_store_result(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const std::optional<RegisterId> write, const bool two_state_code)
{
    if (!write) {
        return false;
    }
    auto& member = members_[member_index];
    const auto index = inst.y + *write;
    const auto width = body.register_widths[index];
    auto& value = member.registers[*write];
    if (width > 64U) {
        if (index < body.wide_base.size() && body.wide_base[index] != 0U) {
            set_wide_value(body, registers, index, value);
        } else {
            body.wide_registers[index] = value;
        }
        return false;
    }
    if (value.width() != width) {
        fail(member_index, inst.x,
            "static kernel generic result width is inconsistent");
    }
    const auto word = exact_uword(value);
    const bool tracked = body.shadow_base != 0U
        && index < body.tracked.size() && body.tracked[index] != 0U;
    // A generic result is a source of the tracking (track_unknowns), so
    // every Logic9 result has its mask words; a Logic4 destination keeps
    // none (its value holds no 'U' or weak element).
    if (word && word->weak != 0U && body.weak == 0U) {
        // design_may_hold_weak is conservative: no source of a weak element
        // is missing from a design without weak support.
        throw std::logic_error { "static kernel met a weak std_logic value in a body without weak support" };
    }
    if (!word || ((word->unknown | word->weak) != 0U && !tracked)) {
        throw KernelDeopt { inst.x, true, *write };
    }
    registers[index] = word->value;
    if (tracked) {
        registers[body.shadow_base + index] = { word->unknown,
            body.weak != 0U ? word->weak : 0U };
    }
    // Two-state code cannot continue with a result with X or 'U' bits.
    return two_state_code && (word->value.b != 0U || word->unknown != 0U);
}

bool Interpreter::Impl::StaticKernel::generic_store_results(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const std::vector<WrittenRegister>& writes, const bool two_state_code)
{
    // Every register the operation wrote (a file operation's count, status
    // and targets) goes back to the compiled register file.
    bool stop = false;
    for (const auto& written : writes) {
        stop = generic_store_result(body, registers, inst, member_index,
                   std::optional<RegisterId> { written.reg }, two_state_code)
            || stop;
    }
    return stop;
}

void Interpreter::Impl::StaticKernel::note_generic_profile(
    const CompiledBody& body, const KInst& inst, const std::uint32_t member_index,
    const char* mangled, const std::vector<RegisterId>& regs,
    const std::optional<RegisterId> out, const std::string_view detail)
{
    int status = 0;
    char* name = abi::__cxa_demangle(mangled, nullptr, nullptr, &status);
    std::string key = name != nullptr ? name : "?";
    std::free(name);
    key = key.substr(key.rfind(':') + 1U);
    key += " w=";
    for (const auto reg : regs) {
        key += std::to_string(body.register_widths[inst.y + reg]) + ",";
    }
    if (out) {
        key += "->" + std::to_string(body.register_widths[inst.y + *out]);
    }
    key += detail;
    if (member_index < profile_names_.size()) {
        // The member, instance indices dropped (as for evaluate).
        auto who = " " + profile_names_[member_index];
        std::erase_if(who, [](const char c) {
            return std::isdigit(static_cast<unsigned char>(c)) != 0;
        });
        key += who;
    }
    ++profile_generic_ops_[key];
}

bool Interpreter::Impl::StaticKernel::execute_generic(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const bool two_state_code)
{
    // The bytecode runs the operation helper native code calls
    // (execute_generic_kind), so both tiers run one implementation of every
    // generic instruction.
    using Kind = bool (StaticKernel::*)(CompiledBody&, Word*, const KInst&,
        std::uint32_t, bool);
    static const auto kinds = []<std::size_t... K>(std::index_sequence<K...>) {
        std::array<Kind, static_kernel_detail::operation_kind_count> table { };
        ((table[K] = &StaticKernel::execute_generic_kind<K>), ...);
        return table;
    }(std::make_index_sequence<static_kernel_detail::operation_kind_count> { });
    // compile_once records each generic instruction's operation kind in
    // sub (as generated code calls its helper by it): no variant visit per
    // run.
    const std::size_t kind = inst.sub;
#ifndef NDEBUG
    if (kind != operation_kind_ordinal(members_[member_index].operations()[inst.x])) {
        throw std::logic_error { "static kernel generic instruction kind is stale" };
    }
#endif
    return (this->*kinds[kind])(body, registers, inst, member_index, two_state_code);
}

std::optional<bool> Interpreter::Impl::StaticKernel::shaped_element_read_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const VhdlShaped& op, const bool two_state_code)
{
    // v(i) of a one-dimensional array with run-time index ranges (IEEE
    // 1076-2008 5.3.2.2, 8.4) whose element fits a register: the element is
    // read from the reference-format register in place, without the generic
    // bridge's register copies. Any other case (an unknown or out-of-range
    // index, a result the body cannot hold) takes the bridge, which reports
    // or deoptimizes as it does for every generic instruction.
    auto& member = members_[member_index];
    if (op.operation != VhdlShapedOperation::element_read || op.operands.size() != 1U
        || !op.inner.empty() || profile_ || shadow_ != nullptr
        || reference_stores_reported() || !member.dynamic_container(op.source)) {
        return std::nullopt;
    }
    const auto& source = *member.dynamic_containers[op.source];
    const auto width = source.type.element_width;
    const auto index_at = inst.y + op.operands.front();
    const auto value_at = inst.y + op.value;
    if (source.shape.size() != 1U || source.elements.empty() || width == 0U
        || width > 64U || width != op.width || index_at >= body.register_widths.size()
        || value_at >= body.register_widths.size()
        || body.register_widths[value_at] != width) {
        return std::nullopt;
    }
    const auto index_width = body.register_widths[index_at];
    const auto tracked_at = [&](const std::uint32_t at) {
        return body.shadow_base != 0U && at < body.tracked.size()
            && body.tracked[at] != 0U;
    };
    const auto index_word = registers[index_at];
    if (index_width == 0U || index_width > 64U || index_word.b != 0U
        || (tracked_at(index_at) && registers[body.shadow_base + index_at].a != 0U)) {
        return std::nullopt;
    }
    const auto shift = 64U - index_width;
    const auto index = static_cast<std::int64_t>(index_word.a << shift) >> shift;
    const auto& range = source.shape.front();
    const auto low = range.descending ? range.right : range.left;
    const auto high = range.descending ? range.left : range.right;
    if (index < low || index > high) {
        return std::nullopt;
    }
    const auto position = range.descending
        ? static_cast<std::uint64_t>(range.left - index)
        : static_cast<std::uint64_t>(index - range.left);
    const auto& payload = source.elements.front();
    const auto offset = payload.width() - static_cast<std::size_t>(position + 1U) * width;
    const auto word = exact_uword(payload.extract_bits(offset, width));
    const bool tracked = tracked_at(value_at);
    if (!word || (word->weak != 0U && body.weak == 0U)
        || ((word->unknown | word->weak) != 0U && !tracked)) {
        return std::nullopt;
    }
    registers[value_at] = word->value;
    if (tracked) {
        registers[body.shadow_base + value_at] = { word->unknown,
            body.weak != 0U ? word->weak : 0U };
    }
    return two_state_code && (word->value.b != 0U || word->unknown != 0U);
}

std::optional<bool> Interpreter::Impl::StaticKernel::shaped_query_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const VhdlShaped& op, const bool two_state_code)
{
    // A'LEFT, 'LENGTH, ... of an array with run-time index ranges in a
    // reference-format register (REPLAN C3e): the attribute of its shape, as
    // execute_container_operation's query, straight to the destination
    // through the generic bridge's store. A value that is not a shaped array,
    // a missing dimension or a destination wider than a word takes the bridge.
    auto& member = members_[member_index];
    if (op.operation != VhdlShapedOperation::query || profile_ || shadow_ != nullptr
        || reference_stores_reported() || !member.dynamic_container(op.source)
        || op.value >= member.registers.size()) {
        return std::nullopt;
    }
    const auto& source = *member.dynamic_containers[op.source];
    if (!source.type.vhdl_shaped || source.elements.size() != 1U
        || source.shape.size() != source.type.vhdl_rank
        || op.dimension >= source.shape.size()) {
        return std::nullopt;
    }
    const auto& range = source.shape[op.dimension];
    const auto destination_width = member.registers[op.value].width();
    const auto width = op.width != 0U ? static_cast<std::size_t>(op.width)
        : destination_width == 0U ? 64U : destination_width;
    if (width == 0U || width > 64U) {
        return std::nullopt;
    }
    std::int64_t result { };
    switch (op.attribute) {
    case VhdlShapedAttribute::left:
        result = range.left;
        break;
    case VhdlShapedAttribute::right:
        result = range.right;
        break;
    case VhdlShapedAttribute::low:
        result = range.descending ? range.right : range.left;
        break;
    case VhdlShapedAttribute::high:
        result = range.descending ? range.left : range.right;
        break;
    case VhdlShapedAttribute::length: {
        // (simir_containers_shaped.cpp's shape_length.)
        const bool empty = range.descending ? range.left < range.right
                                            : range.left > range.right;
        result = empty ? 0
            : static_cast<std::int64_t>((range.descending
                      ? static_cast<std::uint64_t>(range.left)
                          - static_cast<std::uint64_t>(range.right)
                      : static_cast<std::uint64_t>(range.right)
                          - static_cast<std::uint64_t>(range.left))
                + 1U);
        break;
    }
    case VhdlShapedAttribute::ascending:
        result = range.descending ? 0 : 1;
        break;
    }
    // (signed_register_value: the two's complement bits at the width.)
    member.registers[op.value] = PackedLogic4::from_aval_bval(width,
        static_cast<std::uint64_t>(result) & kw::mask(static_cast<std::uint32_t>(width)), 0U);
    return generic_store_result(body, registers, inst, member_index,
        std::optional<RegisterId> { op.value }, two_state_code);
}

std::vector<Interpreter::Impl::StaticKernel::ObjectView>&
Interpreter::Impl::StaticKernel::object_views_of(const std::uint32_t member_index)
{
    // The member's registers naming a shared-value object (built on first
    // use, writes_object_in_place): view_flag_read / view_flag_written, and
    // view_flag_conflict for a register naming two objects, written
    // nonblocking, or naming an object another of the member's registers
    // names without both reading it and writing it back.
    if (object_views_.size() <= member_index) {
        object_views_.resize(members_.size());
    }
    auto& views = object_views_[member_index];
    if (!views.empty()) {
        return views;
    }
    const auto& member = members_[member_index];
    // (One entry past the registers marks the member's views built.)
    views.resize(std::max(member.container_registers.size(),
                     member.dynamic_containers.size())
        + 1U);
    const auto note = [&](const ContainerRegisterId reg, const ContainerRef object,
                          const std::uint8_t flag) {
        if (static_cast<std::size_t>(reg) + 1U >= views.size()) {
            views.resize(static_cast<std::size_t>(reg) + 2U);
        }
        auto& view = views[reg];
        if (view.flags == 0U) {
            view.object = object.word();
        } else if (view.object != object.word()) {
            view.flags |= view_flag_conflict;
        }
        view.flags |= flag;
    };
    for (const auto& operation : member.operations()) {
        if (const auto* read = operation_get_if<ReadContainerObject>(&operation)) {
            note(read->destination, read->object, view_flag_read);
        } else if (const auto* write = operation_get_if<WriteContainerObject>(&operation)) {
            note(write->source, write->object,
                write->nonblocking || write->transaction_signal
                    ? static_cast<std::uint8_t>(view_flag_written | view_flag_conflict)
                    : view_flag_written);
        }
    }
    for (std::size_t reg = 0U; reg + 1U < views.size(); ++reg) {
        if (views[reg].flags == 0U || views[reg].flags == view_flags_view) {
            continue;
        }
        for (std::size_t other = 0U; other + 1U < views.size(); ++other) {
            if (views[other].flags != 0U && views[other].object == views[reg].object) {
                views[other].flags |= view_flag_conflict;
            }
        }
    }
    return views;
}

void Interpreter::Impl::StaticKernel::note_object_view(const std::uint32_t shared,
    const std::uint32_t member_index, const ContainerRegisterId id)
{
    // A register that now holds a shared-value object's value, read from it
    // or written back to it (writes_object_in_place counts the holders
    // among these). Entries whose register holds another value go when the
    // list grows. (A register noted for this object last needs no scan; a
    // program bound to another object meanwhile is scanned, so no register
    // is listed twice.)
    auto& views = object_views_of(member_index);
    const bool in_range = static_cast<std::size_t>(id) + 1U < views.size();
    if (in_range && views[id].noted == shared) {
        return;
    }
    if (view_holders_.size() <= shared) {
        view_holders_.resize(references_.size());
    }
    auto& holders = view_holders_[shared];
    const bool listed = std::ranges::any_of(holders, [&](const ViewHolder& entry) {
        return entry.member == member_index && entry.reg == id;
    });
    if (!listed) {
        if (holders.size() >= 16U) {
            std::erase_if(holders, [&](const ViewHolder& entry) {
                const auto& registers = members_[entry.member].dynamic_containers;
                const bool gone = entry.reg >= registers.size()
                    || registers[entry.reg] != references_[shared];
                if (gone) {
                    auto& other = object_views_[entry.member];
                    if (static_cast<std::size_t>(entry.reg) + 1U < other.size()
                        && other[entry.reg].noted == shared) {
                        other[entry.reg].noted = no_container;
                    }
                }
                return gone;
            });
        }
        holders.push_back({ member_index, id,
            in_range && views[id].flags == view_flags_view });
    }
    if (in_range) {
        views[id].noted = shared;
    }
}

bool Interpreter::Impl::StaticKernel::writes_object_in_place(
    const std::uint32_t member_index, const ContainerRegisterId id,
    const Impl::SharedContainerValue& storage)
{
    // A protected object's variable the kernel holds as a shared value
    // (REPLAN C3e, owner Q-C3-1; IEEE 1076-2008 5.6.2: a method reads and
    // updates the object's own variables): an edit of a register that views
    // it updates the value in place instead of copying it whole. A view is
    // a register its member reads from the object and writes back to it,
    // every other register of the member naming the object being a view
    // too (the lowering keeps one per frame and writes them back before
    // every call and reads them again after it and at entry,
    // flush/reload_hir_vhdl_protected_caches: a view's earlier value is
    // never read). The value is edited in place only when every holder is
    // known: the object, this register and the views note_object_view listed
    // that hold this very value. Any other holder (a local copy, a result
    // register, a saved or parked frame, a pending write, a verify snapshot)
    // leaves the use count above that sum, so the edit copies. (Fable C3
    // audit S1: with today's lowering such holders are never read after the
    // edit, so this count is a guard, not a rule the fixtures can observe;
    // inline-ops-protected-views pins the values other holders keep.) The
    // write back then changes nothing (WriteContainerObject).
    // (FSIM_PROFILE_KERNEL: why an edit of a shared value copies it.)
    const auto copies = [&](const char* why) {
        if (profile_) {
            ++profile_counts_[std::string { "object view copies: " } + why];
        }
        return false;
    };
    if (references_.empty() || verify_objects_ != nullptr) {
        return false;
    }
    const auto& views = object_views_of(member_index);
    if (static_cast<std::size_t>(id) + 1U >= views.size() || views[id].flags == 0U) {
        return copies("register views no object");
    }
    if (views[id].flags != view_flags_view) {
        return copies("a register of the member names the object without viewing it");
    }
    const auto view_object = [&](const std::uint32_t of, const ObjectView& view) {
        const auto ref = ContainerRef::from_word(view.object);
        const auto& side = members_[of];
        if (ref.is_slot() && ref.slot_index().index >= side.bound_containers.size()) {
            return no_container;
        }
        return reference_of(container_object_of(side, ref));
    };
    const auto shared = view_object(member_index, views[id]);
    if (shared == no_container) {
        return copies("object is not a shared value");
    }
    if (references_[shared] != storage) {
        return copies("register holds another value");
    }
    // The holders: the object, this register and the noted views (entries
    // whose register was a view when noted) that still hold the value.
    long holders = 2L;
    if (storage.use_count() > holders && shared < view_holders_.size()) {
        for (const auto& entry : view_holders_[shared]) {
            if (!entry.view || (entry.member == member_index && entry.reg == id)) {
                continue;
            }
            const auto& registers = members_[entry.member].dynamic_containers;
            if (entry.reg < registers.size() && registers[entry.reg] == storage) {
                ++holders;
            }
        }
    }
    if (storage.use_count() != holders) {
        return copies("value held outside the object and its views");
    }
    if (profile_) {
        ++profile_counts_["object view edits in place"];
    }
    return true;
}

std::optional<bool> Interpreter::Impl::StaticKernel::object_read_in_place(
    const std::uint32_t member_index, const std::uint32_t pc,
    const ReadContainerObject& op)
{
    // A read of an object the kernel holds as a shared value into a
    // register of its type: the register shares it (behavioral_operation's
    // ReadContainerObject without the generic bridge).
    auto& member = members_[member_index];
    if (profile_ || shadow_ != nullptr || verify_objects_ != nullptr
        || reference_stores_reported()
        || (op.object.is_slot()
            && op.object.slot_index().index >= member.bound_containers.size())) {
        return std::nullopt;
    }
    if (!member.dynamic_container(op.destination)) {
        // A kernel container register: bound to the object's kernel
        // container, or that copied into the register's own copy (the
        // kernel step's ReadContainerObject, which the generic bridge runs
        // for it: the handler declines a kernel register), without the
        // bridge.
        const auto object_index = container_object_of(member, op.object);
        if (op.destination >= member.container_registers.size()
            || object_index >= container_of_object_.size()
            || container_of_object_[object_index] == no_container) {
            return std::nullopt;
        }
        const auto object = container_of_object_[object_index];
        if (op.destination < member.copy_storage.size()
            && member.copy_storage[op.destination] != no_container) {
            const auto copy = member.copy_storage[op.destination];
            copy_container(copy, object, member_index, pc);
            member.container_registers[op.destination] = copy;
        } else {
            member.container_registers[op.destination] = object;
        }
        return false;
    }
    const auto shared = reference_of(container_object_of(member, op.object));
    if (shared == no_container) {
        return std::nullopt;
    }
    auto& storage = member.dynamic_containers[op.destination];
    const auto& held = references_[shared];
    if (storage != held) {
        if (!(held->type == storage->type)) {
            return std::nullopt;
        }
        storage = held;
    }
    note_object_view(shared, member_index, op.destination);
    return false;
}

std::optional<bool> Interpreter::Impl::StaticKernel::object_write_in_place(
    const std::uint32_t member_index, const std::uint32_t pc,
    const WriteContainerObject& op)
{
    // A blocking write of a register into an object the kernel holds as a
    // shared value: the object shares the register's value
    // (behavioral_operation's WriteContainerObject without the bridge).
    auto& member = members_[member_index];
    if (profile_ || shadow_ != nullptr || verify_objects_ != nullptr
        || reference_stores_reported() || op.nonblocking || op.transaction_signal
        || (op.object.is_slot()
            && op.object.slot_index().index >= member.bound_containers.size())) {
        return std::nullopt;
    }
    if (!member.dynamic_container(op.source)) {
        // A behavioral member's kernel container register written back to
        // its object's kernel container: nothing when it is bound to it,
        // else a private array of its type copied in (behavioral_operation's
        // write-back of a kernel array) without the bridge; anything else
        // takes the handler, which reports it.
        if (member.kind != StaticKernelMemberKind::behavioral) {
            return std::nullopt;
        }
        const auto object_index = container_object_of(member, op.object);
        if (op.source >= member.container_registers.size()
            || object_index >= container_of_object_.size()
            || container_of_object_[object_index] == no_container) {
            return std::nullopt;
        }
        const auto target = container_of_object_[object_index];
        const auto source = member.container_registers[op.source];
        if (source == target) {
            // The register is the object (Member::object_aliases): a
            // dynamic object is published as a whole write publishes it.
            if (containers_[target].storage == StaticKernelContainerStorage::dynamic) {
                publish_dynamic_object(target);
            }
            return false;
        }
        if (source == no_container || containers_[source].object != no_container_object
            || !(containers_[source].type == containers_[target].type)
            || containers_[source].count != containers_[target].count) {
            return std::nullopt;
        }
        copy_container(target, source, member_index, pc);
        return false;
    }
    const auto shared = reference_of(container_object_of(member, op.object));
    if (shared == no_container) {
        return std::nullopt;
    }
    const auto& source = member.dynamic_containers[op.source];
    if (references_[shared] != source) {
        if (!(references_[shared]->type == source->type)) {
            return std::nullopt;
        }
        references_[shared] = source;
    }
    note_object_view(shared, member_index, op.source);
    return false;
}

std::optional<std::size_t> Interpreter::Impl::StaticKernel::fixed_ordinal_in_place(
    const CompiledBody& body, const Word* registers, const std::uint32_t base,
    const Member& member, const RegisterId index, const bool linear,
    const ContainerValue& value) const
{
    const auto& type = value.type;
    if (!type.fixed || type.sparse || type.associative
        || (type.element_kind != ContainerElementKind::Packed
            && type.element_kind != ContainerElementKind::Scalar)) {
        return std::nullopt;
    }
    const auto at = base + index;
    if (at >= body.register_widths.size()) {
        return std::nullopt;
    }
    const auto width = body.register_widths[at];
    // The value register_operand reads (uword_value): a nine-valued kind,
    // or 'U' or weak elements, is Logic9, whose known_signed_value is none.
    const auto kind = index < member.register_kinds.size()
        ? member.register_kinds[index] : ValueKind::logic4;
    const bool shadowed = body.shadow_base != 0U && at < body.tracked.size()
        && body.tracked[at] != 0U;
    const auto word = registers[at];
    if (width == 0U || width > 64U || kind == ValueKind::logic9
        || (word.b & kw::mask(width)) != 0U
        || (shadowed && (registers[body.shadow_base + at].a != 0U
            || (body.weak != 0U && registers[body.shadow_base + at].b != 0U)))) {
        return std::nullopt;
    }
    // PackedLogic4::known_signed_value: the word sign-extended at its width.
    auto bits = word.a & kw::mask(width);
    if (width < 64U && ((bits >> (width - 1U)) & 1U) != 0U) {
        bits |= ~kw::mask(width);
    }
    const auto known = std::bit_cast<std::int64_t>(bits);
    std::size_t ordinal = 0U;
    if (linear) {
        if (known < 0) {
            return std::nullopt;
        }
        ordinal = static_cast<std::size_t>(known);
    } else {
        const auto low = std::min(type.index_left, type.index_right);
        const auto high = std::max(type.index_left, type.index_right);
        if (known < low || known > high) {
            return std::nullopt;
        }
        ordinal = fixed_offset(type, static_cast<std::int32_t>(known));
    }
    if (ordinal >= value.elements.size()) {
        return std::nullopt;
    }
    return ordinal;
}

std::optional<bool> Interpreter::Impl::StaticKernel::container_read_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const ContainerRead& op, const bool two_state_code)
{
    // a[i] of a fixed array in a reference-format register (a suspending
    // program's, a record's fields: REPLAN C3e): the element goes straight
    // to the destination through the generic bridge's store, the index read
    // from its compiled word, without the bridge's operand copies. Any other
    // case takes the bridge (which reads an unknown or out-of-range index as
    // X, as the reference does).
    auto& member = members_[member_index];
    if (op.string_index || profile_ || shadow_ != nullptr || reference_stores_reported()
        || !member.dynamic_container(op.source)
        || op.destination >= member.registers.size()) {
        return std::nullopt;
    }
    const auto& source = *member.dynamic_containers[op.source];
    const auto ordinal = fixed_ordinal_in_place(body, registers, inst.y, member, op.index,
        op.linear_index, source);
    if (!ordinal) {
        return std::nullopt;
    }
    return store_read_element(body, registers, inst, member_index, op.destination,
        source.elements[*ordinal], two_state_code);
}

bool Interpreter::Impl::StaticKernel::store_read_element(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const RegisterId destination, const PackedLogic4& element, const bool two_state_code)
{
    // An element read in place: a wide register with words takes the
    // element's planes straight from the container (no staged copy in the
    // reference-format register, which the generic bridge reloads before
    // every operation); else as the bridge stores a result.
    const auto index = inst.y + destination;
    if (index < body.register_widths.size() && body.register_widths[index] > 64U
        && index < body.wide_base.size() && body.wide_base[index] != 0U
        && element.width() == body.register_widths[index]) {
        set_wide_value(body, registers, index, element);
        return false;
    }
    members_[member_index].registers[destination] = element;
    return generic_store_result(body, registers, inst, member_index,
        std::optional<RegisterId> { destination }, two_state_code);
}

std::optional<std::size_t> Interpreter::Impl::StaticKernel::associative_entry_in_place(
    const CompiledBody& body, const Word* registers, const std::uint32_t base,
    const std::uint32_t member_index, const ContainerValue& source,
    const RegisterId index, bool& present)
{
    // The entry of an integral-keyed associative array in a reference-format
    // register (IEEE 1800-2023 7.8) for a known key of the index's width,
    // found as execute_container_operation finds it (lower_key); none for any
    // other key (the bridge reports it).
    const auto& type = source.type;
    if (!type.associative || type.string_indices) {
        return std::nullopt;
    }
    const auto key = register_operand(body, registers, member_index, base, index);
    if (key.width() != type.index_width || key.is_logic9()
        || std::ranges::any_of(key.bval_words(),
            [](const std::uint64_t word) { return word != 0U; })) {
        return std::nullopt;
    }
    const auto at = lower_key(source, key);
    present = at < source.keys.size() && key_equal(source.keys[at], key);
    return at;
}

std::optional<bool> Interpreter::Impl::StaticKernel::associative_read_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const ContainerRead& op, const bool two_state_code)
{
    // a[k] of an associative array in a reference-format register whose
    // entry exists: the element straight to the destination through the
    // generic bridge's store (a missing entry, with its default or warning,
    // takes the bridge).
    auto& member = members_[member_index];
    if (op.string_index || profile_ || shadow_ != nullptr || reference_stores_reported()
        || !member.dynamic_container(op.source)
        || op.destination >= member.registers.size()) {
        return std::nullopt;
    }
    const auto& source = *member.dynamic_containers[op.source];
    bool present = false;
    const auto at = associative_entry_in_place(body, registers, inst.y, member_index,
        source, op.index, present);
    if (!at || !present) {
        return std::nullopt;
    }
    return store_read_element(body, registers, inst, member_index, op.destination,
        source.elements[*at], two_state_code);
}

std::optional<bool> Interpreter::Impl::StaticKernel::associative_exists_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const ContainerExists& op, const bool two_state_code)
{
    // a.exists(k) of an associative array in a reference-format register
    // (IEEE 1800-2023 7.9.3): 1 or 0 as execute_container_operation writes
    // it.
    auto& member = members_[member_index];
    if (op.string_index || profile_ || shadow_ != nullptr || reference_stores_reported()
        || !member.dynamic_container(op.source)
        || op.destination >= member.registers.size()) {
        return std::nullopt;
    }
    const auto& source = *member.dynamic_containers[op.source];
    bool present = false;
    if (!associative_entry_in_place(body, registers, inst.y, member_index, source,
            op.index, present)) {
        return std::nullopt;
    }
    member.registers[op.destination] = PackedLogic4::from_aval_bval(32, present ? 1U : 0U, 0);
    return generic_store_result(body, registers, inst, member_index,
        std::optional<RegisterId> { op.destination }, two_state_code);
}

std::optional<bool> Interpreter::Impl::StaticKernel::container_write_in_place(
    CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index, const ContainerWrite& op)
{
    // a[i] := v of a fixed array in a reference-format register, as
    // execute_container_operation's (the element admissible, promoted to
    // the array's encoding, the array copied first when it is shared:
    // MemberContainerAccess::container).
    auto& member = members_[member_index];
    if (op.string_index || op.associative_default || profile_ || shadow_ != nullptr
        || reference_stores_reported() || !member.dynamic_container(op.target)) {
        return std::nullopt;
    }
    auto& storage = member.dynamic_containers[op.target];
    const auto ordinal = fixed_ordinal_in_place(body, registers, inst.y, member, op.index,
        op.linear_index, *storage);
    if (!ordinal) {
        return std::nullopt;
    }
    const auto written = register_operand(body, registers, member_index, inst.y, op.source);
    if (!container_element_admissible(storage->type, written)) {
        return std::nullopt;
    }
    std::optional<PackedLogic4> promoted;
    const auto& element = stored_container_element(storage->type, written, promoted);
    if (storage.use_count() != 1
        && !writes_object_in_place(member_index, op.target, storage)) {
        storage = std::make_shared<ContainerValue>(*storage);
    }
    storage->elements[*ordinal] = element;
    return false;
}

template <std::size_t K>
bool Interpreter::Impl::StaticKernel::execute_generic_kind(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const bool two_state_code)
{
    using T = OperationKindAt<K>;
    auto& member = members_[member_index];
    const auto& op = operation_get<T>(member.operations()[inst.x]);
    if constexpr (std::is_same_v<T, InvokeSubprogram>) {
        // An invocation copies its actuals and results between the
        // compiled register files (a verified run records the generic
        // operation's reads and writes below).
        // (Also a delta-mode VHDL member's, whose invocation returns in its
        // step, REPLAN R7 S6a.)
        if (shadow_ == nullptr && inst.y == 0U
            && (member.kind == StaticKernelMemberKind::behavioral || member.vhdl)) {
            if (profile_) {
                // By the program invoked (instance indices dropped).
                const auto callee = op.callee < subprogram_members_.size()
                    ? subprogram_members_[op.callee] : no_slot;
                std::string key = "invoke_compiled "
                    + (callee < profile_names_.size() ? profile_names_[callee]
                                                      : std::string { "(per process)" });
                std::erase_if(key, [](const char c) {
                    return std::isdigit(static_cast<unsigned char>(c)) != 0;
                });
                ++profile_generic_ops_[key];
                ++profile_program_calls_bytecode_;
                ++program_site_indirect_[{ member_index, inst.z }].second;
            }
            return invoke_compiled(body, registers, inst, member_index, op,
                two_state_code);
        }
    }
    if constexpr (std::is_same_v<T, ReadContainerObject>) {
        if (const auto stop = object_read_in_place(member_index, inst.x, op)) {
            return *stop;
        }
    }
    if constexpr (std::is_same_v<T, WriteContainerObject>) {
        if (const auto stop = object_write_in_place(member_index, inst.x, op)) {
            return *stop;
        }
    }
    if constexpr (std::is_same_v<T, ContainerRead>) {
        if (const auto stop = container_read_in_place(
                body, registers, inst, member_index, op, two_state_code)) {
            return *stop;
        }
        if (const auto stop = associative_read_in_place(
                body, registers, inst, member_index, op, two_state_code)) {
            return *stop;
        }
    }
    if constexpr (std::is_same_v<T, ContainerExists>) {
        if (const auto stop = associative_exists_in_place(
                body, registers, inst, member_index, op, two_state_code)) {
            return *stop;
        }
    }
    if constexpr (std::is_same_v<T, ContainerWrite>) {
        if (const auto stop = container_write_in_place(
                body, registers, inst, member_index, op)) {
            return *stop;
        }
    }
    if constexpr (std::is_same_v<T, VhdlShaped>) {
        if (const auto stop = shaped_query_in_place(
                body, registers, inst, member_index, op, two_state_code)) {
            return *stop;
        }
        if (const auto stop = shaped_element_read_in_place(
                body, registers, inst, member_index, op, two_state_code)) {
            if (profile_) {
                std::string key = "shaped_in_place "
                    + (member_index < profile_names_.size() ? profile_names_[member_index]
                                                            : std::string { });
                std::erase_if(key, [](const char c) {
                    return std::isdigit(static_cast<unsigned char>(c)) != 0;
                });
                ++profile_generic_ops_[key];
            }
            return *stop;
        }
    }
    auto& reads = scratch().generic_reads;
    std::optional<RegisterId> write;
    auto& writes = scratch().generic_writes;
    generic_registers_of(op, reads, write, writes);
    if (profile_) {
        // A container operation's shape (REPLAN R7 S1 census): the VHDL
        // shaped operation, and each container register's rank, element
        // width and nine-valued elements (a reference-format register).
        std::string detail;
        const auto shape_of = [&](const ContainerRegisterId id) {
            if (!member.dynamic_container(id)) {
                detail += " c" + std::to_string(id) + "=kernel";
                return;
            }
            const auto& type = member.dynamic_containers[id]->type;
            detail += " c" + std::to_string(id) + "=r"
                + std::to_string(type.vhdl_shaped ? type.vhdl_rank : 0U) + "e"
                + std::to_string(type.element_width)
                + (type.logic9_elements ? "l9" : "")
                + (type.element_kind == ContainerElementKind::Packed ? "" : "k");
            // Why the register is reference-format (REPLAN R7 S4 census):
            // its program's registers all are (recursive or suspending),
            // an invocation shares it with another type, its type has no
            // native container, or an operation with such a register made
            // it so (moved values, a host object binding).
            const auto program = member.subprogram;
            const char* why = "prop";
            if (program != no_slot
                && (program >= subprogram_native_containers_.size()
                    || subprogram_native_containers_[program] == 0U)) {
                why = "prog";
                // Which program, and whether it may suspend (s) or is on
                // a cycle of invocations (r) (REPLAN C3d census).
                if (detail.find(" pg=") == std::string::npos) {
                    detail += " pg=" + std::to_string(program)
                        + (subprogram_suspends(program) ? "s" : "r");
                }
            } else if (program != no_slot && program < subprogram_shared_containers_.size()
                && id < subprogram_shared_containers_[program].size()
                && subprogram_shared_containers_[program][id] != 0U) {
                why = "shared";
            } else if (static_kernel_detail::reference_format_container(type)) {
                why = "fmt";
            }
            if (member_index < profile_reference_reasons_.size()
                && id < profile_reference_reasons_[member_index].size()
                && profile_reference_reasons_[member_index][id] != 0U) {
                detail += "#" + std::to_string(profile_reference_reasons_[member_index][id]);
            }
            detail += std::string { "/" } + why + "/k"
                + std::to_string(static_cast<int>(type.element_kind))
                + (type.queue ? "q" : "") + (type.associative ? "a" : "")
                + (type.fixed ? "f" : "") + (type.sparse ? "s" : "")
                + (type.vhdl_shaped ? "v" : "") + "d"
                + std::to_string(type.dimensions.size());
        };
        if constexpr (std::is_same_v<T, VhdlShaped>) {
            detail += " op=" + std::to_string(static_cast<int>(op.operation));
            shape_of(op.target);
            if (op.source != op.target) {
                shape_of(op.source);
            }
        } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
            shape_of(op.destination);
            shape_of(op.source);
        } else if constexpr (std::is_same_v<T, ContainerRead>
            || std::is_same_v<T, ContainerStringRead>
            || std::is_same_v<T, ContainerExists>) {
            shape_of(op.source);
        } else if constexpr (std::is_same_v<T, ContainerWrite>
            || std::is_same_v<T, ContainerStringWrite>
            || std::is_same_v<T, DeleteContainer>) {
            shape_of(op.target);
        } else if constexpr (std::is_same_v<T, ReadContainerObject>
            || std::is_same_v<T, WriteContainerObject>) {
            // The design object a whole-object copy reads or writes (the
            // census groups copies by record).
            if constexpr (std::is_same_v<T, ReadContainerObject>) {
                shape_of(op.destination);
            } else {
                shape_of(op.source);
            }
            if (!op.object.is_slot()
                && op.object.id() < impl_.container_objects.size()) {
                detail += " obj=" + impl_.container_objects[op.object.id()].name;
            } else {
                detail += " obj=slot";
            }
        }
        note_generic_profile(body, inst, member_index, typeid(T).name(), reads,
            write, detail);
    }
    if constexpr (std::is_same_v<T, DynamicPartInsert>) {
        if (wide_part_insert(body, registers, op, inst.y,
                op.source < member.register_kinds.size()
                    && member.register_kinds[op.source] == ValueKind::logic9)) {
            return false;
        }
    }
    generic_load_operands(body, registers, inst, member_index, reads);
    generic_load_written(body, registers, inst, member_index, reads, writes);
    if (shadow_ != nullptr && !shadow_->reference) {
        shadow_note_reads(member_index, inst.x, reads);
    }
    bool done = false;
    if constexpr (std::is_same_v<T, FormatContainerPattern>) {
        // `%p` of a container the kernel holds (IEEE 1800-2023 21.2.1.6):
        // the reference's formatter on the elements of the kernel container
        // the body binds the register to (a design object's own for an
        // alias, CompiledBody::containers). A register in the reference's
        // format (a reference run) takes the reference's operation.
        if (!member.dynamic_container(op.source)) {
            if (op.source >= body.containers.size()
                || body.containers[op.source] >= containers_.size()
                || containers_[body.containers[op.source]].storage
                    != StaticKernelContainerStorage::dynamic
                || op.destination >= member.strings.size()) {
                fail(member_index, inst.x, "invalid container register ID");
            }
            const auto& container = containers_[body.containers[op.source]];
            member.strings[op.destination] = format_container_assignment_pattern(
                static_kernel_detail::dynamic_value(
                    dynamic_headers_[container.dynamic_header], container.type));
            done = true;
        }
    }
    if (!done
        && (member.kind != StaticKernelMemberKind::behavioral
            || !(this->*behavioral_operation_steps()[K])(member_index, inst.x))) {
        note_stepped_operation<T>();
        (void)(this->*operation_steps()[K])(member_index, inst.x);
    }
    if constexpr (std::is_same_v<T, InvokeSubprogram>) {
        // The invoked program's own generic operations used the scratch
        // lists (invoke_subprogram): this operation's again.
        generic_registers_of(op, reads, write, writes);
    }
    if (shadow_ != nullptr && !shadow_->reference) {
        shadow_record_generic(member_index, inst.x, writes);
    }
    return generic_store_results(body, registers, inst, member_index, writes,
        two_state_code);
}

template <std::size_t K>
void Interpreter::Impl::StaticKernel::native_generic_kind(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::generic);
    ++kernel.native_generic_by_kind_[K];
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[3];
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        if (kernel.execute_generic_kind<K>(
                *static_cast<CompiledBody*>(frame->instance), registers,
                program.code[at], frame->member, kernel.scratch().two_state_running)) {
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

void Interpreter::Impl::StaticKernel::native_program_call(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    constexpr auto invoke_kind = operation_kind_of<InvokeSubprogram>;
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::program_call);
    if (kernel.shadow_ != nullptr) {
        native_generic_kind<invoke_kind>(frame, registers, at);
        return;
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        const auto member_index = frame->member;
        auto& scratch = kernel.scratch();
        scratch.running_position = frame->position;
        const auto& op = operation_get<InvokeSubprogram>(
            kernel.members_[member_index].operations()[inst.x]);
        if (kernel.profile_) {
            // A helper call like any generic instruction's.
            ++kernel.profile_native_calls_[3];
            ++kernel.profile_program_calls_;
        }
        // Generated code calls the callee's code from now on where it can
        // (REPLAN C1 B1).
        if (frame->program_sites != nullptr) {
            kernel.plan_program_site(member_index, inst, op,
                static_cast<const CompiledBody*>(frame->instance));
        } else if (kernel.profile_) {
            ++kernel.profile_counts_["native program call: no site table"];
        }
        if (kernel.profile_) {
            ++kernel.program_site_indirect_[{ member_index, inst.z }].first;
        }
        if (kernel.invoke_compiled(*static_cast<CompiledBody*>(frame->instance), registers,
                inst, member_index, op, scratch.two_state_running)) {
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

std::uint32_t Interpreter::Impl::StaticKernel::native_program_prepare(
    StaticKernelNativeFrame* frame, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::program_prepare);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        const auto member_index = frame->member;
        const auto& op = operation_get<InvokeSubprogram>(
            kernel.members_[member_index].operations()[inst.x]);
        const auto& site = kernel.lean_invocation(member_index, inst.x, op);
        auto& callee = kernel.members_[site.callee];
        const auto& caller = kernel.members_[member_index];
        // Its container slots: this invocation's objects (invoke_lean's).
        // (A tuple member's slots are fixed: Member::fixed_containers.)
        if (!callee.fixed_containers) {
            callee.bound_containers.resize(op.containers.size());
            for (std::size_t slot = 0U; slot < op.containers.size(); ++slot) {
                callee.bound_containers[slot]
                    = container_object_of(caller, op.containers[slot]);
            }
            if (kernel.profile_ && !op.containers.empty()) {
                ++kernel.profile_container_slot_activations_;
            }
        }
        if (site.defaults) {
            kernel.reset_program_containers(callee, op.callee);
        }
        if (site.strings) {
            for (auto& value : callee.strings) {
                value.clear();
            }
        }
        // The string actuals (invoke_lean's).
        for (const auto [from, to] : site.strings_in) {
            callee.strings[to].assign(caller.strings[from].view());
        }
        if (auto& body = *callee.compiled; body.call_stack_base != 0U) {
            // As run_program_direct: the calls start on an empty stack.
            kernel.spill_resident_stack(site.callee);
            body.registers[body.call_stack_base] = { };
        }
        return 0U;
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
    return 1U;
}

void Interpreter::Impl::StaticKernel::native_program_finish(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at,
    StaticKernelNativeFrame* callee, const std::uint32_t status)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::program_finish);
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = program.code[at];
        const auto member_index = frame->member;
        kernel.scratch().running_position = frame->position;
        const auto& op = operation_get<InvokeSubprogram>(
            kernel.members_[member_index].operations()[inst.x]);
        const auto& site = kernel.lean_invocation(member_index, inst.x, op);
        if (kernel.profile_) {
            ++kernel.profile_counts_["native program call finished by the helper"];
            ++kernel.profile_counts_[std::string { "native program call finished by the helper: " }
                // (Generated code copies string actuals and results itself:
                // status 3 with a clean frame is a boundary the callee
                // reached, a STOP or a result mark failure.)
                + (status != 3U ? "status " + std::to_string(status)
                    : callee->status != 0U ? "frame status"
                    : "boundary or result marks")];
        }
        bool stop = false;
        const NativeResume resume { callee, status };
        static_cast<void>(kernel.invoke_lean(*static_cast<CompiledBody*>(frame->instance),
            registers, inst, member_index, op, site, false, stop, &resume));
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::plan_sva_table()
{
    // One entry per (member, directive site), members in order: the
    // instruction's aux is the directive's ordinal in its member
    // (sva_site_ordinal at lowering), so member_base + aux names the entry
    // whatever instance of a shared body runs.
    sva_member_base_.assign(members_.size(), 0U);
    std::uint32_t total = 0U;
    std::vector<std::uint32_t> sites;
    Operation scratch;
    // An assertion control read (SvaKind::control) has no block: its word
    // is the process's control site (Impl::assertion_controls).
    const auto note = [&](const Operation& operation) {
        if (const auto* sva = operation_get_if<SvaOperation>(&operation);
            sva != nullptr && sva->kind != SvaKind::control
            && std::ranges::find(sites, sva->site) == sites.end()) {
            sites.push_back(sva->site);
        }
    };
    // The host member's sites are those of its original program, which
    // the scheduler's stub replaced (host_program_).
    impl_.plan_assertion_controls(host_process_,
        host_program_ ? &*host_program_ : nullptr);
    sva_control_base_.assign(members_.size(), 0U);
    for (std::size_t index = 0U; index < members_.size(); ++index) {
        const auto process = members_[index].process;
        if (process < impl_.assertion_control_base.size()
            && impl_.assertion_control_base[process]
                != Impl::no_assertion_control) {
            sva_control_base_[index] = impl_.assertion_control_base[process];
        }
    }
    for (std::size_t index = 0U; index < members_.size(); ++index) {
        sva_member_base_[index] = total;
        sites.clear();
        const auto& member = members_[index];
        if (member.operations_source != nullptr) {
            // A member restored from the image keeps reading its program's
            // operations: the scan does not copy them (operations()).
            const auto& operations = member.operations_source->processes
                .program_view(member.process).operations();
            // Only directive reads are expanded: a pending binding record
            // stays pending (C4 run memory).
            for (std::size_t op = 0U; op < operations.size(); ++op) {
                if (operation_holds<SvaOperation>(operations.unbound(op))) {
                    note(operations.expanded_ref(op, scratch));
                }
            }
        } else {
            for (const auto& operation : member.operations()) {
                note(operation);
            }
        }
        total += static_cast<std::uint32_t>(sites.size());
    }
    sva_table_used_ = false;
    sva_table_ = StaticKernelSvaTable { };
    sva_table_.pop_serial = &impl_.sva_pop_serial;
    sva_table_.rings = arena_.data();
    sva_table_.sampled = arena_.data();
    sva_table_.now = &sva_now_;
    sva_table_.control_base = sva_control_base_.data();
    sva_table_.controls = impl_.assertion_controls.data();
    sva_table_.history = history_words_.data();
    sva_table_.delta = &sva_delta_;
    sva_table_.thread_process = &sva_thread_process_;
    sva_table_.reports = &sva_reports_;
    if (total == 0U) {
        // No directive; an inline sampled read in procedural code still
        // reads the sampled words and rings through the table.
        sva_blocks_.reset();
        return;
    }
    sva_blocks_ = std::make_shared<std::vector<std::int64_t*>>(total, nullptr);
    sva_table_.blocks = sva_blocks_->data();
    sva_table_.member_base = sva_member_base_.data();
}

void Interpreter::Impl::StaticKernel::reset_sva_blocks() noexcept
{
    if (sva_blocks_) {
        std::ranges::fill(*sva_blocks_, nullptr);
    }
}

void Interpreter::Impl::StaticKernel::execute_sva_outcome(Word* registers,
    const KInst& inst, const std::uint32_t member_index)
{
    // The ring pop of sva::AttemptStorage::pop_outcome, inline on the block
    // (the same words generated code reads): the outcome code, with the
    // attempt's start, the fail position and the pop serial left in the
    // header for the host's callback (39.4.2), and outcome_action_off added
    // when the action controls skip the outcome's action block (20.11).
    using namespace sva::layout;
    auto* const block = sva_block(inst, member_index);
    const auto record = [&] {
        if (shadow_ != nullptr && !shadow_->reference) {
            shadow_->sva_outcomes.emplace_back(inst.x,
                PackedLogic4::from_aval_bval(32,
                    static_cast<std::uint32_t>(registers[inst.d].a), 0U));
        }
    };
    if (block == nullptr || block[h_outcomes_count] == 0) {
        registers[inst.d] = { };
        record();
        return;
    }
    const auto head = static_cast<std::uint64_t>(block[h_outcomes_head]);
    const auto capacity = static_cast<std::uint64_t>(block[h_outcomes_cap]);
    const auto row = static_cast<std::uint64_t>(block[h_outcomes_off])
        + head * outcome_stride;
    registers[inst.d] = { static_cast<std::uint64_t>(
                              outcome_code(block[row], block[h_flags])),
        0U };
    block[h_last_start] = block[row + 1U];
    block[h_last_fail_line] = block[row + 2U];
    block[h_last_fail_column] = block[row + 3U];
    block[h_outcomes_head] = static_cast<std::int64_t>((head + 1U) & (capacity - 1U));
    block[h_outcomes_count] -= 1;
    block[h_pop_serial] = ++impl_.sva_pop_serial;
    record();
}

void Interpreter::Impl::StaticKernel::append_sva_report(
    const std::uint32_t member_index, const std::uint32_t pc,
    const std::uint32_t sites)
{
    // The attempt the member popped last (the interpreter's sva_last_popped
    // over the directives of the process): the start and fail position its
    // pop left in the block (39.4.2 attemptStartTime).
    using namespace sva::layout;
    const std::int64_t* popped = nullptr;
    if (sva_table_.blocks != nullptr) {
        const auto base = sva_member_base_[member_index];
        for (std::uint32_t site = 0U; site < sites; ++site) {
            const auto* const block = sva_table_.blocks[base + site];
            if (block != nullptr && block[h_pop_serial] != 0
                && (popped == nullptr
                    || block[h_pop_serial] > popped[h_pop_serial])) {
                popped = block;
            }
        }
    }
    if (sva_reports_.count == sva_reports_.capacity) {
        grow_sva_reports();
    }
    auto* const row = sva_reports_.words + sva_reports_.count * sva_report_stride;
    row[sva_report_member] = static_cast<std::int64_t>(member_index);
    row[sva_report_site] = static_cast<std::int64_t>(
        pc | (popped != nullptr ? sva_report_popped : 0U));
    row[sva_report_time] = sva_now_;
    row[sva_report_delta] = static_cast<std::int64_t>(sva_delta_);
    row[sva_report_thread] = sva_thread_process_;
    row[sva_report_start] = popped != nullptr ? popped[h_last_start] : 0;
    row[sva_report_fail_line] = popped != nullptr ? popped[h_last_fail_line] : 0;
    row[sva_report_fail_column]
        = popped != nullptr ? popped[h_last_fail_column] : 0;
    ++sva_reports_.count;
}

void Interpreter::Impl::StaticKernel::execute_sva_report(
    const KInst& inst, const std::uint32_t member_index)
{
    append_sva_report(member_index, inst.x, inst.aux);
}

void Interpreter::Impl::StaticKernel::grow_sva_reports()
{
    const auto capacity = std::max<std::uint64_t>(64U, sva_reports_.capacity * 2U);
    sva_report_words_.resize(capacity * sva_report_stride);
    sva_reports_.words = sva_report_words_.data();
    sva_reports_.capacity = capacity;
}

void Interpreter::Impl::StaticKernel::native_sva_report_grow(
    StaticKernelNativeFrame* frame)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::sva);
    try {
        kernel.grow_sva_reports();
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::take_sva_reports(
    std::vector<HostRequestEvent>& rows)
{
    for (std::uint64_t index = 0U; index < sva_reports_.count; ++index) {
        const auto* const row = sva_reports_.words + index * sva_report_stride;
        const auto member_index = static_cast<std::uint32_t>(row[sva_report_member]);
        const auto site = static_cast<std::uint64_t>(row[sva_report_site]);
        const auto pc = static_cast<std::uint32_t>(site & 0xffff'ffffU);
        const auto& request = operation_get<HostRequest>(
            members_[member_index].operations()[pc]);
        // A behavioral thread of the member made it: the thread's process
        // (running_process).
        const auto thread = static_cast<std::uint64_t>(row[sva_report_thread]);
        const ProcessId process = thread != 0U
                && (thread >> 32U) == static_cast<std::uint64_t>(member_index) + 1U
            ? static_cast<ProcessId>(thread & 0xffff'ffffU)
            : members_[member_index].process;
        HostRequestEvent event;
        event.process = process;
        event.design_process = impl_.design_process_of(process);
        event.dynamic_root = impl_.dynamic_root_of(process);
        event.request = &request;
        event.time = static_cast<SimulationTick>(row[sva_report_time]);
        event.delta = static_cast<std::uint64_t>(row[sva_report_delta]);
        if (const auto* const outcome = std::get_if<SvaOutcomeRequest>(&request.request);
            outcome != nullptr && (site & sva_report_popped) != 0U) {
            event.attempt_start = row[sva_report_start];
            if (outcome->outcome == support::SvaOutcome::failure
                && row[sva_report_fail_line] != 0) {
                event.fail = std::pair {
                    static_cast<std::uint32_t>(row[sva_report_fail_line]),
                    static_cast<std::uint32_t>(row[sva_report_fail_column]) };
            }
        }
        rows.push_back(event);
    }
    sva_reports_.count = 0U;
}

void Interpreter::Impl::StaticKernel::note_sva_code(
    const std::size_t index)
{
    // (Asked of the code without decoding it: KInstCode::contains.)
    const auto& compiled = members_[index].compiled;
    if (compiled
        && (compiled->code.contains(KOp::sva_tick) || compiled->code.contains(KOp::sva_outcome)
            || compiled->code.contains(KOp::sva_sampled_load)
            || compiled->code.contains(KOp::sva_report))) {
        sva_table_used_ = true;
    }
    if (compiled && compiled->code.contains(KOp::sva_report)) {
        sva_reports_used_ = true;
        impl_.ensure_host_request_drain();
    }
}

bool Interpreter::Impl::host_request_rows_pending() const noexcept
{
    return !host_request_rows.empty()
        || (static_kernel && static_kernel->sva_reports_pending());
}

void Interpreter::Impl::take_kernel_host_request_rows()
{
    if (static_kernel && static_kernel->sva_reports_pending()) {
        static_kernel->take_sva_reports(host_request_rows);
    }
}

void Interpreter::Impl::ensure_host_request_drain()
{
    if (host_request_drain_token == 0U) {
        host_request_drain_token = scheduler.add_safe_point_hook(
            [this](Scheduler&, SchedulerPhase) { drain_host_request_rows(); });
    }
}

namespace {

/// The planes of a history ring entry (Impl::SampledRing) or of a signal's
/// default (an empty history) as a reader of words: plane `plane`, chunk
/// `chunk`. A ring entry holds two planes per 64 bit chunk for a Logic4
/// signal and four for a Logic9 one, plane after plane; the default is the
/// same words in the body's wide constants, two to a pair.
struct SampledEntryReader {
    // The words of Impl::SampledRing the entries are addressed by.
    static constexpr std::size_t capacity_word { 0U };
    static constexpr std::size_t first_word { 1U };
    static constexpr std::size_t value_words_word { 3U };
    static constexpr std::size_t header_words { 12U };

    const std::uint64_t* ring;
    const kernel_word::Word* defaults;
    std::uint64_t chunks;
    std::uint64_t planes;

    [[nodiscard]] std::uint64_t entry(const std::uint64_t index,
        const std::uint64_t plane, const std::uint64_t chunk) const
    {
        const auto slot = (ring[first_word] + index) % ring[capacity_word];
        return ring[header_words + slot * ring[value_words_word]
            + plane * chunks + chunk];
    }
    [[nodiscard]] std::uint64_t fallback(const std::uint64_t plane,
        const std::uint64_t chunk) const
    {
        const auto flat = plane * chunks + chunk;
        return (flat & 1U) != 0U ? defaults[flat / 2U].b : defaults[flat / 2U].a;
    }
    [[nodiscard]] std::uint64_t word(const bool have, const std::uint64_t index,
        const std::uint64_t plane, const std::uint64_t chunk) const
    {
        return have ? entry(index, plane, chunk) : fallback(plane, chunk);
    }
    /// The value of a chunk of `bits` elements as Logic4 words: a Logic9
    /// entry reads through the Logic9 to Logic4 mapping (kernel_word::
    /// logic9_coerced).
    [[nodiscard]] kernel_word::Word coerced(const bool have,
        const std::uint64_t index, const std::uint64_t chunk,
        const std::uint32_t bits) const
    {
        if (planes == 4U) {
            return kw::logic9_coerced(word(have, index, 0U, chunk),
                word(have, index, 1U, chunk), word(have, index, 2U, chunk),
                word(have, index, 3U, chunk), bits);
        }
        const auto m = kw::mask(bits);
        return { word(have, index, 0U, chunk) & m, word(have, index, 1U, chunk) & m };
    }
};

} // namespace

void Interpreter::Impl::StaticKernel::execute_sva_sampled_load(
    const CompiledBody& body, Word* registers, const KInst& inst,
    const std::uint32_t member_index)
{
    // The reads of run_sampled_read over the host's sampled words and rings.
    // The Logic4 signals of at most 64 bits read their one word pair; a wide
    // or Logic9 signal's ring (aux bit 1) reads its planes by chunk.
    const auto m = kw::mask(inst.width);
    if (inst.aux == 8U) {
        // An assertion control read (IEEE 1800-2023 20.11): the word of
        // site x of the member's process (Impl::assertion_controls).
        const auto index = std::size_t { member_index < sva_control_base_.size()
                                   ? sva_control_base_[member_index] : 0U }
            + inst.x;
        const auto word = index < impl_.assertion_controls.size()
            ? impl_.assertion_controls[index]
            : semantic::sva::control_default;
        registers[inst.d] = { static_cast<std::uint64_t>(word) & m, 0U };
        return;
    }
    if (inst.aux == 16U) {
        // A history attribute of a kernel signal (IEEE 1076-2019 16.2.4):
        // sub 0 'EVENT, 1 'ACTIVE, 2 'LAST_EVENT, 3 'LAST_ACTIVE.
        const bool transaction = (inst.sub & 1U) != 0U;
        const auto* const record = history_words_.data() + inst.x;
        const auto now = static_cast<std::uint64_t>(kernel_now());
        const bool has = (record[0] & (transaction ? 2U : 1U)) != 0U;
        const auto stamp_time = record[transaction ? 3U : 1U];
        std::uint64_t value { };
        if (inst.sub < 2U) {
            value = has && stamp_time == now
                    && record[transaction ? 4U : 2U] == history_words_[0]
                ? 1U : 0U;
        } else {
            value = has ? now - stamp_time
                        : static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max());
        }
        registers[inst.d] = { value & m, 0U };
        return;
    }
    if (inst.aux == 4U) {
        // $time (sub 0) or $stime (sub 1): the time step in the unit's ticks
        // (imm_a each), rounded half up; $realtime (sub 2) the real quotient
        // (systemverilog_time_function).
        const auto now = static_cast<std::uint64_t>(kernel_now());
        if (inst.sub == 2U) {
            registers[inst.d] = { std::bit_cast<std::uint64_t>(static_cast<double>(now)
                                      / static_cast<double>(inst.imm_a)),
                0U };
            return;
        }
        auto units = now / inst.imm_a;
        if (now % inst.imm_a >= inst.imm_a / 2U + inst.imm_a % 2U) {
            ++units;
        }
        registers[inst.d] = { units & m, 0U };
        return;
    }
    if ((inst.aux & 1U) != 0U) {
        // $sampled: the Preponed value (16.5.1).
        const auto* const words = arena_.data() + inst.x;
        registers[inst.d] = { words[0] & m, words[1] & m };
        return;
    }
    using Ring = Impl::SampledRing;
    const auto* const ring = arena_.data() + inst.x;
    // Whether the clock's sample of this time step is in the ring (the
    // clock's publication appended it): this time step is a tick (16.9.3).
    const auto sampled_now_in = [this](const std::uint64_t* const words) {
        return words[Ring::slot_valid] != 0U
            && words[Ring::slot_time] == static_cast<std::uint64_t>(kernel_now())
            && words[Ring::slot_process_domain]
                == static_cast<std::uint64_t>(ProcessSchedulingDomain::systemverilog);
    };
    static_assert(SampledEntryReader::capacity_word == Ring::capacity
        && SampledEntryReader::first_word == Ring::first
        && SampledEntryReader::value_words_word == Ring::value_words
        && SampledEntryReader::header_words == Ring::header_words);
    if ((inst.aux & 2U) != 0U) {
        const auto chunks = inst.imm_a & 0xffff'ffffU;
        const SampledEntryReader reader { ring, body.wide_constants.data() + inst.imm_b,
            chunks, (inst.imm_a >> 32U) != 0U ? 4U : 2U };
        const auto count_now = ring[Ring::count];
        const auto kind_now = static_cast<SignalReadKind>(inst.sub);
        const auto chunk_bits = [&](const std::uint64_t chunk) {
            return static_cast<std::uint32_t>(
                std::min<std::uint64_t>(64U, inst.offset - 64U * chunk));
        };
        if (kind_now == SignalReadKind::sampled) {
            registers[inst.d] = reader.coerced(count_now >= 1U, count_now - 1U, 0U,
                chunk_bits(0U));
            registers[inst.d].a &= m;
            registers[inst.d].b &= m;
            return;
        }
        if (kind_now == SignalReadKind::past) {
            const auto prior = count_now - (sampled_now_in(ring) ? 1U : 0U);
            registers[inst.d] = reader.coerced(prior >= inst.z, prior - inst.z, 0U,
                chunk_bits(0U));
            registers[inst.d].a &= m;
            registers[inst.d].b &= m;
            return;
        }
        // In a time step that is not a tick of the clock the current value
        // is the Preponed one (y - 1 in the sampled words, Logic4) and the
        // previous one the ring's last sample (16.9.3). A SystemVerilog
        // reader compares the values it reads: a Logic9 entry through the
        // Logic4 mapping (21.2.1.3; strength is not part of the value).
        const bool between_ticks = inst.y != 0U && !sampled_now_in(ring);
        const auto* const preponed = between_ticks
            ? arena_.data() + (inst.y - 1U) : nullptr;
        const auto previous_back = between_ticks ? 1U : 2U;
        const bool have_current = count_now >= 1U;
        const bool have_previous = count_now >= previous_back;
        const auto current_index = count_now - 1U;
        const auto previous_index = count_now - previous_back;
        const auto current_value = [&](const std::uint64_t chunk) {
            if (preponed == nullptr) {
                return reader.coerced(have_current, current_index, chunk,
                    chunk_bits(chunk));
            }
            const auto bits_mask = kw::mask(chunk_bits(chunk));
            return Word { preponed[chunk] & bits_mask,
                preponed[chunks + chunk] & bits_mask };
        };
        const auto previous_value = [&](const std::uint64_t chunk) {
            return reader.coerced(have_previous, previous_index, chunk,
                chunk_bits(chunk));
        };
        if (kind_now == SignalReadKind::rose || kind_now == SignalReadKind::fell) {
            const auto current = current_value(0U);
            const auto previous = previous_value(0U);
            const bool rose = kind_now == SignalReadKind::rose;
            const auto level = [&](const Word word) {
                return rose ? (word.a & 1U) != 0U && (word.b & 1U) == 0U
                            : (word.a & 1U) == 0U && (word.b & 1U) == 0U;
            };
            registers[inst.d] = { level(current) && !level(previous) ? 1U : 0U, 0U };
            return;
        }
        // $stable and $changed compare every chunk of the values read.
        bool equal = true;
        for (std::uint64_t chunk = 0U; chunk < chunks && equal; ++chunk) {
            const auto current = current_value(chunk);
            const auto previous = previous_value(chunk);
            equal = current.a == previous.a && current.b == previous.b;
        }
        const bool result = kind_now == SignalReadKind::stable ? equal : !equal;
        registers[inst.d] = { result ? 1U : 0U, 0U };
        return;
    }
    const auto capacity = ring[Ring::capacity];
    const auto first = ring[Ring::first];
    const auto count = ring[Ring::count];
    const auto value_words = ring[Ring::value_words];
    const Word fallback { inst.imm_a, inst.imm_b };
    const auto value = [&](const std::uint64_t index) {
        const auto* const at = ring + Ring::header_words
            + ((first + index) % capacity) * value_words;
        return Word { at[0], at[1] };
    };
    const auto current = count >= 1U ? value(count - 1U) : fallback;
    const auto kind = static_cast<SignalReadKind>(inst.sub);
    if (kind == SignalReadKind::sampled) {
        registers[inst.d] = { current.a & m, current.b & m };
        return;
    }
    if (kind == SignalReadKind::past) {
        // The sample of this time step (the clock's publication appended
        // it) is not a past one (16.9.3).
        const auto prior = count - (sampled_now_in(ring) ? 1U : 0U);
        const auto past = prior >= inst.z ? value(prior - inst.z) : fallback;
        registers[inst.d] = { past.a & m, past.b & m };
        return;
    }
    // A value change function compares the sampled value of this time step
    // with the sample of the most recent strictly prior tick (16.9.3): at a
    // tick the ring's last two samples, in any other time step the Preponed
    // value (y - 1 in the sampled words) and the ring's last sample. Every
    // bit of the signal (offset bits) is compared.
    const bool between_ticks = inst.y != 0U && !sampled_now_in(ring);
    const auto now_value = between_ticks
        ? Word { arena_[inst.y - 1U],
              arena_[inst.y] }
        : current;
    const auto previous = between_ticks ? current
        : count >= 2U ? value(count - 2U) : fallback;
    const auto one = [](const Word word) {
        return (word.a & 1U) != 0U && (word.b & 1U) == 0U;
    };
    const auto zero = [](const Word word) {
        return (word.a & 1U) == 0U && (word.b & 1U) == 0U;
    };
    const auto signal_mask = kw::mask(inst.offset);
    const bool equal = (now_value.a & signal_mask) == (previous.a & signal_mask)
        && (now_value.b & signal_mask) == (previous.b & signal_mask);
    const bool result = kind == SignalReadKind::rose
        ? one(now_value) && !one(previous)
        : kind == SignalReadKind::fell
        ? zero(now_value) && !zero(previous)
        : kind == SignalReadKind::stable ? equal : !equal;
    registers[inst.d] = { result ? 1U : 0U, 0U };
}

void Interpreter::Impl::StaticKernel::native_net_delay(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::net_delay);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[3];
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        kernel.execute_net_delay(program, registers, program.code[at],
            frame->member);
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

// E2 K1: the dedicated instructions of the VITAL operations and of the host
// signals' history attributes. Each helper reads the operation's registers
// from the register file into the member's reference-format registers (the
// form the shared VITAL core and the verify record read), runs the
// operation's own routine, and writes the result back; generated code calls
// one helper per instruction kind, which dispatches over nothing.
template <KOp K>
bool Interpreter::Impl::StaticKernel::execute_dedicated(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const bool two_state_code)
{
    auto& member = members_[member_index];
    const auto& operation = member.operations()[inst.x];
    auto& reads = scratch().generic_reads;
    std::optional<RegisterId> write;
    operation_registers(operation, reads, write);
    auto& writes = scratch().generic_writes;
    operation_written_registers(operation, writes);
    generic_load_operands(body, registers, inst, member_index, reads);
    generic_load_written(body, registers, inst, member_index, reads, writes);
    // FSIM_KERNEL_VERIFY: a VITAL call or a STD.ENV assertion control ran
    // once with its effects (its state, schedules and reports, the host's
    // assertion counts and controls); the reference replay takes its
    // recorded results (run_dedicated_reference). A host attribute has no effect:
    // the replay reads the host's history again and compares.
    constexpr bool recorded = K != KOp::host_attribute;
    if (recorded && shadow_ != nullptr && !shadow_->reference) {
        shadow_note_reads(member_index, inst.x, reads);
    }
    if constexpr (K == KOp::vital_delay) {
        run_vital_delay(member_index, inst.x);
    } else if constexpr (K == KOp::vital_check) {
        run_vital_check(member_index, inst.x);
    } else if constexpr (K == KOp::vital_memory) {
        run_vital_memory(member_index, inst.x);
    } else if constexpr (K == KOp::vhdl_assert) {
        run_vhdl_assert(member_index, inst.x);
    } else {
        static_assert(K == KOp::host_attribute);
        run_host_attribute(member_index, inst.x);
    }
    if (recorded && shadow_ != nullptr && !shadow_->reference) {
        shadow_record_generic(member_index, inst.x, writes);
    }
    return generic_store_results(body, registers, inst, member_index, writes,
        two_state_code);
}

void Interpreter::Impl::StaticKernel::run_dedicated_reference(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    // The reference executor's VITAL call (step_operation): a member on the
    // reference tier, a deopt's continuation, or the verify replay.
    const auto& operation = members_[member_index].operations()[pc];
    if (shadow_ != nullptr && shadow_->reference) {
        // The verify replay: the compiled run made the call (its state,
        // schedules and reports); take its recorded results after checking
        // the operands it read, as for a generic-bridge operation.
        std::string mismatch;
        if (!replay_generic_record(member_index, pc, mismatch)) {
            fail(member_index, pc,
                "FSIM_KERNEL_VERIFY: the reference replay reached a VITAL "
                "or STD.ENV assertion call the compiled run did not make");
        }
        if (!mismatch.empty()) {
            fail(member_index, pc, "FSIM_KERNEL_VERIFY: " + mismatch);
        }
        return;
    }
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    std::vector<WrittenRegister> writes;
    if (shadow_ != nullptr) {
        operation_registers(operation, reads, write);
        operation_written_registers(operation, writes);
        shadow_note_reads(member_index, pc, reads);
    }
    if (operation_holds<VitalDelay>(operation)) {
        run_vital_delay(member_index, pc);
    } else if (operation_holds<VitalTimingCheck>(operation)) {
        run_vital_check(member_index, pc);
    } else if (operation_holds<VitalMemoryDeclare>(operation)) {
        run_vital_memory(member_index, pc);
    } else if (operation_holds<VhdlAssertApi>(operation)
        || operation_holds<VhdlPslApi>(operation)
        || operation_holds<VhdlPslSample>(operation)) {
        run_vhdl_assert(member_index, pc);
    } else {
        fail(member_index, pc,
            "static kernel VITAL step names no VITAL operation");
    }
    if (shadow_ != nullptr) {
        shadow_record_generic(member_index, pc, writes);
    }
}

template <KOp K>
void Interpreter::Impl::StaticKernel::native_dedicated(
    StaticKernelNativeFrame* frame, Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper_op(NativeHelper::dedicated, K);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[1];
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        if (kernel.execute_dedicated<K>(
                *static_cast<CompiledBody*>(frame->instance), registers,
                program.code[at], frame->member,
                kernel.scratch().two_state_running)) {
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

namespace {

/// Fills `array` with `count` elements of `filler` (execute_shaped's
/// create on reserved planes).
void fill_shaped(StaticKernelDynamicContainer& array, const std::uint64_t count,
    const std::uint64_t words, const kernel_word::UWord& filler)
{
    const auto width = array.element_width;
    const auto capacity = array.capacity;
    const std::uint64_t planes[4] = { filler.value.a, filler.value.b, filler.unknown,
        filler.weak };
    for (std::uint64_t plane = 0U; plane < 4U; ++plane) {
        auto* data = array.data + plane * capacity;
        if (width == 1U) {
            std::fill(data, data + words, planes[plane] != 0U ? ~std::uint64_t { 0 } : 0U);
        } else {
            std::fill(data, data + words, std::uint64_t { 0 });
        }
    }
    if (width != 1U) {
        for (std::uint64_t ordinal = 0U; ordinal < count; ++ordinal) {
            set_shaped_bits(array, ordinal * width, width, filler);
        }
    }
    const auto bits = count * width;
    if (bits % 64U != 0U) {
        const auto m = kw::mask(static_cast<std::uint32_t>(bits % 64U));
        for (std::uint64_t plane = 0U; plane < 4U; ++plane) {
            array.data[plane * capacity + bits / 64U] &= m;
        }
    }
}

} // namespace

bool Interpreter::Impl::StaticKernel::execute_shaped(CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t member_index,
    const bool two_state_code)
{
    // A rank-1 VHDL array with run-time index ranges (IEEE 1076-2008
    // 5.3.2.2) held as bit planes (StaticKernelDynamicContainer, REPLAN R7
    // S1): the reference's VhdlShaped operation (simir_containers_shaped)
    // on its planes. Where the reference reports a check (an index or bound
    // that is not a known integer or lies outside its range, a length
    // mismatch, a value without a shape) the reference's operation runs
    // instead (an unexecuted deoptimization: the containers are unchanged),
    // so its message and position are the reference's.
    auto& member = members_[member_index];
    const auto header = [&](const ContainerRegisterId id) -> StaticKernelDynamicContainer& {
        const auto container = id < member.container_registers.size()
            ? member.container_registers[id] : no_container;
        if (container >= containers_.size()
            || containers_[container].storage != StaticKernelContainerStorage::dynamic) {
            throw std::logic_error { "static kernel shaped operation names no kernel array" };
        }
        auto& found = dynamic_headers_[containers_[container].dynamic_header];
        if ((found.flags & dynamic_shaped_flag) == 0U) {
            throw std::logic_error { "static kernel shaped operation names no kernel array" };
        }
        return found;
    };
    const auto& operation = member.operations()[inst.x];
    if (inst.sub == shaped_copy) {
        const auto& copy = operation_get<CopyContainerRegister>(operation);
        copy_shaped(header(copy.destination), header(copy.source));
        return false;
    }
    const auto& op = operation_get<VhdlShaped>(operation);
    const auto deoptimize = [&] { throw KernelDeopt { shaped_resume(inst), false }; };
    const auto tracked = [&](const std::uint32_t index) {
        return body.shadow_base != 0U && index < body.tracked.size()
            && body.tracked[index] != 0U;
    };
    const auto width_of = [&](const RegisterId reg) { return body.register_widths[inst.y + reg]; };
    const auto nine_valued_kind = [&](const RegisterId reg) {
        return reg < member.register_kinds.size()
            && member.register_kinds[reg] == ValueKind::logic9;
    };
    const auto read = [&](const RegisterId reg) {
        const auto index = inst.y + reg;
        const auto m = kw::mask(body.register_widths[index]);
        const bool shadowed = tracked(index);
        return kw::UWord { { registers[index].a & m, registers[index].b & m },
            shadowed ? registers[body.shadow_base + index].a & m : 0U,
            shadowed && body.weak != 0U ? registers[body.shadow_base + index].b & m : 0U };
    };
    // The reference reads a register as a nine-valued value when its kind
    // is, or when it holds a 'U' or weak element (uword_value).
    const auto nine_valued = [&](const RegisterId reg, const kw::UWord& value) {
        return nine_valued_kind(reg) || value.unknown != 0U || value.weak != 0U;
    };
    // known_index: a known INTEGER (a nine-valued register never is one).
    const auto index_of = [&](const RegisterId reg) -> std::int64_t {
        const auto width = width_of(reg);
        const auto value = read(reg);
        if (width == 0U || width > 64U || nine_valued(reg, value) || value.value.b != 0U) {
            deoptimize();
        }
        const auto shift = 64U - width;
        return static_cast<std::int64_t>(value.value.a << shift) >> shift;
    };
    const auto store = [&](const RegisterId reg, const kw::UWord& value) {
        const auto index = inst.y + reg;
        const auto width = body.register_widths[index];
        const auto m = kw::mask(width);
        const kw::UWord masked { { value.value.a & m, value.value.b & m },
            value.unknown & m, value.weak & m };
        if (masked.weak != 0U && body.weak == 0U) {
            deoptimize();
        }
        if ((masked.unknown | masked.weak) != 0U && !tracked(index)) {
            // The reference register file keeps the value (generic_store_result).
            member.registers[reg] = uword_value(masked.value, masked.unknown, width,
                nine_valued_kind(reg) ? ValueKind::logic9 : ValueKind::logic4, masked.weak);
            throw KernelDeopt { inst.x, true, reg };
        }
        registers[index] = masked.value;
        if (tracked(index)) {
            registers[body.shadow_base + index] = { masked.unknown,
                body.weak != 0U ? masked.weak : 0U };
        }
        return two_state_code && (masked.value.b != 0U || masked.unknown != 0U);
    };
    const auto shaped = [](const StaticKernelDynamicContainer& array) {
        return (array.flags & dynamic_shaped_set_flag) != 0U;
    };
    const auto descending = [](const StaticKernelDynamicContainer& array) {
        return (array.flags & dynamic_shaped_descending_flag) != 0U;
    };
    // The bit offset of the element at index `index` (shaped_ordinal,
    // element_offset): the leftmost element is the most significant.
    const auto element_offset = [&](const StaticKernelDynamicContainer& array,
                                    const std::int64_t index) -> std::uint64_t {
        const auto low = descending(array) ? array.right : array.left;
        const auto high = descending(array) ? array.left : array.right;
        if (index < low || index > high) {
            deoptimize();
        }
        const auto position = descending(array)
            ? static_cast<std::uint64_t>(array.left - index)
            : static_cast<std::uint64_t>(index - array.left);
        return (array.size - 1U - position) * array.element_width;
    };
    const auto set_logic9 = [](StaticKernelDynamicContainer& array, const bool logic9) {
        array.flags = logic9 ? array.flags | dynamic_shaped_logic9_flag
                             : array.flags & ~dynamic_shaped_logic9_flag;
    };
    switch (op.operation) {
    case VhdlShapedOperation::create: {
        auto& target = header(op.target);
        const bool refill = op.operands.empty() && op.directions.empty();
        if (op.type.element_width != target.element_width
            || (refill ? !shaped(target)
                       : op.operands.size() != 2U || op.directions.size() != 1U)) {
            deoptimize();
        }
        const auto left = refill ? target.left : index_of(op.operands[0]);
        const auto right = refill ? target.right : index_of(op.operands[1]);
        const bool down = refill ? descending(target) : op.directions[0] != 0U;
        const auto width = target.element_width;
        // A constant filler's load was left out (shaped_fill_constant).
        const bool constant = (inst.flags & shaped_fill_constant) != 0U;
        const auto filler = constant
            ? kw::UWord { { shaped_fill_plane(inst, 0U), shaped_fill_plane(inst, 1U) },
                  shaped_fill_plane(inst, 2U), shaped_fill_plane(inst, 3U) }
            : read(op.value);
        if (!constant && width_of(op.value) != width) {
            deoptimize();
        }
        // shape_length.
        const std::uint64_t count = (down ? left < right : left > right) ? 0U
            : (down ? static_cast<std::uint64_t>(left) - static_cast<std::uint64_t>(right)
                    : static_cast<std::uint64_t>(right) - static_cast<std::uint64_t>(left))
                + 1U;
        const auto words = shaped_plane_words(target, count);
        if (!words) {
            deoptimize();
        }
        try {
            reserve_shaped(target, *words);
        } catch (const std::bad_alloc&) {
            deoptimize();
        }
        fill_shaped(target, count, *words, filler);
        target.size = count;
        target.left = left;
        target.right = right;
        target.flags = (target.flags & ~dynamic_shaped_descending_flag)
            | dynamic_shaped_set_flag | (down ? dynamic_shaped_descending_flag : 0U);
        set_logic9(target, nine_valued(op.value, filler));
        return false;
    }
    case VhdlShapedOperation::query: {
        const auto& source = header(op.source);
        if (!shaped(source) || op.dimension != 0U) {
            deoptimize();
        }
        std::int64_t result { };
        switch (op.attribute) {
        case VhdlShapedAttribute::left:
            result = source.left;
            break;
        case VhdlShapedAttribute::right:
            result = source.right;
            break;
        case VhdlShapedAttribute::low:
            result = descending(source) ? source.right : source.left;
            break;
        case VhdlShapedAttribute::high:
            result = descending(source) ? source.left : source.right;
            break;
        case VhdlShapedAttribute::length:
            result = static_cast<std::int64_t>(source.size);
            break;
        case VhdlShapedAttribute::ascending:
            result = descending(source) ? 0 : 1;
            break;
        }
        // signed_register_value at the register's width.
        return store(op.value, kw::UWord { { static_cast<std::uint64_t>(result), 0U }, 0U, 0U });
    }
    case VhdlShapedOperation::element_read: {
        const auto& source = header(op.source);
        if (!shaped(source) || op.operands.size() != 1U || !op.inner.empty()
            || op.target != op.source || width_of(op.value) != source.element_width) {
            deoptimize();
        }
        const auto offset = element_offset(source, index_of(op.operands.front()));
        return store(op.value, shaped_bits(source, offset, source.element_width));
    }
    case VhdlShapedOperation::element_write: {
        auto& target = header(op.target);
        if (!shaped(target) || op.operands.size() != 1U || !op.inner.empty()
            || width_of(op.value) != target.element_width) {
            deoptimize();
        }
        const auto offset = element_offset(target, index_of(op.operands.front()));
        const auto element = read(op.value);
        set_shaped_bits(target, offset, target.element_width, element);
        // PackedLogic4::insert_bits: a nine-valued element makes the payload
        // nine-valued.
        if (nine_valued(op.value, element)) {
            set_logic9(target, true);
        }
        return false;
    }
    case VhdlShapedOperation::assign: {
        // target keeps its bounds; its payload := source's, of equal length
        // (IEEE 1076-2008 10.6.2.1; simir_containers_shaped's assign, which
        // reports a length mismatch).
        auto& target = header(op.target);
        const auto& source = header(op.source);
        if (!shaped(source) || !shaped(target) || source.size != target.size
            || source.element_width != target.element_width) {
            deoptimize();
        }
        if (&target != &source) {
            // Equal sizes: the target's planes already hold the payload.
            const auto bits = source.size * source.element_width;
            for (std::uint64_t done = 0U; done < bits; done += 64U) {
                const auto width = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    64U, bits - done));
                set_shaped_bits(target, done, width, shaped_bits(source, done, width));
            }
            set_logic9(target, (source.flags & dynamic_shaped_logic9_flag) != 0U);
        }
        return false;
    }
    case VhdlShapedOperation::equal: {
        // value := equal lengths and equal STD_ULOGIC (or other) elements
        // (IEEE 1076-2008 9.2.3; simir_containers_shaped's equal, whose
        // Logic9 and Logic4 payloads of the same values compare equal: the
        // words with their 'U' and weak masks are the values).
        const auto& source = header(op.source);
        const auto& other = header(op.target);
        if (!shaped(source) || !shaped(other)
            || source.element_width != other.element_width) {
            deoptimize();
        }
        bool same = source.size == other.size;
        const auto bits = source.size * source.element_width;
        for (std::uint64_t done = 0U; same && done < bits; done += 64U) {
            const auto width = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                64U, bits - done));
            const auto left = shaped_bits(source, done, width);
            const auto right = shaped_bits(other, done, width);
            same = left.value.a == right.value.a && left.value.b == right.value.b
                && left.unknown == right.unknown && left.weak == right.weak;
        }
        return store(op.value, kw::UWord { { same ? 1U : 0U, 0U }, 0U, 0U });
    }
    case VhdlShapedOperation::slice_read: {
        // value := source(first to/downto last) of `width` bits (8.5;
        // slice_place): a direction, a bound or a length the reference
        // reports runs the reference's operation.
        const auto& source = header(op.source);
        if (!shaped(source) || op.operands.size() != 2U || op.directions.size() != 1U
            || op.width == 0U || op.width > 64U || width_of(op.value) != op.width) {
            deoptimize();
        }
        const auto first = index_of(op.operands[0]);
        const auto last = index_of(op.operands[1]);
        const bool down = op.directions[0] != 0U;
        if (down != descending(source) || (down ? first < last : first > last)) {
            deoptimize();
        }
        const std::uint64_t count = (down
                ? static_cast<std::uint64_t>(first) - static_cast<std::uint64_t>(last)
                : static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first))
            + 1U;
        if (count > 64U || count * source.element_width != op.width) {
            deoptimize();
        }
        static_cast<void>(element_offset(source, first));
        const auto offset = element_offset(source, last);
        return store(op.value, shaped_bits(source, offset, op.width));
    }
    case VhdlShapedOperation::slice: {
        // target := source(first to/downto last), a new value with the
        // slice's range (8.5; slice_place). A direction that differs from
        // the source's, a bound outside its range and a null slice run the
        // reference's operation.
        const auto& source = header(op.source);
        auto& target = header(op.target);
        if (!shaped(source) || &target == &source || op.operands.size() != 2U
            || op.directions.size() != 1U
            || target.element_width != source.element_width) {
            deoptimize();
        }
        const auto first = index_of(op.operands[0]);
        const auto last = index_of(op.operands[1]);
        const bool down = op.directions[0] != 0U;
        if (down != descending(source) || (down ? first < last : first > last)) {
            deoptimize();
        }
        const std::uint64_t count = (down
                ? static_cast<std::uint64_t>(first) - static_cast<std::uint64_t>(last)
                : static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first))
            + 1U;
        // The slice's elements: from its rightmost (the least significant
        // bits) up.
        static_cast<void>(element_offset(source, first));
        const auto offset = element_offset(source, last);
        const auto words = shaped_plane_words(target, count);
        if (!words) {
            deoptimize();
        }
        try {
            reserve_shaped(target, *words);
        } catch (const std::bad_alloc&) {
            deoptimize();
        }
        const auto bits = count * source.element_width;
        for (std::uint64_t done = 0U; done < bits; done += 64U) {
            const auto width = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                64U, bits - done));
            set_shaped_bits(target, done, width, shaped_bits(source, offset + done, width));
        }
        target.size = count;
        target.left = first;
        target.right = last;
        target.flags = (target.flags & ~dynamic_shaped_descending_flag)
            | dynamic_shaped_set_flag | (down ? dynamic_shaped_descending_flag : 0U);
        set_logic9(target, (source.flags & dynamic_shaped_logic9_flag) != 0U);
        return false;
    }
    case VhdlShapedOperation::to_packed:
    case VhdlShapedOperation::to_result: {
        const auto& source = header(op.source);
        const auto bits = source.size * source.element_width;
        if (!shaped(source) || bits != op.width || bits == 0U || width_of(op.value) != bits) {
            deoptimize();
        }
        if (bits > 64U) {
            // A wide register takes the payload (generic_store_result).
            const auto index = inst.y + op.value;
            auto payload = shaped_payload(source);
            if (index < body.wide_base.size() && body.wide_base[index] != 0U) {
                set_wide_value(body, registers, index, payload);
            } else {
                body.wide_registers[index] = std::move(payload);
            }
            return false;
        }
        return store(op.value, shaped_bits(source, 0U, static_cast<std::uint32_t>(bits)));
    }
    case VhdlShapedOperation::from_packed: {
        auto& target = header(op.target);
        const auto bits = width_of(op.value);
        if (!shaped(target) || target.size * target.element_width != bits) {
            deoptimize();
        }
        if (bits == 0U) {
            // A null value for a null target: no element to write.
            return false;
        }
        if (bits > 64U) {
            // The wide register's value as the reference reads it
            // (register_operand).
            set_shaped_payload(target,
                register_operand(body, registers, member_index, inst.y, op.value));
            return false;
        }
        const auto value = read(op.value);
        set_shaped_bits(target, 0U, bits, value);
        set_logic9(target, nine_valued(op.value, value));
        return false;
    }
    default:
        throw std::logic_error { "static kernel shaped operation is not a native one" };
    }
}

void Interpreter::Impl::StaticKernel::native_shaped(StaticKernelNativeFrame* frame,
    Word* registers, const std::uint32_t at)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::shaped);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[1];
    }
    try {
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().running_position = frame->position;
        if (kernel.execute_shaped(*static_cast<CompiledBody*>(frame->instance), registers,
                program.code[at], frame->member, kernel.scratch().two_state_running)) {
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

std::uint32_t Interpreter::Impl::StaticKernel::native_shaped_create(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    StaticKernelDynamicContainer* array, const std::int64_t left, const std::int64_t right,
    const std::uint64_t mode, const std::uint64_t a, const std::uint64_t b,
    const std::uint64_t unknown, const std::uint64_t weak)
{
    // execute_shaped's create (its checks done by generated code): the
    // count a budget or the memory does not allow is the reference's.
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::shaped);
    const auto& program = *static_cast<const CompiledBody*>(frame->program);
    const auto deoptimize = [&] {
        kernel.scratch().pending_deopt = KernelDeopt { shaped_resume(program.code[at]), false };
        frame->status = 2U;
        return 1U;
    };
    const bool down = (mode & 1U) != 0U;
    const std::uint64_t count = (down ? left < right : left > right) ? 0U
        : (down ? static_cast<std::uint64_t>(left) - static_cast<std::uint64_t>(right)
                : static_cast<std::uint64_t>(right) - static_cast<std::uint64_t>(left))
            + 1U;
    const auto words = shaped_plane_words(*array, count);
    if (!words) {
        return deoptimize();
    }
    try {
        reserve_shaped(*array, *words);
    } catch (const std::bad_alloc&) {
        return deoptimize();
    }
    fill_shaped(*array, count, *words, kw::UWord { { a, b }, unknown, weak });
    array->size = count;
    array->left = left;
    array->right = right;
    array->flags = (array->flags & ~(dynamic_shaped_descending_flag | dynamic_shaped_logic9_flag))
        | dynamic_shaped_set_flag | (down ? dynamic_shaped_descending_flag : 0U)
        | ((mode & 2U) != 0U ? dynamic_shaped_logic9_flag : 0U);
    return 0U;
}

std::uint32_t Interpreter::Impl::StaticKernel::native_shaped_copy(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    StaticKernelDynamicContainer* target, const StaticKernelDynamicContainer* source)
{
    try {
        copy_shaped(*target, *source);
        return 0U;
    } catch (const std::bad_alloc&) {
        auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
        kernel.note_native_helper(NativeHelper::shaped);
        const auto& program = *static_cast<const CompiledBody*>(frame->program);
        kernel.scratch().pending_deopt = KernelDeopt { program.code[at].x, false };
        frame->status = 2U;
        return 1U;
    }
}

void Interpreter::Impl::StaticKernel::vital_host_signals_check(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    // The planner keeps a VITAL call's signals on the host
    // (static_kernel_vital_host_signals): the call reads their host values
    // and event times and schedules their host drivers.
    auto& touched = scratch().vital_signals;
    touched.clear();
    static_kernel_vital_host_signals(members_[member_index].operations()[pc],
        touched);
    for (const auto signal : touched) {
        if (signal >= slot_of_signal_.size() || owned(signal)) {
            fail(member_index, pc,
                "static kernel VITAL call names a kernel signal");
        }
    }
}

void Interpreter::Impl::StaticKernel::run_vital_delay(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    auto& member = members_[member_index];
    const auto& operation = operation_get<VitalDelay>(member.operations()[pc]);
    vital_host_signals_check(member_index, pc);
    // The call's state is its process's, keyed by the program's instruction
    // as the interpreter keys it (Impl::execute_vital_delay_operation).
    auto& state = impl_.get_process(member.process).cold().ensure_vital_state()
                      .delay[member.original_instruction(pc)];
    // A VITAL member touches host signals (the planner keeps its signals on
    // the host), so its kernel never warps: kernel_now is the host's time.
    const auto now = kernel_now();
    VitalDelayStep step;
    try {
        step = impl_.evaluate_vital_delay_call(operation, state,
            [&](const RegisterId id) -> const PackedLogic4& {
                if (id >= member.registers.size()) {
                    fail(member_index, pc, "invalid register ID");
                }
                return member.registers[id];
            },
            now);
    } catch (const std::invalid_argument& error) {
        fail(member_index, pc, error.what());
    } catch (const std::overflow_error& error) {
        fail(member_index, pc, error.what());
    }
    // The reports first, then the waveforms, as Impl::apply_vital_delay_step.
    if (impl_.report_hook) {
        if (step.report) {
            impl_.report_hook(member.process, operation.message,
                operation.severity, operation.source_location, now,
                kernel_delta());
        }
        for (const auto& message : step.messages) {
            impl_.report_hook(member.process, message.text, message.severity,
                operation.source_location, now, kernel_delta());
        }
    }
    for (const auto& scheduled : step.waveforms) {
        std::vector<ProjectedWaveformValue> elements;
        elements.reserve(scheduled.elements.size());
        for (const auto& [value, delay] : scheduled.elements) {
            PackedLogic4 element(1U);
            element.fill(value);
            elements.push_back({ std::move(element), delay });
        }
        const auto offset = scheduled.element
            ? std::optional<std::uint32_t> {
                  static_cast<std::uint32_t>(*scheduled.element) }
            : std::nullopt;
        // The kernel's projected-waveform write: the host's driver of the
        // member's process for a host signal, as the interpreter schedules
        // it (schedule_projected_waveform), else the kernel's waveform.
        projected_write(member_index, pc, operation.output.id(), elements, offset,
            scheduled.rejection, scheduled.mode);
        if (step.to_mirrors) {
            for (const auto mirror : signal_ids(operation.wire->mirrors)) {
                projected_write(member_index, pc, mirror, elements, offset,
                    scheduled.rejection, scheduled.mode);
            }
        }
    }
}

void Interpreter::Impl::StaticKernel::run_vital_check(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    auto& member = members_[member_index];
    const auto& operation
        = operation_get<VitalTimingCheck>(member.operations()[pc]);
    if (operation.destination >= member.registers.size()) {
        fail(member_index, pc, "invalid register ID");
    }
    vital_host_signals_check(member_index, pc);
    auto& state = impl_.get_process(member.process).cold().ensure_vital_state()
                      .timing[member.original_instruction(pc)];
    const auto now = kernel_now();
    const auto delta = kernel_delta();
    VitalTimingCheckStep step;
    try {
        // The test, reference and trigger signals are host signals (the
        // planner's VITAL rule): their values and events are the host's.
        auto inputs = impl_.vital_timing_inputs(operation);
        if (operation.check_enabled_register) {
            // CheckEnabled as the member computed it for this call.
            if (*operation.check_enabled_register
                >= member.registers.size()) {
                fail(member_index, pc, "invalid register ID");
            }
            inputs.check_enabled
                = member.registers[*operation.check_enabled_register].get(0)
                == Logic4::one;
        }
        // The limits the member computed for this call.
        for (std::size_t slot { }; slot < operation.limit_registers.size();
             ++slot) {
            if (const auto limit = operation.limit_registers[slot]) {
                if (*limit >= member.registers.size()) {
                    fail(member_index, pc, "invalid register ID");
                }
                if (!inputs.limits) {
                    inputs.limits = operation.limits;
                }
                (*inputs.limits)[slot] = member.registers[*limit]
                                             .known_signed_value()
                                             .value_or(0);
            }
        }
        step = step_vital_timing_check(operation, state, inputs, now, delta,
            impl_.time_format.resolution_femtoseconds);
    } catch (const std::invalid_argument& error) {
        fail(member_index, pc, error.what());
    }
    if (step.trigger_value) {
        // A transport transaction of the process's driver of Trigger, as
        // the interpreter makes it (execute_vital_timing_check).
        PackedLogic4 trigger(1U);
        trigger.fill(*step.trigger_value);
        std::vector<ProjectedWaveformValue> elements;
        elements.push_back({ std::move(trigger), step.trigger_delay });
        projected_write(member_index, pc, operation.trigger_signal->id(), elements,
            operation.trigger_selection
                ? std::optional<std::uint32_t> {
                      operation.trigger_selection->offset }
                : std::nullopt,
            0U, ProjectedDelayMode::transport);
    }
    if (impl_.report_hook) {
        for (const auto& message : step.messages) {
            impl_.report_hook(member.process, message, operation.severity,
                operation.source, now, delta);
        }
    }
    PackedLogic4 result(1U);
    result.fill(step.result);
    member.registers[operation.destination] = std::move(result);
}

void Interpreter::Impl::StaticKernel::run_vital_memory(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    auto& member = members_[member_index];
    const auto& operation
        = operation_get<VitalMemoryDeclare>(member.operations()[pc]);
    if (operation.destination >= member.registers.size()) {
        fail(member_index, pc, "invalid register ID");
    }
    if (operation.load_file >= member.strings.size()) {
        fail(member_index, pc, "invalid string register ID");
    }
    if (vital_memories_.size() < members_.size()) {
        vital_memories_.resize(members_.size());
    }
    auto& memories = vital_memories_[member_index];
    if (memories.size() >= std::numeric_limits<std::uint32_t>::max()) {
        fail(member_index, pc, "VITAL memory handle space is exhausted");
    }
    memories.push_back(impl_.make_declared_vital_memory(member.process,
        operation, member.strings[operation.load_file].str()));
    member.registers[operation.destination]
        = PackedLogic4::from_aval_bval(32, memories.size(), 0U);
}

void Interpreter::Impl::StaticKernel::run_host_attribute(
    const std::uint32_t member_index, const std::uint32_t pc)
{
    auto& member = members_[member_index];
    const auto destination = [&](const RegisterId id) -> PackedLogic4& {
        if (id >= member.registers.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        return member.registers[id];
    };
    const auto kind_of = [&](const RegisterId id) {
        return id < member.register_kinds.size() ? member.register_kinds[id]
                                                 : ValueKind::logic4;
    };
    // The host's history of a host signal (IEEE 1076-2019 16.2.4), as the
    // reference reads it (step_operation): the kernel's rounds are host
    // cycles, so the current one is the host's.
    const auto& operation = member.operations()[pc];
    try {
        if (const auto* event = operation_get_if<SignalEvent>(&operation)) {
            destination(event->destination) = PackedLogic4(1,
                impl_.signal_event_attribute(event->signal.id(), event->selection)
                    ? Logic4::one : Logic4::zero);
        } else if (const auto* active = operation_get_if<SignalActive>(&operation)) {
            destination(active->destination) = PackedLogic4(1,
                impl_.signal_active_attribute(active->signal.id(), active->selection)
                    ? Logic4::one : Logic4::zero);
        } else if (const auto* last = operation_get_if<SignalLastValue>(&operation)) {
            destination(last->destination) = Impl::coerce_value_kind(
                impl_.signal_last_value_attribute(last->signal.id(), last->selection),
                kind_of(last->destination));
        } else if (const auto* elapsed = operation_get_if<SignalLastEvent>(&operation)) {
            destination(elapsed->destination) = PackedLogic4::from_aval_bval(64,
                impl_.signal_last_event_attribute(elapsed->signal.id(),
                    elapsed->selection), 0);
        } else if (const auto* quiet = operation_get_if<SignalLastActive>(&operation)) {
            destination(quiet->destination) = PackedLogic4::from_aval_bval(64,
                impl_.signal_last_active_attribute(quiet->signal.id(),
                    quiet->selection), 0);
        } else {
            fail(member_index, pc,
                "static kernel host attribute names no attribute operation");
        }
    } catch (const std::invalid_argument& error) {
        fail(member_index, pc, error.what());
    }
}

template <std::size_t K>
std::uint32_t Interpreter::Impl::StaticKernel::native_step_kind(
    StaticKernelNativeFrame* frame, const std::uint32_t pc)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    try {
        if (++kernel.operation_tier_steps_ > run_step_limit) {
            kernel.fail(frame->member, pc, "static kernel member did not terminate");
        }
        return (kernel.*operation_steps()[K])(frame->member, pc);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return operation_tier_stop;
    }
}

template <std::size_t K>
std::uint32_t Interpreter::Impl::StaticKernel::native_thread_step_kind(
    StaticKernelNativeFrame* frame, const std::uint32_t pc)
{
    // As the thread runner's reference loop: the operation's boundary
    // (wait, fork, halt, debug point), else its behavioral or kernel step.
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    try {
        const auto outcome
            = (kernel.*boundary_steps()[K])(kernel.operation_tier_thread_, pc);
        if (outcome == Boundary::none) {
            if ((kernel.*behavioral_operation_steps()[K])(frame->member, pc)) {
                return pc + 1U;
            }
            return (kernel.*operation_steps()[K])(frame->member, pc);
        }
        if (outcome == Boundary::advance) {
            return pc + 1U;
        }
        kernel.operation_tier_boundary_ = outcome;
        kernel.operation_tier_pc_ = pc;
        return operation_tier_stop;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return operation_tier_stop;
    }
}

template <std::size_t K>
std::uint32_t Interpreter::Impl::StaticKernel::native_boundary_kind(void* kernel,
    const std::uint32_t thread, const std::uint32_t pc)
{
    // Called by the thread runner (not by native code) once the compiled
    // registers are back in the member's state.
    return static_cast<std::uint32_t>(
        (static_cast<StaticKernel*>(kernel)->*boundary_steps()[K])(thread, pc));
}

template <std::size_t K>
std::uint32_t Interpreter::Impl::StaticKernel::native_hosted_step_kind(
    StaticKernelNativeFrame* frame, const std::uint32_t pc)
{
    // The evaluator's semantics for this operation kind on the process, then
    // its boundary handling (Impl::hosted_step).
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    try {
        auto& process = *static_cast<ProcessState*>(frame->instance);
        return (kernel.impl_.*Impl::hosted_steps()[K])(process, pc);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return operation_tier_stop;
    }
}

template <KOp Op>
Interpreter::Impl::StaticKernel::Word
Interpreter::Impl::StaticKernel::evaluate_slow_op(const CompiledBody& body,
    const KInst& inst, const std::uint32_t at, const std::uint32_t member_index,
    const std::uint32_t body_begin, const Word x, const Word y, const Word z,
    const std::uint32_t resolved, const std::vector<PackedLogic4>* wide)
{
    // Source bit reader: wide slot (sub 1), wide register (sub 2), or x.
    const auto fail_at = [&](const std::string& message) {
        fail(member_index, body_begin + at, message);
    };
    // Source bits from a wide slot (sub 1) or wide register (sub 2); 'U'
    // elements of a Logic9 register need a tracked destination.
    const auto source_field = [&](const std::uint32_t offset,
                                  const std::uint32_t width) -> kw::UWord {
        if (inst.op == KOp::load_field9 || inst.sub == 1U) {
            const auto& slot = slots_[resolved];
            if (slot.planes != 4U) {
                return { read_field(resolved, offset, width), 0U, 0U };
            }
            // A Logic9 slot read in place; imm_b 1 coerces to Logic4.
            std::uint64_t planes[4] { };
            const auto word = offset / 64U;
            const auto shift = offset % 64U;
            for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                const auto* base = arena_.data() + slot.offset + plane * slot.words;
                planes[plane] = base[word] >> shift;
                if (shift != 0U && shift + width > 64U && word + 1U < slot.words) {
                    planes[plane] |= base[word + 1U] << (64U - shift);
                }
            }
            if (inst.op == KOp::load_field9 ? inst.sub == 1U : inst.imm_b != 0U) {
                return { kw::logic9_coerced(planes[0], planes[1], planes[2],
                             planes[3], width),
                    0U, 0U };
            }
            // All nine codes: 'U' and the weak elements go to the masks of
            // the (tracked) destination.
            const auto field = kw::logic9_uword(planes[0], planes[1], planes[2],
                planes[3], width);
            if (field.weak != 0U && body.weak == 0U) {
                throw std::logic_error { "static kernel met a weak std_logic value in a body without weak support" };
            }
            return field;
        }
        if (inst.sub == 3U) {
            // A wide register's chunks (imm_b of them; imm_a: 'U' masks).
            const auto field = wide_field(scratch().wide_file, inst.x,
                static_cast<std::uint32_t>(inst.imm_b), inst.imm_a != 0U, offset,
                width);
            return field;
        }
        const auto& source = (*wide)[inst.x];
        if (!source.is_logic9()) {
            return { packed_field(source, offset, width), 0U, 0U };
        }
        std::uint64_t planes[4] { };
        const auto word = offset / 64U;
        const auto shift = offset % 64U;
        for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
            const auto words = source.logic9_plane_words(plane);
            if (word >= words.size()) {
                return { kw::all_x(width), 0U, 0U };
            }
            planes[plane] = words[word] >> shift;
            if (shift != 0U && shift + width > 64U && word + 1U < words.size()) {
                planes[plane] |= words[word + 1U] << (64U - shift);
            }
        }
        const auto field = kw::logic9_uword(planes[0], planes[1], planes[2],
            planes[3], width);
        if (field.weak != 0U && body.weak == 0U) {
            throw std::logic_error { "static kernel met a weak std_logic value in a body without weak support" };
        }
        return field;
    };
    // Runs SimIR operation `origin + at` on the reference evaluator with the
    // given operand words and returns its destination as a word.
    // The operation's kernel step (its kind's, chosen here).
    const auto reference = [&](const auto& operation,
                               const std::initializer_list<
                                   std::pair<RegisterId, Word>> operands,
                               const RegisterId destination) -> Word {
        using T = std::decay_t<decltype(operation)>;
        auto& member = members_[member_index];
        const auto& widths = body.register_widths;
        for (const auto& [reg, value] : operands) {
            const auto kind = reg < member.register_kinds.size()
                ? member.register_kinds[reg] : ValueKind::logic4;
            member.registers[reg] = Impl::coerce_value_kind(
                PackedLogic4::from_aval_bval(widths[reg], value.a, value.b), kind);
        }
        (void)(this->*operation_steps()[operation_kind_of<T>])(member_index,
            body_begin + at);
        // An integer result holds 0, 1, X and Z only ('U' and weak
        // elements read as the words of their masks).
        if (const auto word = exact_uword(member.registers[destination])) {
            return word->value;
        }
        fail_at("static kernel integer result has no register representation");
        return { };
    };
    switch (Op) {
    case KOp::load_field9: {
        const auto field = source_field(inst.offset, inst.width);
        scratch().last_unknown = field.unknown;
        scratch().last_weak = field.weak;
        return field.value;
    }
    case KOp::branch: {
        // A wide or polymorphic condition register (sub 2).
        const auto& condition = (*wide)[inst.x];
        if (condition.width() != 1U) {
            fail_at("branch condition must be scalar");
        }
        switch (condition.get(0)) {
        case Logic4::zero:
            return { 0U, 0U };
        case Logic4::one:
            return { 1U, 0U };
        case Logic4::z:
            return { 0U, 1U };
        case Logic4::x:
            break;
        }
        return { 1U, 1U };
    }
    case KOp::ret: {
        // Runtime-owned call stack (z == 0).
        auto& member = members_[member_index];
        if (member.call_stack.empty()) {
            fail_at("call-stack underflow");
        }
        const auto target = member.call_stack.back();
        member.call_stack.pop_back();
        if (target >= member.operations().size()) {
            fail_at("call-stack return target is invalid");
        }
        return { target, 0U };
    }
    case KOp::load_slot9: {
        const auto& slot = slots_[resolved];
        const auto* planes = arena_.data() + slot.offset;
        scratch().last_unknown = 0U;
        scratch().last_weak = 0U;
        if (inst.sub == 1U) {
            return kw::logic9_coerced(planes[0], planes[1], planes[2], planes[3],
                inst.width);
        }
        const auto word = kw::logic9_uword(planes[0], planes[1], planes[2],
            planes[3], inst.width);
        if (word.weak != 0U && body.weak == 0U) {
            // design_may_hold_weak finds every source of a weak element.
            throw std::logic_error { "static kernel met a weak std_logic value in a body without weak support" };
        }
        scratch().last_unknown = word.unknown;
        scratch().last_weak = word.weak;
        return word.value;
    }
    case KOp::integer_binary: {
        const auto& op = *operation_get_if<IntegerBinary>(
            &members_[member_index].operations()[body_begin + at]);
        if (inst.width == 32U && ((x.b | y.b) & kw::mask(32U)) == 0U) {
            const auto left = static_cast<std::int64_t>(
                static_cast<std::int32_t>(static_cast<std::uint32_t>(x.a)));
            const auto right = static_cast<std::int64_t>(
                static_cast<std::int32_t>(static_cast<std::uint32_t>(y.a)));
            std::optional<std::int64_t> result;
            switch (op.operation) {
            case IntegerBinaryOperator::add:
                result = left + right;
                break;
            case IntegerBinaryOperator::subtract:
                result = left - right;
                break;
            case IntegerBinaryOperator::multiply:
                result = left * right;
                break;
            default:
                break;
            }
            if (result && *result >= std::numeric_limits<std::int32_t>::min()
                && *result <= std::numeric_limits<std::int32_t>::max()) {
                return { static_cast<std::uint64_t>(*result) & kw::mask(32U), 0U };
            }
        }
        return reference(op, { { op.lhs, x }, { op.rhs, y } }, op.destination);
    }
    case KOp::integer_unary: {
        const auto& op = *operation_get_if<IntegerUnary>(
            &members_[member_index].operations()[body_begin + at]);
        return reference(op, { { op.source, x } }, op.destination);
    }
    case KOp::load_host: {
        const auto& current = impl_.logical_signal_value(resolved);
        scratch().last_unknown = 0U;
        scratch().last_weak = 0U;
        if (inst.sub == 1U && current.is_logic9()) {
            if (const auto word = exact_uword(current)) {
                if (word->weak != 0U && body.weak == 0U) {
                    throw std::logic_error { "static kernel met a weak std_logic value in a body without weak support" };
                }
                scratch().last_unknown = word->unknown;
                scratch().last_weak = word->weak;
                return word->value;
            }
        }
        const auto value = Impl::coerce_value_kind(current, ValueKind::logic4);
        const auto aval = value.aval_words();
        const auto bval = value.bval_words();
        return { aval.empty() ? 0U : aval[0], bval.empty() ? 0U : bval[0] };
    }
    case KOp::shift:
        return kw::shift(static_cast<ShiftOperator>(inst.sub), x, inst.width, y,
            inst.offset, (inst.flags & flag_signed) != 0U);
    case KOp::binary:
        return kw::binary(static_cast<BinaryOperator>(inst.sub), x, y,
            inst.width);
    case KOp::extract: {
        // A selection from a wide register (sub 2).
        const auto field = source_field(inst.offset, inst.width);
        scratch().last_unknown = field.unknown;
        scratch().last_weak = field.weak;
        return field.value;
    }
    case KOp::dynamic_extract: {
        scratch().last_unknown = 0U;
        scratch().last_weak = 0U;
        const auto offset = kw::dynamic_index(y, body.indices[inst.aux]);
        if (inst.sub != 0U && offset && *offset < inst.width) {
            const auto field = source_field(*offset, 1U);
            scratch().last_unknown = field.unknown;
            scratch().last_weak = field.weak;
            return field.value;
        }
        if (!offset || *offset >= inst.width) {
            if ((inst.flags & flag_strict) != 0U) {
                fail_at(offset ? "extract range is outside the source value"
                               : "dynamic packed index contains an unknown or "
                                 "high-impedance value or is outside the "
                                 "declared range");
            }
            return kw::all_x(1U);
        }
        // z holds the source register's 'U' and weak masks.
        scratch().last_unknown = (z.a >> *offset) & 1U;
        scratch().last_weak = (z.b >> *offset) & 1U;
        return kw::extract(x, *offset, 1U);
    }
    case KOp::dynamic_part_select: {
        const auto& part = body.parts[inst.aux];
        if (inst.sub != 0U) {
            // Source bits come from the wide slot; mirror
            // dynamic_part_select_value bit by bit.
            Word result = (inst.flags & flag_two_state) != 0U
                ? Word { } : kw::all_x(inst.width);
            if ((y.b & kw::mask(32U)) != 0U) {
                return result;
            }
            const auto signed_base = static_cast<std::int64_t>(
                static_cast<std::int32_t>(static_cast<std::uint32_t>(y.a)));
            const auto lower = std::min(part.left, part.right);
            const auto upper = std::max(part.left, part.right);
            const auto edge = static_cast<std::int64_t>(inst.width - 1U);
            const bool increasing = (inst.flags & flag_increasing) != 0U;
            const bool descending = (inst.flags & flag_descending) != 0U;
            const auto selected_right = increasing
                ? signed_base + (descending ? 0 : edge)
                : signed_base - (descending ? edge : 0);
            scratch().last_unknown = 0U;
            scratch().last_weak = 0U;
            if ((descending && part.right == lower)
                || (!descending && part.right == upper)) {
                // Result bit i is source bit first + i: one field read.
                const auto first = static_cast<std::int64_t>(part.base_offset)
                    + (descending ? selected_right - part.right
                                  : part.right - selected_right);
                auto low = std::max<std::int64_t>(
                    descending ? lower - selected_right : selected_right - upper,
                    0);
                auto high = std::min<std::int64_t>(
                    descending ? upper - selected_right : selected_right - lower,
                    edge);
                high = std::min<std::int64_t>(high,
                    static_cast<std::int64_t>(inst.offset) - 1 - first);
                low = std::max<std::int64_t>(low, -first);
                if (low <= high) {
                    const auto count = static_cast<std::uint32_t>(high - low + 1);
                    const auto source = source_field(
                        static_cast<std::uint32_t>(first + low), count);
                    const auto shift = static_cast<std::uint32_t>(low);
                    const auto m = kw::mask(count) << shift;
                    result.a = (result.a & ~m) | (source.value.a << shift);
                    result.b = (result.b & ~m) | (source.value.b << shift);
                    scratch().last_unknown = source.unknown << shift;
                    scratch().last_weak = source.weak << shift;
                }
                return result;
            }
            for (std::uint32_t bit = 0U; bit < inst.width; ++bit) {
                const auto selected = descending
                    ? selected_right + static_cast<std::int64_t>(bit)
                    : selected_right - static_cast<std::int64_t>(bit);
                if (selected < lower || selected > upper) {
                    continue;
                }
                const auto offset
                    = support::index_distance(selected, part.right);
                if (offset > std::numeric_limits<std::uint32_t>::max()
                        - part.base_offset
                    || part.base_offset + offset >= inst.offset) {
                    continue;
                }
                const auto source = source_field(
                    static_cast<std::uint32_t>(part.base_offset + offset), 1U);
                const auto one = std::uint64_t { 1 } << bit;
                result.a = (result.a & ~one) | (source.value.a << bit);
                result.b = (result.b & ~one) | (source.value.b << bit);
                scratch().last_unknown |= source.unknown << bit;
                scratch().last_weak |= source.weak << bit;
            }
            return result;
        }
        // z holds the source register's 'U' and weak masks: the same
        // selection of each, with bits outside the source neither.
        scratch().last_unknown = kw::dynamic_part_select({ z.a, 0U }, inst.offset, y,
            part.left, part.right, part.base_offset, inst.width,
            (inst.flags & flag_increasing) != 0U,
            (inst.flags & flag_descending) != 0U, true).a;
        scratch().last_weak = kw::dynamic_part_select({ z.b, 0U }, inst.offset, y,
            part.left, part.right, part.base_offset, inst.width,
            (inst.flags & flag_increasing) != 0U,
            (inst.flags & flag_descending) != 0U, true).a;
        return kw::dynamic_part_select(x, inst.offset, y, part.left, part.right,
            part.base_offset, inst.width, (inst.flags & flag_increasing) != 0U,
            (inst.flags & flag_descending) != 0U,
            (inst.flags & flag_two_state) != 0U);
    }
    case KOp::dynamic_insert: {
        const auto offset = kw::dynamic_index(z, body.indices[inst.aux]);
        if (!offset || *offset > inst.width || inst.offset > inst.width - *offset) {
            if ((inst.flags & flag_strict) != 0U) {
                if (!offset) {
                    // An index outside the declared range or with unknown
                    // bits reports the reference's message (simir_logic).
                    try {
                        (void)dynamic_index_offset(
                            PackedLogic4::from_aval_bval(32U, z.a, z.b),
                            body.indices[inst.aux]);
                    } catch (const std::invalid_argument& error) {
                        fail_at(error.what());
                    }
                }
                fail_at("dynamic packed index is invalid");
            }
            return x;
        }
        return kw::insert(x, y, *offset, inst.offset);
    }
    case KOp::dynamic_part_insert: {
        const auto write = kw::dynamic_part_write(y, z, body.parts[inst.aux]);
        if (!write.valid) {
            fail_at("invalid dynamic part-select write");
        }
        if (!write.write) {
            return x;
        }
        if (write.write->offset > inst.width
            || write.write->width > inst.width - write.write->offset) {
            fail_at("insert range is outside the target value");
        }
        return kw::insert(x, write.write->value, write.write->offset,
            write.write->width);
    }
    case KOp::mem_read: {
        const auto& container = containers_[resolved];
        const auto& type = container.type;
        const auto element_width = static_cast<std::uint32_t>(type.element_width);
        const Word unknown = type.two_state ? Word { } : kw::all_x(element_width);
        // A four-plane element's 'U' and weak masks (mem_nine_valued; none
        // for an index outside the array).
        scratch().last_unknown = 0U;
        scratch().last_weak = 0U;
        const auto element = [&](const std::size_t ordinal) {
            const auto masks = container_element_masks(container, ordinal);
            scratch().last_unknown = masks.first;
            scratch().last_weak = masks.second;
            return container_element_word(container, ordinal);
        };
        if (!kw::known(y)) {
            return unknown;
        }
        const auto value = kw::sign_extend(y.a, inst.width);
        if ((inst.flags & flag_linear) != 0U) {
            return value < 0 || static_cast<std::uint64_t>(value) >= container.count
                ? unknown
                : element(static_cast<std::size_t>(value));
        }
        const auto low = std::min(type.index_left, type.index_right);
        const auto high = std::max(type.index_left, type.index_right);
        return value < low || value > high
            ? unknown
            : element(fixed_offset(type, static_cast<std::int32_t>(value)));
    }
    default:
        break;
    }
    fail_at("static kernel instruction has no slow evaluation");
    return { };
}

void Interpreter::Impl::StaticKernel::grow_frame_stack(NativeCallStack& stack,
    const std::uint64_t depth, const std::uint64_t pairs,
    const std::uint32_t member, const std::uint32_t instruction)
{
    // Capacity growth only: room for `pairs` more register-file pairs (two
    // entries each) at `depth`, within the owning-storage budget.
    const auto needed = 2U * (depth + pairs);
    if (needed <= stack.capacity) {
        return;
    }
    if (needed > maximum_container_storage_bytes / sizeof(std::uint64_t)) {
        fail(member, instruction,
            "automatic callable frames exceed their owning-storage budget");
    }
    stack.reserve(needed);
}

void Interpreter::Impl::StaticKernel::grow_call_stack(NativeCallStack& stack,
    const std::uint64_t depth, const std::uint32_t member,
    const std::uint32_t instruction)
{
    // Capacity growth only: room for one more entry. The reference's
    // owning-storage budget applies to the depth.
    if (depth < stack.capacity) {
        return;
    }
    if (depth >= maximum_container_storage_bytes / sizeof(InstructionIndex)) {
        fail(member, instruction,
            "dynamic call stack exceeds its owning-storage budget");
    }
    stack.reserve(depth + 1U);
}

template <KOp Op>
void Interpreter::Impl::StaticKernel::effect_slow_op(const CompiledBody& body,
    const KInst& inst, const std::uint32_t at, const std::uint32_t member_index,
    const std::uint32_t body_begin, const Word x, const Word y, const Word z,
    const std::uint32_t resolved)
{
    const auto fail_at = [&](const std::string& message) {
        fail(member_index, body_begin + at, message);
    };
    const auto to_packed = [](const Word value, const std::uint32_t width) {
        return PackedLogic4::from_aval_bval(width, value.a, value.b);
    };
    // A later piece of one wide nonblocking write continues the update of the
    // piece before it (write_continues).
    const std::uint32_t recorded_at = (body_begin + at)
        | ((Op == KOp::store_slot_part || Op == KOp::store_slot_dynamic)
                    && (inst.flags & flag_continues) == flag_continues
                ? write_continues : 0U);
    const auto pending_slice = [&](const std::uint32_t slot,
                                   const std::uint32_t offset, const Word value,
                                   const std::uint32_t width, const bool slice) {
        (void)slice;
        StaticKernelWrite write;
        write.slot = slot;
        write.offset = offset;
        write.width = width;
        write.member = member_index;
        write.a = value.a;
        write.b = value.b;
        write.instruction = recorded_at;
        push_write(write);
    };
    // Runs SimIR operation `body_begin + at` on the reference evaluator with
    // its operand register set to `value`.
    const auto reference = [&](const auto& operation, const RegisterId reg,
                               const Word value) {
        using T = std::decay_t<decltype(operation)>;
        auto& member = members_[member_index];
        const auto kind = reg < member.register_kinds.size()
            ? member.register_kinds[reg] : ValueKind::logic4;
        member.registers[reg] = Impl::coerce_value_kind(
            PackedLogic4::from_aval_bval(body.register_widths[reg], value.a,
                value.b),
            kind);
        (void)(this->*operation_steps()[operation_kind_of<T>])(member_index,
            body_begin + at);
    };
    switch (Op) {
    case KOp::store_vhdl: {
        auto offset = inst.offset;
        if (inst.sub == 1U || inst.sub == 3U) {
            const auto& selection = body.indices[inst.aux];
            const auto selected = kw::dynamic_index(y, selection);
            if (!selected) {
                try {
                    (void)dynamic_index_offset(to_packed(y, 32U), selection);
                } catch (const std::invalid_argument& error) {
                    fail_at(error.what());
                }
                fail_at("dynamic packed index is invalid");
            }
            offset = *selected;
        }
        auto& slot = slots_[resolved];
        if (offset > slot.width || inst.width > slot.width - offset) {
            fail_at("partial update range is outside its target signal");
        }
        if (inst.sub >= 2U) {
            // A nine-value constant into a resolved slot: its codes, which
            // no register holds, from the body's constants (kind 3), one
            // write per 64-bit chunk.
            // Sub 3 carries the source count above the constants' index.
            const auto constant
                = (inst.sub == 2U ? inst.imm_a : inst.imm_b) & 0xffffffffU;
            for (std::uint32_t done = 0U; done < inst.width; done += 64U) {
                StaticKernelWrite write;
                write.slot = resolved;
                write.offset = offset + done;
                write.width = std::min(64U, inst.width - done);
                write.member = member_index;
                write.a = constant + done / 32U;
                write.kind = 3U;
                write.instruction = body_begin + at;
                // Resolved into the slot's next block now; the queued write
                // marks the slot for the update phase.
                set_net_bits(resolved, member_process_[member_index], write.offset,
                    write.width, net_constant_codes(write), true);
                push_write(write);
            }
            return;
        }
        if ((inst.flags & flag_blocking) != 0U) {
            // Shared variable: immediate.
            last_writer_[resolved] = member_process_[member_index];
            const WordSnapshot before(
                arena_.data() + slot.offset, slot.planes * slot.words);
            store_slot_word(resolved, x, offset, inst.width, z.a, z.b);
            if (!std::equal(before.begin(), before.end(),
                    arena_.begin() + slot.offset)) {
                slot_changed(resolved, 0U, before.data());
            }
            return;
        }
        StaticKernelWrite write;
        write.slot = resolved;
        write.offset = offset;
        write.width = inst.width;
        write.member = member_index;
        write.a = x.a;
        write.b = x.b;
        write.unknown = z.a & kw::mask(inst.width);
        write.weak = z.b & kw::mask(inst.width);
        write.instruction = body_begin + at;
        if (slot.resolved) {
            // A VHDL assignment to a resolved slot resolves into its next
            // block now (kind 4); the queued write marks the slot for the
            // update phase.
            write.kind = 4U;
            set_net_bits(resolved, member_process_[member_index], offset,
                inst.width,
                kw::logic9_planes(x, inst.width, write.unknown, write.weak), true);
        }
        push_write(write);
        return;
    }
    case KOp::integer_check: {
        const auto lower = static_cast<std::int64_t>(inst.imm_a);
        const auto upper = static_cast<std::int64_t>(inst.imm_b);
        if ((x.b & kw::mask(inst.width)) == 0U) {
            const auto bits = x.a & kw::mask(inst.width);
            std::optional<std::int64_t> value;
            if (inst.width == 32U || inst.width == 64U || lower < 0) {
                value = kw::sign_extend(bits, inst.width);
            } else if (bits <= static_cast<std::uint64_t>(
                           std::numeric_limits<std::int64_t>::max())) {
                value = static_cast<std::int64_t>(bits);
            }
            if (value && *value >= lower && *value <= upper) {
                return;
            }
        }
        const auto& op = *operation_get_if<IntegerCheck>(
            &members_[member_index].operations()[body_begin + at]);
        reference(op, op.source, x);
        return;
    }
    case KOp::frame_push:
    case KOp::frame_pop:
        // Native code reports a frame stack without the frame here.
        fail_at("automatic callable frame stack mismatch");
        return;
    case KOp::call:
    case KOp::ret: {
        if (inst.op == KOp::call && inst.z == 0U) {
            auto& member = members_[member_index];
            if (member.call_stack.size() >= maximum_container_storage_bytes
                    / sizeof(InstructionIndex)) {
                fail_at("dynamic call stack exceeds its owning-storage budget");
            }
            member.call_stack.push_back(
                static_cast<InstructionIndex>(inst.imm_a));
            return;
        }
        // Native code reports a failed call or return here.
        if ((x.b & kw::mask(32U)) != 0U) {
            fail_at("call-stack pointer is unknown");
        }
        const auto depth = x.a & kw::mask(32U);
        if (inst.op == KOp::call) {
            fail_at("call-stack capacity is exhausted");
        }
        if (depth == 0U
            || ((inst.flags & flag_linear) == 0U && depth > inst.z)) {
            fail_at("call-stack underflow");
        }
        fail_at("call-stack return target is invalid");
        return;
    }
    case KOp::assert_check: {
        if ((x.a & 1U) != 0U && (x.b & 1U) == 0U) {
            return;
        }
        const auto& op = *operation_get_if<Assert>(
            &members_[member_index].operations()[body_begin + at]);
        reference(op, op.condition, x);
        return;
    }
    case KOp::store_slot:
        write_slot_word(resolved, x, inst.offset, inst.width, member_index);
        return;
    case KOp::store_slot_nba:
        pending_slice(resolved, inst.offset, x, inst.width,
            (inst.flags & flag_linear) != 0U);
        return;
    case KOp::store_slot_dynamic: {
        const auto offset = kw::dynamic_index(y, body.indices[inst.aux]);
        if (!offset) {
            if ((inst.flags & flag_strict) != 0U) {
                fail_at("dynamic packed index contains an unknown or "
                        "high-impedance value or is outside the declared "
                        "range");
            }
            // IEEE 1800-2023 11.5.1: the write has no effect.
            return;
        }
        const auto& slot = slots_[resolved];
        if (*offset > slot.width || inst.width > slot.width - *offset) {
            fail_at("static kernel write is outside its signal");
        }
        if ((inst.flags & flag_nba) != 0U && slot.planes == 4U && !slot.resolved) {
            // A nine-value slot: the source's 'U' and weak masks (z) go with
            // the field, as store_slot_part queues them.
            StaticKernelWrite queued;
            queued.slot = resolved;
            queued.offset = *offset;
            queued.width = inst.width;
            queued.member = member_index;
            queued.a = x.a;
            queued.b = x.b;
            queued.unknown = z.a & kw::mask(inst.width);
            queued.weak = z.b & kw::mask(inst.width);
            queued.instruction = recorded_at;
            push_write(queued);
        } else if ((inst.flags & flag_nba) != 0U) {
            pending_slice(resolved, *offset, x, inst.width, true);
        } else if (inst.sub == 3U) {
            // A nine-value slot written at once: the masks of z with the
            // field, one change report.
            last_writer_[resolved] = member_process_[member_index];
            const WordSnapshot before(
                arena_.data() + slot.offset, slot.planes * slot.words);
            store_slot_word(resolved, x, *offset, inst.width,
                z.a & kw::mask(inst.width), z.b & kw::mask(inst.width));
            if (!std::equal(before.begin(), before.end(),
                    arena_.begin() + slot.offset)) {
                slot_changed(resolved, 0U, before.data());
            }
        } else {
            write_slot_word(resolved, x, *offset, inst.width, member_index);
        }
        return;
    }
    case KOp::store_slot_part: {
        const auto write = kw::dynamic_part_write(x, y, body.parts[inst.aux]);
        if (!write.valid) {
            fail_at("invalid dynamic part-select write");
        }
        if (!write.write) {
            return;
        }
        const auto& slot = slots_[resolved];
        if (write.write->offset > slot.width
            || write.write->width > slot.width - write.write->offset) {
            fail_at("static kernel write is outside its signal");
        }
        if ((inst.flags & flag_nba) != 0U) {
            // The value's 'U' and weak masks (z) go with the bits written, as
            // a VHDL assignment to a nine-value slot queues them
            // (IEEE 1076-2019 10.5.2.1): the masks select the same bits as
            // the value, so the same selection places them.
            const auto masks = kw::dynamic_part_write(z, y, body.parts[inst.aux]);
            StaticKernelWrite queued;
            queued.slot = resolved;
            queued.offset = write.write->offset;
            queued.width = write.write->width;
            queued.member = member_index;
            queued.a = write.write->value.a;
            queued.b = write.write->value.b;
            if (masks.write) {
                queued.unknown = masks.write->value.a & kw::mask(queued.width);
                queued.weak = masks.write->value.b & kw::mask(queued.width);
            }
            queued.instruction = recorded_at;
            if (slot.resolved) {
                // Resolved into the slot's next block now (kind 4); the
                // queued write marks the slot for the update phase.
                queued.kind = 4U;
                set_net_bits(resolved, member_process_[member_index], queued.offset,
                    queued.width,
                    kw::logic9_planes(write.write->value, queued.width,
                        queued.unknown, queued.weak),
                    true);
            }
            push_write(queued);
        } else if (inst.sub == 3U) {
            // A shared variable of nine values (IEEE 1076-2019 6.4.2.4):
            // immediate, the masks of z selected like the value's bits, one
            // change report.
            const auto masks = kw::dynamic_part_write(z, y, body.parts[inst.aux]);
            last_writer_[resolved] = member_process_[member_index];
            const WordSnapshot before(
                arena_.data() + slot.offset, slot.planes * slot.words);
            store_slot_word(resolved, write.write->value, write.write->offset,
                write.write->width,
                masks.write ? masks.write->value.a & kw::mask(write.write->width) : 0U,
                masks.write ? masks.write->value.b & kw::mask(write.write->width) : 0U);
            if (!std::equal(before.begin(), before.end(),
                    arena_.begin() + slot.offset)) {
                slot_changed(resolved, 0U, before.data());
            }
        } else {
            write_slot_word(resolved, write.write->value, write.write->offset,
                write.write->width, member_index);
        }
        return;
    }
    case KOp::store_host: {
        // A tracked value with weak elements ('U' is excluded by the
        // operand check) is a nine-value one: the word and its mask.
        auto value = z.b != 0U ? uword_value(x, 0U, inst.width, ValueKind::logic9, z.b)
                               : to_packed(x, inst.width);
        std::optional<std::uint32_t> offset;
        if ((inst.flags & flag_linear) != 0U) {
            offset = inst.offset;
        } else if (inst.aux != 0U) {
            // A dynamic index (offset 0) or part select (offset 1; IEEE
            // 1800-2023 11.5.1): register y holds the index or base.
            if (inst.offset == 0U) {
                const auto selected = kw::dynamic_index(y, body.indices[inst.aux - 1U]);
                if (!selected) {
                    if ((inst.flags & flag_strict) != 0U) {
                        fail_at("dynamic packed index contains an unknown or "
                                "high-impedance value or is outside the "
                                "declared range");
                    }
                    // The write has no effect.
                    return;
                }
                offset = *selected;
            } else {
                const auto part = kw::dynamic_part_write(x, y, body.parts[inst.aux - 1U]);
                if (!part.valid) {
                    fail_at("invalid dynamic part-select write");
                }
                if (!part.write) {
                    return;
                }
                value = to_packed(part.write->value, part.write->width);
                offset = static_cast<std::uint32_t>(part.write->offset);
            }
        }
        write_host(member_index, resolved, std::move(value), offset,
            (inst.flags & flag_blocking) != 0U,
            static_cast<SignalUpdateDomain>(inst.sub));
        return;
    }
    case KOp::mem_copy:
        // x carries the source container; resolved is the destination. A
        // nonblocking whole-array write (10.4.2) queues the elements now.
        if ((inst.flags & flag_nba) != 0U) {
            push_container_copy(resolved, static_cast<std::uint32_t>(x.a), member_index,
                body_begin + at);
            return;
        }
        copy_container(resolved, static_cast<std::uint32_t>(x.a), member_index,
            body_begin + at);
        return;
    case KOp::wide_move: {
        move_wide(body, inst, at, member_index, static_cast<std::uint32_t>(x.a),
            y, resolved);
        return;
    }
    case KOp::mem_write: {
        NbaEntry entry;
        entry.kind = inst.aux != 0U ? NbaKind::element_part : NbaKind::element;
        entry.member = member_index;
        entry.instruction = body_begin + at;
        entry.target = resolved;
        entry.value = x;
        entry.width = inst.width;
        entry.index = y;
        entry.index_width = inst.offset;
        entry.linear_index = (inst.flags & flag_linear) != 0U;
        if (inst.aux != 0U) {
            entry.base = z;
            entry.part = &body.parts[inst.aux - 1U];
        } else if ((inst.imm_b & static_kernel_detail::mem_nine_valued) != 0U) {
            entry.unknown = z.a;
            entry.weak = z.b;
        }
        if ((inst.flags & flag_nba) != 0U) {
            push_element_write(entry);
        } else {
            write_element_entry(entry);
        }
        return;
    }
    default:
        break;
    }
    fail_at("static kernel instruction has no effect evaluation");
}

namespace {

/// Instruction kinds with slow evaluate and effect semantics
/// (evaluate_slow_op, effect_slow_op).
constexpr std::array evaluate_kinds { KOp::load_field9, KOp::branch, KOp::ret,
    KOp::load_slot9, KOp::integer_binary, KOp::integer_unary, KOp::load_host,
    KOp::shift, KOp::binary, KOp::extract, KOp::dynamic_extract,
    KOp::dynamic_part_select, KOp::dynamic_insert, KOp::dynamic_part_insert,
    KOp::mem_read };
constexpr std::array effect_kinds { KOp::store_vhdl, KOp::integer_check,
    KOp::call, KOp::ret, KOp::frame_push, KOp::frame_pop, KOp::assert_check, KOp::store_slot,
    KOp::store_slot_nba, KOp::store_slot_dynamic, KOp::store_slot_part,
    KOp::store_host, KOp::mem_copy, KOp::wide_move, KOp::mem_write };

} // namespace

Interpreter::Impl::StaticKernel::Word
Interpreter::Impl::StaticKernel::evaluate_slow(const CompiledBody& body,
    const KInst& inst, const std::uint32_t at, const std::uint32_t member_index,
    const std::uint32_t body_begin, const Word x, const Word y, const Word z,
    const std::uint32_t resolved, const std::vector<PackedLogic4>* wide)
{
    using Evaluate = Word (StaticKernel::*)(const CompiledBody&, const KInst&,
        std::uint32_t, std::uint32_t, std::uint32_t, Word, Word, Word,
        std::uint32_t, const std::vector<PackedLogic4>*);
    static constexpr auto table = []<std::size_t... I>(
                                      std::index_sequence<I...>) {
        std::array<Evaluate, kernel_op_count> entries { };
        ((entries[static_cast<std::size_t>(evaluate_kinds[I])]
             = &StaticKernel::evaluate_slow_op<evaluate_kinds[I]>),
            ...);
        return entries;
    }(std::make_index_sequence<evaluate_kinds.size()>());
    const auto entry = table[static_cast<std::size_t>(inst.op)];
    if (entry == nullptr) {
        fail(member_index, body_begin + at,
            "static kernel instruction has no slow evaluation");
    }
    return (this->*entry)(body, inst, at, member_index, body_begin, x, y, z,
        resolved, wide);
}

void Interpreter::Impl::StaticKernel::effect_slow(const CompiledBody& body,
    const KInst& inst, const std::uint32_t at, const std::uint32_t member_index,
    const std::uint32_t body_begin, const Word x, const Word y, const Word z,
    const std::uint32_t resolved)
{
    using Effect = void (StaticKernel::*)(const CompiledBody&, const KInst&,
        std::uint32_t, std::uint32_t, std::uint32_t, Word, Word, Word,
        std::uint32_t);
    static constexpr auto table = []<std::size_t... I>(
                                      std::index_sequence<I...>) {
        std::array<Effect, kernel_op_count> entries { };
        ((entries[static_cast<std::size_t>(effect_kinds[I])]
             = &StaticKernel::effect_slow_op<effect_kinds[I]>),
            ...);
        return entries;
    }(std::make_index_sequence<effect_kinds.size()>());
    const auto entry = table[static_cast<std::size_t>(inst.op)];
    if (entry == nullptr) {
        fail(member_index, body_begin + at,
            "static kernel instruction has no effect evaluation");
    }
    (this->*entry)(body, inst, at, member_index, body_begin, x, y, z, resolved);
}

template <KOp Op>
void Interpreter::Impl::StaticKernel::native_evaluate(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    const std::uint64_t xa, const std::uint64_t xb, const std::uint64_t ya,
    const std::uint64_t yb, const std::uint64_t za, const std::uint64_t zb,
    std::uint64_t* out)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper_op(NativeHelper::evaluate, static_cast<const CompiledBody*>(frame->program)->code[at].op);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[0];
    }
    try {
        const auto& body = *static_cast<const CompiledBody*>(frame->program);
        const auto inst = with_bound_offset(body.code[at], frame->bindings);
        if (kernel.profile_) {
            static const bool who = std::getenv("FSIM_PROFILE_KERNEL_WHO") != nullptr;
            std::string member;
            if (who && frame->member < kernel.profile_names_.size()) {
                member = " " + kernel.profile_names_[frame->member];
                std::erase_if(member, [](const char c) {
                    return std::isdigit(static_cast<unsigned char>(c)) != 0;
                });
            }
            ++kernel.profile_generic_ops_["evaluate op="
                + std::to_string(static_cast<int>(inst.op)) + " sub="
                + std::to_string(inst.sub) + " w=" + std::to_string(inst.width) + member];
        }
        std::uint32_t resolved = 0U;
        if (inst.op == KOp::load_host || inst.op == KOp::mem_read) {
            resolved = frame->bindings[2U * inst.x];
        } else if (((inst.op == KOp::dynamic_extract
                        || inst.op == KOp::dynamic_part_select)
                       && inst.sub == 1U)
            || inst.op == KOp::load_slot9 || inst.op == KOp::load_field9) {
            resolved = frame->bindings[2U * inst.x + 1U] & ~partition_tag;
        }
        const auto result = kernel.evaluate_slow_op<Op>(body, inst, at, frame->member,
            kernel.members_[frame->member].vhdl ? 0U : kernel.members_[frame->member].body_begin,
            { xa, xb }, { ya, yb },
            { za, zb }, resolved,
            &static_cast<CompiledBody*>(frame->instance)->wide_registers);
        out[0] = result.a;
        out[1] = result.b;
        out[2] = kernel.scratch().last_unknown;
        out[3] = kernel.scratch().last_weak;
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        if (kernel.scratch().pending_deopt->resume == 0xffffffffU) {
            kernel.scratch().pending_deopt->resume = at;
        }
        frame->status = 2U;
        out[0] = 0U;
        out[1] = 0U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        out[0] = 0U;
        out[1] = 0U;
    }
}

template <KOp Op>
void Interpreter::Impl::StaticKernel::native_effect(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    const std::uint64_t xa, const std::uint64_t xb, const std::uint64_t ya,
    const std::uint64_t yb, const std::uint64_t za, const std::uint64_t zb,
    std::uint64_t* out)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper_op(NativeHelper::effect, static_cast<const CompiledBody*>(frame->program)->code[at].op);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[1];
    }
    out[0] = 0U;
    out[1] = 0U;
    try {
        const auto& body = *static_cast<const CompiledBody*>(frame->program);
        const auto inst = with_bound_offset(body.code[at], frame->bindings);
        if constexpr (Op == KOp::frame_push || Op == KOp::frame_pop) {
            if (Op == KOp::frame_push && za == 1U) {
                // Capacity growth of the body's frame stack: xa is the
                // depth, ya the pairs the frame needs.
                auto& instance = *static_cast<CompiledBody*>(frame->instance);
                kernel.grow_frame_stack(instance.frame_entries,
                    xa & kw::mask(32U), ya, frame->member, at);
                return;
            }
            if (za == 2U) {
                // The runtime's part of the frame (sub 1): its strings,
                // containers and private arrays.
                kernel.frame_storage(frame->member, inst.y,
                    Op == KOp::frame_push, static_cast<CompiledBody*>(frame->instance),
                    &body, inst.aux);
                return;
            }
        }
        if constexpr (Op == KOp::call) {
            if ((inst.flags & flag_linear) != 0U && za != 0U) {
                // Capacity growth of the body's call stack: xa is the depth.
                auto& instance = *static_cast<CompiledBody*>(frame->instance);
                kernel.grow_call_stack(instance.call_entries,
                    xa & kw::mask(32U), frame->member, at);
                return;
            }
        }
        if (kernel.profile_) {
            static const bool who = std::getenv("FSIM_PROFILE_KERNEL_WHO") != nullptr;
            std::string member;
            if (who && frame->member < kernel.profile_names_.size()) {
                member = " " + kernel.profile_names_[frame->member];
                std::erase_if(member, [](const char c) {
                    return std::isdigit(static_cast<unsigned char>(c)) != 0;
                });
            }
            ++kernel.profile_generic_ops_["effect op="
                + std::to_string(static_cast<int>(inst.op)) + " sub="
                + std::to_string(inst.sub) + " w=" + std::to_string(inst.width) + member];
        }
        const auto binding = inst.d;
        std::uint32_t resolved = 0U;
        auto source = Word { xa, xb };
        if (inst.op == KOp::store_host || inst.op == KOp::mem_write
            || inst.op == KOp::mem_copy) {
            resolved = frame->bindings[2U * binding];
        } else if (inst.op == KOp::store_slot || inst.op == KOp::store_slot_nba
            || inst.op == KOp::store_slot_dynamic
            || inst.op == KOp::store_slot_part || inst.op == KOp::store_vhdl
            || inst.op == KOp::wide_move) {
            resolved = frame->bindings[2U * binding + 1U] & ~partition_tag;
        }
        if (inst.op == KOp::mem_copy) {
            // x carries the source container.
            source = { frame->bindings[2U * inst.x], 0U };
        }
        if (inst.op == KOp::wide_move) {
            // x carries the source slot.
            source = { frame->bindings[2U * inst.x + 1U] & ~partition_tag, 0U };
        }
        kernel.scratch().running_position = frame->position;
        kernel.effect_slow_op<Op>(body, inst, at, frame->member,
            kernel.members_[frame->member].vhdl ? 0U : kernel.members_[frame->member].body_begin,
            source, { ya, yb }, { za, zb }, resolved);
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        if (kernel.scratch().pending_deopt->resume == 0xffffffffU) {
            kernel.scratch().pending_deopt->resume = at;
        }
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}


void Interpreter::Impl::StaticKernel::set_instruction_helpers(
    StaticKernelNativeHelpers& helpers)
{
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        ((helpers.evaluate_ops[static_cast<std::size_t>(evaluate_kinds[I])]
             = &StaticKernel::native_evaluate<evaluate_kinds[I]>),
            ...);
    }(std::make_index_sequence<evaluate_kinds.size()>());
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        ((helpers.effect_ops[static_cast<std::size_t>(effect_kinds[I])]
             = &StaticKernel::native_effect<effect_kinds[I]>),
            ...);
    }(std::make_index_sequence<effect_kinds.size()>());
    static constexpr std::array wide_kinds { KOp::wide_load, KOp::wide_copy,
        KOp::wide_const, KOp::wide_concat, KOp::wide_store, KOp::wide_part_insert,
        KOp::dynamic_extract, KOp::dynamic_part_select, KOp::mem_read,
        KOp::mem_write };
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        ((helpers.wide_ops[static_cast<std::size_t>(wide_kinds[I])]
             = &StaticKernel::native_wide<wide_kinds[I]>),
            ...);
    }(std::make_index_sequence<wide_kinds.size()>());
    helpers.net_delay = &StaticKernel::native_net_delay;
    helpers.vital_delay = &StaticKernel::native_dedicated<KOp::vital_delay>;
    helpers.vital_check = &StaticKernel::native_dedicated<KOp::vital_check>;
    helpers.vital_memory = &StaticKernel::native_dedicated<KOp::vital_memory>;
    helpers.vhdl_assert = &StaticKernel::native_dedicated<KOp::vhdl_assert>;
    helpers.host_attribute
        = &StaticKernel::native_dedicated<KOp::host_attribute>;
    helpers.shaped = &StaticKernel::native_shaped;
    helpers.shaped_create = &StaticKernel::native_shaped_create;
    helpers.shaped_copy = &StaticKernel::native_shaped_copy;
    helpers.program_call = &StaticKernel::native_program_call;
    helpers.program_finish = &StaticKernel::native_program_finish;
    helpers.program_prepare = &StaticKernel::native_program_prepare;
    helpers.sva_tick = &StaticKernel::native_sva_tick;
    helpers.sva_ensure = &StaticKernel::native_sva_ensure;
    helpers.sva_grow = &StaticKernel::native_sva_grow;
    helpers.dyn_grow = &StaticKernel::native_dyn_grow;
    helpers.dyn_erase = &StaticKernel::native_dyn_erase;
    helpers.dyn_warn = &StaticKernel::native_dyn_warn;
    helpers.dyn_reshape = &StaticKernel::native_dyn_reshape;
    helpers.str_nba = &StaticKernel::native_str_nba;
    helpers.str_reserve = &StaticKernel::native_str_reserve;
    helpers.string_object_load = &StaticKernel::native_string_object_load;
    helpers.string_object_store = &StaticKernel::native_string_object_store;
    helpers.plusarg = &StaticKernel::native_plusarg;
    helpers.dyn_text_reserve = &StaticKernel::native_dyn_text_reserve;
    helpers.dyn_scratch = &StaticKernel::native_dyn_scratch;
    helpers.dyn_stream_wide = &StaticKernel::native_dyn_stream_wide;
    helpers.scalar_fail = &StaticKernel::native_scalar_fail;
    helpers.coverage_record = &StaticKernel::native_coverage_record;
    helpers.str_format = &StaticKernel::native_str_format;
    helpers.str_radix = &StaticKernel::native_str_radix;
    helpers.str_method = &StaticKernel::native_str_method;
    helpers.sva_post = &StaticKernel::native_sva_post;
    helpers.sva_filter = &StaticKernel::native_sva_filter;
    helpers.sva_check = &StaticKernel::native_sva_check;
    helpers.sva_verify = &StaticKernel::native_sva_verify;
    helpers.sva_bind = &StaticKernel::native_sva_bind;
    helpers.sva_verify_outcome = &StaticKernel::native_sva_verify_outcome;
    helpers.sva_report_grow = &StaticKernel::native_sva_report_grow;
    // E2 K2: one helper per file operation and the computed report.
    set_file_helpers(helpers);
    [&]<std::size_t... K>(std::index_sequence<K...>) {
        ((helpers.generic_ops[K] = &StaticKernel::native_generic_kind<K>), ...);
        ((helpers.step_ops[K] = &StaticKernel::native_step_kind<K>), ...);
        ((helpers.thread_step_ops[K] = &StaticKernel::native_thread_step_kind<K>),
            ...);
        ((helpers.hosted_step_ops[K] = &StaticKernel::native_hosted_step_kind<K>),
            ...);
        ((helpers.boundary_ops[K] = &StaticKernel::native_boundary_kind<K>), ...);
    }(std::make_index_sequence<operation_kind_count>());
}

void Interpreter::Impl::StaticKernel::move_wide(const CompiledBody& body,
    const KInst& inst, const std::uint32_t at, const std::uint32_t member_index,
    const std::uint32_t source_slot, const Word base,
    const std::uint32_t target_slot)
{
    // Bit ranges of word planes; widths are at most 64.
    const auto read_bits = [](const std::uint64_t* plane, const std::uint32_t words,
                               const std::uint64_t bit, const std::uint32_t count) {
        const auto word = bit / 64U;
        const auto shift = bit % 64U;
        auto value = plane[word] >> shift;
        if (shift != 0U && shift + count > 64U && word + 1U < words) {
            value |= plane[word + 1U] << (64U - shift);
        }
        return value & kw::mask(count);
    };
    const auto write_bits = [](std::uint64_t* plane, const std::uint64_t bit,
                                const std::uint32_t count, const std::uint64_t value) {
        const auto word = bit / 64U;
        const auto shift = bit % 64U;
        const auto m = kw::mask(count);
        plane[word] = (plane[word] & ~(m << shift)) | ((value & m) << shift);
        if (shift != 0U && shift + count > 64U) {
            const auto spill = 64U - shift;
            plane[word + 1U] = (plane[word + 1U] & ~(m >> spill))
                | ((value & m) >> spill);
        }
    };
    const auto& source = slots_[source_slot];
    const auto* source_a = arena_.data() + source.offset;
    const auto* source_b = source_a + source.words;
    const auto width = inst.width;
    const auto words = (width + 63U) / 64U;
    auto& value = scratch().wide_move;
    value.assign(2U * words, 0U);
    auto* value_a = value.data();
    auto* value_b = value_a + words;
    const auto copy = [&](const std::uint64_t from, const std::uint64_t to,
                          const std::uint64_t count) {
        for (std::uint64_t done = 0U; done < count; done += 64U) {
            const auto chunk = static_cast<std::uint32_t>(
                std::min<std::uint64_t>(64U, count - done));
            write_bits(value_a, to + done, chunk,
                read_bits(source_a, source.words, from + done, chunk));
            write_bits(value_b, to + done, chunk,
                read_bits(source_b, source.words, from + done, chunk));
        }
    };
    if (inst.sub == 0U) {
        copy(0U, 0U, width);
    } else {
        // dynamic_part_select_value: bits outside the source stay X (0 for
        // two-state); an unknown base selects nothing.
        if ((inst.flags & flag_two_state) == 0U) {
            for (std::uint32_t word = 0U; word < words; ++word) {
                const auto m = kw::mask(std::min(64U, width - 64U * word));
                value_a[word] = m;
                value_b[word] = m;
            }
        }
        const auto& part = body.parts[inst.aux];
        if ((base.b & kw::mask(32U)) == 0U) {
            const auto signed_base = static_cast<std::int64_t>(
                static_cast<std::int32_t>(static_cast<std::uint32_t>(base.a)));
            const auto lower = std::min(part.left, part.right);
            const auto upper = std::max(part.left, part.right);
            const auto edge = static_cast<std::int64_t>(width - 1U);
            const bool increasing = (inst.flags & flag_increasing) != 0U;
            const bool descending = (inst.flags & flag_descending) != 0U;
            const auto selected_right = increasing
                ? signed_base + (descending ? 0 : edge)
                : signed_base - (descending ? edge : 0);
            const auto source_width = static_cast<std::int64_t>(source.width);
            if ((descending && part.right == lower)
                || (!descending && part.right == upper)) {
                // Destination bit i reads source bit first + i.
                const auto first = static_cast<std::int64_t>(part.base_offset)
                    + (descending ? selected_right - part.right
                                  : part.right - selected_right);
                auto low = descending ? lower - selected_right
                                      : selected_right - upper;
                auto high = descending ? upper - selected_right
                                       : selected_right - lower;
                low = std::max<std::int64_t>(low, 0);
                high = std::min<std::int64_t>(high, edge);
                high = std::min<std::int64_t>(high, source_width - 1 - first);
                low = std::max<std::int64_t>(low, -first);
                if (low <= high) {
                    copy(static_cast<std::uint64_t>(first + low),
                        static_cast<std::uint64_t>(low),
                        static_cast<std::uint64_t>(high - low + 1));
                }
            } else {
                for (std::uint32_t bit = 0U; bit < width; ++bit) {
                    const auto selected = descending
                        ? selected_right + static_cast<std::int64_t>(bit)
                        : selected_right - static_cast<std::int64_t>(bit);
                    if (selected < lower || selected > upper) {
                        continue;
                    }
                    const auto offset
                        = support::index_distance(selected, part.right);
                    if (offset > std::numeric_limits<std::uint32_t>::max()
                                - part.base_offset
                        || part.base_offset + offset >= source.width) {
                        continue;
                    }
                    copy(part.base_offset + offset, bit, 1U);
                }
            }
        }
    }
    // The write: one word write per 64-bit chunk, as the reference's wide
    // write notifies once per changed range.
    for (std::uint32_t word = 0U; word < words; ++word) {
        const auto chunk = std::min(64U, width - 64U * word);
        const Word next { value_a[word], value_b[word] };
        const auto offset = inst.offset + 64U * word;
        if ((inst.flags & flag_nba) != 0U) {
            StaticKernelWrite write;
            write.slot = target_slot;
            write.offset = offset;
            write.width = chunk;
            write.member = member_index;
            write.a = next.a;
            write.b = next.b;
            write.instruction = word != 0U ? at | write_continues : at;
            push_write(write);
        } else {
            write_slot_word(target_slot, next, offset, chunk, member_index);
        }
    }
}

PackedLogic4 Interpreter::Impl::StaticKernel::wide_value(
    const CompiledBody& body, const Word* registers, const std::uint32_t reg,
    const ValueKind kind)
{
    return wide_value_at(registers, body.wide_base[reg],
        body.register_widths[reg], kind);
}

PackedLogic4 Interpreter::Impl::StaticKernel::wide_value_at(
    const Word* registers, const std::uint32_t entry, const std::uint32_t width,
    const ValueKind kind)
{
    const auto base = entry & ~wide_unknown_flag;
    const auto chunks = wide_chunks(width);
    // As uword_value: a value with 'U' or weak bits is Logic9 whatever the
    // kind.
    bool unknown = false;
    for (std::uint32_t chunk = 0U;
         chunk < chunks && (entry & wide_unknown_flag) != 0U; ++chunk) {
        unknown = unknown || registers[base + chunks + chunk].a != 0U
            || registers[base + chunks + chunk].b != 0U;
    }
    if (!unknown && kind != ValueKind::logic9) {
        // One buffer for both planes; short values stay off the heap.
        std::array<std::uint64_t, 16> inline_planes;
        std::vector<std::uint64_t> heap_planes;
        auto* planes = inline_planes.data();
        if (2U * chunks > inline_planes.size()) {
            heap_planes.resize(2U * chunks);
            planes = heap_planes.data();
        }
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            planes[chunk] = registers[base + chunk].a;
            planes[chunks + chunk] = registers[base + chunk].b;
        }
        return PackedLogic4::from_word_planes(width,
            { planes, chunks }, { planes + chunks, chunks });
    }
    // The Logic9 code planes, built directly (a nine-valued kind's known
    // value too: logic9_planes maps 0, 1, X and Z as promote_to_logic9),
    // in one buffer that keeps short values off the heap.
    const bool masked = (entry & wide_unknown_flag) != 0U;
    std::array<std::uint64_t, 32> inline_codes;
    std::vector<std::uint64_t> heap_codes;
    auto* codes = inline_codes.data();
    if (4U * chunks > inline_codes.size()) {
        heap_codes.resize(4U * chunks);
        codes = heap_codes.data();
    }
    for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
        const auto planes = kw::logic9_planes(registers[base + chunk],
            std::min(64U, width - 64U * chunk),
            masked ? registers[base + chunks + chunk].a : 0U,
            masked ? registers[base + chunks + chunk].b : 0U);
        codes[chunk] = planes.p0;
        codes[chunks + chunk] = planes.p1;
        codes[2U * chunks + chunk] = planes.p2;
        codes[3U * chunks + chunk] = planes.p3;
    }
    return PackedLogic4::from_logic9_word_planes(width, { codes, chunks },
        { codes + chunks, chunks }, { codes + 2U * chunks, chunks },
        { codes + 3U * chunks, chunks });
}

void Interpreter::Impl::StaticKernel::set_wide_value(const CompiledBody& body,
    Word* registers, const std::uint32_t reg, const PackedLogic4& value)
{
    set_wide_value_at(body, registers, body.wide_base[reg],
        body.register_widths[reg], value);
}

void Interpreter::Impl::StaticKernel::set_wide_value_at(const CompiledBody& body,
    Word* registers, const std::uint32_t entry, const std::uint32_t width,
    const PackedLogic4& value)
{
    const auto base = entry & ~wide_unknown_flag;
    const auto chunks = wide_chunks(width);
    if ((entry & wide_unknown_flag) == 0U || !value.is_logic9()) {
        // (A Logic4 value's own words: no coerced copy.)
        const auto store = [&](const PackedLogic4& logic4) {
            const auto a = logic4.aval_words();
            const auto b = logic4.bval_words();
            for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                const auto m = kw::mask(std::min(64U, width - 64U * chunk));
                registers[base + chunk] = { (chunk < a.size() ? a[chunk] : 0U) & m,
                    (chunk < b.size() ? b[chunk] : 0U) & m };
                if ((entry & wide_unknown_flag) != 0U) {
                    registers[base + chunks + chunk] = { };
                }
            }
        };
        if (value.is_logic9()) {
            store(Impl::coerce_value_kind(value, ValueKind::logic4));
        } else {
            store(value);
        }
        return;
    }
    // Every Logic9 code has a representation: the word and its masks. A
    // design without weak sources (CompiledBody::weak) has no weak mask.
    const std::array planes { value.logic9_plane_words(0U), value.logic9_plane_words(1U),
        value.logic9_plane_words(2U), value.logic9_plane_words(3U) };
    const auto plane = [&](const std::uint32_t index, const std::uint32_t chunk) {
        const auto& words = planes[index];
        return chunk < words.size() ? words[chunk] : 0U;
    };
    for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
        const auto field = kw::logic9_uword(plane(0U, chunk), plane(1U, chunk),
            plane(2U, chunk), plane(3U, chunk), std::min(64U, width - 64U * chunk));
        registers[base + chunk] = field.value;
        registers[base + chunks + chunk]
            = { field.unknown, body.weak != 0U ? field.weak : 0U };
    }
}

bool Interpreter::Impl::StaticKernel::wide_field_alu(const CompiledBody& body,
    Word* registers, const KInst& inst)
{
    const auto family = static_cast<WideFamily>(inst.offset);
    const auto has = [&](const std::uint32_t group, const std::uint32_t slot) {
        return (inst.aux & (group << slot)) != 0U;
    };
    // Operand `slot` (register `reg`, `width` bits): its four planes, the
    // value word's a and b, the 'U' mask and the weak mask (each element's
    // encoding is its own bits', kernel_word::logic9_uword).
    struct Planes {
        std::uint64_t a { };
        std::uint64_t b { };
        std::uint64_t unknown { };
        std::uint64_t weak { };
    };
    struct Operand {
        const Word* words { };
        const Word* masks { };
        std::uint32_t chunks { };
        Word narrow { };
        std::uint64_t narrow_unknown { };
        std::uint64_t narrow_weak { };
        bool wide { };
    };
    const auto operand = [&](const std::uint32_t slot, const std::uint32_t reg,
                             const std::uint32_t width) {
        Operand result;
        if (has(wide_alu_wide, slot)) {
            result.wide = true;
            result.chunks = wide_chunks(width);
            result.words = registers + reg;
            result.masks = has(wide_alu_masks, slot) ? registers + reg + result.chunks
                                                     : nullptr;
            return result;
        }
        result.chunks = 1U;
        result.narrow = registers[reg];
        if (body.shadow_base != 0U && reg < body.tracked.size() && body.tracked[reg] != 0U) {
            result.narrow_unknown = registers[body.shadow_base + reg].a;
            result.narrow_weak = body.weak != 0U ? registers[body.shadow_base + reg].b : 0U;
        }
        return result;
    };
    const auto word_of = [](const Operand& from, const std::uint32_t chunk) {
        if (!from.wide) {
            return Planes { from.narrow.a, from.narrow.b, from.narrow_unknown,
                from.narrow_weak };
        }
        const auto value = from.words[chunk];
        const auto masks = from.masks != nullptr ? from.masks[chunk] : Word { };
        return Planes { value.a, value.b, masks.a, masks.b };
    };
    // `count` (1..64) bits of `from` at bit `bit`.
    const auto read = [&](const Operand& from, const std::uint64_t bit,
                          const std::uint32_t count) {
        const auto chunk = static_cast<std::uint32_t>(bit / 64U);
        const auto shift = static_cast<std::uint32_t>(bit % 64U);
        auto low = word_of(from, chunk);
        Planes result { low.a >> shift, low.b >> shift, low.unknown >> shift,
            low.weak >> shift };
        if (shift != 0U && shift + count > 64U && chunk + 1U < from.chunks) {
            const auto high = word_of(from, chunk + 1U);
            result.a |= high.a << (64U - shift);
            result.b |= high.b << (64U - shift);
            result.unknown |= high.unknown << (64U - shift);
            result.weak |= high.weak << (64U - shift);
        }
        const auto m = kw::mask(count);
        return Planes { result.a & m, result.b & m, result.unknown & m, result.weak & m };
    };
    const auto width = inst.width;
    const auto chunks = wide_chunks(width);
    auto& planes = scratch().wide_field;
    planes.assign(4U * chunks, 0U);
    auto* plane_a = planes.data();
    auto* plane_b = plane_a + chunks;
    auto* plane_u = plane_b + chunks;
    auto* plane_w = plane_u + chunks;
    const auto write = [&](const std::uint64_t bit, const std::uint32_t count,
                           const Planes& value) {
        const auto chunk = bit / 64U;
        const auto shift = bit % 64U;
        const auto m = kw::mask(count);
        const auto put = [&](std::uint64_t* plane, const std::uint64_t field) {
            plane[chunk] = (plane[chunk] & ~(m << shift)) | ((field & m) << shift);
            if (shift != 0U && shift + count > 64U) {
                const auto spill = 64U - shift;
                plane[chunk + 1U] = (plane[chunk + 1U] & ~(m >> spill))
                    | ((field & m) >> spill);
            }
        };
        put(plane_a, value.a);
        put(plane_b, value.b);
        put(plane_u, value.unknown);
        put(plane_w, value.weak);
    };
    // `count` bits of `from` at `from_bit` to the result's bit `to_bit`.
    const auto copy = [&](const Operand& from, const std::uint64_t from_bit,
                          const std::uint64_t to_bit, const std::uint64_t count) {
        for (std::uint64_t done = 0U; done < count; done += 64U) {
            const auto chunk = static_cast<std::uint32_t>(
                std::min<std::uint64_t>(64U, count - done));
            write(to_bit + done, chunk, read(from, from_bit + done, chunk));
        }
    };
    // Whether `from` (`width` bits) has a 'U' or weak bit.
    const auto any_masked = [&](const Operand& from, const std::uint32_t bits) {
        for (std::uint32_t chunk = 0U; chunk < from.chunks; ++chunk) {
            const auto m = kw::mask(std::min(64U, bits - 64U * chunk));
            const auto planes_of = word_of(from, chunk);
            if (((planes_of.unknown | planes_of.weak) & m) != 0U) {
                return true;
            }
        }
        return false;
    };
    switch (family) {
    case WideFamily::extract: {
        // imm_a the offset, imm_b the source's width.
        const auto source = operand(1U, inst.x, static_cast<std::uint32_t>(inst.imm_b));
        copy(source, inst.imm_a, 0U, width);
        break;
    }
    case WideFamily::insert: {
        // imm_a the inserted value's width, imm_b the offset; the target
        // (slot 1) has the result's width.
        const auto target = operand(1U, inst.x, width);
        const auto value_width = static_cast<std::uint32_t>(inst.imm_a);
        const auto value = operand(2U, inst.y, value_width);
        // PackedLogic4::insert_bits of nine-valued bits into a Logic4 value:
        // the reference decides.
        if (!has(wide_alu_logic9, 1U) && !any_masked(target, width)
            && any_masked(value, value_width)) {
            return false;
        }
        copy(target, 0U, 0U, width);
        copy(value, 0U, inst.imm_b, value_width);
        break;
    }
    case WideFamily::dynamic_part_select: {
        // imm_a the source's width, imm_b the part, y the 32 bit base
        // (dynamic_part_select_value): bits outside the source are X (0 for
        // two-state, X for a Logic9 source), an unknown base selects
        // nothing.
        const auto source_width = static_cast<std::uint32_t>(inst.imm_a);
        const auto source = operand(1U, inst.x, source_width);
        const auto base = operand(2U, inst.y, 32U);
        const bool logic9_source = has(wide_alu_logic9, 1U) || any_masked(source, source_width);
        if ((inst.flags & flag_two_state) == 0U || logic9_source) {
            for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                const auto m = kw::mask(std::min(64U, width - 64U * chunk));
                plane_a[chunk] = m;
                plane_b[chunk] = m;
            }
        }
        const auto base_word = word_of(base, 0U);
        if ((base_word.b & kw::mask(32U)) != 0U) {
            break;
        }
        const auto& part = body.parts[inst.imm_b];
        const auto signed_base = static_cast<std::int64_t>(
            static_cast<std::int32_t>(static_cast<std::uint32_t>(base_word.a)));
        const auto lower = std::min(part.left, part.right);
        const auto upper = std::max(part.left, part.right);
        const auto edge = static_cast<std::int64_t>(width - 1U);
        const bool increasing = (inst.flags & flag_increasing) != 0U;
        const bool descending = (inst.flags & flag_descending) != 0U;
        const auto selected_right = increasing
            ? signed_base + (descending ? 0 : edge)
            : signed_base - (descending ? edge : 0);
        const auto source_bits = static_cast<std::int64_t>(source_width);
        if ((descending && part.right == lower) || (!descending && part.right == upper)) {
            // Result bit i reads source bit first + i.
            const auto first = static_cast<std::int64_t>(part.base_offset)
                + (descending ? selected_right - part.right : part.right - selected_right);
            auto low = descending ? lower - selected_right : selected_right - upper;
            auto high = descending ? upper - selected_right : selected_right - lower;
            low = std::max<std::int64_t>(low, 0);
            high = std::min<std::int64_t>(high, edge);
            high = std::min<std::int64_t>(high, source_bits - 1 - first);
            low = std::max<std::int64_t>(low, -first);
            if (low <= high) {
                copy(source, static_cast<std::uint64_t>(first + low),
                    static_cast<std::uint64_t>(low), static_cast<std::uint64_t>(high - low + 1));
            }
        } else {
            for (std::uint32_t bit = 0U; bit < width; ++bit) {
                const auto selected = descending
                    ? selected_right + static_cast<std::int64_t>(bit)
                    : selected_right - static_cast<std::int64_t>(bit);
                if (selected < lower || selected > upper) {
                    continue;
                }
                const auto offset = support::index_distance(selected, part.right);
                if (offset > std::numeric_limits<std::uint32_t>::max() - part.base_offset
                    || part.base_offset + offset >= source_width) {
                    continue;
                }
                copy(source, part.base_offset + offset, bit, 1U);
            }
        }
        break;
    }
    default:
        return false;
    }
    const bool masked = has(wide_alu_masks, 0U);
    if (!masked) {
        // set_wide_value_at coerces nine-valued bits: the reference's.
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            if ((plane_u[chunk] | plane_w[chunk]) != 0U) {
                return false;
            }
        }
    }
    const auto base = inst.d;
    for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
        const auto m = kw::mask(std::min(64U, width - 64U * chunk));
        registers[base + chunk] = { plane_a[chunk] & m, plane_b[chunk] & m };
        if (masked) {
            registers[base + chunks + chunk]
                = { plane_u[chunk] & m, body.weak != 0U ? plane_w[chunk] & m : 0U };
        }
    }
    return true;
}

const char* Interpreter::Impl::StaticKernel::execute_wide_alu(const CompiledBody& body,
    Word* registers, const KInst& inst)
{
    const auto family = static_cast<WideFamily>(inst.offset);
    if ((family == WideFamily::extract || family == WideFamily::insert
            || family == WideFamily::dynamic_part_select)
        && (inst.aux & (wide_alu_wide << 0U)) != 0U
        && wide_field_alu(body, registers, inst)) {
        return nullptr;
    }
    const auto has = [&](const std::uint32_t group, const std::uint32_t slot) {
        return (inst.aux & (group << slot)) != 0U;
    };
    const auto kind = [&](const std::uint32_t slot) {
        return has(wide_alu_logic9, slot) ? ValueKind::logic9 : ValueKind::logic4;
    };
    const auto entry = [&](const std::uint32_t slot, const std::uint32_t reg) {
        return reg | (has(wide_alu_masks, slot) ? wide_unknown_flag : 0U);
    };
    // Operand `slot` named `reg`, of `width` bits: wide chunks, or a narrow
    // register with its shadow masks (as register_operand reads one).
    const auto operand = [&](const std::uint32_t slot, const std::uint32_t reg,
                             const std::uint32_t width) {
        if (has(wide_alu_wide, slot)) {
            return wide_value_at(registers, entry(slot, reg), width, kind(slot));
        }
        const bool shadowed = body.shadow_base != 0U && reg < body.tracked.size()
            && body.tracked[reg] != 0U;
        const auto unknown = shadowed ? registers[body.shadow_base + reg].a : 0U;
        const auto weak = shadowed && body.weak != 0U
            ? registers[body.shadow_base + reg].b : 0U;
        return uword_value(registers[reg], unknown, width, kind(slot), weak);
    };
    const auto x_width = static_cast<std::uint32_t>(inst.imm_b);
    const auto y_width = static_cast<std::uint32_t>(inst.imm_a);
    PackedLogic4 result;
    switch (family) {
    case WideFamily::binary:
        result = binary_value(static_cast<BinaryOperator>(inst.sub),
            operand(1U, inst.x, inst.width), operand(2U, inst.y, inst.width));
        break;
    case WideFamily::shift:
        result = shift_value(static_cast<ShiftOperator>(inst.sub),
            operand(1U, inst.x, inst.width), operand(2U, inst.y, y_width),
            (inst.flags & flag_signed) != 0U);
        break;
    case WideFamily::unary_not:
        result = unary_not(operand(1U, inst.x, inst.width));
        break;
    case WideFamily::reduce:
        result = (inst.sub & kw::reduce_count) != 0U
            ? count_bits_value(operand(1U, inst.x, inst.width),
                  static_cast<std::uint8_t>(inst.sub & 0x0FU))
            : wide_reduce_nine_valued(inst)
            // E2 F7: the nine-valued reduction of a Logic9 operand into a
            // Logic9 result (std_logic_1164-body :509-576).
            ? kw::reduce_logic9_value(static_cast<ReductionOperator>(inst.sub),
                  operand(1U, inst.x, inst.width))
            : reduce_value(static_cast<ReductionOperator>(inst.sub),
                  operand(1U, inst.x, inst.width));
        break;
    case WideFamily::conditional:
        result = conditional_value(operand(1U, inst.x, 1U),
            operand(2U, inst.y, inst.width), operand(3U, inst.z, inst.width));
        break;
    case WideFamily::logical_not:
        result = logical_not(operand(1U, inst.x, inst.width));
        break;
    case WideFamily::logical_binary:
        result = logical_binary(static_cast<LogicalBinaryOperator>(inst.sub),
            operand(1U, inst.x, x_width), operand(2U, inst.y, y_width));
        break;
    case WideFamily::two_state: {
        // ConvertToTwoState: the elements that read as 1.
        const auto source = operand(1U, inst.x, inst.width);
        result = PackedLogic4(source.width(), Logic4::zero);
        for (std::size_t bit = 0U; bit < source.width(); ++bit) {
            if (to_logic4(source.get_logic9(bit)) == Logic4::one) {
                result.set(bit, Logic4::one);
            }
        }
        break;
    }
    case WideFamily::extract:
        // imm_a the offset, imm_b the source's width.
        result = operand(1U, inst.x, x_width).extract_bits(
            static_cast<std::size_t>(inst.imm_a), inst.width);
        break;
    case WideFamily::insert:
        // imm_a the source's width, imm_b the offset.
        result = operand(1U, inst.x, inst.width);
        result.insert_bits(operand(2U, inst.y, y_width),
            static_cast<std::size_t>(inst.imm_b));
        break;
    case WideFamily::dynamic_part_select: {
        // imm_a the source's width, imm_b the part, y the 32 bit base.
        const auto& part = body.parts[inst.imm_b];
        result = dynamic_part_select_value(
            operand(1U, inst.x, static_cast<std::uint32_t>(inst.imm_a)),
            operand(2U, inst.y, 32U), part.left, part.right, part.base_offset,
            inst.width, (inst.flags & flag_increasing) != 0U,
            (inst.flags & flag_descending) != 0U, (inst.flags & flag_two_state) != 0U);
        break;
    }
    case WideFamily::dynamic_insert: {
        // IEEE 1800-2023 11.5.1: an unknown or out-of-range index, or a
        // field past the target, writes nothing (strict: an error).
        const auto offset
            = kw::dynamic_index(registers[inst.z], body.indices[inst.imm_b]);
        result = operand(1U, inst.x, inst.width);
        if (!offset || *offset > inst.width || y_width > inst.width - *offset) {
            if ((inst.flags & flag_strict) != 0U) {
                if (!offset) {
                    // The reference's message for an index outside the
                    // declared range or with unknown bits.
                    static thread_local std::string reference_message;
                    try {
                        (void)dynamic_index_offset(
                            PackedLogic4::from_aval_bval(32U, registers[inst.z].a,
                                registers[inst.z].b),
                            body.indices[inst.imm_b]);
                    } catch (const std::invalid_argument& error) {
                        reference_message = error.what();
                        return reference_message.c_str();
                    }
                }
                return "dynamic packed index is invalid";
            }
        } else {
            result.insert_bits(operand(2U, inst.y, y_width), *offset);
        }
        break;
    }
    }
    if (has(wide_alu_wide, 0U)) {
        set_wide_value_at(body, registers, entry(0U, inst.d), inst.width, result);
        return nullptr;
    }
    const auto front = [](const std::span<const std::uint64_t> words) {
        return words.empty() ? std::uint64_t { 0 } : words.front();
    };
    const bool shadowed = body.shadow_base != 0U && inst.d < body.tracked.size()
        && body.tracked[inst.d] != 0U;
    if (result.is_logic9()) {
        // The matching equality of std_ulogic values gives 'U' where an
        // element pair of 'U' decides it (binary_value): X in the word, the
        // result's 'U' mask set (the narrow KOp::binary does the same).
        const auto code = result.get_logic9(0U);
        const auto word = kw::from_logic4(to_logic4(code));
        registers[inst.d] = { word.a & 1U, word.b & 1U };
        if (shadowed) {
            registers[body.shadow_base + inst.d] = { code == Logic9::u ? 1U : 0U, 0U };
        }
        return nullptr;
    }
    // A scalar, or a count's 32 bits.
    const auto m = kw::mask(static_cast<std::uint32_t>(std::min<std::size_t>(64U, result.width())));
    registers[inst.d] = { front(result.aval_words()) & m, front(result.bval_words()) & m };
    if (shadowed) {
        registers[body.shadow_base + inst.d] = { };
    }
    return nullptr;
}

namespace {

/// The planes of the element a mem_read sub 2 / mem_write sub 2 names in
/// kernel arena storage (index register value `index`), or null.
struct InPlaceElement {
    std::uint64_t* planes { };
    std::uint32_t words { };
};

/// 64 bits of a plane of `words` words from bit `position` (signed; bits
/// outside the plane read 0).
[[nodiscard]] std::uint64_t plane_bits(const std::uint64_t* plane, const std::uint32_t words,
    const std::int64_t position)
{
    const auto word = position >> 6;
    const auto shift = static_cast<std::uint32_t>(position & 63);
    const auto at = [&](const std::int64_t index) -> std::uint64_t {
        return index >= 0 && index < static_cast<std::int64_t>(words)
            ? plane[static_cast<std::size_t>(index)] : 0U;
    };
    const auto low = at(word);
    return shift == 0U ? low : (low >> shift) | (at(word + 1) << (64U - shift));
}

/// Where a dynamic part write of a source of the part's whole width lands
/// (dynamic_part_write's field, in closed form): `write` false when it
/// writes nothing (an unknown base, a selection outside the target);
/// `valid` false when it writes only some of the source or out of order or
/// outside `target_width` bits (the reference's to report or to write).
struct WholePartWrite {
    bool write { };
    bool valid { true };
    std::uint64_t offset { };
};

WholePartWrite whole_part_write(const DynamicPartIndex& part, const kw::Word base,
    const std::uint32_t target_width)
{
    if ((base.b & kw::mask(32U)) != 0U) {
        return { };
    }
    const bool descending = part.source_descending;
    const auto edge = static_cast<std::int64_t>(part.width) - 1;
    const auto lower = std::min(part.left, part.right);
    const auto upper = std::max(part.left, part.right);
    const auto selected_right = kw::sign_extend(base.a, 32U)
        + (part.increasing ? (descending ? 0 : edge) : (descending ? -edge : 0));
    const auto from = descending ? lower - selected_right : selected_right - upper;
    const auto to = descending ? upper - selected_right : selected_right - lower;
    const auto first = std::max(from, std::int64_t { 0 });
    const auto last = std::min(to, edge);
    if (first > last) {
        return { };
    }
    const auto first_index = descending ? selected_right + first : selected_right - first;
    const auto distance = first_index - part.right;
    const auto offset = static_cast<std::uint64_t>(distance >= 0 ? distance : -distance)
        + part.base_offset;
    const auto count = static_cast<std::uint64_t>(last - first + 1);
    const bool follows = count < 2U
        || (descending ? first_index >= part.right : first_index <= part.right);
    const bool inside = offset <= target_width && count <= target_width - offset;
    return { true, first == 0 && last == edge && follows && inside, offset };
}

/// Puts the `count` bits of the words `source(0)`, `source(1)`, .. at bit
/// `offset` of the words `target(n)` (references), keeping the others.
template <typename Source, typename Target>
void place_bits(const Source& source, const std::uint32_t count, const Target& target,
    const std::uint64_t offset)
{
    for (std::uint32_t chunk = 0U; 64U * chunk < count; ++chunk) {
        const auto bits = std::min(64U, count - 64U * chunk);
        const auto m = kw::mask(bits);
        const auto value = source(chunk) & m;
        const auto at = offset + 64U * chunk;
        const auto word = static_cast<std::size_t>(at / 64U);
        const auto shift = static_cast<std::uint32_t>(at % 64U);
        auto& low = target(word);
        low = (low & ~(m << shift)) | (value << shift);
        if (shift != 0U && shift + bits > 64U) {
            auto& high = target(word + 1U);
            high = (high & ~(m >> (64U - shift))) | (value >> (64U - shift));
        }
    }
}

} // namespace

bool Interpreter::Impl::StaticKernel::read_part_in_place(const CompiledBody& body,
    Word* registers, const KInst& inst)
{
    // The element (as KOp::mem_read sub 1 finds it): kernel arena words,
    // two planes (four with a nine-valued element's 'U' and weak masks,
    // mem_part_four_planes), at a known index inside the array.
    const auto element_width = static_cast<std::uint32_t>(inst.imm_a);
    const auto& container = containers_[inst.x];
    const auto& type = container.type;
    const bool four = (inst.imm_b & static_kernel_detail::mem_part_four_planes) != 0U;
    if (container.storage != StaticKernelContainerStorage::elements
        || container.element_planes != (four ? 4U : 2U) || type.element_width != element_width
        || inst.aux == 0U || inst.aux > body.parts.size()) {
        return false;
    }
    const auto index = registers[inst.y];
    if (!kw::known(index)) {
        return false;
    }
    const auto value = kw::sign_extend(index.a, inst.width);
    std::size_t ordinal = 0U;
    if ((inst.flags & flag_linear) != 0U) {
        if (value < 0 || static_cast<std::uint64_t>(value) >= container.count) {
            return false;
        }
        ordinal = static_cast<std::size_t>(value);
    } else {
        if (value < std::min(type.index_left, type.index_right)
            || value > std::max(type.index_left, type.index_right)) {
            return false;
        }
        ordinal = fixed_offset(type, static_cast<std::int32_t>(value));
    }
    const auto words = container.element_words;
    const auto* const planes = arena_.data() + container.element_offset
        + std::size_t { container.element_stride() } * ordinal;
    // dynamic_part_select_value of the element, in the field orientation
    // (as emit_wide_dynamic_part_select): result bit i is element bit
    // first + i for i in [low, high]; other bits read X (0 two-state).
    const auto& part = body.parts[inst.aux - 1U];
    const auto bits = inst.offset;
    const bool increasing = (inst.imm_b & static_kernel_detail::mem_part_increasing) != 0U;
    const bool descending = (inst.imm_b & static_kernel_detail::mem_part_descending) != 0U;
    const bool two_state = (inst.imm_b & static_kernel_detail::mem_part_two_state) != 0U;
    const auto base = registers[inst.z];
    const bool known = (base.b & kw::mask(32U)) == 0U;
    const auto edge = static_cast<std::int64_t>(bits) - 1;
    const auto lower = std::min(part.left, part.right);
    const auto upper = std::max(part.left, part.right);
    const auto selected_right = kw::sign_extend(base.a, 32U)
        + (increasing ? (descending ? 0 : edge) : (descending ? -edge : 0));
    auto low = descending ? lower - selected_right : selected_right - upper;
    auto high = descending ? upper - selected_right : selected_right - lower;
    const auto first = static_cast<std::int64_t>(part.base_offset)
        + (descending ? selected_right - part.right : part.right - selected_right);
    low = std::max({ low, std::int64_t { 0 }, -first });
    high = std::min({ high, edge, static_cast<std::int64_t>(element_width) - 1 - first });
    const bool any = known && low <= high;
    const bool wide = (inst.imm_b & static_kernel_detail::mem_part_wide_destination) != 0U;
    const bool destination_masks
        = (inst.imm_b & static_kernel_detail::mem_part_destination_masks) != 0U;
    const auto chunks = wide_chunks(bits);
    // The window of result chunk `chunk` (the bits read from the element).
    const auto window_of = [&](const std::uint32_t chunk) {
        const auto chunk_bits = std::min(64U, bits - 64U * chunk);
        const auto from = static_cast<std::int64_t>(64U * chunk);
        if (!any) {
            return std::uint64_t { 0 };
        }
        const auto window_low = std::max(low - from, std::int64_t { 0 });
        const auto window_high = std::min(high - from, static_cast<std::int64_t>(chunk_bits) - 1);
        return window_low <= window_high
            ? kw::mask(static_cast<std::uint32_t>(window_high - window_low + 1)) << window_low
            : std::uint64_t { 0 };
    };
    if (four) {
        // Masks the destination cannot hold (a wide one without mask
        // chunks, weak elements in a body without weak support) are the
        // reference's: nothing written yet.
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            const auto window = window_of(chunk);
            const auto position = first + static_cast<std::int64_t>(64U * chunk);
            const auto unknown = plane_bits(planes + 2U * words, words, position) & window;
            const auto weak = plane_bits(planes + 3U * words, words, position) & window;
            if ((wide && !destination_masks && (unknown | weak) != 0U)
                || (weak != 0U && body.weak == 0U)) {
                return false;
            }
            if (!wide) {
                break;
            }
        }
    }
    for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
        const auto chunk_bits = std::min(64U, bits - 64U * chunk);
        const auto m = kw::mask(chunk_bits);
        const auto from = static_cast<std::int64_t>(64U * chunk);
        const auto window = window_of(chunk);
        const auto position = first + from;
        const auto fill = two_state ? std::uint64_t { 0 } : m;
        const Word result {
            ((plane_bits(planes, words, position) & window) | (fill & ~window)) & m,
            ((plane_bits(planes + words, words, position) & window) | (fill & ~window)) & m };
        // The part's 'U' and weak masks (bits outside the window read X).
        const Word masks = four
            ? Word { plane_bits(planes + 2U * words, words, position) & window,
                  plane_bits(planes + 3U * words, words, position) & window }
            : Word { };
        if (!wide) {
            registers[inst.d] = result;
            scratch().last_unknown = masks.a;
            scratch().last_weak = masks.b;
            return true;
        }
        registers[inst.d + chunk] = result;
        if (destination_masks) {
            registers[inst.d + chunks + chunk] = masks;
        }
    }
    return true;
}

bool Interpreter::Impl::StaticKernel::write_part_in_place(const CompiledBody& body,
    Word* registers, const KInst& inst, const Word masks)
{
    const auto element_width = static_cast<std::uint32_t>(inst.imm_a);
    auto& container = containers_[inst.d];
    const auto& type = container.type;
    const bool four = (inst.imm_b & static_kernel_detail::mem_part_four_planes) != 0U;
    if (container.storage != StaticKernelContainerStorage::elements
        || container.element_planes != (four ? 4U : 2U) || type.element_width != element_width
        || inst.aux == 0U || inst.aux > body.parts.size() || inst.width == 0U) {
        return false;
    }
    const auto index = registers[inst.y];
    if (!kw::known(index)) {
        return false;
    }
    const auto value = kw::sign_extend(index.a, inst.offset);
    std::size_t ordinal = 0U;
    if ((inst.flags & flag_linear) != 0U) {
        if (value < 0 || static_cast<std::uint64_t>(value) >= container.count) {
            return false;
        }
        ordinal = static_cast<std::size_t>(value);
    } else {
        if (value < std::min(type.index_left, type.index_right)
            || value > std::max(type.index_left, type.index_right)) {
            return false;
        }
        ordinal = fixed_offset(type, static_cast<std::int32_t>(value));
    }
    if (inst.width > 64U) {
        // A wide source (its chunks, then its mask chunks with imm_b bit 0),
        // written whole (closure audit item 1).
        const auto& part = body.parts[inst.aux - 1U];
        const auto placed = whole_part_write(part, registers[inst.z], element_width);
        if (!placed.valid) {
            return false;
        }
        if (!placed.write) {
            return true;
        }
        const auto source_chunks = wide_chunks(inst.width);
        const bool source_masks = (inst.imm_b & 1U) != 0U;
        for (std::uint32_t chunk = 0U; chunk < source_chunks; ++chunk) {
            const auto m = kw::mask(std::min(64U, inst.width - 64U * chunk));
            if (!four && source_masks
                && ((registers[inst.x + source_chunks + chunk].a
                        | registers[inst.x + source_chunks + chunk].b) & m) != 0U) {
                return false;
            }
            if (type.two_state && (registers[inst.x + chunk].b & m) != 0U) {
                return false;
            }
        }
        const auto words = container.element_words;
        auto* const planes = arena_.data() + container.element_offset
            + std::size_t { container.element_stride() } * ordinal;
        const auto plane = [&](const std::uint32_t index) {
            return [planes, words, index](const std::size_t w) -> std::uint64_t& {
                return planes[std::size_t { index } * words + w];
            };
        };
        place_bits([&](const std::uint32_t c) { return registers[inst.x + c].a; },
            inst.width, plane(0U), placed.offset);
        place_bits([&](const std::uint32_t c) { return registers[inst.x + c].b; },
            inst.width, plane(1U), placed.offset);
        if (four) {
            place_bits([&](const std::uint32_t c) {
                return source_masks ? registers[inst.x + source_chunks + c].a
                                    : std::uint64_t { 0 }; },
                inst.width, plane(2U), placed.offset);
            place_bits([&](const std::uint32_t c) {
                return source_masks ? registers[inst.x + source_chunks + c].b
                                    : std::uint64_t { 0 }; },
                inst.width, plane(3U), placed.offset);
        }
        return true;
    }
    const auto source = registers[inst.x];
    // 'U' or weak elements of a two-plane element are the reference's (the
    // register keeps them, the element does not); a four-plane one stores
    // them.
    if (!four && ((masks.a | masks.b) & kw::mask(inst.width)) != 0U) {
        return false;
    }
    // X or Z into a two-state element converts: the reference's write.
    if (type.two_state && (source.b & kw::mask(inst.width)) != 0U) {
        return false;
    }
    // dynamic_part_insert's field (as part_write_fields).
    const auto& part = body.parts[inst.aux - 1U];
    const bool descending = part.source_descending;
    const auto edge = static_cast<std::int64_t>(part.width) - 1;
    const auto lower = std::min(part.left, part.right);
    const auto upper = std::max(part.left, part.right);
    const auto base = registers[inst.z];
    if ((base.b & kw::mask(32U)) != 0U) {
        // An unknown base selects nothing.
        return true;
    }
    const auto selected_right = kw::sign_extend(base.a, 32U)
        + (part.increasing ? (descending ? 0 : edge) : (descending ? -edge : 0));
    const auto from = descending ? lower - selected_right : selected_right - upper;
    const auto to = descending ? upper - selected_right : selected_right - lower;
    const auto first = std::max(from, std::int64_t { 0 });
    const auto last = std::min(to, edge);
    if (first > last) {
        return true;
    }
    const auto count = static_cast<std::uint32_t>(last - first + 1);
    const auto first_index = descending ? selected_right + first : selected_right - first;
    const auto distance = first_index - part.right;
    const auto offset = static_cast<std::uint64_t>(distance >= 0 ? distance : -distance)
        + part.base_offset;
    const bool follows = count < 2U
        || (descending ? first_index >= part.right : first_index <= part.right);
    const bool inside = offset <= element_width && count <= element_width - offset;
    if (!follows || !inside || count > 64U) {
        return false;
    }
    const auto m = kw::mask(count);
    const auto words = container.element_words;
    auto* const planes = arena_.data() + container.element_offset
        + std::size_t { container.element_stride() } * ordinal;
    const auto word = static_cast<std::size_t>(offset / 64U);
    const auto shift = static_cast<std::uint32_t>(offset % 64U);
    const auto put = [&](std::uint64_t* plane, const std::uint64_t bits) {
        const auto field = (bits >> first) & m;
        plane[word] = (plane[word] & ~(m << shift)) | (field << shift);
        if (shift != 0U && shift + count > 64U && word + 1U < words) {
            plane[word + 1U] = (plane[word + 1U] & ~(m >> (64U - shift)))
                | (field >> (64U - shift));
        }
    };
    put(planes, source.a);
    put(planes + words, source.b);
    if (four) {
        put(planes + 2U * words, masks.a);
        put(planes + 3U * words, masks.b);
    }
    return true;
}

void Interpreter::Impl::StaticKernel::execute_wide(const CompiledBody& body,
    Word* registers, const KInst& inst, const std::uint32_t at,
    const std::uint32_t member_index, const std::uint32_t body_begin,
    const Word y, const Word y_masks, const Word z,
    const std::uint32_t resolved)
{
    const auto chunks = wide_chunks(inst.width);
    const auto chunk_width = [&](const std::uint32_t chunk) {
        return std::min(64U, inst.width - 64U * chunk);
    };
    if (profile_) {
        // FSIM_PROFILE_KERNEL: executed wide instructions by kind, sub and
        // width (rounded up to a power of two).
        ++profile_wide_ops_[(std::uint64_t { static_cast<std::uint8_t>(inst.op) } << 40U)
            | (std::uint64_t { inst.sub } << 32U) | std::bit_ceil(std::max(inst.width, 1U))];
        if ((inst.op == KOp::mem_read || inst.op == KOp::mem_write)
            && resolved < containers_.size()) {
            ++profile_wide_containers_[(std::uint64_t { resolved } << 32U) | member_index];
        }
    }
    switch (inst.op) {
    case KOp::wide_load: {
        if (inst.sub >= 4U) {
            // A wide $sampled or $past (IEEE 1800-2023 16.5.1, 16.9.3): the
            // chunks of the Preponed value (sub 4) or of a ring entry (sub
            // 5), read as the narrow KOp::sva_sampled_load reads them. A
            // register with masks gets them cleared (Logic4 values).
            if (inst.sub == 4U) {
                const auto* const words = arena_.data() + inst.x;
                for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                    const auto m = kw::mask(chunk_width(chunk));
                    registers[inst.d + chunk] = { words[chunk] & m,
                        words[chunks + chunk] & m };
                }
            } else {
                using Ring = Impl::SampledRing;
                const auto* const ring = arena_.data() + inst.x;
                const SampledEntryReader reader { ring,
                    body.wide_constants.data() + inst.imm_b, chunks,
                    (inst.imm_a >> 32U) != 0U ? 4U : 2U };
                const auto count_now = ring[Ring::count];
                std::uint64_t index = count_now - 1U;
                bool have = count_now >= 1U;
                if (inst.offset == 1U) {
                    const bool sampled_now = ring[Ring::slot_valid] != 0U
                        && ring[Ring::slot_time]
                            == static_cast<std::uint64_t>(kernel_now())
                        && ring[Ring::slot_process_domain]
                            == static_cast<std::uint64_t>(
                                ProcessSchedulingDomain::systemverilog);
                    const auto prior = count_now - (sampled_now ? 1U : 0U);
                    index = prior - inst.z;
                    have = prior >= inst.z;
                }
                for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                    registers[inst.d + chunk]
                        = reader.coerced(have, index, chunk, chunk_width(chunk));
                }
            }
            if (inst.aux != 0U) {
                for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                    registers[inst.d + chunks + chunk] = { };
                }
            }
            return;
        }
        if (inst.sub == 3U) {
            // A host signal that has no mirror (resolved: the signal): its
            // chunks, with the masks of the nine values in a register that
            // has them (as load_host sub 1), else coerced to four states.
            set_wide_value_at(body, registers,
                inst.d | (inst.aux != 0U ? wide_unknown_flag : 0U), inst.width,
                impl_.logical_signal_value(resolved));
            return;
        }
        const auto& slot = slots_[resolved];
        const auto* planes = arena_.data() + slot.offset;
        const auto words = static_cast<std::uint32_t>(inst.imm_a);
        // Sub 0 reads the field of the slot from bit inst.offset (a wide
        // element read in place, 0 for the whole slot).
        const auto field_word = [&](const std::uint64_t plane,
                                    const std::uint32_t chunk) {
            const auto bit = std::uint64_t { inst.offset } + 64U * chunk;
            const auto word = static_cast<std::uint32_t>(bit / 64U);
            const auto shift = static_cast<std::uint32_t>(bit % 64U);
            auto value = planes[plane * words + word] >> shift;
            if (shift != 0U && shift + chunk_width(chunk) > 64U) {
                value |= planes[plane * words + word + 1U] << (64U - shift);
            }
            return value;
        };
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            const auto m = kw::mask(chunk_width(chunk));
            switch (inst.sub) {
            case 0U:
                registers[inst.d + chunk] = { field_word(0U, chunk) & m,
                    field_word(1U, chunk) & m };
                if (inst.aux != 0U) {
                    registers[inst.d + chunks + chunk] = { };
                }
                break;
            case 1U: {
                const auto field = kw::logic9_uword(planes[chunk],
                    planes[words + chunk], planes[2U * words + chunk],
                    planes[3U * words + chunk], chunk_width(chunk));
                registers[inst.d + chunk] = field.value;
                registers[inst.d + chunks + chunk] = { field.unknown, field.weak };
                break;
            }
            default:
                registers[inst.d + chunk] = kw::logic9_coerced(planes[chunk],
                    planes[words + chunk], planes[2U * words + chunk],
                    planes[3U * words + chunk], chunk_width(chunk));
                if (inst.aux != 0U) {
                    registers[inst.d + chunks + chunk] = { };
                }
                break;
            }
        }
        return;
    }
    case KOp::wide_copy:
        for (std::uint32_t index = 0U; index < inst.aux; ++index) {
            registers[inst.d + index] = registers[inst.x + index];
        }
        if (inst.sub == 1U) {
            // A Logic4 destination reads the source's weak elements as
            // coerce_weak does ('W' and '-' as X); inst.aux is the chunk
            // count, the source's masks follow its chunks.
            for (std::uint32_t index = 0U; index < inst.aux; ++index) {
                registers[inst.d + index] = kw::coerce_weak(registers[inst.x + index],
                    registers[inst.x + inst.aux + index].b);
            }
        }
        for (std::uint64_t index = 0U; index < inst.imm_a; ++index) {
            registers[inst.d + inst.aux + index] = { };
        }
        return;
    case KOp::wide_const:
        for (std::uint32_t index = 0U; index < inst.aux; ++index) {
            registers[inst.d + index] = body.wide_constants[inst.imm_a + index];
        }
        return;
    case KOp::wide_concat: {
        // Into scratch first: an operand may be the destination.
        auto& value = scratch().wide_concat;
        value.assign(4U * chunks, 0U);
        const auto place = [&](const Word raw, const Word masks,
                               const std::uint32_t width,
                               const std::uint32_t offset) {
            const auto m = kw::mask(width);
            const auto word = offset / 64U;
            const auto shift = offset % 64U;
            // A Logic4 result reads a weak element through coerce_weak ('W'
            // and '-' as X; 'H' and 'L' keep their 1 and 0): the word of '-'
            // is Z, so its a bit is set.
            const Word bits = inst.sub != 1U
                ? Word { raw.a | (masks.b & raw.b), raw.b } : raw;
            const std::uint64_t parts[4] { bits.a & m, bits.b & m, masks.a & m,
                masks.b & m };
            for (std::uint32_t plane = 0U; plane < 4U; ++plane) {
                value[plane * chunks + word] |= parts[plane] << shift;
                if (shift != 0U && shift + width > 64U) {
                    value[plane * chunks + word + 1U] |= parts[plane] >> (64U - shift);
                }
            }
        };
        std::uint32_t offset = 0U;
        for (std::uint32_t index = inst.x; index-- > 0U;) {
            const auto& operand = body.concat[inst.aux + index];
            if (operand.width <= 64U) {
                const bool shadowed = body.shadow_base != 0U
                    && operand.reg < body.tracked.size()
                    && body.tracked[operand.reg] != 0U;
                place(registers[operand.reg],
                    shadowed ? Word { registers[body.shadow_base + operand.reg].a,
                                   body.weak != 0U
                                       ? registers[body.shadow_base + operand.reg].b
                                       : 0U }
                             : Word { },
                    operand.width, offset);
            } else {
                const auto count = wide_chunks(operand.width);
                for (std::uint32_t chunk = 0U; chunk < count; ++chunk) {
                    place(registers[operand.reg + chunk],
                        operand.unknown != 0U
                            ? registers[operand.reg + count + chunk] : Word { },
                        std::min(64U, operand.width - 64U * chunk),
                        offset + 64U * chunk);
                }
            }
            offset += operand.width;
        }
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            registers[inst.d + chunk] = { value[chunk], value[chunks + chunk] };
            if (inst.sub == 1U) {
                registers[inst.d + chunks + chunk]
                    = { value[2U * chunks + chunk], value[3U * chunks + chunk] };
            }
        }
        return;
    }
    case KOp::wide_store: {
        if (inst.sub == 3U) {
            // A host signal's write (resolved: the signal): the chunks, with
            // the 'U' and weak elements of a register that has masks, become
            // the host's value, whole or at a static offset (flag_linear),
            // a dynamic index (imm_a the position in indices + 1; IEEE
            // 1800-2023 11.5.1: an unknown or out-of-range one writes
            // nothing, a strict one is an error) or a dynamic part (imm_a
            // from bit 32; y the base).
            auto value = wide_value_at(registers,
                inst.x | (inst.aux != 0U ? wide_unknown_flag : 0U), inst.width,
                ValueKind::logic4);
            std::optional<std::uint32_t> offset;
            if ((inst.flags & flag_linear) != 0U) {
                offset = inst.offset;
            } else if (inst.imm_a != 0U) {
                const auto position = static_cast<std::uint32_t>(inst.imm_a & 0xffffffffU) - 1U;
                try {
                    if ((inst.imm_a >> 32U) == 0U) {
                        const auto selected = kw::dynamic_index(y, body.indices[position]);
                        if (!selected) {
                            if ((inst.flags & flag_strict) != 0U) {
                                fail(member_index, body_begin + at,
                                    "dynamic packed index contains an unknown or "
                                    "high-impedance value or is outside the declared "
                                    "range");
                            }
                            return;
                        }
                        offset = *selected;
                    } else {
                        auto write = dynamic_part_write_value(value,
                            PackedLogic4::from_aval_bval(32U, y.a, y.b),
                            body.parts[position]);
                        if (!write) {
                            return;
                        }
                        value = std::move(write->value);
                        offset = write->offset;
                    }
                } catch (const std::invalid_argument& error) {
                    fail(member_index, body_begin + at, error.what());
                }
            }
            write_host(member_index, resolved, std::move(value), offset,
                (inst.flags & flag_blocking) != 0U,
                static_cast<SignalUpdateDomain>(inst.imm_b));
            return;
        }
        auto& slot = slots_[resolved];
        if (inst.offset > slot.width || inst.width > slot.width - inst.offset) {
            fail(member_index, body_begin + at,
                "partial update range is outside its target signal");
        }
        const auto unknown = [&](const std::uint32_t chunk) {
            return inst.aux != 0U ? registers[inst.x + chunks + chunk].a
                    & kw::mask(chunk_width(chunk))
                                  : 0U;
        };
        const auto weak = [&](const std::uint32_t chunk) {
            return inst.aux != 0U && body.weak != 0U
                ? registers[inst.x + chunks + chunk].b & kw::mask(chunk_width(chunk))
                : 0U;
        };
        if (inst.sub == 2U && (inst.flags & flag_blocking) != 0U) {
            // A shared variable: immediate, one change report.
            last_writer_[resolved] = member_process_[member_index];
            const WordSnapshot before(
                arena_.data() + slot.offset, slot.planes * slot.words);
            for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                store_slot_word(resolved, registers[inst.x + chunk],
                    inst.offset + 64U * chunk, chunk_width(chunk), unknown(chunk),
                    weak(chunk));
            }
            if (!std::equal(before.begin(), before.end(),
                    arena_.begin() + slot.offset)) {
                slot_changed(resolved, 0U, before.data());
            }
            return;
        }
        // One write per 64-bit chunk (as KOp::wide_move).
        for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
            const auto m = kw::mask(chunk_width(chunk));
            const auto value = registers[inst.x + chunk];
            const auto offset = inst.offset + 64U * chunk;
            if (inst.sub == 0U) {
                // A Logic4 slot reads 'W' and '-' as X.
                write_slot_word(resolved,
                    kw::coerce_weak({ value.a & m, value.b & m }, weak(chunk)), offset,
                    chunk_width(chunk), member_index);
                continue;
            }
            StaticKernelWrite write;
            write.slot = resolved;
            write.offset = offset;
            write.width = chunk_width(chunk);
            write.member = member_index;
            write.a = value.a & m;
            write.b = value.b & m;
            write.unknown = unknown(chunk);
            write.weak = weak(chunk);
            write.instruction = chunk != 0U ? (body_begin + at) | write_continues
                                            : body_begin + at;
            if (slot.resolved) {
                // A VHDL assignment to a resolved slot resolves into its next
                // block now (kind 4); the queued write marks the slot for the
                // update phase.
                write.kind = 4U;
                set_net_bits(resolved, member_process_[member_index], offset,
                    write.width,
                    kw::logic9_planes({ write.a, write.b }, write.width, write.unknown,
                        write.weak),
                    true);
            }
            push_write(write);
        }
        return;
    }
    case KOp::mem_read: {
        // An element of more than 64 bits (sub 1; offset its width, aux
        // whether the destination has masks, width the index's): the
        // element's planes, or X for a two-state-less array (zero for a
        // two-state one) where the index is unknown or outside the array
        // (IEEE 1800-2023 7.4.6, 7.9), as the narrow read.
        const auto& container = containers_[resolved];
        const auto& type = container.type;
        const auto element_width = inst.offset;
        if (container.storage == StaticKernelContainerStorage::elements
            && element_width == type.element_width) {
            // Arena elements: their plane words straight into the register
            // (as set_wide_value_at stores a four-state value), no value
            // built.
            std::optional<std::size_t> ordinal;
            if (kw::known(y)) {
                const auto index = kw::sign_extend(y.a, inst.width);
                if ((inst.flags & flag_linear) != 0U) {
                    if (index >= 0 && static_cast<std::uint64_t>(index) < container.count) {
                        ordinal = static_cast<std::size_t>(index);
                    }
                } else {
                    const auto low = std::min(type.index_left, type.index_right);
                    const auto high = std::max(type.index_left, type.index_right);
                    if (index >= low && index <= high) {
                        ordinal = fixed_offset(type, static_cast<std::int32_t>(index));
                    }
                }
            }
            const auto element_chunks = wide_chunks(element_width);
            const auto words = container.element_words;
            const bool four = container.element_planes == 4U;
            const auto* const planes = ordinal
                ? arena_.data() + container.element_offset
                    + std::size_t { container.element_stride() } * *ordinal
                : nullptr;
            for (std::uint32_t chunk = 0U; chunk < element_chunks; ++chunk) {
                const auto m = kw::mask(std::min(64U, element_width - 64U * chunk));
                if (planes == nullptr) {
                    registers[inst.d + chunk] = type.two_state ? Word { } : Word { m, m };
                } else {
                    registers[inst.d + chunk] = {
                        (chunk < words ? planes[chunk] : 0U) & m,
                        (chunk < words ? planes[words + chunk] : 0U) & m };
                }
                if (inst.aux != 0U) {
                    // A nine-valued element's 'U' and weak masks (four
                    // planes); none otherwise.
                    registers[inst.d + element_chunks + chunk]
                        = four && planes != nullptr && chunk < words
                        ? Word { planes[2U * words + chunk] & m, planes[3U * words + chunk] & m }
                        : Word { };
                }
            }
            return;
        }
        auto value = type.two_state ? PackedLogic4(element_width, Logic4::zero)
                                    : PackedLogic4(element_width, Logic4::x);
        if (kw::known(y)) {
            const auto index = kw::sign_extend(y.a, inst.width);
            if ((inst.flags & flag_linear) != 0U) {
                if (index >= 0 && static_cast<std::uint64_t>(index) < container.count) {
                    value = container_element(container, static_cast<std::size_t>(index));
                }
            } else {
                const auto low = std::min(type.index_left, type.index_right);
                const auto high = std::max(type.index_left, type.index_right);
                if (index >= low && index <= high) {
                    value = container_element(container,
                        fixed_offset(type, static_cast<std::int32_t>(index)));
                }
            }
        }
        set_wide_value_at(body, registers,
            inst.d | (inst.aux != 0U ? wide_unknown_flag : 0U), element_width, value);
        return;
    }
    case KOp::mem_write: {
        // A write of an element of more than 64 bits (sub 1; width the
        // value's, offset the index's, aux 1 + the part when it is a
        // dynamic part-select write with base register z, imm_b bit 0 masks
        // in the source): the reference's element write, now or queued in
        // the update phase (flag_nba).
        if (inst.aux == 0U && (inst.flags & flag_nba) == 0U) {
            // A whole element written now into arena storage: the register's
            // words straight into the element (write_container_element's
            // words), after resolve_element_write's index rules; a value
            // with 'U' or weak elements, or unknowns in a two-state array,
            // takes the reference write, which reports it.
            auto& container = containers_[resolved];
            const auto& type = container.type;
            bool direct = container.storage == StaticKernelContainerStorage::elements
                && type.element_width == inst.width && container.element_words == chunks
                && (type.element_kind == ContainerElementKind::Packed
                    || type.element_kind == ContainerElementKind::Scalar);
            const bool four = container.element_planes == 4U;
            for (std::uint32_t chunk = 0U; direct && chunk < chunks; ++chunk) {
                if ((inst.imm_b & 1U) != 0U && !four
                    && (registers[inst.x + chunks + chunk].a != 0U
                        || registers[inst.x + chunks + chunk].b != 0U)) {
                    direct = false;
                }
                if (type.two_state
                    && (registers[inst.x + chunk].b & kw::mask(chunk_width(chunk))) != 0U) {
                    direct = false;
                }
            }
            if (direct) {
                const auto instruction = body_begin + at;
                const auto process = members_[member_index].process;
                const auto index = PackedLogic4::from_aval_bval(inst.offset, y.a, y.b);
                const bool linear = (inst.flags & flag_linear) != 0U;
                if (!linear && !fixed_index_in_range(type, index)) {
                    // An unknown or out-of-range index writes nothing
                    // (IEEE 1800-2023 7.4.6).
                    return;
                }
                const auto selected = linear
                    ? known_index(process, instruction, index, true,
                          "multidimensional linear index")
                    : fixed_offset(process, instruction, type, index);
                if (selected >= container.count) {
                    fail(member_index, instruction, "container index is out of range");
                }
                const auto words = container.element_words;
                auto* const planes = arena_.data() + container.element_offset
                    + std::size_t { container.element_stride() } * selected;
                for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                    const auto m = kw::mask(chunk_width(chunk));
                    planes[chunk] = registers[inst.x + chunk].a & m;
                    planes[words + chunk] = registers[inst.x + chunk].b & m;
                    if (four) {
                        // The value's 'U' and weak masks (none without).
                        const auto masks = (inst.imm_b & 1U) != 0U
                            ? registers[inst.x + chunks + chunk] : Word { };
                        planes[2U * words + chunk] = masks.a & m;
                        planes[3U * words + chunk] = masks.b & m;
                    }
                }
                return;
            }
        }
        Pending pending;
        pending.kind = inst.aux != 0U ? PendingKind::element_part : PendingKind::element;
        pending.member = member_index;
        pending.instruction = body_begin + at;
        pending.target = resolved;
        // A four-plane array keeps the value's nine values.
        pending.value = wide_value_at(registers,
            inst.x | ((inst.imm_b & 1U) != 0U ? wide_unknown_flag : 0U), inst.width,
            containers_[resolved].element_planes == 4U ? ValueKind::logic9
                                                       : ValueKind::logic4);
        pending.index = PackedLogic4::from_aval_bval(inst.offset, y.a, y.b);
        pending.signed_index = (inst.flags & flag_signed) != 0U;
        pending.linear_index = (inst.flags & flag_linear) != 0U;
        if (inst.aux != 0U) {
            pending.base = PackedLogic4::from_aval_bval(32U, z.a, z.b);
            pending.part = body.parts[inst.aux - 1U];
        }
        if ((inst.flags & flag_nba) != 0U) {
            push_generic_pending(std::move(pending));
        } else {
            write_element(pending);
        }
        return;
    }
    case KOp::wide_part_insert: {
        const auto& part = body.parts[inst.aux];
        if (inst.sub == 1U) {
            // A wide source y (chunks, then mask chunks with imm_b bit 0)
            // placed whole into a copy of the target x.
            const auto placed = whole_part_write(part, z, inst.width);
            if (!placed.valid) {
                throw KernelDeopt { at, false };
            }
            const bool masks = inst.imm_a != 0U;
            if (inst.d != inst.x) {
                const auto count = masks ? 2U * chunks : chunks;
                for (std::uint32_t index = 0U; index < count; ++index) {
                    registers[inst.d + index] = registers[inst.x + index];
                }
            }
            if (!placed.write) {
                return;
            }
            const auto source_chunks = wide_chunks(part.width);
            const bool source_masks = (inst.imm_b & 1U) != 0U;
            place_bits([&](const std::uint32_t c) { return registers[inst.y + c].a; },
                part.width, [&](const std::size_t w) -> std::uint64_t& {
                    return registers[inst.d + w].a; }, placed.offset);
            place_bits([&](const std::uint32_t c) { return registers[inst.y + c].b; },
                part.width, [&](const std::size_t w) -> std::uint64_t& {
                    return registers[inst.d + w].b; }, placed.offset);
            if (masks) {
                place_bits([&](const std::uint32_t c) {
                    return source_masks ? registers[inst.y + source_chunks + c].a
                                        : std::uint64_t { 0 }; },
                    part.width, [&](const std::size_t w) -> std::uint64_t& {
                        return registers[inst.d + chunks + w].a; }, placed.offset);
                place_bits([&](const std::uint32_t c) {
                    return source_masks ? registers[inst.y + source_chunks + c].b
                                        : std::uint64_t { 0 }; },
                    part.width, [&](const std::size_t w) -> std::uint64_t& {
                        return registers[inst.d + chunks + w].b; }, placed.offset);
            }
            return;
        }
        const auto write = kw::dynamic_part_write(y, z, part);
        // An invalid write, or one outside the target, is the reference's
        // to report (nothing written yet).
        if (!write.valid
            || (write.write
                && (write.write->offset > inst.width
                    || write.write->width > inst.width - write.write->offset))) {
            throw KernelDeopt { at, false };
        }
        const bool masks = inst.imm_a != 0U;
        if (inst.d != inst.x) {
            const auto count = masks ? 2U * chunks : chunks;
            for (std::uint32_t index = 0U; index < count; ++index) {
                registers[inst.d + index] = registers[inst.x + index];
            }
        }
        if (!write.write) {
            return;
        }
        const auto field_masks = (y_masks.a | y_masks.b) != 0U
            ? kw::dynamic_part_write(y_masks, z, part).write->value
            : Word { };
        const auto width = write.write->width;
        const auto m = kw::mask(width);
        const auto word = write.write->offset / 64U;
        const auto shift = write.write->offset % 64U;
        const auto insert = [&](const std::uint32_t chunk, const bool high) {
            const auto field_mask = high ? m >> (64U - shift) : m << shift;
            auto& target = registers[inst.d + chunk];
            const auto place = [&](const std::uint64_t bits) {
                return high ? (bits & m) >> (64U - shift) : (bits & m) << shift;
            };
            target.a = (target.a & ~field_mask) | place(write.write->value.a);
            target.b = (target.b & ~field_mask) | place(write.write->value.b);
            if (masks) {
                auto& mask = registers[inst.d + chunks + chunk];
                mask.a = (mask.a & ~field_mask) | place(field_masks.a);
                mask.b = (mask.b & ~field_mask) | place(field_masks.b);
            }
        };
        insert(word, false);
        if (shift != 0U && shift + width > 64U) {
            insert(word + 1U, true);
        }
        return;
    }
    default:
        break;
    }
    fail(member_index, body_begin + at, "static kernel wide instruction is invalid");
}

template <KOp Op>
void Interpreter::Impl::StaticKernel::native_wide(StaticKernelNativeFrame* frame,
    Word* registers, const std::uint32_t at, const std::uint64_t xa,
    const std::uint64_t xb, const std::uint64_t ya, const std::uint64_t yb,
    const std::uint64_t za, const std::uint64_t zb, std::uint64_t* out)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper_op(NativeHelper::wide, Op);
    if (kernel.profile_) {
        ++kernel.profile_native_calls_[1];
    }
    out[0] = 0U;
    out[1] = 0U;
    out[2] = 0U;
    out[3] = 0U;
    try {
        const auto& body = *static_cast<const CompiledBody*>(frame->program);
        const auto& inst = body.code[at];
        const auto& member = kernel.members_[frame->member];
        const auto body_begin = member.vhdl ? 0U : member.body_begin;
        kernel.scratch().running_position = frame->position;
        if constexpr (Op == KOp::dynamic_extract || Op == KOp::dynamic_part_select) {
            kernel.scratch().wide_file = registers;
            const auto result = kernel.evaluate_slow_op<Op>(body, inst, at,
                frame->member, body_begin, { }, { ya, yb }, { }, 0U,
                &static_cast<CompiledBody*>(frame->instance)->wide_registers);
            out[0] = result.a;
            out[1] = result.b;
            out[2] = kernel.scratch().last_unknown;
            out[3] = kernel.scratch().last_weak;
        } else {
            std::uint32_t resolved = 0U;
            if constexpr (Op == KOp::wide_load) {
                // Sub 3 reads a host signal: its binding is the signal.
                // Sub 4 and 5 read the sampled words and rings: no binding.
                resolved = inst.sub >= 4U ? 0U
                    : inst.sub == 3U
                    ? frame->bindings[2U * inst.x]
                    : frame->bindings[2U * inst.x + 1U] & ~partition_tag;
            } else if constexpr (Op == KOp::wide_store) {
                resolved = inst.sub == 3U
                    ? frame->bindings[2U * inst.d]
                    : frame->bindings[2U * inst.d + 1U] & ~partition_tag;
            } else if constexpr (Op == KOp::mem_read) {
                // A container's binding (kind 3).
                resolved = frame->bindings[2U * inst.x];
            } else if constexpr (Op == KOp::mem_write) {
                resolved = frame->bindings[2U * inst.d];
            }
            // x carries the 'U' (xa) and weak (xb) masks of y.
            kernel.execute_wide(body, registers, inst, at, frame->member, body_begin,
                { ya, yb }, { xa, xb }, { za, zb }, resolved);
        }
    } catch (const KernelDeopt& deopt) {
        kernel.scratch().pending_deopt = deopt;
        if (kernel.scratch().pending_deopt->resume == 0xffffffffU) {
            kernel.scratch().pending_deopt->resume = at;
        }
        frame->status = 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

} // namespace fsim::runtime::simir
