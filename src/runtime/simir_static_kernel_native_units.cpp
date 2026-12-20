// SPDX-License-Identifier: Apache-2.0
//
// Native units of the engine v4 static kernel: generated-code entry,
// runtime helpers, template binding and partitions.
#include "simir_static_kernel_compiled_internal.hpp"
#include "simir_static_kernel_dynamic.hpp"
#include "fsim/runtime/file_scanning.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/string_methods.hpp"
#include "fsim/support/parallel_for.hpp"

#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <algorithm>
#include <atomic>
#include <new>
#include <cctype>
#include <array>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace fsim::runtime::simir {

using namespace static_kernel_detail;
using namespace static_kernel_compiled_detail;
namespace kw = kernel_word;

namespace {
constexpr std::string_view native_magic { "fsim-static-kernel-templates-v11" };

/// Whether two instructions of canonical bodies are the same; `shape` leaves
/// open what units of one shape differ in (constants, field offsets).
bool same_inst(const KInst& left, const KInst& right, const bool shape)
{
    const bool field = shape && binding_offset_field(left);
    const bool open = shape && left.op == KOp::constant;
    // A coverage update's counter is the instance's (a binding when the
    // template's units differ in it); its toggle bit count is the shape's.
    const bool counter = shape && left.op == KOp::coverage;
    return left.op == right.op && left.sub == right.sub
        && left.flags == right.flags && left.width == right.width
        && left.d == right.d && left.x == right.x && left.y == right.y
        && left.z == right.z && (field || left.offset == right.offset)
        && left.aux == right.aux
        && (open
            || ((counter || left.imm_a == right.imm_a) && left.imm_b == right.imm_b));
}

bool same_body(const CompiledBody& left, const CompiledBody& right, const bool shape)
{
    if (left.code.size() != right.code.size()
        || left.register_count() != right.register_count()
        || left.entry != right.entry || left.shadow_base != right.shadow_base
        || left.weak != right.weak || left.tracked != right.tracked || left.u_mode != right.u_mode
        || left.u_operands != right.u_operands
        || left.return_targets != right.return_targets
        || left.indices.size() != right.indices.size()
        || left.parts.size() != right.parts.size()
        || left.concat.size() != right.concat.size()
        || left.wide_base != right.wide_base
        || left.wide_constants.size() != right.wide_constants.size()
        || left.string_operands != right.string_operands
        || left.coverage_counters != right.coverage_counters
        || left.string_formats != right.string_formats
        || left.string_bytes != right.string_bytes
        || left.predicate_words != right.predicate_words
        || left.sva_plans != right.sva_plans) {
        return false;
    }
    for (std::size_t at = 0U; at < left.wide_constants.size(); ++at) {
        if (left.wide_constants[at].a != right.wide_constants[at].a
            || left.wide_constants[at].b != right.wide_constants[at].b) {
            return false;
        }
    }
    for (std::size_t at = 0U; at < left.code.size(); ++at) {
        if (!same_inst(left.code[at], right.code[at], shape)) {
            return false;
        }
    }
    for (std::size_t at = 0U; at < left.indices.size(); ++at) {
        const auto& a = left.indices[at];
        const auto& b = right.indices[at];
        if (a.index != b.index || a.left != b.left || a.right != b.right
            || a.base_offset != b.base_offset || a.strict != b.strict) {
            return false;
        }
    }
    for (std::size_t at = 0U; at < left.parts.size(); ++at) {
        const auto& a = left.parts[at];
        const auto& b = right.parts[at];
        if (a.left != b.left || a.right != b.right || a.base != b.base
            || a.base_offset != b.base_offset || a.width != b.width
            || a.increasing != b.increasing
            || a.source_descending != b.source_descending) {
            return false;
        }
    }
    for (std::size_t at = 0U; at < left.concat.size(); ++at) {
        if (left.concat[at].reg != right.concat[at].reg
            || left.concat[at].width != right.concat[at].width
            || left.concat[at].unknown != right.concat[at].unknown) {
            return false;
        }
    }
    return true;
}

std::uint64_t hash_body(const CompiledBody& body, const bool shape)
{
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    const auto mix = [&](const std::uint64_t value) {
        hash = (hash ^ value) * 0x100000001b3ULL;
        hash ^= hash >> 29U;
    };
    for (const auto& inst : body.code) {
        mix(static_cast<std::uint64_t>(inst.op)
            | static_cast<std::uint64_t>(inst.sub) << 8U
            | static_cast<std::uint64_t>(inst.flags) << 16U
            | static_cast<std::uint64_t>(inst.width) << 32U);
        mix(inst.d | static_cast<std::uint64_t>(inst.x) << 32U);
        mix(inst.y | static_cast<std::uint64_t>(inst.z) << 32U);
        mix((shape && binding_offset_field(inst) ? 0U : inst.offset)
            | static_cast<std::uint64_t>(inst.aux) << 32U);
        if (!(shape && (inst.op == KOp::constant || inst.op == KOp::coverage))) {
            mix(inst.imm_a);
            mix(inst.imm_b);
        } else if (inst.op == KOp::coverage) {
            mix(inst.imm_b);
        }
    }
    mix(body.register_count());
    mix(body.entry | static_cast<std::uint64_t>(body.shadow_base) << 32U);
    mix(body.u_operands.size() | body.indices.size() << 20U
        | body.parts.size() << 40U);
    mix(body.wide_base.size() | body.wide_constants.size() << 32U);
    mix(body.sva_plans.size());
    mix(body.string_operands.size() | body.string_bytes.size() << 32U);
    mix(body.predicate_words.size());
    for (const auto word : body.predicate_words) {
        mix(word);
    }
    return hash;
}
} // namespace

std::string static_kernel_canonical_identity()
{
    return std::string { native_magic } + ";" __DATE__ " " __TIME__ ";"
        + static_kernel_compiler_identity();
}

void Interpreter::Impl::StaticKernel::run_compiled(const std::uint32_t member_index,
    const std::uint32_t start)
{
    auto& member = members_[member_index];
    if (member.native.entry == nullptr
        && member.native.lazy_template != no_slot) {
        note_lazy_run(member.native.lazy_template);
    }
    // Kernel bytecode enters at the activation entry: a prologue runs on the
    // reference evaluator first.
    const auto bytecode = [&] {
        if (start == static_kernel_prologue_entry) {
            if (const auto stopped = run_operation_tier(member_index, 0U, false)) {
                // The whole first run (prologue, then the activation) in
                // operation-tier code.
                if (*stopped != member.body_end) {
                    run_generic_from(member_index, *stopped);
                }
                sync_compiled_registers(member_index);
                return;
            }
            std::uint32_t pc = 0U;
            {
                const InterpretingScope scope { *this, InterpretedCause::prologue };
                pc = run_generic_from(member_index, 0U, member.prologue_end);
            }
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
        }
        execute(*member.compiled, member_index);
        if (member.native.two_state) {
            // Two-state code writes register values only: every register
            // must hold no X plane or 'U' mask when it runs. A bytecode run
            // (before the lazy code installs) writes them, after the
            // prologue's check said known: check again (R55-P1, a
            // non-live register's X plane from a 'U' actual reached a
            // program call's in-copy).
            member.registers_known = registers_known(*member.compiled);
        }
    };
    if (member.native.entry != nullptr
        && (!member.native.two_state
            || (member.registers_known && !member.two_state_off))) {
        run_native(member.native, *member.compiled, member_index, false, start);
        return;
    }
    if (member.native.entry == nullptr || !member.native.two_state) {
        bytecode();
        return;
    }
    // A two-state member with X or 'U' values runs its full-semantics code
    // (built ahead of time, or compiled now).
    if (member.native.full_entry == nullptr) {
        compile_full_template(member.native.full_template);
    }
    if (member.native.full_entry != nullptr) {
        run_native(member.native, *member.compiled, member_index, true, start);
    } else {
        bytecode();
    }
    if (!member.two_state_off) {
        member.registers_known = registers_known(*member.compiled);
    } else {
        retry_two_state(member_index);
    }
}

void Interpreter::Impl::StaticKernel::retry_two_state(const std::uint32_t member_index)
{
    auto& member = members_[member_index];
    if (++member.off_runs < member.off_retry) {
        return;
    }
    member.off_runs = 0U;
    member.off_retry = member.off_retry < (1U << 20U)
        ? member.off_retry * 2U : member.off_retry;
    member.registers_known = registers_known(*member.compiled);
    if (member.registers_known) {
        // Known values again: two-state code gets a fresh start.
        member.two_state_off = false;
        member.two_state_deopts = 0U;
        fast_runs_[member_index].two_state_runs = 0U;
        refresh_fast_run(member_index);
    }
}

void Interpreter::Impl::StaticKernel::compile_full_template(
    const std::uint32_t full_template)
{
    if (full_template == no_slot) {
        return;
    }
    auto& full = full_templates_[full_template];
    if (full.runs != 0U) {
        return;
    }
    full.runs = 1U;
    const std::array batch { full.code };
    const auto entries = codegen_->compile(batch, native_helpers_);
    if (entries.empty() || entries.front() == nullptr) {
        return;
    }
    for (auto* unit : full.units) {
        unit->full_entry = entries.front();
    }
}

bool Interpreter::Impl::StaticKernel::registers_known(
    CompiledBody& body) noexcept
{
    // A register an activation writes before reading holds nothing for the
    // next one: clear its X plane and 'U' mask instead of checking them.
    const auto live = [&](const std::size_t reg) {
        return body.live_at_entry.empty()
            || (reg / 64U < body.live_at_entry.size()
                && (body.live_at_entry[reg / 64U] >> (reg % 64U) & 1U) != 0U);
    };
    auto registers = body.shadow_base != 0U
        ? std::min<std::size_t>(body.shadow_base, body.registers.size())
        : body.registers.size();
    // Wide registers' chunks (at the end of the file) are read with their X
    // planes, so two-state code may start with X in them.
    for (const auto entry : body.wide_base) {
        if (entry != 0U) {
            registers = std::min<std::size_t>(registers, entry & ~wide_unknown_flag);
        }
    }
    bool known = true;
    for (std::size_t reg = 0U; reg < registers; ++reg) {
        auto& word = body.registers[reg];
        const bool tracked = body.shadow_base != 0U
            && reg < body.tracked.size() && body.tracked[reg] != 0U;
        auto* unknown = tracked ? &body.registers[body.shadow_base + reg].a
                                : nullptr;
        if (word.b == 0U && (unknown == nullptr || *unknown == 0U)) {
            continue;
        }
        if (live(reg)) {
            known = false;
            continue;
        }
        word.b = 0U;
        if (unknown != nullptr) {
            *unknown = 0U;
        }
    }
    if (!known) {
        // (The loop above clears every dead register's planes, so it runs
        // to the end; the rest only reads.)
        return false;
    }
    // The words past them: the narrow registers' shadow words, then each
    // wide register's chunks (and, with wide_unknown_flag, its mask
    // chunks). Two-state code reads a wide register with its X plane and
    // 'U' mask ('U' is X in the word) and hands any instruction whose
    // narrow result would hold X or 'U' to the full code (the code
    // generator's store_register guard), so the value chunks' X planes and
    // the 'U' masks may hold unknowns: a formal array of records with 'U'
    // in a field the program never reads keeps its two-state code. Two-state
    // code tracks no weak values, so every weak mask word must be zero, as
    // every other word's X plane.
    std::size_t next = registers;
    const auto check_to = [&](const std::size_t end) {
        for (; next < end; ++next) {
            if (body.registers[next].b != 0U) {
                return false;
            }
        }
        return true;
    };
    // (compile_body gives the wide registers their storage in register
    // order, so the bases ascend.)
    for (std::uint32_t reg = 0U; reg < body.wide_base.size(); ++reg) {
        const auto entry = body.wide_base[reg];
        if (entry == 0U) {
            continue;
        }
        const std::size_t base = entry & ~wide_unknown_flag;
        const bool masks = (entry & wide_unknown_flag) != 0U;
        const std::size_t chunks = reg < body.register_widths.size()
            ? wide_chunks(body.register_widths[reg]) : 0U;
        if (chunks == 0U || base < next
            || base + (masks ? 2U : 1U) * chunks > body.registers.size()) {
            // (Not the layout compile_body builds: every word is checked.)
            next = registers;
            return check_to(body.registers.size());
        }
        if (!check_to(base)) {
            return false;
        }
        next = base + chunks;
        if (masks) {
            // The mask chunks' a words are 'U' masks, their b words weak
            // masks.
            if (!check_to(next + chunks)) {
                return false;
            }
        }
    }
    return check_to(body.registers.size());
}

namespace {

/// Set once the registry below is destroyed: a kernel destroyed later (one
/// a static object owns) has no registry to leave.
constinit std::atomic<bool> lazy_registry_destroyed { false };

/// The background compilers running in the process. The interpreter stops
/// its kernel's before an exit without teardown (stop_background_work);
/// this registry's destructor is the fallback for an exit that leaves a
/// kernel alive otherwise. It is destroyed before the statics registered
/// when the generator module loaded (the first lazy compile on the
/// kernel's thread loads it, request_lazy_templates), not before those
/// LLVM creates later on the worker's first use (helgrind, bf418).
class LazyCompilerRegistry {
public:
    using Stop = void (*)(void*) noexcept;
    static LazyCompilerRegistry& instance()
    {
        static LazyCompilerRegistry registry;
        return registry;
    }
    void add(void* const compiler, const Stop stop)
    {
        const std::scoped_lock lock { mutex_ };
        entries_.emplace_back(compiler, stop);
    }
    void remove(void* const compiler) noexcept
    {
        const std::scoped_lock lock { mutex_ };
        std::erase_if(entries_, [&](const auto& entry) { return entry.first == compiler; });
    }
    ~LazyCompilerRegistry()
    {
        lazy_registry_destroyed.store(true);
        std::vector<std::pair<void*, Stop>> entries;
        {
            const std::scoped_lock lock { mutex_ };
            entries.swap(entries_);
        }
        for (const auto& [compiler, stop] : entries) {
            stop(compiler);
        }
    }
    LazyCompilerRegistry(const LazyCompilerRegistry&) = delete;
    LazyCompilerRegistry& operator=(const LazyCompilerRegistry&) = delete;

private:
    LazyCompilerRegistry() = default;
    std::mutex mutex_;
    std::vector<std::pair<void*, Stop>> entries_;
};

} // namespace

void Interpreter::Impl::StaticKernel::note_lazy_run(
    const std::uint32_t lazy_template)
{
    // A template reaching the threshold is compiled before this run (by
    // default its first: compiled code never waits on the interpreter).
    // (A unit waiting for its code checks whether it is ready.)
    if (lazy_compiler_ && lazy_compiler_->ready.load(std::memory_order_acquire)) {
        install_lazy_templates();
    }
    auto& lazy = lazy_templates_[lazy_template];
    // A behavioral template (one with resume entries) is compiled by the
    // work interpreted in it instead (note_lazy_work): a thread may run once
    // and stay resident, so its runs say nothing about its weight.
    if (!lazy.code.body->resume_entries.empty()) {
        return;
    }
    if (++lazy.runs == lazy_threshold_) {
        queue_lazy_template(lazy_template);
        request_lazy_templates();
    }
}

void Interpreter::Impl::StaticKernel::queue_lazy_template(const std::uint32_t lazy_template)
{
    // (With the lazy templates of the programs its code calls: build_native.)
    std::vector<std::uint32_t> work { lazy_template };
    while (!work.empty()) {
        const auto index = work.back();
        work.pop_back();
        if (index < lazy_due_.size()) {
            if (lazy_due_[index] != 0U) {
                continue;
            }
            lazy_due_[index] = 1U;
        }
        lazy_pending_.push_back(index);
        if (index < lazy_callees_.size()) {
            work.insert(work.end(), lazy_callees_[index].begin(), lazy_callees_[index].end());
        }
    }
}

void Interpreter::Impl::StaticKernel::note_lazy_work(
    const std::uint32_t lazy_template, const std::size_t steps)
{
    if (lazy_compiler_ && lazy_compiler_->ready.load(std::memory_order_acquire)) {
        install_lazy_templates();
    }
    auto& lazy = lazy_templates_[lazy_template];
    const std::uint64_t size = lazy.code.body->code.size();
    // FSIM_STATIC_KERNEL_LAZY_RUNS scales the work as it sets the runs of
    // the other templates (default 1): a large value keeps every lazy
    // template, behavioral ones included, on the bytecode tier.
    const std::uint64_t base = size * (200U + size / 10U);
    const std::uint64_t factor = std::max<std::uint64_t>(1U, lazy_threshold_);
    const auto threshold = base > std::numeric_limits<std::uint64_t>::max() / factor
        ? std::numeric_limits<std::uint64_t>::max() : base * factor;
    if (lazy.work < threshold && lazy.work + steps >= threshold) {
        // FSIM_STATIC_KERNEL_HOT_LAZY_MAX=N (measurement knob, default 0:
        // off): a template of 64..N instructions that came due by the work
        // it ran takes the optimizing backend. Measured 12-15: the
        // scoreboard's cached run 6.45 -> 6.0-6.4 s, but cr_fc's first run
        // 5.35 -> 6.4-6.6 s (its code arrives later); a tier-up needs a
        // second, background compilation of code already running (H5-B).
        static const std::uint64_t hot_lazy_max = [] {
            const char* text = std::getenv("FSIM_STATIC_KERNEL_HOT_LAZY_MAX");
            return text != nullptr ? std::strtoull(text, nullptr, 10) : 0U;
        }();
        // (Only once the background compiler runs: the first batch compiles
        // on this thread, request_lazy_templates, so its compile time would
        // be the run's.)
        if (lazy_compiler_ && size >= 64U && size <= hot_lazy_max) {
            lazy.code.tier = 2U;
        }
        queue_lazy_template(lazy_template);
        request_lazy_templates();
    }
    lazy.work += steps;
}

void Interpreter::Impl::StaticKernel::request_lazy_templates()
{
    // FSIM_STATIC_KERNEL_SYNC_LAZY (diagnostic): compile on the kernel's
    // thread when the template is due, as before the background compiler.
    static const bool synchronous
        = std::getenv("FSIM_STATIC_KERNEL_SYNC_LAZY") != nullptr;
    // A worker lane never starts the compiler (the leader installs).
    if (synchronous || codegen_ == nullptr || codegen_->ahead_of_time()
        || worker_lane_ != nullptr) {
        compile_lazy_templates();
        return;
    }
    if (!lazy_compiler_) {
        // The first batch compiles here: the generator module (and LLVM)
        // loads on this thread before the worker and its registry exist
        // (unless this thread compiled already: generator_loaded_).
        const bool loaded = generator_loaded_;
        if (!loaded) {
            compile_lazy_templates();
        }
        lazy_compiler_ = std::make_unique<LazyCompiler>();
        // The worker owns copies of what it reads: the generator (shared),
        // the helper table, and each request's template (its body is a
        // kernel template program, unchanged while the kernel lives; the
        // destructor stops the worker first).
        lazy_compiler_->worker = std::thread {
            [compiler = lazy_compiler_.get(), codegen = codegen_,
                helpers = native_helpers_, profile = profile_] {
                for (;;) {
                    std::vector<std::pair<std::uint32_t, StaticKernelTemplate>> batch;
                    {
                        std::unique_lock lock { compiler->mutex };
                        compiler->wake.wait(lock, [&] {
                            return compiler->stop || !compiler->requests.empty()
                                || !compiler->upgrades.empty();
                        });
                        if (compiler->stop) {
                            return;
                        }
                        if (!compiler->requests.empty()) {
                            batch.swap(compiler->requests);
                        } else {
                            batch.push_back(std::move(compiler->upgrades.back()));
                            compiler->upgrades.pop_back();
                        }
                    }
                    std::vector<StaticKernelTemplate> code;
                    code.reserve(batch.size());
                    for (const auto& request : batch) {
                        code.push_back(request.second);
                    }
                    std::vector<StaticKernelNativeEntry> entries;
                    std::exception_ptr failure;
                    // Its profile lines go to the kernel's thread: written
                    // here they could split one of that thread's lines.
                    std::string report;
                    const auto started = std::chrono::steady_clock::now();
                    try {
                        // One template per hold of the generator: a
                        // compilation the kernel's thread needs meanwhile
                        // (compile, compile_on) goes first (the loader's
                        // priority) and waits for one template, not the
                        // whole batch (cr_fc's first run: 22 such waited
                        // 1.5 s; 0.9 s now, first run 5.5 -> 5.1-5.2 s).
                        constexpr std::size_t chunk = 1U;
                        for (std::size_t first = 0U; first < code.size(); first += chunk) {
                            const auto count = std::min(chunk, code.size() - first);
                            auto part = codegen->compile_reporting(
                                std::span<const StaticKernelTemplate> { code }.subspan(first, count),
                                helpers, report);
                            entries.insert(entries.end(), part.begin(), part.end());
                        }
                    } catch (...) {
                        failure = std::current_exception();
                    }
                    if (profile) {
                        // When each batch compiled, and what it held.
                        const auto ms = [](const auto at) {
                            return std::chrono::duration<double, std::milli>(
                                at.time_since_epoch()).count();
                        };
                        report += "fsim-kernel: lazy batch started_ms="
                            + std::to_string(ms(started)) + " compile_ms="
                            + std::to_string(ms(std::chrono::steady_clock::now()) - ms(started))
                            + " templates=";
                        for (const auto& request : batch) {
                            report += std::to_string(request.first) + ',';
                        }
                        report += '\n';
                    }
                    const std::scoped_lock lock { compiler->mutex };
                    compiler->report += report;
                    for (std::size_t at = 0U; at < batch.size(); ++at) {
                        compiler->done.emplace_back(batch[at].first,
                            at < entries.size() ? entries[at] : nullptr);
                    }
                    if (failure && !compiler->failure) {
                        compiler->failure = failure;
                    }
                    compiler->ready.store(true, std::memory_order_release);
                }
            } };
        LazyCompilerRegistry::instance().add(lazy_compiler_.get(), &stop_lazy_worker);
        if (!loaded) {
            return;
        }
    }
    if (profile_) {
        std::cerr << "fsim-kernel: lazy request ms="
                  << std::chrono::duration<double, std::milli>(
                         std::chrono::steady_clock::now().time_since_epoch()).count()
                  << " templates=";
        for (const auto index : lazy_pending_) {
            std::cerr << index << ',';
        }
        std::cerr << '\n';
    }
    {
        const std::scoped_lock lock { lazy_compiler_->mutex };
        for (const auto index : lazy_pending_) {
            lazy_compiler_->requests.emplace_back(index, lazy_templates_[index].code);
        }
    }
    lazy_pending_.clear();
    lazy_compiler_->wake.notify_one();
}

std::size_t Interpreter::Impl::StaticKernel::tier_up_max_size()
{
    static const std::size_t size = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TIER_UP_MAX");
        return text != nullptr ? static_cast<std::size_t>(std::strtoull(text, nullptr, 10))
                               : std::size_t { 0 };
    }();
    return size;
}

void Interpreter::Impl::StaticKernel::install_lazy_templates()
{
    if (worker_lane_ != nullptr) {
        return;
    }
    std::vector<std::pair<std::uint32_t, StaticKernelNativeEntry>> done;
    std::exception_ptr failure;
    std::string report;
    {
        const std::scoped_lock lock { lazy_compiler_->mutex };
        done.swap(lazy_compiler_->done);
        failure = std::exchange(lazy_compiler_->failure, nullptr);
        report.swap(lazy_compiler_->report);
        lazy_compiler_->ready.store(false, std::memory_order_relaxed);
    }
    if (!report.empty()) {
        std::cerr.write(report.data(), static_cast<std::streamsize>(report.size()));
        std::cerr.flush();
    }
    if (failure) {
        // As a compile on the kernel's thread would have thrown.
        std::rethrow_exception(failure);
    }
    if (profile_ && !done.empty()) {
        std::cerr << "fsim-kernel: lazy install ms="
                  << std::chrono::duration<double, std::milli>(
                         std::chrono::steady_clock::now().time_since_epoch()).count()
                  << " templates=" << done.size() << '\n';
    }
    // H5-B tier-up: a small template's first code is the fast tier's, so it
    // runs as soon as it would without; once installed, the same template
    // compiles again on the optimizing backend in the background, and that
    // code replaces it (FSIM_STATIC_KERNEL_TIER_UP_MAX=N instructions;
    // default 0: off). Frames hold KIR positions, so a suspended run
    // resumes in either code; direct sites replan on the new entry.
    // Measured 12-15 (N=512): scoreboard first run 6.9 -> 6.6 s, but cr_fc's
    // first run 5.5 -> 7.8-8.4 s with its main thread off the CPU ~4 s while
    // the worker compiled (not yet traced to its lock), so it stays off.
    const auto tier_up_max = tier_up_max_size();
    if (lazy_tier_up_.size() < lazy_templates_.size()) {
        lazy_tier_up_.resize(lazy_templates_.size(), 0U);
    }
    std::vector<std::pair<std::uint32_t, StaticKernelTemplate>> upgrades;
    for (const auto& [index, entry] : done) {
        if (entry == nullptr) {
            continue;
        }
        if (lazy_tier_up_[index] == 1U) {
            // The optimizing backend's code of a template already running.
            lazy_tier_up_[index] = 2U;
            // (A direct site replans when its callee's entry changes.)
            for (auto* unit : lazy_templates_[index].units) {
                unit->entry = entry;
            }
            continue;
        }
        for (auto* unit : lazy_templates_[index].units) {
            if (unit->entry == nullptr) {
                unit->entry = entry;
                ++native_units_;
            }
        }
        const auto& code = lazy_templates_[index].code;
        const auto size = code.body->code.size();
        // (Not two-state code: its hand-over points are the full code's.)
        if (lazy_tier_up_[index] == 0U && code.tier < 2U && !code.two_state && size >= 64U
            && size <= tier_up_max) {
            lazy_tier_up_[index] = 1U;
            auto upgraded = code;
            upgraded.tier = 2U;
            upgrades.emplace_back(index, upgraded);
        }
    }
    if (!upgrades.empty()) {
        {
            const std::scoped_lock lock { lazy_compiler_->mutex };
            lazy_compiler_->upgrades.insert(lazy_compiler_->upgrades.end(),
                upgrades.begin(), upgrades.end());
        }
        lazy_compiler_->wake.notify_one();
        if (profile_) {
            std::cerr << "fsim-kernel: tier-up queued templates=" << upgrades.size() << '\n';
        }
    }
}

void Interpreter::Impl::StaticKernel::stop_lazy_worker(void* const compiler) noexcept
{
    auto& lazy = *static_cast<LazyCompiler*>(compiler);
    {
        const std::scoped_lock lock { lazy.mutex };
        lazy.stop = true;
    }
    lazy.wake.notify_one();
    if (lazy.worker.joinable()) {
        lazy.worker.join();
    }
}

Interpreter::Impl::StaticKernel::LazyCompiler::~LazyCompiler()
{
    if (!lazy_registry_destroyed.load()) {
        LazyCompilerRegistry::instance().remove(this);
    }
    stop_lazy_worker(this);
    // The batches compiled after the last install.
    if (!report.empty()) {
        std::cerr.write(report.data(), static_cast<std::streamsize>(report.size()));
        std::cerr.flush();
    }
}

void Interpreter::Impl::StaticKernel::stop_lazy_compiler() noexcept
{
    lazy_compiler_.reset();
}

void Interpreter::Impl::StaticKernel::compile_lazy_templates()
{
    std::vector<StaticKernelTemplate> batch;
    batch.reserve(lazy_pending_.size());
    for (const auto index : lazy_pending_) {
        batch.push_back(lazy_templates_[index].code);
    }
    const auto entries = codegen_->compile(batch, native_helpers_);
    for (std::size_t at = 0U; at < entries.size(); ++at) {
        if (entries[at] == nullptr) {
            continue;
        }
        for (auto* unit : lazy_templates_[lazy_pending_[at]].units) {
            unit->entry = entries[at];
            ++native_units_;
        }
    }
    lazy_pending_.clear();
}

void Interpreter::Impl::StaticKernel::run_native(NativeUnit& unit,
    CompiledBody& body, const std::uint32_t member, const bool full,
    const std::uint32_t start)
{
    if (profile_) {
        profile_native_calls_[4] += 1U;
    }
    if (profile_) {
        ++profile_template_runs_[unit.program];
    }
    StaticKernelNativeFrame frame;
    frame.arena = arena_.data();
    frame.bindings = unit.bindings.data();
    frame.kernel = this;
    frame.program = unit.program;
    frame.instance = &body;
    frame.call_stack = &body.call_entries;
    frame.frame_stack = &body.frame_entries;
    frame.writes = &write_queue();
    frame.containers = container_info_.data();
    frame.member = member;
    frame.position = 0U;
    frame.status = 0U;
    const bool behavioral = !body.resume_entries.empty();
    // Behavioral bodies start at a resume point and return 3 when they
    // reach a suspension, whose operation index comes back in `reserved`.
    frame.reserved = behavioral ? behavioral_entry_ : start;
    bind_fast_notify(frame);
    if (profile_) {
        profile_operations_ += body.code.size();
    }
    const bool two_state = unit.two_state && !full;
    scratch().two_state_running = two_state;
    const auto status = (full ? unit.full_entry : unit.entry)(
        &frame, body.registers.data());
    scratch().two_state_running = false;
    if (two_state) {
        ++fast_runs_[member].two_state_runs;
    }
    if (status != 0U || frame.status != 0U) {
        finish_native(unit, body, member, frame, status, full);
    }
}

namespace {

/// Step code for an operation stream: one step instruction per operation
/// (the helper family `aux`), then native control flow to its static
/// successors (pc + 1, jump and branch targets, call and return targets).
/// `stops(pc)` positions return to the runner. Any operation may be where a
/// run starts (a deoptimization or a resumed process continues anywhere).
template <typename Operations, typename Stops>
void build_step_code(CompiledBody& body, const Operations& operations,
    const std::uint32_t aux, const Stops& stops)
{
    const auto size = static_cast<std::uint32_t>(operations.size());
    for (std::uint32_t pc = 0U; pc < size; ++pc) {
        if (const auto* call = operation_get_if<Call>(&operations[pc])) {
            body.return_targets.push_back(call->return_target);
        }
    }
    std::ranges::sort(body.return_targets);
    body.return_targets.erase(std::unique(body.return_targets.begin(),
                                  body.return_targets.end()),
        body.return_targets.end());
    body.code.reserve(size);
    for (std::uint32_t pc = 0U; pc < size; ++pc) {
        KInst inst;
        inst.x = pc;
        if (stops(pc)) {
            inst.op = KOp::suspend;
            body.code.push_back(inst);
            continue;
        }
        const auto& operation = operations[pc];
        inst.op = KOp::step;
        inst.sub = static_cast<std::uint8_t>(operation_kind_ordinal(operation));
        inst.aux = aux;
        if (const auto* jump = operation_get_if<Jump>(&operation)) {
            inst.d = jump->target;
            inst.z = 1U;
        } else if (const auto* branch = operation_get_if<Branch>(&operation)) {
            inst.d = branch->when_true;
            inst.y = branch->when_false;
            inst.z = 2U;
        } else if (const auto* call = operation_get_if<Call>(&operation)) {
            inst.d = call->target;
            inst.z = 1U;
        } else if (operation_holds<Return>(operation)) {
            inst.offset = 1U;
        } else if (aux == 2U
            && (operation_holds<InvokeSubprogram>(operation)
                || operation_holds<ReturnSubprogram>(operation))) {
            // A hosted process enters or leaves a subprogram program
            // (Impl::invoke_subprogram): it continues in another operation
            // list, whose tier the runner takes (no static successor).
        } else {
            inst.d = pc + 1U;
            inst.z = 1U;
        }
        body.code.push_back(inst);
    }
    body.resume_entries.resize(size);
    for (std::uint32_t pc = 0U; pc < size; ++pc) {
        body.resume_entries[pc] = pc;
    }
}

/// Content hash of step code (op, kind, successors and return targets).
std::uint64_t step_code_hash(const CompiledBody& body)
{
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&](const std::uint64_t value) {
        hash = (hash ^ value) * 1099511628211ULL;
    };
    for (const auto& inst : body.code) {
        mix(static_cast<std::uint64_t>(inst.op) | std::uint64_t { inst.sub } << 8U
            | std::uint64_t { inst.z } << 16U | std::uint64_t { inst.offset } << 24U
            | std::uint64_t { inst.aux } << 32U);
        mix(inst.d | std::uint64_t { inst.y } << 32U);
    }
    for (const auto target : body.return_targets) {
        mix(target);
    }
    return hash;
}

bool same_step_code(const CompiledBody& left, const CompiledBody& right)
{
    return left.return_targets == right.return_targets
        && std::ranges::equal(left.code, right.code, [](const KInst& a, const KInst& b) {
               return a.op == b.op && a.sub == b.sub && a.aux == b.aux && a.x == b.x
                   && a.d == b.d && a.y == b.y && a.z == b.z && a.offset == b.offset;
           });
}

/// Instructions one run of `body` executes, estimated: its size, plus each
/// loop body (a backward jump or branch) again per estimated iteration. A
/// loop's exit test comparing against a constant gives the trip count
/// (capped); otherwise eight iterations are assumed.
std::size_t estimated_run_size(const CompiledBody& body)
{
    constexpr std::uint64_t default_trips = 8U;
    constexpr std::uint64_t maximum_trips = 1024U;
    const auto size = body.code.size();
    std::uint64_t total = size;
    const auto constant_of = [&](const std::uint32_t reg, const std::size_t before)
        -> std::optional<std::uint64_t> {
        for (auto at = before; at-- > 0U;) {
            const auto& inst = body.code[at];
            if (inst.d == reg && inst.op == KOp::constant && inst.sub == 0U
                && inst.imm_b == 0U) {
                return inst.imm_a;
            }
            if (before - at > 8U) {
                break;
            }
        }
        return std::nullopt;
    };
    for (std::size_t at = 0U; at < size; ++at) {
        const auto& inst = body.code[at];
        std::uint32_t target = std::numeric_limits<std::uint32_t>::max();
        if (inst.op == KOp::jump && inst.d <= at) {
            target = inst.d;
        } else if (inst.op == KOp::branch) {
            target = std::min(inst.y <= at ? inst.y : target,
                inst.z <= at ? inst.z : target);
        }
        if (target == std::numeric_limits<std::uint32_t>::max()) {
            continue;
        }
        // The header's first branch tests a comparison with a constant.
        std::uint64_t trips = default_trips;
        for (auto scan = static_cast<std::size_t>(target);
             scan < std::min<std::size_t>(at, target + 16U); ++scan) {
            const auto& test = body.code[scan];
            if (test.op != KOp::branch) {
                continue;
            }
            for (auto define = scan; define-- > target;) {
                const auto& compare = body.code[define];
                if (compare.d != test.x || compare.op != KOp::binary) {
                    continue;
                }
                const auto bound = constant_of(compare.y, define);
                if (bound && *bound >= 2U) {
                    trips = std::min(*bound, maximum_trips);
                }
                break;
            }
            break;
        }
        total += (at - target + 1U) * (trips - 1U);
    }
    return static_cast<std::size_t>(std::min<std::uint64_t>(total,
        std::numeric_limits<std::uint32_t>::max()));
}

} // namespace

std::unique_ptr<Interpreter::Impl::StaticKernel::OperationTier>
Interpreter::Impl::StaticKernel::build_operation_tier(
    const std::uint32_t member_index, const bool thread) const
{
    // The member variant stops where the reference loop stops
    // (run_generic_from at the VHDL wait, run_generic outside the body); the
    // thread variant stops at the boundaries its helpers report.
    const auto& member = members_[member_index];
    const auto size = static_cast<std::uint32_t>(member.operations().size());
    auto tier = std::make_unique<OperationTier>();
    auto& body = tier->body;
    build_step_code(body, member.operations(), thread ? 1U : 0U,
        [&](const std::uint32_t pc) {
            return !thread
                && (member.vhdl ? pc == member.body_end
                                : pc < member.body_begin
                                    || (pc >= member.body_end
                                        && pc < (member.family_expansion_begin != 0U
                                                ? member.family_expansion_begin
                                                : pc + 1U)));
        });
    if (!thread && native_prologue(member) && member.prologue_end != member.body_begin
        && member.prologue_end < size) {
        // A specialized member's first run leaves the prologue for the
        // specialized body (as its compiled code does).
        KInst jump;
        jump.op = KOp::jump;
        jump.d = member.body_begin;
        body.code[member.prologue_end] = jump;
    }
    return tier;
}

StaticKernelTemplate Interpreter::Impl::StaticKernel::operation_template(
    const OperationTier& tier) const
{
    StaticKernelTemplate code;
    code.body = &tier.body;
    return code;
}

Interpreter::Impl::StaticKernel::OperationTier*
Interpreter::Impl::StaticKernel::operation_tier(const std::uint32_t member_index,
    const bool thread)
{
    // Helpers are bound once build_native has run. A verify replay
    // (FSIM_KERNEL_VERIFY) is the reference evaluator's own run: the compiled
    // code is checked against it, not against more generated code.
    if (codegen_ == nullptr || replaying_ || native_helpers_.step_ops[0] == nullptr
        || members_[member_index].operations().empty()) {
        return nullptr;
    }
    const bool built = operation_tiers_.size() == members_.size()
        && operation_tiers_[member_index][thread ? 1U : 0U] != nullptr;
    if (!built && !operation_tier_due(member_index, thread)) {
        return nullptr;
    }
    auto& tier = operation_tier_slot(member_index, thread);
    if (!built && tier.entry == nullptr) {
        const std::array batch { operation_template(tier) };
        const auto entries = codegen_->compile(batch, native_helpers_);
        if (!entries.empty()) {
            tier.entry = entries.front();
        }
        // The members sharing this body take the code at their next entry
        // (operation_tier_due is not asked again).
        const auto& member = members_[member_index];
        if (tier.entry != nullptr && member.body_identity != nullptr) {
            for (std::uint32_t other = 0U; other < members_.size(); ++other) {
                const auto& candidate = members_[other];
                auto& slot = operation_tiers_[other][thread ? 1U : 0U];
                if (slot == nullptr && candidate.body_identity == member.body_identity
                    && candidate.body_begin == member.body_begin
                    && candidate.body_end == member.body_end
                    && candidate.prologue_end == member.prologue_end) {
                    slot = &tier;
                }
            }
        }
    }
    return tier.entry != nullptr ? &tier : nullptr;
}

bool Interpreter::Impl::StaticKernel::operation_tier_due(
    const std::uint32_t member_index, [[maybe_unused]] const bool thread)
{
    if (operation_tier_threshold_ == 0U) {
        return true;
    }
    if (member_interpreted_steps_.size() != members_.size()) {
        member_interpreted_steps_.resize(members_.size(), 0U);
    }
    // The code generator's time and memory grow faster than the program
    // (one block and one resume case per operation, measured on UVVM
    // cr_fc: a 27k-operation tier cost ~20 s and ~3.5 GB), so a program
    // larger than 1024 operations waits proportionally longer.
    const std::uint64_t size = members_[member_index].operations().size();
    const auto scale = std::max<std::uint64_t>(1U, size / 1024U);
    return member_interpreted_steps_[member_index]
        >= std::uint64_t { operation_tier_threshold_ } * size * scale;
}

Interpreter::Impl::StaticKernel::OperationTier&
Interpreter::Impl::StaticKernel::operation_tier_slot(const std::uint32_t member_index,
    const bool thread)
{
    if (operation_tiers_.size() != members_.size()) {
        operation_tiers_.resize(members_.size());
    }
    auto& slot = operation_tiers_[member_index][thread ? 1U : 0U];
    if (slot != nullptr) {
        return *slot;
    }
    const auto& member = members_[member_index];
    const auto key = std::tuple { member.body_identity, member.body_begin,
        member.body_end, member.prologue_end, thread };
    if (member.body_identity != nullptr) {
        if (const auto found = shared_operation_tiers_.find(key);
            found != shared_operation_tiers_.end()) {
            slot = found->second;
            return *slot;
        }
    }
    auto tier = build_operation_tier(member_index, thread);
    if (member.body_identity != nullptr) {
        slot = operation_tier_store_.emplace_back(std::move(tier)).get();
        shared_operation_tiers_.emplace(key, slot);
        return *slot;
    }
    // A specialized member: equal step code shares one tier.
    auto& candidates = operation_tiers_by_content_[step_code_hash(tier->body)];
    for (auto* candidate : candidates) {
        if (same_step_code(candidate->body, tier->body)) {
            slot = candidate;
            return *slot;
        }
    }
    slot = operation_tier_store_.emplace_back(std::move(tier)).get();
    candidates.push_back(slot);
    return *slot;
}

std::optional<std::uint32_t> Interpreter::Impl::StaticKernel::run_operation_tier(
    const std::uint32_t member_index, const std::uint32_t pc, const bool thread)
{
    auto* tier = operation_tier(member_index, thread);
    if (tier == nullptr) {
        return std::nullopt;
    }
    const HeldContainerLoan held_containers { *this, member_index };
    StaticKernelNativeFrame frame;
    frame.arena = arena_.data();
    frame.kernel = this;
    frame.program = &tier->body;
    frame.instance = &tier->body;
    frame.writes = &write_queue();
    frame.containers = container_info_.data();
    frame.member = member_index;
    frame.reserved = pc;
    bind_write_marks(frame);
    // A step may run another member's tier (nested runs keep their counts).
    const auto steps = std::exchange(operation_tier_steps_, 0U);
    const auto status = tier->entry(&frame, nullptr);
    if (profile_) {
        ++profile_operation_tier_runs_;
        profile_operation_tier_steps_ += operation_tier_steps_;
    }
    operation_tier_steps_ = steps;
    if (frame.status != 0U || status != 3U) {
        auto error = std::exchange(scratch().native_exception, nullptr);
        if (error) {
            std::rethrow_exception(error);
        }
        fail(member_index, pc, "static kernel operation tier failed");
    }
    return frame.reserved;
}

Interpreter::Impl::StaticKernel::OperationTier&
Interpreter::Impl::StaticKernel::hosted_tier_slot(const OperationList& operations)
{
    auto tier = std::make_unique<OperationTier>();
    build_step_code(tier->body, operations, 2U, [](const std::uint32_t) { return false; });
    auto& candidates = hosted_tiers_by_content_[step_code_hash(tier->body)];
    for (auto* candidate : candidates) {
        if (same_step_code(candidate->body, tier->body)) {
            return *candidate;
        }
    }
    auto* slot = hosted_tier_store_.emplace_back(std::move(tier)).get();
    candidates.push_back(slot);
    return *slot;
}

Interpreter::Impl::StaticKernel::OperationTier*
Interpreter::Impl::StaticKernel::hosted_tier(ProcessState& process,
    const OperationList& operations)
{
    // Helpers are bound once build_native has run. A verified run hosts
    // its processes as any compiled run does (the verify replay covers the
    // kernel's members, not hosted processes).
    if (codegen_ == nullptr || native_helpers_.hosted_step_ops[0] == nullptr
        || operations.size() == 0U) {
        return nullptr;
    }
    auto& cold = process.cold();
    if (cold.hosted_tier != nullptr && cold.hosted_tier_list == &operations
        && cold.hosted_tier_body == operations.body_identity()
        && cold.hosted_tier_size == operations.size()) {
        return static_cast<OperationTier*>(const_cast<void*>(cold.hosted_tier));
    }
    // A design subprogram program the process runs (its list is the
    // program's own): its tier by the program's id.
    const auto* const invoked = cold.invoked_program;
    const auto subprogram = invoked != nullptr && &invoked->operations == &operations
        ? invoked->subprogram : std::nullopt;
    OperationTier* shared = subprogram && *subprogram < hosted_subprogram_tiers_.size()
        ? hosted_subprogram_tiers_[*subprogram] : nullptr;
    auto& tier = shared != nullptr ? *shared : hosted_tier_slot(operations);
    if (tier.entry == nullptr && shared == nullptr) {
        const std::array batch { operation_template(tier) };
        const auto entries = codegen_->compile(batch, native_helpers_);
        if (!entries.empty()) {
            tier.entry = entries.front();
        }
    }
    if (subprogram && shared == nullptr) {
        if (*subprogram >= hosted_subprogram_tiers_.size()) {
            hosted_subprogram_tiers_.resize(static_cast<std::size_t>(*subprogram) + 1U);
        }
        hosted_subprogram_tiers_[*subprogram] = &tier;
    }
    if (tier.entry == nullptr) {
        return nullptr;
    }
    cold.hosted_tier = &tier;
    cold.hosted_tier_list = &operations;
    cold.hosted_tier_body = operations.body_identity();
    cold.hosted_tier_size = operations.size();
    return &tier;
}

void Interpreter::Impl::StaticKernel::build_hosted_tiers()
{
    // An ahead-of-time build compiles the hosted processes' tiers with the
    // rest of the image; the simulation finds them there.
    if (codegen_ == nullptr || !codegen_->ahead_of_time()
        || native_helpers_.hosted_step_ops[0] == nullptr) {
        return;
    }
    std::vector<StaticKernelTemplate> code;
    std::vector<OperationTier*> tier_of;
    std::unordered_set<OperationTier*> queued;
    std::vector<std::uint8_t> reached(impl_.subprograms.size(), 0U);
    std::vector<SubprogramId> pending;
    const auto reach = [&](const OperationList& operations) {
        Operation expanded;
        for (std::size_t at = 0U; at < operations.size(); ++at) {
            if (const auto* invoke = operation_get_if<InvokeSubprogram>(
                    &operations.expanded_ref(at, expanded));
                invoke != nullptr && invoke->callee < reached.size()
                && impl_.subprograms[invoke->callee]
                && reached[invoke->callee] == 0U) {
                reached[invoke->callee] = 1U;
                pending.push_back(invoke->callee);
            }
        }
    };
    for (ProcessId id = 0U; id < impl_.static_kernel_hosted_process.size(); ++id) {
        if (impl_.static_kernel_hosted_process[id] == 0U) {
            continue;
        }
        const auto* state = std::as_const(impl_.processes).full_state_if_present(id);
        if (state == nullptr) {
            continue;
        }
        const auto& operations = state->program().operations();
        if (operations.size() == 0U) {
            continue;
        }
        auto& tier = hosted_tier_slot(operations);
        if (tier.entry == nullptr && queued.insert(&tier).second) {
            code.push_back(operation_template(tier));
            tier_of.push_back(&tier);
        }
        reach(operations);
    }
    // A hosted process runs a subprogram program it invokes in that
    // program's tier (run_hosted_tier: gate BF P1): every program a hosted
    // process may reach, through the programs it invokes.
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        const auto& operations = impl_.subprograms[id]->operations;
        if (operations.size() == 0U) {
            continue;
        }
        auto& tier = hosted_tier_slot(operations);
        if (tier.entry == nullptr && queued.insert(&tier).second) {
            code.push_back(operation_template(tier));
            tier_of.push_back(&tier);
        }
        reach(operations);
    }
    if (!code.empty()) {
        const auto compiled = codegen_->compile(code, native_helpers_);
        for (std::size_t at = 0U; at < compiled.size(); ++at) {
            tier_of[at]->entry = compiled[at];
        }
    }
}

bool Interpreter::Impl::StaticKernel::run_hosted_tier(ProcessState& process)
{
    StaticKernelNativeFrame frame;
    frame.arena = arena_.data();
    frame.kernel = this;
    frame.instance = &process;
    frame.writes = &write_queue();
    frame.containers = container_info_.data();
    frame.member = process.id;
    bind_write_marks(frame);
    // The process runs to its next suspension. A step that leaves the
    // operation's static successors (a disable, a fork redirect) re-enters
    // at the process's new position, in the tier of the operation list it
    // is in (a subprogram program it entered or left: gate BF P1).
    while (!process.halted) {
        const auto& operations = process.program().operations();
        if (process.pc >= operations.size()) {
            // The evaluator reports the position (Impl::execute).
            return false;
        }
        auto* tier = hosted_tier(process, operations);
        if (tier == nullptr) {
            // The evaluator continues from here.
            return false;
        }
        frame.program = &tier->body;
        frame.status = 0U;
        frame.reserved = process.pc;
        const auto status = tier->entry(&frame, nullptr);
        if (frame.status != 0U || status != 3U) {
            auto error = std::exchange(scratch().native_exception, nullptr);
            if (error) {
                std::rethrow_exception(error);
            }
            impl_.fail(process, "static kernel hosted tier failed");
        }
        if (frame.reserved == operation_tier_stop) {
            return true;
        }
        process.pc = frame.reserved;
    }
    return true;
}

void Interpreter::Impl::StaticKernel::refresh_fast_run(
    const std::uint32_t member_index)
{
    auto& fast = fast_runs_[member_index];
    const auto& member = members_[member_index];
    const auto& unit = member.native;
    const bool eligible = !trace_ && !profile_ && !verify_ && !observe_pending_
        && member.compiled
        && !member.fresh && !member.generic_mode
        && member.kind != StaticKernelMemberKind::behavioral
        && member.partition == no_slot && unit.entry != nullptr
        && member.compiled->resume_entries.empty()
        && (!unit.two_state
            || (member.registers_known && !member.two_state_off));
    fast.entry = eligible ? unit.entry : nullptr;
    fast.bindings = unit.bindings.data();
    fast.program = unit.program;
    fast.body = eligible ? const_cast<CompiledBody*>(&*member.compiled) : nullptr;
    fast.registers = fast.body != nullptr ? fast.body->registers.data() : nullptr;
    fast.two_state = unit.two_state;
}

void Interpreter::Impl::StaticKernel::finish_native(NativeUnit& unit,
    CompiledBody& body, const std::uint32_t member,
    StaticKernelNativeFrame& frame, std::uint32_t status, const bool full)
{
    const bool behavioral = !body.resume_entries.empty();
    const bool two_state = unit.two_state && !full;
    bool continued = false;
    if (two_state) {
        auto& state = members_[member];
        if (frame.status == 4U) {
            // An X or 'U' value: the full code continues at `reserved`.
            if (unit.full_entry == nullptr) {
                compile_full_template(unit.full_template);
            }
            if (unit.full_entry == nullptr) {
                fail(member, members_[member].body_begin,
                    "static kernel full code could not be compiled");
            }
            if (profile_) {
                // Where two-state code hands over (the instruction itself,
                // or the one after a guarded store).
                const auto* program = static_cast<const CompiledBody*>(unit.program);
                const auto at = frame.reserved;
                std::string key = "two-state hand-over at op=";
                key += at < program->code.size()
                    ? std::to_string(static_cast<int>(program->code[at].op)) : "end";
                if (at > 0U && at - 1U < program->code.size()) {
                    key += " after op="
                        + std::to_string(static_cast<int>(program->code[at - 1U].op));
                }
                ++profile_generic_ops_[key];
            }
            // Mostly X or 'U' inputs: two-state code only adds detours.
            if (++state.two_state_deopts >= 16U
                && 8U * state.two_state_deopts
                    >= fast_runs_[member].two_state_runs) {
                state.two_state_off = true;
            }
            frame.status = 0U;
            status = unit.full_entry(&frame, body.registers.data());
            continued = true;
        }
    }
    if (frame.status == 2U && scratch().pending_deopt) {
        if (behavioral) {
            return;
        }
        if (fused_running_) {
            // handle_deopt reads the member's registers at base 0; a fused
            // group's members sit at their concatenation bases.
            throw std::logic_error("static kernel fused dispatch group deoptimized");
        }
        const auto deopt = *scratch().pending_deopt;
        scratch().pending_deopt.reset();
        handle_deopt(frame.member, body, deopt);
        if (unit.two_state) {
            members_[member].registers_known = registers_known(body);
        }
        return;
    }
    if (continued) {
        // (A behavioral body, a program copy, is checked when it next runs:
        // its invocation reads the results first.)
        members_[member].registers_known = !behavioral && registers_known(body);
    }
    if (behavioral && status == 3U && frame.status == 0U) {
        behavioral_suspended_ = frame.reserved;
        behavioral_boundary_helper_ = frame.boundary;
        return;
    }
    if (status != 0U || frame.status != 0U) {
        auto error = std::exchange(scratch().native_exception, nullptr);
        if (error) {
            std::rethrow_exception(error);
        }
        fail(frame.member, members_[frame.member].body_begin,
            "static kernel native code failed (status " + std::to_string(status)
                + ", frame status " + std::to_string(frame.status) + ", at "
                + std::to_string(frame.reserved) + (two_state ? ", two-state" : "")
                + (continued ? ", continued in the full code" : "") + ")");
    }
}

namespace {

/// The error generated code reports through fsim_sk_fail (reason 2, a
/// deoptimization, is handled by the caller). The messages are those of the
/// reference operations (evaluate_slow_op, integer_binary_value, ...), so a
/// run reports the same text whichever tier executes the instruction.
[[nodiscard]] const char* native_fail_message(const std::uint32_t reason)
{
    if (reason >= static_kernel_detail::dyn_fail_first) {
        return static_kernel_detail::dyn_fail_message(
            static_cast<static_kernel_detail::DynFailure>(
                reason - static_kernel_detail::dyn_fail_first));
    }
    switch (reason) {
    case 3U:
        return "dynamic packed index contains an unknown or high-impedance "
               "value or is outside the declared range";
    case 4U:
        return "extract range is outside the source value";
    case 5U:
        return "VHDL integer operand contains an unknown or high-impedance value";
    case 6U:
        return "VHDL integer arithmetic overflow";
    case 7U:
        return "VHDL integer division by zero";
    case 8U:
        return "VHDL integer exponent must be nonnegative";
    case 9U:
        // The reference's text without its operand detail (it appends the
        // index and range): a prefix of it.
        return "dynamic packed index is outside the declared range";
    case 10U:
        return "invalid dynamic part-select write";
    case 11U:
        return "insert range is outside the target value";
    case 12U:
        return "static kernel write is outside its signal";
    case 13U:
        return "dynamic packed index contains an unknown or high-impedance "
               "value";
    default:
        return "branch condition is unknown or high impedance";
    }
}

// The language check of a native fail reason: the VHDL integer
// arithmetic errors (IEEE 1076-2008 9.2.6, 9.2.7, 9.2.8).
[[nodiscard]] RunTimeCheck native_fail_check(const std::uint32_t reason) noexcept
{
    return reason >= 6U && reason <= 8U ? RunTimeCheck::arithmetic
                                        : RunTimeCheck::none;
}

} // namespace

std::uint32_t Interpreter::Impl::StaticKernel::native_dyn_grow(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    StaticKernelDynamicContainer* container, const std::uint64_t needed)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    try {
        static_kernel_detail::grow_dynamic(*container, needed);
        return 0U;
    } catch (const std::bad_alloc&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_dyn_erase(
    StaticKernelNativeFrame* frame, StaticKernelDynamicContainer* container,
    const std::uint64_t at)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    static_kernel_detail::erase_dynamic_key(*container, at);
}

void Interpreter::Impl::StaticKernel::native_dyn_warn(
    StaticKernelNativeFrame* frame, const std::uint32_t /*at*/,
    const std::uint32_t reason)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::dyn);
    try {
        kernel.warn(frame->member,
            static_kernel_detail::dyn_fail_message(
                static_cast<static_kernel_detail::DynFailure>(
                    reason - static_kernel_detail::dyn_fail_first)));
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_dyn_reshape(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    StaticKernelDynamicContainer* target, const StaticKernelDynamicContainer* source)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    try {
        static_kernel_detail::reshape_dynamic(*target, *source);
        return 0U;
    } catch (const std::bad_alloc&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_str_reserve(
    StaticKernelNativeFrame* frame, const std::uint32_t at, StaticKernelString* target,
    const std::uint64_t needed)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    try {
        KernelString::of(target).reserve(needed);
        return 0U;
    } catch (const std::exception&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_str_nba(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const std::uint64_t object, const StaticKernelString* source)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_text);
    try {
        kernel.queue_string_update(frame->member, static_cast<StringObjectId>(object),
            KernelString::of(source).str());
    } catch (...) {
        (void)at;
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_string_object_load(
    StaticKernelNativeFrame* frame, const std::uint32_t at, const std::uint64_t object,
    StaticKernelString* target)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_object);
    try {
        // The reference's ReadStringObject (the member's serial place).
        KernelString::of(target)
            = kernel.impl_.string_object_storage(static_cast<StringObjectId>(object));
        return 0U;
    } catch (const std::bad_alloc&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 1U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_string_object_store(
    StaticKernelNativeFrame* frame, const std::uint32_t at, const std::uint64_t object,
    const StaticKernelString* source)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_object);
    try {
        // The reference's blocking WriteStringObject.
        kernel.store_string_object(frame->member,
            static_cast<StringObjectId>(object), KernelString::of(source).view());
        return 0U;
    } catch (const std::bad_alloc&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 1U;
    }
}

std::uint64_t Interpreter::Impl::StaticKernel::native_plusarg(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const StaticKernelString* query, StaticKernelString* selected)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::plusarg);
    try {
        // The reference's PlusArgSelect without a format query (IEEE
        // 1800-2023 21.6).
        const auto found
            = select_plusarg(kernel.impl_.plusargs, KernelString::of(query).view(), false);
        if (selected != nullptr) {
            KernelString::of(selected) = found.value_or(std::string_view { });
        }
        return found ? 1U : 0U;
    } catch (const std::bad_alloc&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 2U;
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
        return 2U;
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::native_dyn_text_reserve(
    StaticKernelNativeFrame* frame, const std::uint32_t at, std::uint64_t* slot,
    const std::uint64_t needed)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    try {
        const auto grown = static_kernel_detail::reserve_text({ slot[0], slot[1] }, needed);
        slot[0] = grown.a;
        slot[1] = grown.b;
        return 0U;
    } catch (const std::exception&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return 1U;
    }
}

std::uint64_t* Interpreter::Impl::StaticKernel::native_dyn_scratch(
    StaticKernelNativeFrame* frame, const std::uint32_t at, const std::uint64_t words)
{
    static_cast<StaticKernel*>(frame->kernel)->note_native_helper(NativeHelper::allocation);
    // Parallel lanes run members at once: each thread has its own block.
    thread_local std::vector<std::uint64_t> scratch;
    try {
        if (words > scratch.max_size()) {
            throw std::bad_alloc { };
        }
        if (scratch.size() < words) {
            scratch.resize(static_cast<std::size_t>(words));
        }
        return scratch.data();
    } catch (const std::exception&) {
        native_fail(frame, at, static_kernel_detail::dyn_fail_first
                + static_cast<std::uint32_t>(
                    static_kernel_detail::DynFailure::out_of_memory));
        return nullptr;
    }
}

void Interpreter::Impl::StaticKernel::native_dyn_stream_wide(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const std::uint64_t bits, const std::uint64_t width)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::dyn);
    try {
        // The reference's ContainerBitstream to_value text.
        kernel.fail(frame->member, kernel.members_[frame->member].body_begin + at,
            "a bit stream of " + std::to_string(bits) + " bits is wider than its "
                + std::to_string(width) + "-bit target");
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_scalar_fail(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const std::uint64_t error, const std::uint64_t fields)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::scalar_fail);
    try {
        KInst inst;
        inst.sub = static_cast<std::uint8_t>(error >> 32U);
        inst.imm_a = fields;
        kernel.fail(frame->member, kernel.members_[frame->member].body_begin + at,
            static_kernel_detail::scalar_failure_message(inst,
                static_cast<std::uint32_t>(error)));
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::record_coverage(const std::uint32_t member_index,
    const std::uint32_t pc, const CodeCoverageCounterId counter)
{
    const auto update = impl_.code_coverage_counters.record(counter);
    if (update == CodeCoverageCounterUpdate::Unavailable) {
        fail(member_index, pc, "code coverage counter service is unavailable");
    }
    if (update == CodeCoverageCounterUpdate::OutOfRange) {
        fail(member_index, pc, "code coverage counter is out of range");
    }
    if (update == CodeCoverageCounterUpdate::FirstOverflow
        && impl_.code_coverage_overflow_hook) {
        impl_.code_coverage_overflow_hook(counter);
    }
}

void Interpreter::Impl::StaticKernel::native_coverage_record(StaticKernelNativeFrame* frame,
    const std::uint32_t position, const std::uint64_t counter)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::coverage);
    try {
        kernel.record_coverage(frame->member, position,
            CodeCoverageCounterId { static_cast<std::uint32_t>(counter) });
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

std::uint64_t Interpreter::Impl::StaticKernel::native_str_method(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const std::uint64_t operation, const std::uint32_t flags,
    StaticKernelString* source, const StaticKernelString* argument, const std::uint64_t first_a,
    const std::uint64_t first_b, const std::uint64_t second_a, const std::uint64_t second_b,
    StaticKernelString* destination)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_text);
    try {
        try {
            return static_kernel_detail::execute_str_method(operation,
                static_cast<std::uint8_t>(flags), KernelString::of(source),
                argument != nullptr ? KernelString::of(argument).view() : std::string_view { },
                Word { first_a, first_b }, Word { second_a, second_b },
                destination != nullptr ? &KernelString::of(destination) : nullptr,
                kernel.time_resolution_ != 0U
                    ? kernel.time_resolution_
                    : kernel.impl_.time_format.resolution_femtoseconds);
        } catch (const std::exception& error) {
            const auto& member = kernel.members_[frame->member];
            kernel.fail(frame->member, (member.vhdl ? 0U : member.body_begin) + at,
                error.what());
        }
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
    return 0U;
}

void Interpreter::Impl::StaticKernel::native_str_radix(StaticKernelNativeFrame* frame,
    StaticKernelString* destination, const StaticKernelString* source, const std::uint32_t flags)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_text);
    try {
        KernelString::of(destination) = vhdl_logic9_radix_string(
            KernelString::of(source).view(), (flags & 1U) != 0U, (flags & 2U) != 0U);
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_str_format(StaticKernelNativeFrame* frame,
    const std::uint32_t at, const std::uint64_t* record, StaticKernelString* destination,
    const std::uint64_t* value, const void* registers, const std::uint32_t entry,
    const std::uint32_t bits, const StaticKernelString* argument, const std::uint64_t* field,
    const std::uint32_t field_bits)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::string_text);
    try {
        try {
            const auto kind = static_kernel_detail::string_format_value_kind(record);
            const auto packed = bits == 0U ? PackedLogic4 { 1, Logic4::zero }
                : registers != nullptr
                ? wide_value_at(static_cast<const Word*>(registers), entry, bits, kind)
                : static_kernel_detail::uword_value(Word { value[0], value[1] }, value[2], bits,
                      kind, value[3]);
            const auto width = field_bits == 0U ? PackedLogic4 { 1, Logic4::zero }
                : static_kernel_detail::uword_value(Word { field[0], field[1] }, field[2],
                      field_bits, static_kernel_detail::string_format_width_kind(record),
                      field[3]);
            static_kernel_detail::append_str_format(record, KernelString::of(destination),
                packed, KernelString::of(argument).view(), width, kernel.kernel_now(),
                kernel.impl_.time_format);
        } catch (const std::exception& error) {
            const auto& member = kernel.members_[frame->member];
            kernel.fail(frame->member, (member.vhdl ? 0U : member.body_begin) + at,
                error.what());
        }
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::native_fail(
    StaticKernelNativeFrame* frame, const std::uint32_t at,
    const std::uint32_t reason)
{
    auto& kernel = *static_cast<StaticKernel*>(frame->kernel);
    kernel.note_native_helper(NativeHelper::fail);
    if (reason == 2U) {
        // An operand holds 'U' where compiled code needs a known kind.
        kernel.scratch().pending_deopt = KernelDeopt { at, false };
        frame->status = 2U;
        return;
    }
    try {
        kernel.fail(frame->member,
            (kernel.members_[frame->member].vhdl ? 0U : kernel.members_[frame->member].body_begin) + at,
            native_fail_message(reason), native_fail_check(reason));
    } catch (...) {
        kernel.scratch().native_exception = std::current_exception();
        frame->status = 1U;
    }
}

void Interpreter::Impl::StaticKernel::build_native(StaticKernelCodegen& codegen)
{
    std::unordered_map<std::uint32_t, std::uint32_t> slot_of_offset;
    slot_of_offset.reserve(slots_.size());
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        slot_of_offset.emplace(slots_[slot].offset, slot);
    }
    struct Unit {
        NativeUnit* native;
        const CompiledBody* body;
        /// VHDL bodies keep their constants (Logic9 and 'U' metadata).
        bool vhdl { };
        /// The member a member unit runs (no_slot: a partition or fused
        /// group).
        std::uint32_t member { no_slot };
    };
    std::vector<Unit> units;
    for (auto& partition_state : partitions_) {
        units.push_back({ &partition_state.native, &partition_state.program, false });
    }
    for (auto& member : members_) {
        if (member.compiled && member.partition == no_slot) {
            units.push_back({ &member.native, &*member.compiled, member.vhdl,
                static_cast<std::uint32_t>(&member - members_.data()) });
        }
    }
    const auto fused_begin = units.size();
    for (auto& group : dispatch_groups_) {
        if (group.fused) {
            units.push_back({ &group.native, &group.program, false });
        }
    }
    // Canonical templates and per-unit bindings recorded ahead of time
    // (StaticKernelRuntimeSpec::native_image) replace steps 1 to 3.
    std::vector<std::uint32_t> template_of_unit(units.size(), no_slot);
    bool restored = false;
    if (restored_native_ && restored_native_->starts_with(native_magic)) {
        BodyReader reader { restored_native_->substr(
            native_magic.size()) };
        std::uint64_t template_count { };
        std::uint64_t unit_count { };
        bool valid = reader.get(template_count) && template_count <= units.size();
        std::vector<std::unique_ptr<CompiledBody>> templates;
        if (valid) {
            templates.resize(static_cast<std::size_t>(template_count));
            for (auto& code : templates) {
                code = std::make_unique<CompiledBody>();
                if (!reader.body(*code)) {
                    valid = false;
                    break;
                }
            }
        }
        std::vector<std::vector<std::uint32_t>> bindings(units.size());
        valid = valid && reader.get(unit_count) && unit_count == units.size();
        for (std::size_t unit = 0U; valid && unit < units.size(); ++unit) {
            std::uint32_t index { };
            valid = reader.get(index) && index < templates.size()
                && templates[index]->code.size() == units[unit].body->code.size()
                && reader.integers(bindings[unit]);
            template_of_unit[unit] = index;
        }
        if (valid && reader.done()) {
            templates_ = std::move(templates);
            for (std::size_t unit = 0U; unit < units.size(); ++unit) {
                units[unit].native->bindings = std::move(bindings[unit]);
                units[unit].native->program = templates_[template_of_unit[unit]].get();
            }
            restored = true;
        } else {
            std::ranges::fill(template_of_unit, no_slot);
        }
    }
    if (!restored) {
        // 1. Canonical bodies: slots, host signals, memories and marks become
        // per-unit bindings.
        struct Canonical {
            std::unique_ptr<CompiledBody> body;
            std::vector<std::uint32_t> bindings;
            std::unordered_map<std::uint64_t, std::uint32_t> binding_of;
        };
        std::vector<Canonical> canonicals(units.size());
        const auto bind_in = [](Canonical& unit_state, const std::uint64_t kind,
                                 const std::uint32_t value, const std::uint32_t first,
                                 const std::uint32_t second) {
            const auto key = (kind << 40U) | value;
            const auto [it, inserted] = unit_state.binding_of.emplace(
                key, static_cast<std::uint32_t>(unit_state.bindings.size() / 2U));
            if (inserted) {
                unit_state.bindings.push_back(first);
                unit_state.bindings.push_back(second);
            }
            return it->second;
        };
        // (Each unit's canonical body is its own: on the build's threads,
        // Q-C4-4 step 2; the grouping below stays in unit order.)
        std::vector<std::uint64_t> shape_hash(units.size());
        support::parallel_for(units.size(), [&](std::size_t, const std::size_t unit) {
            auto& state = canonicals[unit];
            canonicalize_unit(*units[unit].body, slot_of_offset, state.body,
                state.bindings, state.binding_of);
            // A toggle's counters are the instance's: each bit's rise and
            // fall counters are a binding (sub coverage_bound, z the first).
            auto& canonical = *state.body;
            for (auto& inst : canonical.code) {
                if (inst.op != KOp::coverage || (inst.sub & coverage_toggle) == 0U
                    || (inst.sub & coverage_bound) != 0U) {
                    continue;
                }
                const auto first = static_cast<std::uint32_t>(state.bindings.size() / 2U);
                for (std::uint64_t at = 0U; at < 2U * inst.imm_b; ++at) {
                    state.bindings.push_back(canonical.coverage_counters[inst.imm_a + at]);
                }
                inst.sub |= coverage_bound;
                inst.z = first;
                inst.imm_a = 0U;
            }
            canonical.coverage_counters.clear();
            shape_hash[unit] = hash_body(canonical, true);
        }, 8U);
        // Units are grouped by shape (constants and field offsets may differ)
        // and then by their exact canonical body: a 64-bit hash of the fields
        // picks the bucket and an exact comparison of the same fields decides.
        // 2. Units with the same shape share one template: the constants that
        // differ between them are loaded from their bindings (sub 1, x and y the
        // bindings of the aval and bval words as two 32-bit halves).
        {
            std::vector<std::vector<std::uint32_t>> shapes;
            std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> shapes_by_hash;
            for (std::size_t unit = 0U; unit < units.size(); ++unit) {
                const auto& body = *canonicals[unit].body;
                auto& bucket = shapes_by_hash[shape_hash[unit]];
                const auto found = std::ranges::find_if(bucket, [&](const std::uint32_t shape) {
                    return same_body(*canonicals[shapes[shape].front()].body, body, true);
                });
                if (found != bucket.end()) {
                    shapes[*found].push_back(static_cast<std::uint32_t>(unit));
                } else {
                    bucket.push_back(static_cast<std::uint32_t>(shapes.size()));
                    shapes.push_back({ static_cast<std::uint32_t>(unit) });
                }
            }
            for (const auto& group : shapes) {
                if (group.size() < 2U) {
                    continue;
                }
                const auto& first = canonicals[group.front()].body->code;
                for (std::uint32_t at = 0U; at < first.size(); ++at) {
                    if (binding_offset_field(first[at])) {
                        // Field reads (and VHDL signal assignments) at different
                        // bit offsets of the same-shaped slot take the offset
                        // from a binding: load_field sub 1 and y; load_field9
                        // and store_vhdl z, the binding plus one.
                        const bool offsets_differ = std::ranges::any_of(group,
                            [&](const std::uint32_t unit) {
                                return canonicals[unit].body->code[at].offset
                                    != first[at].offset;
                            });
                        if (offsets_differ) {
                            for (const auto unit : group) {
                                auto& state = canonicals[unit];
                                auto& inst = state.body->code[at];
                                const auto offset = bind_in(state, 7U, at, inst.offset, 0U);
                                if (inst.op == KOp::load_field) {
                                    inst.sub = 1U;
                                    inst.y = offset;
                                } else {
                                    inst.z = offset + 1U;
                                }
                                inst.offset = 0U;
                            }
                        }
                        continue;
                    }
                    if (first[at].op == KOp::coverage) {
                        // Units that update their own counters read the
                        // counter (or the toggle's first counter) from a
                        // binding (sub coverage_bound, z).
                        const bool counters_differ = std::ranges::any_of(group,
                            [&](const std::uint32_t unit) {
                                return canonicals[unit].body->code[at].imm_a
                                    != first[at].imm_a;
                            });
                        if (counters_differ) {
                            for (const auto unit : group) {
                                auto& state = canonicals[unit];
                                auto& inst = state.body->code[at];
                                inst.sub |= coverage_bound;
                                inst.z = bind_in(state, 8U, at,
                                    static_cast<std::uint32_t>(inst.imm_a), 0U);
                                inst.imm_a = 0U;
                            }
                        }
                        continue;
                    }
                    if (first[at].op != KOp::constant) {
                        continue;
                    }
                    const bool differs = std::ranges::any_of(group,
                        [&](const std::uint32_t unit) {
                            const auto& inst = canonicals[unit].body->code[at];
                            return inst.imm_a != first[at].imm_a
                                || inst.imm_b != first[at].imm_b;
                        });
                    // A VHDL template runs two-state code only without X or 'U'
                    // literals (unknown_constant), so a literal that has X bits
                    // in any unit stays an immediate there.
                    const bool unknown = std::ranges::any_of(group,
                        [&](const std::uint32_t unit) {
                            const auto& constant = canonicals[unit].body->code[at];
                            return units[unit].vhdl
                                && (constant.imm_b != 0U
                                    || constant_weak(constant.x, constant.y) != 0U);
                        });
                    if (!differs || unknown) {
                        continue;
                    }
                    for (const auto unit : group) {
                        auto& state = canonicals[unit];
                        auto& inst = state.body->code[at];
                        inst.sub = 1U;
                        inst.x = bind_in(state, 5U, at,
                            static_cast<std::uint32_t>(inst.imm_a),
                            static_cast<std::uint32_t>(inst.imm_a >> 32U));
                        inst.y = bind_in(state, 6U, at,
                            static_cast<std::uint32_t>(inst.imm_b),
                            static_cast<std::uint32_t>(inst.imm_b >> 32U));
                        inst.imm_a = 0U;
                        inst.imm_b = 0U;
                    }
                }
            }
        }
        // 3. Templates.
        std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> templates_by_hash;
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            auto& state = canonicals[unit];
            auto& bucket = templates_by_hash[hash_body(*state.body, false)];
            const auto found = std::ranges::find_if(bucket, [&](const std::uint32_t index) {
                return same_body(*templates_[index], *state.body, false);
            });
            std::uint32_t index { };
            if (found != bucket.end()) {
                index = *found;
            } else {
                index = static_cast<std::uint32_t>(templates_.size());
                bucket.push_back(index);
                templates_.push_back(std::move(state.body));
            }
            template_of_unit[unit] = index;
            units[unit].native->bindings = std::move(state.bindings);
            units[unit].native->program = templates_[index].get();
        }
    }
    if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
        // Heap bytes (capacity) of the member bodies and of the canonical
        // templates by field (REPLAN C2: one copy per body).
        const auto report = [](const char* what, const auto& bodies) {
            std::array<std::uint64_t, 8> bytes { };
            std::uint64_t count { };
            const auto of = [](const auto& values) {
                return static_cast<std::uint64_t>(values.capacity())
                    * sizeof(typename std::decay_t<decltype(values)>::value_type);
            };
            for (const CompiledBody* body : bodies) {
                if (body == nullptr) {
                    continue;
                }
                ++count;
                bytes[0] += of(body->code);
                bytes[1] += of(body->registers);
                bytes[2] += of(body->register_widths);
                bytes[3] += of(body->wide_registers) + of(body->wide_constants)
                    + of(body->wide_base);
                bytes[4] += of(body->tracked) + of(body->u_mode)
                    + of(body->u_operand_begin) + of(body->u_operands);
                bytes[5] += of(body->live_at_entry) + of(body->statement_starts)
                    + of(body->variable_stores) + of(body->container_publishes);
                bytes[6] += of(body->string_bytes) + of(body->string_operands)
                    + of(body->string_formats) + of(body->predicate_words)
                    + of(body->coverage_counters);
                bytes[7] += of(body->indices) + of(body->parts) + of(body->concat)
                    + of(body->containers) + of(body->return_targets)
                    + of(body->frame_saves) + of(body->frame_items)
                    + of(body->frame_registers) + of(body->frame_wide)
                    + of(body->resume_entries) + of(body->bound_fields);
            }
            std::cerr << "fsim-profile: static-kernel-body-bytes " << what
                      << " bodies=" << count << " code=" << bytes[0]
                      << " registers=" << bytes[1] << " widths=" << bytes[2]
                      << " wide=" << bytes[3] << " unknown_modes=" << bytes[4]
                      << " liveness=" << bytes[5] << " strings=" << bytes[6]
                      << " other=" << bytes[7] << '\n';
        };
        std::vector<const CompiledBody*> member_bodies;
        member_bodies.reserve(members_.size());
        for (const auto& member : members_) {
            member_bodies.push_back(member.compiled ? &*member.compiled : nullptr);
        }
        report("members", member_bodies);
        std::vector<const CompiledBody*> template_bodies;
        template_bodies.reserve(templates_.size());
        for (const auto& body : templates_) {
            template_bodies.push_back(body.get());
        }
        report("templates", template_bodies);
    }
    if (recorded_native_ && !restored) {
        recorded_native_->assign(native_magic);
        BodyWriter writer { *recorded_native_ };
        // FSIM_PROFILE_PHASES: the record's bytes by field.
        BodyWriter::FieldBytes fields;
        const bool profile_record = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
        if (profile_record) {
            writer.count_fields(&fields);
        }
        writer.put(templates_.size());
        for (const auto& code : templates_) {
            writer.body(*code);
        }
        if (profile_record) {
            std::cerr << "fsim-profile: static-kernel-record templates bodies_bytes="
                      << recorded_native_->size() << ' ' << fields.line() << '\n';
        }
        writer.put(units.size());
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            writer.put(template_of_unit[unit]);
            writer.integers(units[unit].native->bindings);
        }
    }
    std::vector<std::size_t> template_units(templates_.size(), 0U);
    // Partitions rerun whole whenever any of their inputs changes, so their
    // code runs far more often than a member's (which runs only when its
    // own inputs change); only heavy partition templates repay the
    // optimizing backend's compile time, heavy member templates get the
    // cheaper warm tier.
    std::vector<std::uint8_t> template_partition(templates_.size(), 0U);
    std::vector<std::uint8_t> template_program(templates_.size(), 0U);
    std::vector<std::uint8_t> template_vhdl(templates_.size(), 0U);
    std::vector<std::vector<std::uint32_t>> results;
    // Templates whose every unit is a program member specialized on
    // constant arguments (R7 S7): 1 such, 2 another unit seen.
    std::vector<std::uint8_t> template_copy(templates_.size(), 0U);
    for (std::size_t unit = 0U; unit < template_of_unit.size(); ++unit) {
        ++template_units[template_of_unit[unit]];
        template_vhdl[template_of_unit[unit]] |= units[unit].vhdl ? 1U : 0U;
        {
            const auto member = units[unit].member;
            const bool copy = unit >= partitions_.size() && unit < fused_begin
                && member != no_slot && member < members_.size()
                && members_[member].program_specialization != no_slot;
            auto& kind = template_copy[template_of_unit[unit]];
            kind = copy && kind != 2U ? 1U : 2U;
        }
        if (unit < partitions_.size() || unit >= fused_begin) {
            template_partition[template_of_unit[unit]] = 1U;
        }
    }
    // A shared subprogram program (gate BF P1) is one member that every
    // process invoking it runs: its template weighs one unit per process
    // reaching it (directly or through the programs between), as the
    // per-process copies it replaces did, not its one member's. REPLAN R7
    // S5 (12-09): rs mixed P1+b0 ran its gf_mult_school program, 540
    // callers' work, on the fast tier, 48% of the simulation.
    {
        std::vector<std::uint8_t> is_program(members_.size(), 0U);
        for (const auto program : subprogram_members_) {
            if (program < members_.size()) {
                is_program[program] = 1U;
            }
        }
        // (A program specialized on constant arguments, R7 S7.)
        for (const auto& [site, program] : specialized_callees_) {
            if (program < members_.size()) {
                is_program[program] = 1U;
            }
        }
        std::vector<std::vector<std::uint32_t>> callees(members_.size());
        // Per subprogram: the registers its invocations read after it runs
        // (post_run_reads_), whoever invokes it: a member that is not
        // compiled (its operations run on the kernel's own tier) reads its
        // callee's results from the register file too, and an invocation may
        // run any member of the subprogram (the shared one, one specialized
        // on constants or on its objects; KF-1219-13).
        std::vector<std::vector<std::uint32_t>> subprogram_reads(impl_.subprograms.size());
        Operation scratch;
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            const auto& member = members_[index];
            auto& list = callees[index];
            const auto add = [&](const Operation& operation, const std::size_t at) {
                const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                if (invoke == nullptr || invoke->callee >= subprogram_members_.size()) {
                    return;
                }
                auto callee = subprogram_members_[invoke->callee];
                if (!specialized_callees_.empty()) {
                    // (The member specialized on this invocation's constants.)
                    const auto site = at < member.origin.size() ? member.origin[at] : at;
                    if (const auto found = specialized_callees_.find(
                            (std::uint64_t { index } << 32U) | site);
                        found != specialized_callees_.end()) {
                        callee = found->second;
                    }
                }
                if (member.compiled && callee < members_.size() && callee != index) {
                    list.push_back(callee);
                }
                // What the invocation reads after the callee's run: the
                // registers it copies back and the callee's windows
                // (copy_windows makes them copies too).
                if (invoke->callee < subprogram_reads.size()) {
                    auto& reads = subprogram_reads[invoke->callee];
                    for (const auto& copy : invoke->copies) {
                        if (copy.out && copy.kind == SubprogramRegisterKind::packed) {
                            reads.push_back(copy.callee);
                        }
                    }
                }
            };
            if (member.operations_source != nullptr) {
                // Not materialized (R6: a restored member reads them on first
                // use): the process table's, an instance's invocation
                // expanded only where its shared body invokes.
                const auto& operations
                    = impl_.processes.program_view(member.process).operations();
                for (std::size_t at = 0U; at < operations.size(); ++at) {
                    if (operation_holds<InvokeSubprogram>(operations.unbound(at))) {
                        add(operations.expanded_ref(at, scratch), at);
                    }
                }
            } else {
                const auto& operations = member.operations();
                for (std::size_t at = 0U; at < operations.size(); ++at) {
                    add(operations[at], at);
                }
            }
            std::ranges::sort(list);
            const auto duplicates = std::ranges::unique(list);
            list.erase(duplicates.begin(), duplicates.end());
        }
        for (std::size_t id = 0U; id < subprogram_reads.size(); ++id) {
            auto& reads = subprogram_reads[id];
            if (impl_.subprograms[id] != nullptr) {
                for (const auto& window : impl_.subprograms[id]->windows) {
                    if (window.kind == SubprogramRegisterKind::packed) {
                        reads.push_back(window.reg);
                    }
                }
            }
            std::ranges::sort(reads);
            reads.erase(std::ranges::unique(reads).begin(), reads.end());
        }
        results.assign(members_.size(), { });
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            if (const auto id = members_[index].subprogram; id < subprogram_reads.size()) {
                results[index] = subprogram_reads[id];
            }
        }
        std::vector<std::size_t> invokers(members_.size(), 0U);
        std::vector<std::uint32_t> reached(members_.size(), no_slot);
        std::vector<std::uint32_t> pending;
        for (std::uint32_t root = 0U; root < members_.size(); ++root) {
            if (is_program[root] != 0U || callees[root].empty()) {
                continue;
            }
            // Each program this process reaches counts it once (a
            // recursive program's cycle ends at a reached one).
            pending.assign(callees[root].begin(), callees[root].end());
            while (!pending.empty()) {
                const auto program = pending.back();
                pending.pop_back();
                if (reached[program] == root) {
                    continue;
                }
                reached[program] = root;
                ++invokers[program];
                pending.insert(pending.end(), callees[program].begin(),
                    callees[program].end());
            }
        }
        for (std::size_t unit = 0U; unit < template_of_unit.size(); ++unit) {
            const auto member = units[unit].member;
            if (member != no_slot && is_program[member] != 0U && invokers[member] > 1U) {
                template_units[template_of_unit[unit]] += invokers[member] - 1U;
            }
            if (member != no_slot && is_program[member] != 0U) {
                template_program[template_of_unit[unit]] = 1U;
            }
        }
    }
    std::vector<StaticKernelTemplate> templates;
    templates.reserve(templates_.size());
    // A small program (a subprogram's code, called per activation of its
    // callers, however few call it) takes the optimizing backend up to this
    // size (FSIM_STATIC_KERNEL_HOT_PROGRAM_MAX; 0: by weight like any).
    static const std::size_t hot_program_max = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_HOT_PROGRAM_MAX");
        return text != nullptr ? static_cast<std::size_t>(std::strtoull(text, nullptr, 10))
                               : std::size_t { 0 };
    }();
    const char* threshold_text = std::getenv("FSIM_STATIC_KERNEL_HOT_THRESHOLD");
    const std::size_t hot_threshold = threshold_text != nullptr
        ? static_cast<std::size_t>(std::strtoull(threshold_text, nullptr, 10))
        : 32768U;
    // The optimizing backend's cost grows faster than a template's size: a
    // loop template larger than this stays with the fast one
    // (FSIM_STATIC_KERNEL_HOT_LOOP_MAX_SIZE).
    const char* loop_max_text = std::getenv("FSIM_STATIC_KERNEL_HOT_LOOP_MAX_SIZE");
    const std::size_t hot_loop_max_size = loop_max_text != nullptr
        ? static_cast<std::size_t>(std::strtoull(loop_max_text, nullptr, 10))
        : 4096U;
    // VHDL templates run two-state code while their registers hold known
    // values (FSIM_STATIC_KERNEL_TWO_STATE=0 keeps the full code). A literal
    // with X or 'U' bits would leave it on every run.
    const auto unknown_constant = [](const CompiledBody& body) {
        return std::ranges::any_of(body.code, [](const KInst& inst) {
            return inst.op == KOp::constant && inst.sub == 0U
                && (inst.imm_b != 0U
                    || constant_unknown(inst.offset, inst.aux) != 0U
                    || constant_weak(inst.x, inst.y) != 0U);
        });
    };
    static const bool two_state = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TWO_STATE");
        return text == nullptr || std::string_view { text } != "0";
    }();
    // FSIM_STATIC_KERNEL_TWO_STATE=2 also gives SystemVerilog templates
    // two-state code. It is off by default: SystemVerilog members commonly
    // hold X until reset, so most templates then also need their full code
    // (the throughput case compiled twice as much and ran slower).
    static const bool two_state_sv = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TWO_STATE");
        return text != nullptr && std::string_view { text } == "2";
    }();
    // A template of at least 64 instructions gets a two-state variant (a
    // second compilation) only when its instances times its estimated run
    // size reach this weight. REPLAN R7 S1f: rs_thru_tb's large process
    // bodies (one to three instances, about 1000 instructions per run)
    // compiled twice for no gain; 4096 and 16384 measured alike, mixed b0
    // 3.33 -> 3.24 s, default budget 2.68 -> 2.63 s.
    // FSIM_STATIC_KERNEL_TWO_STATE_WEIGHT overrides it (measurement).
    static const std::size_t two_state_min_weight = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TWO_STATE_WEIGHT");
        return text != nullptr ? static_cast<std::size_t>(std::strtoull(text, nullptr, 10))
                               : std::size_t { 4096 };
    }();
    for (std::size_t index = 0U; index < templates_.size(); ++index) {
        // Instances times size estimates how much run time a template
        // carries; only the heaviest get the slower optimizing backend.
        // Loops (their bodies counted per iteration) need it as partitions
        // do: the fast register allocator spills every live value around
        // each loop block.
        const auto size = templates_[index]->code.size();
        const auto run_size = estimated_run_size(*templates_[index]);
        const bool hot_loop = run_size >= 2U * size && size <= hot_loop_max_size
            && template_units[index] * run_size >= hot_threshold;
        templates.push_back({ templates_[index].get(),
            static_cast<std::uint8_t>(size < 64U ? 0U
                    : hot_loop
                        || (template_program[index] != 0U && size <= hot_program_max)
                        || (template_partition[index] != 0U
                                      && template_units[index] * size >= hot_threshold)
                    ? 2U
                    : template_units[index] * size >= hot_threshold ? 1U
                                                                    : 0U),
            template_vhdl[index] != 0U,
            two_state
                // (A VHDL body without 'U'-tracked registers, shadow_base 0,
                // too: its two-state entry checks the value planes alone,
                // registers_known and run_behavioral_code; item 2: small
                // called functions had only full code.)
                && ((template_vhdl[index] != 0U
                        // Weak elements need the full code (nothing holds
                        // their masks in two-state code).
                        && templates_[index]->weak == 0U)
                    || (two_state_sv && template_vhdl[index] == 0U))
                // A specialized program copy (R7 S7), and a behavioral body
                // that never suspends (its only resume entry is operation
                // 0, compile_behavioral), starts each activation at its
                // start with its arguments in place (run_behavioral_code
                // checks they are known); a thread resumed after a
                // suspension may hold X values the check does not see.
                && (templates_[index]->resume_entries.empty()
                    || template_copy[index] == 1U
                    || std::ranges::all_of(templates_[index]->resume_entries,
                        [](const std::uint32_t entry) { return entry == 0U; }))
                && !unknown_constant(*templates_[index])
                // Queue and heap operations have no two-state form
                // (emit_dyn).
                && std::ranges::none_of(templates_[index]->code,
                    [](const KInst& inst) { return inst.op == KOp::dyn; })
                // A subprogram's body (a program copy or shared program)
                // runs once per call, which its instances do not count
                // (closure item 2, owner Q-ITEM2-1: UVVM's pos_of_leftmost
                // scan, one instance, 150 M characters: 30.8 G -> 18.2 G
                // instructions; cr_fc first run and RSS unchanged with every
                // template given one).
                && (size < 64U || template_units[index] * run_size >= two_state_min_weight
                    || template_copy[index] == 1U || template_program[index] != 0U) });
    }
    continuations_.assign(templates.size(), { });
    for (std::size_t index = 0U; index < templates.size(); ++index) {
        if (templates[index].two_state) {
            templates[index].resume_points = &continuations_[index];
        }
    }
    // The registers read after a template's runs (run-local registers,
    // closure item 2): a program member's invocations read their results,
    // anything else may read a member's variables (VHPI) between its
    // activations. A partition or group unit has none. The update commit
    // reads the result of a resolution function, a port conversion or a
    // driving value from its program's output register (run_resolver, IEEE
    // 1076-2019 14.7.3.2; KF-1219-12).
    std::vector<std::vector<std::uint32_t>> resolver_outputs(members_.size());
    {
        const auto output_of = [&](const ProcessId process, const RegisterId output) {
            if (const auto found = resolver_members_.find(process);
                found != resolver_members_.end()
                && found->second < resolver_outputs.size()) {
                resolver_outputs[found->second].push_back(output);
            }
        };
        for (const auto& [signal, resolver] : impl_.vhdl_resolvers) {
            static_cast<void>(signal);
            output_of(resolver.process, resolver.output);
            for (const auto& variant : resolver.variants) {
                output_of(variant.process, variant.output);
            }
            if (resolver.driving_resolver) {
                output_of(resolver.driving_resolver->process,
                    resolver.driving_resolver->output);
            }
        }
        for (const auto& [signal, drivers] : impl_.vhdl_conversion_drivers) {
            static_cast<void>(signal);
            for (const auto& driver : drivers) {
                output_of(driver.program, driver.output);
            }
        }
        // (The kernel took these out of the host's tables.)
        for (const auto& wire : wires_) {
            output_of(wire.convert, wire.convert_output);
        }
        for (const auto& [slot, program] : split_programs_) {
            static_cast<void>(slot);
            output_of(program.process, program.output);
        }
    }
    post_run_reads_.assign(templates.size(), { });
    for (std::size_t unit = 0U; unit < template_of_unit.size(); ++unit) {
        auto& reads = post_run_reads_[template_of_unit[unit]];
        const auto member = units[unit].member;
        if (member != no_slot && member < resolver_outputs.size()) {
            reads.insert(reads.end(), resolver_outputs[member].begin(),
                resolver_outputs[member].end());
        }
        if (member != no_slot && member < results.size()
            && members_[member].subprogram != no_slot) {
            reads.insert(reads.end(), results[member].begin(), results[member].end());
        } else if (member != no_slot) {
            for (const auto reg : templates_[template_of_unit[unit]]->variable_stores) {
                if (reg != no_variable_store) {
                    reads.push_back(reg);
                }
            }
        }
    }
    for (std::size_t index = 0U; index < templates.size(); ++index) {
        auto& reads = post_run_reads_[index];
        std::ranges::sort(reads);
        reads.erase(std::ranges::unique(reads).begin(), reads.end());
        templates[index].post_run_reads = &reads;
    }
    template_codes_ = templates;
    StaticKernelNativeHelpers helpers;
    set_instruction_helpers(helpers);
    helpers.notify = &StaticKernel::native_notify;
    helpers.notify_field = &StaticKernel::native_notify_field;
    helpers.member_due = &StaticKernel::native_member_due;
    helpers.variable_store = &StaticKernel::native_variable_store;
    helpers.flush_writes = &StaticKernel::native_flush_writes;
    helpers.container_publish = &StaticKernel::native_container_publish;
    helpers.fail = &StaticKernel::native_fail;
    if (std::getenv("FSIM_STATIC_KERNEL_PERF_MAP") != nullptr) {
        std::vector<std::size_t> units_of(templates_.size(), 0U);
        std::vector<std::string> example(templates_.size());
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            const auto index = template_of_unit[unit];
            if (units_of[index]++ == 0U) {
                for (std::uint32_t member = 0U; member < members_.size(); ++member) {
                    if (&members_[member].native == units[unit].native) {
                        example[index]
                            = impl_.processes.program_view(members_[member].process).name();
                        // (A program's: the first statement it has a source
                        // for, so a hot template can be named.)
                        const auto& operations = std::as_const(members_[member]).operations();
                        for (std::uint32_t at = 0U; at < operations.size() && at < 4096U; ++at) {
                            if (const auto where = statement_source(operations, at)) {
                                example[index] += " source=" + where->path.str()
                                    + ":" + std::to_string(where->line);
                                break;
                            }
                        }
                    }
                }
            }
        }
        for (std::size_t index = 0U; index < templates_.size(); ++index) {
            std::cerr << "fsim-kernel-template: " << index << " units="
                      << units_of[index] << " insts=" << templates_[index]->code.size()
                      << " run=" << estimated_run_size(*templates_[index])
                      << " tier=" << static_cast<unsigned>(templates[index].tier)
                      << " example=" << example[index] << '\n';
        }
    }
    // Diagnostic: FSIM_KERNEL_DIFF_TEMPLATES=A,B lists the instructions in
    // which two templates differ (what kept them from sharing a shape).
    if (const char* pair = std::getenv("FSIM_KERNEL_DIFF_TEMPLATES")) {
        char* rest = nullptr;
        const auto left_index = std::strtoull(pair, &rest, 10);
        const auto right_index = rest != nullptr && *rest == ','
            ? std::strtoull(rest + 1, nullptr, 10) : left_index;
        if (left_index < templates_.size() && right_index < templates_.size()) {
            const auto& left = *templates_[left_index];
            const auto& right = *templates_[right_index];
            std::cerr << "fsim-kernel-diff: sizes " << left.code.size() << ' '
                      << right.code.size() << " registers " << left.registers.size()
                      << ' ' << right.registers.size() << " indices "
                      << left.indices.size() << ' ' << right.indices.size()
                      << " parts " << left.parts.size() << ' ' << right.parts.size()
                      << " wide " << left.wide_constants.size() << ' '
                      << right.wide_constants.size() << '\n';
            // The side tables a template's key also covers.
            const auto table = [&](const char* name, const auto& a, const auto& b) {
                if (a != b) {
                    std::cerr << "fsim-kernel-diff: " << name << " differ (sizes "
                              << a.size() << ' ' << b.size() << ")\n";
                }
            };
            table("register_widths", left.register_widths, right.register_widths);
            table("return_targets", left.return_targets, right.return_targets);
            table("tracked", left.tracked, right.tracked);
            table("u_mode", left.u_mode, right.u_mode);
            table("u_operands", left.u_operands, right.u_operands);
            table("wide_base", left.wide_base, right.wide_base);
            table("resume_entries", left.resume_entries, right.resume_entries);
            if (left.entry != right.entry || left.shadow_base != right.shadow_base
                || left.call_stack_base != right.call_stack_base) {
                std::cerr << "fsim-kernel-diff: entry/shadow/call-stack differ\n";
            }
            std::size_t shown = 0U;
            for (std::size_t at = 0U; at < std::min(left.code.size(), right.code.size())
                 && shown < 40U;
                 ++at) {
                const auto& x = left.code[at];
                const auto& y = right.code[at];
                if (x.op == y.op && x.sub == y.sub && x.flags == y.flags
                    && x.width == y.width && x.d == y.d && x.x == y.x && x.y == y.y
                    && x.z == y.z && x.offset == y.offset && x.aux == y.aux
                    && x.imm_a == y.imm_a && x.imm_b == y.imm_b) {
                    continue;
                }
                ++shown;
                std::cerr << "fsim-kernel-diff: at " << at << " op "
                          << static_cast<int>(x.op) << '/' << static_cast<int>(y.op)
                          << " sub " << int(x.sub) << '/' << int(y.sub) << " d " << x.d
                          << '/' << y.d << " x " << x.x << '/' << y.x << " y " << x.y
                          << '/' << y.y << " z " << x.z << '/' << y.z << " off "
                          << x.offset << '/' << y.offset << " w " << x.width << '/'
                          << y.width << " aux " << x.aux << '/' << y.aux << " imm "
                          << x.imm_a << '/' << y.imm_a << ' ' << x.imm_b << '/'
                          << y.imm_b << " flags " << int(x.flags) << '/'
                          << int(y.flags) << '\n';
            }
        }
    }
    // Cold member templates are compiled when they first run, so members
    // that never run cost nothing (FSIM_STATIC_KERNEL_LAZY_RUNS: the run
    // that compiles them, and the factor on a behavioral template's work
    // threshold, note_lazy_work; 0 compiles everything now).
    static const std::uint32_t lazy_threshold = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_LAZY_RUNS");
        return text != nullptr
            ? static_cast<std::uint32_t>(std::strtoul(text, nullptr, 10))
            : 1U;
    }();
    // An ahead-of-time build compiles every template now; code built ahead
    // of time is used from the start.
    const bool ahead_of_time = codegen.ahead_of_time();
    lazy_threshold_ = ahead_of_time ? 0U : lazy_threshold;
    native_helpers_ = helpers;
    // A small template an earlier run tiered up (install_lazy_templates)
    // links its optimizing-backend code when the cache has it: its tier-2
    // form is looked up with the rest, in one call (the generator and the
    // loader take the list as the kernel's templates: the warm manifest).
    std::vector<StaticKernelTemplate> looked_up;
    std::vector<std::size_t> upgraded_of;
    if (!ahead_of_time && tier_up_max_size() != 0U) {
        looked_up = templates;
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto size = templates[index].body->code.size();
            if (templates[index].tier < 2U && !templates[index].two_state && size >= 64U
                && size <= tier_up_max_size()) {
                looked_up.push_back(templates[index]);
                looked_up.back().tier = 2U;
                upgraded_of.push_back(index);
            }
        }
    }
    auto built = ahead_of_time
        ? std::vector<StaticKernelNativeEntry>(templates.size(), nullptr)
        : codegen.available(looked_up.empty() ? templates : looked_up, helpers);
    if (!looked_up.empty()) {
        for (std::size_t at = 0U; at < upgraded_of.size()
             && templates.size() + at < built.size(); ++at) {
            if (const auto found = built[templates.size() + at]; found != nullptr) {
                built[upgraded_of[at]] = found;
                templates[upgraded_of[at]].tier = 2U;
            }
        }
        built.resize(templates.size());
    }
    // Per template, the templates of the programs its members' code calls
    // (lean invocations, which generated code calls directly: REPLAN C1
    // B1). A template is compiled with its callers' code (eager with an
    // eager caller, in a lazy caller's batch), so caller code finds its
    // callees' code from its first call.
    std::vector<std::vector<std::uint32_t>> callees_of(templates.size());
    {
        std::vector<std::uint32_t> unit_of_member(members_.size(), no_slot);
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            if (units[unit].member != no_slot) {
                unit_of_member[units[unit].member] = static_cast<std::uint32_t>(unit);
            }
        }
        Operation call_scratch;
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            const auto caller = units[unit].member;
            const auto from = template_of_unit[unit];
            if (caller == no_slot || from == no_slot || from >= templates.size()) {
                continue;
            }
            // Read in place: a restored member's operations stay
            // unmaterialized (R6), only its program-call sites are expanded.
            const auto& caller_member = members_[caller];
            const auto* const in_place = caller_member.operations_source != nullptr
                ? &caller_member.operations_source->processes
                       .program_view(caller_member.process).operations()
                : nullptr;
            const auto caller_operations = in_place != nullptr
                ? in_place->size() : caller_member.operations().size();
            for (const auto& inst : units[unit].body->code) {
                if (inst.op != KOp::generic || inst.aux != generic_program_call
                    || inst.x >= caller_operations) {
                    continue;
                }
                const auto& operation = in_place != nullptr
                    ? in_place->expanded_ref(inst.x, call_scratch)
                    : caller_member.operations()[inst.x];
                const auto* op = operation_get_if<InvokeSubprogram>(&operation);
                if (op == nullptr) {
                    continue;
                }
                const auto& site = lean_invocation(caller, inst.x, *op);
                if (!site.lean || site.callee >= members_.size()
                    || unit_of_member[site.callee] == no_slot) {
                    continue;
                }
                const auto to = template_of_unit[unit_of_member[site.callee]];
                if (to != no_slot && to != from
                    && std::ranges::find(callees_of[from], to) == callees_of[from].end()) {
                    callees_of[from].push_back(to);
                }
            }
        }
    }
    std::vector<StaticKernelTemplate> eager;
    std::vector<std::size_t> eager_of;
    std::vector<std::uint32_t> lazy_of(templates.size(), no_slot);
    std::vector<std::uint8_t> must_compile(templates.size(), 0U);
    {
        // Eager callers' callees, transitively (decided below as the
        // other templates: built ahead of time, partitions and tiers).
        std::vector<std::uint32_t> work;
        const auto eager_now = [&](const std::size_t index) {
            const bool behavioral = !templates_[index]->resume_entries.empty();
            static const bool lazy_behavioral_now = [] {
                const char* text = std::getenv("FSIM_STATIC_KERNEL_LAZY_BEHAVIORAL");
                return text == nullptr || std::string_view { text } != "0";
            }();
            return built[index] == nullptr
                && !(lazy_threshold_ != 0U && template_partition[index] == 0U
                    && (behavioral ? lazy_behavioral_now : templates[index].tier == 0U));
        };
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            if (eager_now(index) || built[index] != nullptr) {
                work.push_back(static_cast<std::uint32_t>(index));
            }
        }
        while (!work.empty()) {
            const auto from = work.back();
            work.pop_back();
            for (const auto to : callees_of[from]) {
                if (built[to] == nullptr && must_compile[to] == 0U && !eager_now(to)) {
                    must_compile[to] = 1U;
                    work.push_back(to);
                }
            }
        }
    }
    for (std::size_t index = 0U; index < templates.size(); ++index) {
        if (built[index] != nullptr) {
            continue;
        }
        // Behavioral templates (with resume entries) count interpreted
        // work instead of runs (note_lazy_work), whatever their tier: their
        // size says nothing about how much of them runs (a large VVC thread
        // spends most of its run in a few loops);
        // FSIM_STATIC_KERNEL_LAZY_BEHAVIORAL=0 compiles them now.
        static const bool lazy_behavioral = [] {
            const char* text = std::getenv("FSIM_STATIC_KERNEL_LAZY_BEHAVIORAL");
            return text == nullptr || std::string_view { text } != "0";
        }();
        const bool behavioral = !templates_[index]->resume_entries.empty();
        if (lazy_threshold_ != 0U && template_partition[index] == 0U && must_compile[index] == 0U
            && (behavioral ? lazy_behavioral : templates[index].tier == 0U)) {
            lazy_of[index] = static_cast<std::uint32_t>(lazy_templates_.size());
            lazy_templates_.push_back({ templates[index], { }, 0U });
            continue;
        }
        eager_of.push_back(index);
        eager.push_back(templates[index]);
    }
    lazy_callees_.assign(lazy_templates_.size(), { });
    lazy_due_.assign(lazy_templates_.size(), 0U);
    for (std::size_t index = 0U; index < templates.size(); ++index) {
        if (lazy_of[index] == no_slot) {
            continue;
        }
        for (const auto to : callees_of[index]) {
            if (lazy_of[to] != no_slot) {
                lazy_callees_[lazy_of[index]].push_back(lazy_of[to]);
            }
        }
    }
    std::vector<StaticKernelNativeEntry> entries = built;
    if (!eager.empty()) {
        const auto compiled = codegen.compile(eager, helpers);
        generator_loaded_ = true;
        for (std::size_t at = 0U; at < compiled.size(); ++at) {
            entries[eager_of[at]] = compiled[at];
        }
    }
    std::vector<std::uint32_t> full_of(templates.size(), no_slot);
    std::vector<StaticKernelTemplate> full_code;
    for (std::size_t index = 0U; index < templates.size(); ++index) {
        if (templates[index].two_state) {
            full_of[index] = static_cast<std::uint32_t>(full_templates_.size());
            auto code = templates[index];
            code.two_state = false;
            full_templates_.push_back({ code, { }, 0U });
            full_code.push_back(code);
        }
    }
    if (ahead_of_time && !full_code.empty()) {
        // Full code continues two-state code that leaves at one of its
        // resume points, known now that the two-state code is compiled.
        static_cast<void>(codegen.compile(full_code, helpers));
    }
    if (ahead_of_time) {
        // Members without compiled bodies run their operation tier; later
        // runs find it with the rest of the code built now. Instances of one
        // design unit share it. A compiled VHDL member continues in its tier
        // only after a deoptimization (Logic9 values its full code does not
        // represent), which is rare, so that tier is compiled when first
        // needed (operation_tier).
        std::vector<StaticKernelTemplate> tier_code;
        std::vector<OperationTier*> tier_of;
        std::unordered_set<OperationTier*> queued;
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            const auto& member = members_[index];
            if (member.compiled || member.partition != no_slot
                || member.operation_count() == 0U) {
                continue;
            }
            const bool thread = member.kind == StaticKernelMemberKind::behavioral;
            auto& tier = operation_tier_slot(index, thread);
            if (queued.insert(&tier).second) {
                tier_code.push_back(operation_template(tier));
                tier_of.push_back(&tier);
            }
        }
        if (!tier_code.empty()) {
            const auto compiled = codegen.compile(tier_code, helpers);
            for (std::size_t at = 0U; at < compiled.size(); ++at) {
                tier_of[at]->entry = compiled[at];
            }
        }
    }

    for (std::size_t unit = 0U; unit < units.size(); ++unit) {
        const auto index = template_of_unit[unit];
        units[unit].native->two_state = templates[index].two_state;
        if (full_of[index] != no_slot) {
            units[unit].native->full_template = full_of[index];
            full_templates_[full_of[index]].units.push_back(units[unit].native);
        }
        if (entries[index] != nullptr) {
            units[unit].native->entry = entries[index];
            ++native_units_;
        } else if (lazy_of[index] != no_slot) {
            units[unit].native->lazy_template = lazy_of[index];
            lazy_templates_[lazy_of[index]].units.push_back(units[unit].native);
        }
    }
    // The canonical templates' register values are never read: generated
    // code runs on each unit's own register file and the generator takes
    // only their count (REPLAN C2: one copy per body). canonicalize_unit
    // copies none; a template restored with values (an older canonical
    // image) drops them here, before the background compiler sees it.
    for (auto& body : templates_) {
        if (!body->registers.empty()) {
            body->template_register_count = static_cast<std::uint32_t>(body->registers.size());
            RegisterFile {}.swap(body->registers);
        }
        std::vector<PackedLogic4> {}.swap(body->wide_registers);
    }
    // A program member specialized on constant arguments (REPLAN R7 S7) is
    // made for its invocations' weight (add_program_specializations): its
    // template is due now, compiled on the background compiler while the
    // rest starts, instead of after its interpreted work.
    constexpr bool early_copies = true;
    if (early_copies && !ahead_of_time) {
        std::vector<std::uint8_t> due(lazy_templates_.size(), 0U);
        for (std::size_t unit = 0U; unit < units.size(); ++unit) {
            const auto lazy = units[unit].native->lazy_template;
            if (lazy != no_slot && lazy < due.size() && units[unit].member != no_slot
                && members_[units[unit].member].program_specialization != no_slot
                && due[lazy] == 0U) {
                due[lazy] = 1U;
                queue_lazy_template(lazy);
            }
        }
        if (!lazy_pending_.empty()) {
            request_lazy_templates();
        }
    }
    // The writers of objects observed before the build report each write.
    if (dynamic_observed_) {
        observe_units();
    }
}

void Interpreter::Impl::StaticKernel::respecialize_silent(
    const std::vector<std::uint8_t>& unsilenced)
{
    const auto unsilenced_slot = [&](const std::uint32_t info) {
        const auto slot = info & ~partition_tag;
        return slot < unsilenced.size() && unsilenced[slot] != 0U;
    };
    std::vector<NativeUnit*> units;
    for (auto& partition_state : partitions_) {
        units.push_back(&partition_state.native);
    }
    for (auto& member : members_) {
        if (member.compiled && member.partition == no_slot) {
            units.push_back(&member.native);
        }
    }
    for (auto& group : dispatch_groups_) {
        if (group.fused) {
            units.push_back(&group.native);
        }
    }
    std::unordered_map<const CompiledBody*, std::uint32_t> template_of;
    for (std::uint32_t index = 0U; index < templates_.size(); ++index) {
        template_of.emplace(templates_[index].get(), index);
    }
    // Units of one template whose plain stores to these slots are the same
    // instructions share one new template.
    std::map<std::pair<const CompiledBody*, std::vector<std::uint32_t>>, std::size_t>
        copy_of;
    std::vector<StaticKernelTemplate> batch;
    std::vector<std::vector<NativeUnit*>> batch_units;
    for (auto* unit : units) {
        if (unit->program == nullptr) {
            continue;
        }
        // The stores that are not plain test the slot's silent bit in its
        // binding as they run.
        std::vector<std::uint32_t> plain;
        const auto& code = unit->program->code;
        for (std::uint32_t at = 0U; at < code.size(); ++at) {
            visit_slot_operands(code[at], [&](const std::uint32_t binding, bool) {
                auto& info = unit->bindings[2U * binding + 1U];
                if (unsilenced_slot(info)) {
                    info &= ~partition_tag;
                }
            });
            if (code[at].op == KOp::store_slot && code[at].sub == 0U
                && code[at].aux != 0U
                && unsilenced_slot(unit->bindings[2U * code[at].d + 1U])) {
                plain.push_back(at);
            }
        }
        // A unit without code (it failed to compile) runs the kernel's own
        // instructions, which test Slot::silent.
        if (plain.empty() || (unit->entry == nullptr && unit->lazy_template == no_slot)) {
            continue;
        }
        const auto [it, inserted] = copy_of.try_emplace(
            std::pair { unit->program, plain }, batch.size());
        if (inserted) {
            auto body = std::make_unique<CompiledBody>(*unit->program);
            for (const auto at : plain) {
                body->code[at].aux = 0U;
            }
            // Full-semantics code: valid for any register values, so the
            // two-state code's continuations are not needed.
            auto derived = template_codes_[template_of.at(unit->program)];
            derived.body = body.get();
            derived.two_state = false;
            derived.resume_points = nullptr;
            templates_.push_back(std::move(body));
            template_codes_.push_back(derived);
            batch.push_back(derived);
            batch_units.emplace_back();
        }
        batch_units[it->second].push_back(unit);
    }
    if (batch.empty()) {
        return;
    }
    const auto entries = codegen_ != nullptr
        ? codegen_->compile(batch, native_helpers_)
        : std::vector<StaticKernelNativeEntry>(batch.size(), nullptr);
    for (std::size_t index = 0U; index < batch.size(); ++index) {
        for (auto* unit : batch_units[index]) {
            if (unit->lazy_template != no_slot) {
                std::erase(lazy_templates_[unit->lazy_template].units, unit);
                unit->lazy_template = no_slot;
            }
            if (unit->entry == nullptr && entries[index] != nullptr) {
                ++native_units_;
            }
            if (unit->full_template != no_slot) {
                std::erase(full_templates_[unit->full_template].units, unit);
                unit->full_template = no_slot;
            }
            unit->program = batch[index].body;
            unit->two_state = false;
            unit->full_entry = nullptr;
            unit->entry = entries[index];
            invalidate_program_sites();
        }
    }
    // A member's fast run holds its unit's entry and program.
    for (std::uint32_t member = 0U; member < members_.size(); ++member) {
        if (member < fast_runs_.size() && members_[member].compiled
            && members_[member].partition == no_slot) {
            refresh_fast_run(member);
        }
    }
}

void Interpreter::Impl::StaticKernel::canonicalize_unit(const CompiledBody& instance,
    const std::unordered_map<std::uint32_t, std::uint32_t>& slot_of_offset,
    std::unique_ptr<CompiledBody>& body, std::vector<std::uint32_t>& bindings,
    std::unordered_map<std::uint64_t, std::uint32_t>& binding_of) const
{
    {
        // A canonical body is compared and compiled by its shape, never run
        // on its own registers: it is copied without the register values
        // (REPLAN C2: one copy per body; at their peak, cr_fc's template
        // copies held 97 MB of them), keeping their count. The values move
        // out of the instance for the copy and back (no allocation); every
        // instance is a kernel-owned, non-const body.
        auto& source = const_cast<CompiledBody&>(instance);
        auto registers = std::move(source.registers);
        auto wide_registers = std::move(source.wide_registers);
        struct Restore {
            CompiledBody& source;
            RegisterFile& registers;
            std::vector<PackedLogic4>& wide_registers;
            ~Restore()
            {
                source.registers = std::move(registers);
                source.wide_registers = std::move(wide_registers);
            }
        } restore { source, registers, wide_registers };
        source.registers.clear();
        source.wide_registers.clear();
        body = std::make_unique<CompiledBody>(source);
        body->template_register_count = static_cast<std::uint32_t>(
            registers.empty() ? instance.template_register_count : registers.size());
    }
    const auto bind = [&](const std::uint64_t kind, const std::uint32_t value,
                          const std::uint32_t first, const std::uint32_t second) {
        const auto key = (kind << 40U) | value;
        const auto [it, inserted] = binding_of.emplace(
            key, static_cast<std::uint32_t>(bindings.size() / 2U));
        if (inserted) {
            bindings.push_back(first);
            bindings.push_back(second);
        }
        return it->second;
    };
    const auto bind_slot = [&](const std::uint32_t slot) {
        return bind(1U, slot, slots_[slot].offset,
            slot | (slots_[slot].silent ? partition_tag : 0U));
    };
    // A contextual program's slot k (a bound field, REPLAN R3 step 4a-2)
    // is binding k: each activation writes its actual's location there
    // (install_native_binding), so the slots take the first bindings.
    const auto& bound = instance.bound_fields;
    if (!bound.empty()) {
        if (!bindings.empty()) {
            throw std::logic_error(
                "contextual program bindings must come first in its unit");
        }
        for (std::uint32_t slot = 0U; slot < instance.bound_slot_count; ++slot) {
            bind(5U, slot, 0U, 0U);
        }
    }
    for (std::size_t at = 0U; at < body->code.size(); ++at) {
        auto& inst = body->code[at];
        const std::uint8_t mask = bound.empty() ? 0U : bound[at];
        // A silent slot's store is plain in the template (aux 1): part
        // of its shape, so units whose slot is not silent get their
        // own template (and a watched one, respecialize_silent).
        if (inst.op == KOp::store_slot && inst.sub == 0U
            && (mask & bound_field_d) == 0U && slots_[inst.d].silent) {
            inst.aux = 1U;
        }
        visit_slot_operands(inst, [&](std::uint32_t& field, const bool offset) {
            const bool is_bound = &field == &inst.d ? (mask & bound_field_d) != 0U
                                                    : (mask & bound_field_x) != 0U;
            if (!is_bound) {
                field = bind_slot(offset ? slot_of_offset.at(field) : field);
            }
        });
        switch (inst.op) {
        case KOp::load_host:
            inst.x = bind(2U, inst.x, inst.x, 0U);
            break;
        case KOp::wide_load:
            if (inst.sub == 3U) {
                inst.x = bind(2U, inst.x, inst.x, 0U);
            }
            break;
        case KOp::store_host:
            inst.d = bind(2U, inst.d, inst.d, 0U);
            break;
        case KOp::wide_store:
            if (inst.sub == 3U) {
                inst.d = bind(2U, inst.d, inst.d, 0U);
            }
            break;
        case KOp::mem_read:
            inst.x = bind(3U, inst.x, inst.x, 0U);
            break;
        case KOp::mem_write:
            inst.d = bind(3U, inst.d, inst.d, 0U);
            break;
        case KOp::mem_copy:
            inst.d = bind(3U, inst.d, inst.d, 0U);
            inst.x = bind(3U, inst.x, inst.x, 0U);
            break;
        case KOp::dyn:
            inst.aux = bind(3U, inst.aux, inst.aux, 0U);
            if (inst.z != no_container) {
                inst.z = bind(3U, inst.z, inst.z, 0U);
            }
            if (dyn_third_container(static_cast<DynOp>(inst.sub))) {
                inst.y = bind(3U, inst.y, inst.y, 0U);
            }
            break;
        case KOp::str:
            inst.aux = bind(3U, inst.aux, inst.aux, 0U);
            break;
        case KOp::shaped:
            // Its arrays (aux; a copy's source z), whose headers generated
            // code reads (dyn_header).
            if ((inst.flags & shaped_inline) != 0U) {
                inst.aux = bind(3U, inst.aux, inst.aux, 0U);
                if (inst.z != no_container) {
                    inst.z = bind(3U, inst.z, inst.z, 0U);
                }
            }
            break;
        case KOp::mark:
            inst.x = bind(4U, inst.x, inst.x, 0U);
            break;
        default:
            break;
        }
    }
}

void Interpreter::Impl::StaticKernel::detach_native_unit(NativeUnit& unit)
{
    invalidate_program_sites();
    if (unit.lazy_template != no_slot) {
        std::erase(lazy_templates_[unit.lazy_template].units, &unit);
        unit.lazy_template = no_slot;
    }
    if (unit.full_template != no_slot) {
        std::erase(full_templates_[unit.full_template].units, &unit);
        unit.full_template = no_slot;
    }
    unit.full_entry = nullptr;
}

void Interpreter::Impl::StaticKernel::rebuild_unit_lists()
{
    for (auto& lazy : lazy_templates_) {
        lazy.units.clear();
    }
    for (auto& full : full_templates_) {
        full.units.clear();
    }
    const auto add = [&](NativeUnit& unit) {
        if (unit.lazy_template != no_slot) {
            lazy_templates_[unit.lazy_template].units.push_back(&unit);
        }
        if (unit.full_template != no_slot) {
            full_templates_[unit.full_template].units.push_back(&unit);
        }
    };
    for (auto& state : partitions_) {
        add(state.native);
    }
    for (auto& member : members_) {
        add(member.native);
    }
    for (auto& group : dispatch_groups_) {
        add(group.native);
    }
}

void Interpreter::Impl::StaticKernel::bind_native_unit(NativeUnit& unit,
    std::unique_ptr<CompiledBody> canonical, std::vector<std::uint32_t> bindings,
    const bool partition_like, bool observed, const StaticKernelTemplate* const source,
    std::vector<DeferredUnit>* const deferred)
{
    detach_native_unit(unit);
    unit.bindings = std::move(bindings);
    unit.entry = nullptr;
    unit.two_state = false;
    unit.program = nullptr;
    unit.observed = observed;
    if (codegen_ == nullptr || template_codes_.size() != templates_.size()) {
        // No native code (FSIM_STATIC_KERNEL_GENERIC): the unit runs its
        // kernel bytecode.
        return;
    }
    std::uint32_t index = no_slot;
    for (std::uint32_t at = 0U; at < templates_.size(); ++at) {
        if (template_codes_[at].observer_hooks == observed
            && (source == nullptr || template_codes_[at].vhdl == source->vhdl)
            && same_body(*templates_[at], *canonical, false)) {
            index = at;
            break;
        }
    }
    if (index == no_slot) {
        index = static_cast<std::uint32_t>(templates_.size());
        templates_.push_back(std::move(canonical));
        const auto size = templates_.back()->code.size();
        StaticKernelTemplate code;
        code.body = templates_.back().get();
        code.tier = static_cast<std::uint8_t>(
            size < 64U ? 0U : partition_like ? 2U : 1U);
        if (source != nullptr) {
            // The same code but for the hooks: the source's tier and VHDL
            // prologue.
            code.tier = source->tier;
            code.vhdl = source->vhdl;
        }
        code.observer_hooks = observed;
        template_codes_.push_back(code);
    }
    unit.program = templates_[index].get();
    // A unit of that template that has its code (or compiles it when it
    // first runs) shares it.
    NativeUnit* donor = nullptr;
    const auto find = [&](NativeUnit& other) {
        if (donor == nullptr && &other != &unit && other.program == unit.program
            && (other.entry != nullptr || other.lazy_template != no_slot)) {
            donor = &other;
        }
    };
    for (auto& state : partitions_) {
        find(state.native);
    }
    for (auto& member : members_) {
        find(member.native);
    }
    for (auto& group : dispatch_groups_) {
        find(group.native);
    }
    if (donor != nullptr) {
        unit.entry = donor->entry;
        unit.two_state = donor->two_state;
        unit.full_entry = donor->full_entry;
        unit.lazy_template = donor->lazy_template;
        unit.full_template = donor->full_template;
        if (unit.lazy_template != no_slot) {
            lazy_templates_[unit.lazy_template].units.push_back(&unit);
        }
        if (unit.full_template != no_slot) {
            full_templates_[unit.full_template].units.push_back(&unit);
        }
        if (unit.entry != nullptr) {
            ++native_units_;
        }
        return;
    }
    if (deferred != nullptr) {
        // Compiled with the other deferred units (compile_deferred_units).
        deferred->push_back({ &unit, index });
        return;
    }
    // Full-semantics code, valid for any register values.
    auto code = template_codes_[index];
    code.two_state = false;
    code.resume_points = nullptr;
    const auto entries = codegen_->compile(
        std::span<const StaticKernelTemplate> { &code, 1U }, native_helpers_);
    if (!entries.empty() && entries.front() != nullptr) {
        unit.entry = entries.front();
        ++native_units_;
    }
}

void Interpreter::Impl::StaticKernel::compile_deferred_units(
    const std::vector<DeferredUnit>& deferred)
{
    if (deferred.empty()) {
        return;
    }
    // Full-semantics code, valid for any register values, once per
    // template.
    std::vector<std::uint32_t> order;
    std::vector<StaticKernelTemplate> batch;
    for (const auto& entry : deferred) {
        if (std::ranges::find(order, entry.template_index) != order.end()) {
            continue;
        }
        order.push_back(entry.template_index);
        auto code = template_codes_[entry.template_index];
        code.two_state = false;
        code.resume_points = nullptr;
        batch.push_back(code);
    }
    // The units an observer just attached to run next: their compile
    // takes every hardware thread.
    const auto entries = codegen_->compile_on(batch, native_helpers_, 0U);
    for (const auto& entry : deferred) {
        const auto at = static_cast<std::size_t>(
            std::ranges::find(order, entry.template_index) - order.begin());
        if (at < entries.size() && entries[at] != nullptr) {
            entry.unit->entry = entries[at];
            ++native_units_;
        }
    }
}

bool Interpreter::Impl::StaticKernel::member_writes_watched(
    const std::uint32_t index) const
{
    const auto watched = [&](const SignalId signal) {
        if (signal >= slot_of_signal_.size()) {
            return false;
        }
        const auto slot_watched = [&](const std::uint32_t slot) {
            return slot < watched_slot_.size() && watched_slot_[slot] != 0U;
        };
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            return std::ranges::any_of(families_[family].leaves,
                [&](const auto& leaf) { return slot_watched(leaf.slot); });
        }
        return slot_of_signal_[signal] != no_slot
            && slot_watched(slot_of_signal_[signal]);
    };
    // The stores are the operations naming the signal they write (the
    // statement starts' rule, compile).
    for (const auto& operation : members_[index].operations()) {
        bool stores = false;
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (requires { op.signal; }) {
                if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(op.signal)>>
                    && !std::is_same_v<T, ReadSignal>) {
                    stores = watched(::fsim::runtime::simir::signal_field_id(op.signal));
                }
            }
        }, operation);
        if (stores) {
            return true;
        }
    }
    return false;
}

bool Interpreter::Impl::StaticKernel::observe_unit(NativeUnit& unit,
    const bool partition_like, std::vector<DeferredUnit>& deferred)
{
    if (unit.observed || unit.program == nullptr) {
        return false;
    }
    const auto& body = *unit.program;
    const bool hooks = std::ranges::any_of(body.statement_starts,
                           [](const std::uint8_t start) { return start != 0U; })
        || std::ranges::any_of(body.variable_stores,
            [](const std::uint32_t reg) { return reg != no_variable_store; })
        || std::ranges::any_of(body.container_publishes,
            [](const std::uint32_t container) { return container != no_variable_store; });
    if (!hooks) {
        unit.observed = true;
        return false;
    }
    const auto found = std::ranges::find_if(templates_,
        [&](const auto& entry) { return entry.get() == unit.program; });
    if (found == templates_.end()
        || static_cast<std::size_t>(found - templates_.begin()) >= template_codes_.size()) {
        throw std::logic_error("static kernel observed unit's template is unknown");
    }
    const auto source = template_codes_[static_cast<std::size_t>(found - templates_.begin())];
    auto bindings = unit.bindings;
    bind_native_unit(unit, std::make_unique<CompiledBody>(body), std::move(bindings),
        partition_like, true, &source, &deferred);
    return true;
}

void Interpreter::Impl::StaticKernel::observe_units()
{
    if (codegen_ == nullptr || template_codes_.size() != templates_.size()
        || (!watch_writes_ && !variable_hooks_active_ && !dynamic_observed_)) {
        return;
    }
    std::vector<std::uint8_t> needs(members_.size(), 0U);
    bool any = false;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (members_[index].native.observed) {
            continue;
        }
        if ((variable_hooks_active_ && index < variable_hook_members_.size()
                && variable_hook_members_[index] != 0U)
            || (watch_writes_ && member_writes_watched(index))
            || (dynamic_observed_ && member_publishes_observed(index))) {
            needs[index] = 1U;
            any = true;
        }
    }
    if (!any) {
        return;
    }
    std::vector<DeferredUnit> deferred;
    std::vector<std::uint32_t> rebound;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (needs[index] != 0U
            && observe_unit(members_[index].native, false, deferred)
            && index < fast_runs_.size()) {
            rebound.push_back(index);
        }
    }
    const auto needed = [&](const std::vector<std::uint32_t>& members) {
        return std::ranges::any_of(members, [&](const std::uint32_t member) {
            return member < needs.size() && needs[member] != 0U;
        });
    };
    for (auto& state : partitions_) {
        if (needed(state.members)) {
            (void)observe_unit(state.native, true, deferred);
        }
    }
    for (auto& group : dispatch_groups_) {
        if (needed(group.members)) {
            (void)observe_unit(group.native, true, deferred);
        }
    }
    compile_deferred_units(deferred);
    for (const auto index : rebound) {
        refresh_fast_run(index);
    }
}

void Interpreter::Impl::StaticKernel::observe_pending_units()
{
    // Called where no unit's code is running (a member or thread about to
    // run): a thread stopped at a debug point resumes at its continuation
    // in the hooked code, which has the same body and entries.
    observe_pending_ = false;
    observe_units();
    for (std::uint32_t index = 0U; index < fast_runs_.size(); ++index) {
        refresh_fast_run(index);
    }
}

void Interpreter::Impl::StaticKernel::graft_rebind_native(
    const std::vector<GraftCopy>& copies, const std::vector<std::uint32_t>& groups)
{
    // The units moved with members_ and dispatch_groups_.
    rebuild_unit_lists();
    std::unordered_map<std::uint32_t, std::uint32_t> slot_of_offset;
    slot_of_offset.reserve(slots_.size());
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        slot_of_offset.emplace(slots_[slot].offset, slot);
    }
    // The binding of a unit's template that names the slot (kind 1), if any.
    const auto slot_binding = [&](const NativeUnit& unit, const std::uint32_t offset,
                                  const std::uint32_t slot) -> std::optional<std::uint32_t> {
        if (unit.program == nullptr) {
            return std::nullopt;
        }
        std::optional<std::uint32_t> found;
        for (const auto& inst : unit.program->code) {
            visit_slot_operands(inst, [&](const std::uint32_t binding, const bool) {
                if (!found && 2U * binding + 1U < unit.bindings.size()
                    && unit.bindings[2U * binding] == offset
                    && (unit.bindings[2U * binding + 1U] & ~partition_tag) == slot) {
                    found = binding;
                }
            });
        }
        return found;
    };
    for (const auto& copy : copies) {
        const auto net_offset = slots_[copy.net_slot].offset;
        const auto copy_offset = slots_[copy.copy_slot].offset;
        // Instance programs name a slot by arena offset (load_slot) or by
        // index.
        const auto retarget = [&](KInst& inst) {
            visit_slot_operands(inst, [&](std::uint32_t& field, const bool offset) {
                if (offset ? field == net_offset : field == copy.net_slot) {
                    field = offset ? copy_offset : copy.copy_slot;
                }
            });
        };
        std::map<std::uint32_t, std::vector<std::uint32_t>> by_partition;
        for (const auto load : copy.loads) {
            auto& member = members_[load];
            if (member.partition != no_slot) {
                by_partition[member.partition].push_back(load);
                continue;
            }
            // The member's own program and unit: no other member shares
            // them, and every read of the net in them moves.
            if (member.compiled) {
                for (auto& inst : member.compiled->code) {
                    retarget(inst);
                }
            }
            if (const auto binding
                = slot_binding(member.native, net_offset, copy.net_slot)) {
                member.native.bindings[2U * *binding] = copy_offset;
                member.native.bindings[2U * *binding + 1U] = copy.copy_slot;
            }
        }
        for (const auto& [partition, partition_loads] : by_partition) {
            auto& state = partitions_[partition];
            auto& code = state.program.code;
            // The members' instructions between their marks.
            std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
            const auto size = static_cast<std::uint32_t>(code.size());
            for (const auto load : partition_loads) {
                std::uint32_t begin = size;
                for (std::uint32_t at = 0U; at < size; ++at) {
                    if (code[at].op == KOp::mark && code[at].x == load) {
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
                ranges.emplace_back(begin, end);
            }
            const auto in_ranges = [&](const std::uint32_t at) {
                return std::ranges::any_of(ranges, [&](const auto& range) {
                    return at >= range.first && at < range.second;
                });
            };
            for (const auto& [begin, end] : ranges) {
                for (auto at = begin; at < end; ++at) {
                    retarget(code[at]);
                }
            }
            // A load the partition forwarded from an earlier member's store
            // of the net reads the copy again: the copy has no store in the
            // pass.
            std::vector<std::uint32_t> restored;
            for (std::size_t at = 0U; at + 1U < state.forwarded.size(); at += 2U) {
                const auto load = state.forwarded[at];
                if (state.forwarded[at + 1U] != net_offset || !in_ranges(load)
                    || code[load].op != KOp::copy) {
                    continue;
                }
                code[load].op = KOp::load_slot;
                code[load].x = copy_offset;
                restored.push_back(load);
            }
            auto& unit = state.native;
            const auto binding = slot_binding(unit, net_offset, copy.net_slot);
            if (!binding) {
                continue;
            }
            // The binding of the net is shared with the members that keep
            // reading (or writing) it: the unit gets one for the copy and
            // the rewritten members' instructions name that.
            bool shared = false;
            for (std::uint32_t at = 0U; at < size && !shared; ++at) {
                if (in_ranges(at)) {
                    continue;
                }
                visit_slot_operands(unit.program->code[at],
                    [&](const std::uint32_t field, const bool) {
                        shared = shared || field == *binding;
                    });
            }
            if (!shared && restored.empty()) {
                unit.bindings[2U * *binding] = copy_offset;
                unit.bindings[2U * *binding + 1U] = copy.copy_slot;
                continue;
            }
            const auto added = static_cast<std::uint32_t>(unit.bindings.size() / 2U);
            unit.bindings.push_back(copy_offset);
            unit.bindings.push_back(copy.copy_slot);
            auto body = std::make_unique<CompiledBody>(*unit.program);
            for (const auto& [begin, end] : ranges) {
                for (auto at = begin; at < end; ++at) {
                    visit_slot_operands(body->code[at],
                        [&](std::uint32_t& field, const bool) {
                            if (field == *binding) {
                                field = added;
                            }
                        });
                }
            }
            for (const auto load : restored) {
                body->code[load].op = KOp::load_slot;
                body->code[load].x = added;
            }
            const auto found = std::ranges::find_if(templates_,
                [&](const auto& entry) { return entry.get() == unit.program; });
            const auto at = static_cast<std::size_t>(found - templates_.begin());
            if (at >= template_codes_.size() || codegen_ == nullptr) {
                throw std::logic_error("static kernel partition template is unknown");
            }
            auto derived = template_codes_[at];
            derived.body = body.get();
            derived.two_state = false;
            derived.resume_points = nullptr;
            templates_.push_back(std::move(body));
            template_codes_.push_back(derived);
            const auto entries = codegen_->compile(
                std::span<const StaticKernelTemplate> { &derived, 1U }, native_helpers_);
            detach_native_unit(unit);
            unit.program = derived.body;
            unit.two_state = false;
            unit.entry = entries.empty() ? nullptr : entries.front();
            if (unit.entry != nullptr) {
                ++native_units_;
            }
        }
    }
    // The groups whose members' programs changed, or whose members changed:
    // their fused program is the members' bodies again.
    for (const auto id : groups) {
        auto& group = dispatch_groups_[id];
        detach_native_unit(group.native);
        group.native = NativeUnit { };
        group.program = CompiledBody { };
        if (!group.fused || group.members.size() < 2U) {
            group.fused = false;
            continue;
        }
        concatenate_members(group.program, group.members, false);
        std::unique_ptr<CompiledBody> canonical;
        std::vector<std::uint32_t> bindings;
        std::unordered_map<std::uint64_t, std::uint32_t> binding_of;
        canonicalize_unit(group.program, slot_of_offset, canonical, bindings, binding_of);
        bind_native_unit(group.native, std::move(canonical), std::move(bindings), true);
    }
    // The drivers' new units.
    for (const auto& copy : copies) {
        for (const auto driver : copy.drivers) {
            auto& member = members_[driver];
            if (!member.compiled) {
                continue;
            }
            std::unique_ptr<CompiledBody> canonical;
            std::vector<std::uint32_t> bindings;
            std::unordered_map<std::uint64_t, std::uint32_t> binding_of;
            canonicalize_unit(*member.compiled, slot_of_offset, canonical, bindings,
                binding_of);
            bind_native_unit(member.native, std::move(canonical), std::move(bindings),
                false);
            install_native_binding(member);
        }
    }
    observe_units();
}

void Interpreter::Impl::StaticKernel::note_partition_wake(const std::uint32_t partition,
    const std::uint32_t position)
{
    if (profile_partition_first_wake_.empty()) {
        profile_partition_pass_ops_.assign(3U, 0U);
        profile_partition_first_wake_.assign(partitions_.size(), no_slot);
    }
    auto& first = profile_partition_first_wake_[partition];
    first = first == no_slot ? position : std::min(first, position);
}

void Interpreter::Impl::StaticKernel::run_partition(const std::uint32_t partition)
{
    if (observe_pending_) [[unlikely]] {
        observe_pending_units();
    }
    auto& state = partitions_[partition];
    const auto operations_before = profile_operations_;
    if (profile_) {
        ++profile_partition_runs_;
        if (profile_partition_counts_.empty()) {
            profile_partition_counts_.assign(partitions_.size(), 0U);
            profile_partition_operations_.assign(partitions_.size(), 0U);
        }
        ++profile_partition_counts_[partition];
    }
    if (profile_) {
        // Instructions of this pass, and those before the earliest woken
        // member (FSIM_PROFILE_KERNEL partition-passes).
        if (profile_partition_pass_ops_.empty()) {
            profile_partition_pass_ops_.assign(3U, 0U);
            profile_partition_first_wake_.assign(partitions_.size(), no_slot);
        }
        const auto& code = state.program.code;
        profile_partition_pass_ops_[0] += code.size();
        const auto first = std::exchange(profile_partition_first_wake_[partition], no_slot);
        if (first == no_slot) {
            profile_partition_pass_ops_[2] += code.size();
        } else {
            for (std::size_t at = 0U; at < code.size(); ++at) {
                if (code[at].op == KOp::mark && code[at].d >= first) {
                    profile_partition_pass_ops_[1] += at;
                    break;
                }
            }
        }
    }
    scratch().running_partition = partition;
    scratch().running_position = 0U;
    try {
        if (state.native.entry != nullptr) {
            run_native(state.native, state.program, state.members.front());
        } else {
            execute(state.program, state.members.front());
        }
    } catch (...) {
        scratch().running_partition = no_slot;
        throw;
    }
    scratch().running_partition = no_slot;
    if (!pending_dissolves_.empty()) {
        for (const auto pending : std::exchange(pending_dissolves_, { })) {
            dissolve_member(pending);
        }
    }
    if (profile_) {
        profile_partition_operations_[partition]
            += profile_operations_ - operations_before;
    }
}

std::size_t Interpreter::Impl::StaticKernel::forward_partition_stores(
    CompiledBody& program,
    const std::unordered_map<std::uint32_t, std::uint32_t>& slot_of_offset,
    std::vector<std::uint32_t>& register_of_slot,
    std::vector<std::uint32_t>& restore) const
{
    // A partition runs its members in order, every pass from the start. A
    // load of a whole narrow slot that a branch-free member stored earlier
    // in the pass, with no other write to the slot or its register since,
    // reads the stored register instead of the arena (the store itself
    // stays). The optimizing backend then keeps the value in a machine
    // register; it cannot see through arena offsets, which are bindings.
    // Flat maps (no_slot = absent): register_of_slot is scratch sized to
    // the slots and left all-absent between calls; live lists the slots
    // that may hold an entry (stale names are skipped).
    if (register_of_slot.size() < slots_.size()) {
        register_of_slot.assign(slots_.size(), no_slot);
    }
    std::vector<std::uint32_t> slot_of_register(program.registers.size(), no_slot);
    std::vector<std::uint32_t> live;
    const auto forget_slot = [&](const std::uint32_t slot) {
        if (slot < register_of_slot.size() && register_of_slot[slot] != no_slot) {
            slot_of_register[register_of_slot[slot]] = no_slot;
            register_of_slot[slot] = no_slot;
        }
    };
    const auto forget_register = [&](const std::uint32_t reg) {
        if (reg < slot_of_register.size() && slot_of_register[reg] != no_slot) {
            register_of_slot[slot_of_register[reg]] = no_slot;
            slot_of_register[reg] = no_slot;
        }
    };
    const auto forget_all = [&] {
        for (const auto slot : live) {
            if (register_of_slot[slot] != no_slot) {
                slot_of_register[register_of_slot[slot]] = no_slot;
                register_of_slot[slot] = no_slot;
            }
        }
        live.clear();
    };
    const auto whole_narrow = [&](const std::uint32_t slot, const std::uint32_t width) {
        return slot < slots_.size() && slots_[slot].words == 1U
            && slots_[slot].planes == 2U && slots_[slot].width == width;
    };
    std::size_t forwarded = 0U;
    const std::vector<Operation> no_operations;
    std::vector<std::uint32_t> use;
    std::optional<std::uint32_t> def;
    std::optional<std::uint32_t> also;
    std::vector<std::uint32_t> next;
    bool branching = false;
    const auto size = program.code.size();
    for (std::size_t at = 0U; at < size; ++at) {
        auto& inst = program.code[at];
        switch (inst.op) {
        case KOp::mark: {
            // A member whose stores may be skipped: its own stores forward
            // nothing.
            branching = false;
            for (auto scan = at + 1U; scan < size && program.code[scan].op != KOp::mark;
                 ++scan) {
                const auto op = program.code[scan].op;
                branching = branching || op == KOp::branch || op == KOp::jump;
            }
            continue;
        }
        case KOp::load_slot: {
            // In a member with branches a loop could reach the load again
            // after a later store to the slot.
            const auto slot = slot_of_offset.find(inst.x);
            // load_slot reads the whole slot (its width is not set).
            if (!branching && slot != slot_of_offset.end()
                && whole_narrow(slot->second, slots_[slot->second].width)) {
                if (const auto found = register_of_slot[slot->second];
                    found != no_slot && found != inst.d) {
                    restore.push_back(static_cast<std::uint32_t>(at));
                    restore.push_back(inst.x);
                    inst.op = KOp::copy;
                    inst.x = found;
                    ++forwarded;
                }
            }
            break;
        }
        case KOp::store_slot: {
            forget_slot(inst.d);
            // A resolved slot (sub 2 and 3) holds the resolution, not the
            // stored value.
            if (!branching && (inst.flags & flag_linear) == 0U && inst.sub < 2U
                && whole_narrow(inst.d, inst.width)) {
                forget_register(inst.x);
                if (inst.x >= slot_of_register.size()) {
                    slot_of_register.resize(
                        static_cast<std::size_t>(inst.x) + 1U, no_slot);
                }
                register_of_slot[inst.d] = inst.x;
                slot_of_register[inst.x] = inst.d;
                live.push_back(inst.d);
            }
            continue;
        }
        case KOp::store_slot_nba:
            // Deferred: the slot keeps its value for the rest of the pass.
            continue;
        case KOp::store_slot_dynamic:
        case KOp::store_slot_part:
        case KOp::wide_move:
        case KOp::wide_store:
            forget_slot(inst.d);
            continue;
        case KOp::generic:
        // E2 K2: a file read may write a signal target (commit_file_target);
        // a report's hooks run foreign code, as on the generic bridge.
        case KOp::file:
        case KOp::string_report:
        case KOp::net_delay:
        // E2 K1: their helpers write through the host or the kernel's
        // projected waveforms, like a generic instruction.
        case KOp::vital_delay:
        case KOp::vital_check:
        case KOp::vital_memory:
        case KOp::host_attribute:
        case KOp::vhdl_assert:
        case KOp::shaped:
        case KOp::mem_write:
        case KOp::mem_copy:
        case KOp::mem_read:
            // May write any slot (or a memory a slot holds); a delayed
            // interconnect write names its target only through the
            // operation.
            forget_all();
            continue;
        default:
            break;
        }
        kinst_flow(inst, static_cast<std::uint32_t>(at), program, no_operations,
            0U, use, def, also, next);
        if (def) {
            forget_register(*def);
        }
        if (also) {
            forget_register(*also);
        }
    }
    forget_all();
    return forwarded;
}

NodeLevels static_kernel_detail::condensed_levels(
    const std::vector<std::vector<std::uint32_t>>& successors)
{
    // Tarjan's algorithm emits each component after every component it
    // reaches, so the emission order reversed is a topological order.
    constexpr auto unvisited = std::numeric_limits<std::uint32_t>::max();
    const auto node_total = static_cast<std::uint32_t>(successors.size());
    std::vector<std::uint32_t> order(node_total, unvisited);
    std::vector<std::uint32_t> low(node_total, 0U);
    std::vector<std::uint8_t> stacked(node_total, 0U);
    std::vector<std::uint32_t> stack;
    std::vector<std::uint32_t> component_of(node_total, 0U);
    // Components laid end to end: component c holds
    // flat[start[c], start[c + 1]), each range sorted.
    std::vector<std::uint32_t> flat;
    std::vector<std::size_t> start;
    std::uint32_t counter = 0U;
    struct Frame {
        std::uint32_t node;
        std::size_t next;
    };
    std::vector<Frame> frames;
    for (std::uint32_t root = 0U; root < node_total; ++root) {
        if (order[root] != unvisited) {
            continue;
        }
        frames.push_back({ root, 0U });
        order[root] = low[root] = counter++;
        stack.push_back(root);
        stacked[root] = 1U;
        while (!frames.empty()) {
            auto& frame = frames.back();
            const auto node = frame.node;
            if (frame.next < successors[node].size()) {
                const auto successor = successors[node][frame.next++];
                if (order[successor] == unvisited) {
                    order[successor] = low[successor] = counter++;
                    stack.push_back(successor);
                    stacked[successor] = 1U;
                    frames.push_back({ successor, 0U });
                } else if (stacked[successor] != 0U) {
                    low[node] = std::min(low[node], order[successor]);
                }
                continue;
            }
            if (low[node] == order[node]) {
                const auto component = static_cast<std::uint32_t>(start.size());
                const auto begin = flat.size();
                start.push_back(begin);
                for (;;) {
                    const auto top = stack.back();
                    stack.pop_back();
                    stacked[top] = 0U;
                    component_of[top] = component;
                    flat.push_back(top);
                    if (top == node) {
                        break;
                    }
                }
                std::sort(flat.begin() + static_cast<std::ptrdiff_t>(begin), flat.end());
            }
            frames.pop_back();
            if (!frames.empty()) {
                low[frames.back().node] = std::min(low[frames.back().node], low[node]);
            }
        }
    }
    NodeLevels result;
    result.level.assign(node_total, 0U);
    start.push_back(flat.size());
    const auto component_total = start.size() - 1U;
    std::vector<std::uint32_t> base(component_total, 0U);
    for (auto component = component_total; component-- > 0U;) {
        const std::span<const std::uint32_t> members { flat.data() + start[component],
            flat.data() + start[component + 1U] };
        const auto first = base[component];
        const auto span = static_cast<std::uint32_t>(members.size());
        if (span > 1U) {
            result.cyclic += span;
        }
        for (std::uint32_t position = 0U; position < span; ++position) {
            result.level[members[position]] = first + position;
        }
        result.count = std::max(result.count, first + span);
        for (const auto member : members) {
            for (const auto successor : successors[member]) {
                if (const auto target = component_of[successor];
                    target != component) {
                    base[target] = std::max(base[target], first + span);
                }
            }
        }
    }
    return result;
}

void Interpreter::Impl::StaticKernel::build_fused_groups()
{
    static const bool enabled = [] {
        const char* text = std::getenv("FSIM_CYCLE_DRIVER");
        return text != nullptr && std::string_view { text } != "0";
    }();
    if (!enabled) {
        return;
    }
    // Instructions concatenate_members does not take (VHDL bodies).
    const auto concatenable = [](const KInst& inst) {
        switch (inst.op) {
        case KOp::load_slot9:
        case KOp::store_vhdl:
        case KOp::integer_binary:
        case KOp::integer_unary:
        case KOp::integer_check:
        case KOp::call:
        case KOp::ret:
        case KOp::frame_push:
        case KOp::frame_pop:
        case KOp::assert_check:
        case KOp::load_field9:
            return false;
        default:
            return true;
        }
    };
    // SystemVerilog two-state code (FSIM_STATIC_KERNEL_TWO_STATE=2) keeps
    // per-member state the fused program would not update.
    static const bool two_state_sv = [] {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TWO_STATE");
        return text != nullptr && std::string_view { text } == "2";
    }();
    if (two_state_sv) {
        return;
    }
    // The fused program holds copies of the members' registers, and a group
    // still runs member by member in merged or expanded rounds, so only
    // members whose registers are all dead at entry are fused: then neither
    // copy carries a value from one activation to the next. SystemVerilog
    // members do not deoptimize (their generic results are exact words);
    // run_triggered_round checks that.
    // Compiled SystemVerilog bodies keep no liveness (live_at_entry is
    // VHDL's), so the operations' register liveness decides.
    const auto dead_at_entry = [&](const std::uint32_t index) {
        std::vector<std::uint8_t> skip(members_[index].operations().size(), 0U);
        std::vector<std::uint64_t> live;
        prune_operations(index, skip, live);
        return std::ranges::all_of(live,
            [](const std::uint64_t word) { return word == 0U; });
    };
    for (auto& group : dispatch_groups_) {
        const bool fusable = std::ranges::all_of(group.members,
            [&](const std::uint32_t index) {
                const auto& member = members_[index];
                return !member.vhdl && member.kind == StaticKernelMemberKind::sequential
                    && member.compiled && member.partition == no_slot
                    && member.compiled->resume_entries.empty() && !member.generic_mode
                    && !member.fresh && dead_at_entry(index)
                    && std::ranges::all_of(member.compiled->code, concatenable);
            });
        if (fusable) {
            concatenate_members(group.program, group.members, false);
            group.fused = true;
        }
        if (profile_) {
            // Why a group is not fused: the first member's first reason.
            std::string reason = "fused";
            for (const auto index : group.members) {
                const auto& member = members_[index];
                reason = member.vhdl ? "vhdl"
                    : member.kind != StaticKernelMemberKind::sequential ? "kind"
                    : !member.compiled ? "not_compiled"
                    : member.partition != no_slot ? "partitioned"
                    : !member.compiled->resume_entries.empty() ? "resumable"
                    : member.generic_mode || member.fresh ? "generic_or_fresh"
                    : !dead_at_entry(index) ? "live_at_entry"
                    : !std::ranges::all_of(member.compiled->code, concatenable)
                    ? "instructions"
                    : "fused";
                if (reason != "fused") {
                    break;
                }
            }
            ++profile_fused_groups_[reason];
        }
    }
    for (const auto& [reason, count] : profile_fused_groups_) {
        std::cerr << "fsim-kernel: dispatch-groups " << reason << '=' << count << '\n';
    }
}

void Interpreter::Impl::StaticKernel::concatenate_members(CompiledBody& program,
    const std::vector<std::uint32_t>& members, const bool take)
{
    // One program running the members' bodies in order, each after a mark
    // (member, position); `take` moves the member state into it.
    {
        // Size the concatenated vectors once.
        std::size_t code_total = 1U * members.size();
        std::size_t register_total = 0U;
        std::size_t index_total = 0U;
        std::size_t part_total = 0U;
        std::size_t concat_total = 0U;
        std::size_t constant_total = 0U;
        for (const auto member : members) {
            const auto& sized = *members_[member].compiled;
            code_total += sized.code.size();
            register_total += sized.registers.size();
            index_total += sized.indices.size();
            part_total += sized.parts.size();
            concat_total += sized.concat.size();
            constant_total += sized.wide_constants.size();
        }
        program.code.reserve(code_total);
        program.registers.reserve(register_total);
        program.register_widths.reserve(register_total);
        program.indices.reserve(index_total);
        program.parts.reserve(part_total);
        program.concat.reserve(concat_total);
        program.wide_constants.reserve(constant_total);
    }
    for (std::uint32_t position = 0U; position < members.size();
         ++position) {
        const auto index = members[position];
        const auto& body = *members_[index].compiled;
        const auto register_base
            = static_cast<std::uint32_t>(program.registers.size());
        const auto code_base = static_cast<std::uint32_t>(program.code.size())
            + 1U;
        const auto exit = code_base
            + static_cast<std::uint32_t>(body.code.size());
        const auto index_base
            = static_cast<std::uint32_t>(program.indices.size());
        const auto part_base = static_cast<std::uint32_t>(program.parts.size());
        const auto concat_base
            = static_cast<std::uint32_t>(program.concat.size());
        const auto constant_base
            = static_cast<std::uint32_t>(program.wide_constants.size());
        const auto string_operand_base = program.string_operands.size();
        const auto string_byte_base = program.string_bytes.size();
        program.string_operands.insert(program.string_operands.end(),
            body.string_operands.begin(), body.string_operands.end());
        program.string_bytes += body.string_bytes;
        const auto coverage_base = program.coverage_counters.size();
        program.coverage_counters.insert(program.coverage_counters.end(),
            body.coverage_counters.begin(), body.coverage_counters.end());
        const auto string_format_base = program.string_formats.size();
        program.string_formats.insert(program.string_formats.end(),
            body.string_formats.begin(), body.string_formats.end());
        const auto predicate_base = program.predicate_words.size() / dyn_graph_node_words;
        program.predicate_words.insert(program.predicate_words.end(),
            body.predicate_words.begin(), body.predicate_words.end());
        const auto plan_base = static_cast<std::uint32_t>(program.sva_plans.size());
        program.sva_plans.insert(program.sva_plans.end(), body.sva_plans.begin(),
            body.sva_plans.end());
        if (!body.wide_base.empty() || !program.wide_base.empty()) {
            program.wide_base.resize(register_base, 0U);
            program.wide_base.resize(register_base + body.registers.size(), 0U);
            for (std::size_t reg = 0U; reg < body.wide_base.size(); ++reg) {
                if (const auto entry = body.wide_base[reg]; entry != 0U) {
                    program.wide_base[register_base + reg] = entry + register_base;
                }
            }
        }
        program.wide_constants.insert(program.wide_constants.end(),
            body.wide_constants.begin(), body.wide_constants.end());
        program.registers.insert(program.registers.end(),
            body.registers.begin(), body.registers.end());
        if (!body.wide_registers.empty() || !program.wide_registers.empty()) {
            program.wide_registers.resize(register_base, PackedLogic4 { });
            if (body.wide_registers.empty()) {
                program.wide_registers.resize(
                    register_base + body.registers.size(), PackedLogic4 { });
            } else {
                program.wide_registers.insert(program.wide_registers.end(),
                    body.wide_registers.begin(), body.wide_registers.end());
            }
        }
        program.register_widths.insert(program.register_widths.end(),
            body.register_widths.begin(), body.register_widths.end());
        program.indices.insert(program.indices.end(), body.indices.begin(),
            body.indices.end());
        program.parts.insert(program.parts.end(), body.parts.begin(),
            body.parts.end());
        for (auto operand : body.concat) {
            operand.reg += register_base;
            program.concat.push_back(operand);
        }
        KInst mark;
        mark.op = KOp::mark;
        mark.d = position;
        mark.x = index;
        program.code.push_back(mark);
        for (auto inst : body.code) {
            const auto target = [&](std::uint32_t& value) {
                value = value >= body.code.size() ? exit : code_base + value;
            };
            const auto reg = [&](std::uint32_t& value) {
                value += register_base;
            };
            switch (inst.op) {
            case KOp::nop:
            case KOp::mem_bind:
            case KOp::mark:
            case KOp::suspend:
            case KOp::step:
            case KOp::sva_report:
                break;
            case KOp::generic:
            // E2 K1: y is the operation's register base, as for generic.
            case KOp::vital_delay:
            case KOp::vital_check:
            case KOp::vital_memory:
            case KOp::host_attribute:
            case KOp::vhdl_assert:
                inst.y += register_base;
                break;
            case KOp::shaped:
                inst.y += register_base;
                if (shaped_reads_value(inst) || shaped_writes_value(inst)) {
                    reg(inst.d);
                }
                if (shaped_reads_index(inst)) {
                    reg(inst.offset);
                }
                if (shaped_reads_right(inst)) {
                    inst.imm_a += register_base;
                }
                break;
            // E2 K2: the operation's registers at the member's base.
            case KOp::file:
            case KOp::string_report:
                inst.y += register_base;
                break;
            case KOp::sva_tick:
            case KOp::sva_outcome:
                // The tick reads its SimIR operands at the register base.
                inst.y += register_base;
                reg(inst.d);
                if (inst.op == KOp::sva_tick && inst.z != 0U) {
                    inst.z += plan_base;
                }
                break;
            case KOp::sva_sampled_load:
                reg(inst.d);
                if ((inst.aux & 2U) != 0U) {
                    // A wide or Logic9 ring's default constants.
                    inst.imm_b += constant_base;
                }
                break;
            case KOp::net_delay:
                // y is the SimIR operation, not a register.
                reg(inst.x);
                break;
            case KOp::constant:
            case KOp::load_slot:
            case KOp::load_host:
                reg(inst.d);
                break;
            case KOp::copy:
            case KOp::reduce:
            case KOp::unary_not:
            case KOp::logical_not:
            case KOp::two_state:
            case KOp::extract:
                reg(inst.d);
                reg(inst.x);
                break;
            case KOp::binary:
            case KOp::logical_binary:
            case KOp::shift:
            case KOp::insert:
                reg(inst.d);
                reg(inst.x);
                reg(inst.y);
                break;
            case KOp::concat:
                reg(inst.d);
                inst.aux += concat_base;
                break;
            case KOp::conditional:
            case KOp::dynamic_insert:
                reg(inst.d);
                reg(inst.x);
                reg(inst.y);
                reg(inst.z);
                if (inst.op == KOp::dynamic_insert) {
                    inst.aux += index_base;
                }
                break;
            case KOp::dynamic_part_insert:
                reg(inst.d);
                reg(inst.x);
                reg(inst.y);
                reg(inst.z);
                inst.aux += part_base;
                break;
            case KOp::dynamic_extract:
                reg(inst.d);
                if (inst.sub != 1U) {
                    reg(inst.x);
                }
                reg(inst.y);
                inst.aux += index_base;
                break;
            case KOp::dynamic_part_select:
                reg(inst.d);
                if (inst.sub != 1U) {
                    reg(inst.x);
                }
                reg(inst.y);
                inst.aux += part_base;
                break;
            case KOp::load_field:
                reg(inst.d);
                break;
            case KOp::jump:
                target(inst.d);
                break;
            case KOp::branch:
                reg(inst.x);
                target(inst.y);
                target(inst.z);
                break;
            case KOp::store_slot:
            case KOp::store_slot_nba:
                reg(inst.x);
                break;
            case KOp::store_host:
                reg(inst.x);
                if (inst.aux != 0U) {
                    // A dynamic index (offset 0) or part select (1): the
                    // base register, and the selection in the body's side
                    // tables.
                    reg(inst.y);
                    inst.aux += inst.offset == 0U ? index_base : part_base;
                }
                break;
            case KOp::store_slot_dynamic:
                reg(inst.x);
                reg(inst.y);
                inst.aux += index_base;
                break;
            case KOp::store_slot_part:
                reg(inst.x);
                reg(inst.y);
                inst.aux += part_base;
                break;
            case KOp::mem_read:
                reg(inst.d);
                reg(inst.y);
                if (inst.sub == 2U) {
                    // An in-place part read: its base and part.
                    reg(inst.z);
                    inst.aux += part_base;
                }
                break;
            case KOp::mem_write:
                reg(inst.x);
                reg(inst.y);
                if (inst.aux != 0U) {
                    reg(inst.z);
                    inst.aux += part_base;
                }
                break;
            case KOp::wide_move:
                if (inst.sub == 1U) {
                    reg(inst.y);
                    inst.aux += part_base;
                }
                break;
            case KOp::mem_copy:
                break;
            case KOp::dyn: {
                const auto op = static_cast<DynOp>(inst.sub);
                if (dyn_has_graph(op) && dyn_graph_count(inst.imm_b) != 0U) {
                    inst.imm_b += predicate_base;
                }
                if (op == DynOp::aggregate_element_read
                    || op == DynOp::aggregate_element_write) {
                    // The leaves' nodes (x).
                    inst.x += static_cast<std::uint32_t>(predicate_base);
                }
                if (dyn_writes_destination(op)) {
                    reg(inst.d);
                }
                if (dyn_reads_source(op)) {
                    reg(inst.x);
                }
                if (dyn_reads_index(inst) || dyn_writes_index(inst)) {
                    reg(inst.y);
                }
                break;
            }
            case KOp::scalar:
                reg(inst.d);
                reg(inst.x);
                if (scalar_fields(inst.imm_a).has_second) {
                    reg(inst.y);
                }
                break;
            case KOp::coverage:
                if ((inst.sub & coverage_toggle) != 0U) {
                    reg(inst.x);
                    reg(inst.y);
                    if ((inst.sub & coverage_bound) == 0U) {
                        inst.imm_a += coverage_base;
                    }
                }
                break;
            case KOp::random:
                reg(inst.d);
                if ((inst.imm_a & 1U) != 0U) {
                    reg(inst.x);
                }
                if ((inst.imm_a & 2U) != 0U) {
                    reg(inst.y);
                }
                break;
            case KOp::str: {
                const auto op = static_cast<StrOp>(inst.sub);
                if (str_reads_index(op)) {
                    reg(inst.y);
                }
                if (str_reads_byte(op)) {
                    reg(inst.x);
                }
                if (str_inst_writes_register(inst)) {
                    reg(inst.d);
                }
                if (str_method_reads_first(inst)) {
                    reg(inst.x);
                }
                if (str_method_reads_second(inst)) {
                    reg(inst.y);
                }
                if (op == StrOp::format && inst.width != 0U) {
                    // A narrow or chunked value register.
                    reg(inst.x);
                }
                if (str_format_reads_width(inst)) {
                    reg(inst.y);
                }
                if (op == StrOp::concat) {
                    inst.imm_a += string_operand_base;
                } else if (op == StrOp::load_constant) {
                    inst.imm_a += string_byte_base;
                } else if (op == StrOp::format) {
                    inst.imm_a += string_format_base;
                }
                break;
            }
            case KOp::wide_load:
                reg(inst.d);
                if (inst.sub == 5U) {
                    // A history ring's default constants.
                    inst.imm_b += constant_base;
                }
                break;
            case KOp::wide_copy:
                reg(inst.d);
                reg(inst.x);
                break;
            case KOp::wide_const:
                reg(inst.d);
                inst.imm_a += constant_base;
                break;
            case KOp::wide_concat:
                reg(inst.d);
                inst.aux += concat_base;
                break;
            case KOp::wide_store:
                reg(inst.x);
                if (inst.sub == 3U && inst.imm_a != 0U) {
                    // A host signal's dynamic write: register y, and the
                    // selection (imm_a: position + 1, from bit 32 a part).
                    reg(inst.y);
                    inst.imm_a += (inst.imm_a >> 32U) != 0U ? part_base : index_base;
                }
                break;
            case KOp::wide_part_insert:
                reg(inst.d);
                reg(inst.x);
                reg(inst.y);
                reg(inst.z);
                inst.aux += part_base;
                break;
            case KOp::wide_alu:
                // Unused operand slots hold zero: shifted with the rest,
                // they name nothing.
                reg(inst.d);
                reg(inst.x);
                reg(inst.y);
                reg(inst.z);
                if (static_cast<WideFamily>(inst.offset) == WideFamily::dynamic_insert) {
                    // imm_b names the selection in the body's indices.
                    inst.imm_b += index_base;
                } else if (static_cast<WideFamily>(inst.offset)
                    == WideFamily::dynamic_part_select) {
                    // imm_b names the part in the body's parts.
                    inst.imm_b += part_base;
                }
                break;
            case KOp::load_slot9:
            case KOp::store_vhdl:
            case KOp::integer_binary:
            case KOp::integer_unary:
            case KOp::integer_check:
            case KOp::call:
            case KOp::ret:
            case KOp::frame_push:
            case KOp::frame_pop:
            case KOp::assert_check:
            case KOp::load_field9:
                throw std::logic_error(
                    "VHDL kernel instructions are not partitioned");
            case KOp::sampled_snapshot:
                // Only the sampled-state snapshot unit holds it.
                throw std::logic_error(
                    "the sampled-state snapshot is not partitioned");
            }
            program.code.push_back(inst);
        }
        if (take) {
            // Member state now lives in the partition program.
            spill_resident_stack(static_cast<std::uint32_t>(index));
            members_[index].compiled.reset();
            if (index < not_compiled_reason_.size()) {
                not_compiled_reason_[index] = "partitioned";
            }
        }
    }
}

std::vector<std::vector<Interpreter::Impl::StaticKernel::SignalBits>>
Interpreter::Impl::StaticKernel::member_event_lists() const
{
    std::vector<std::vector<SignalBits>> lists(members_.size());
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        for (const auto& reader : slots_[slot].readers) {
            lists[reader.member].push_back({ slot, reader.offset,
                reader.width == 0U ? slots_[slot].width
                                   : std::uint64_t { reader.offset } + reader.width });
        }
    }
    for (const auto& input : inputs_) {
        const auto width = impl_.get_signal(input.signal).initial_value.width();
        for (const auto& reader : input.readers) {
            lists[reader.member].push_back({ slots_.size() + input.signal,
                reader.offset,
                reader.width == 0U ? width
                                   : std::uint64_t { reader.offset } + reader.width });
        }
    }
    return lists;
}

// A partition runs all of its members when any of them is triggered, and at
// time zero when any of them starts there. A process runs only on its own
// events (IEEE 1800-2023 9.4.2), so a member may join one only if a run none
// of its events caused leaves everything as it was:
//  - it runs at time zero of its own accord (a continuous assignment,
//    always_comb, always_latch): an always block waits first, and its
//    outputs keep their initial values until its first event;
//  - its event list names every bit it reads from outside (`always @(a)
//    y = b` keeps the b of the last event of a);
//  - whatever it reads of its own outputs, and every register it reads, it
//    has assigned earlier in the same run (`n = n + 1` counts its runs);
//  - an array it writes has no other writer, which only always_comb and
//    always_latch guarantee (9.2.2.2), and it does not read that array;
//  - it counts nothing: code coverage reports how often a block ran.
// What cannot be decided here counts as shown: the member then runs alone.
const char* Interpreter::Impl::StaticKernel::extra_run_shows(
    const Member& member, const std::vector<SignalBits>& event_list) const
{
    if (!member.run_at_start) {
        return "waits_first";
    }
    using Bits = std::vector<SignalBits>;
    // The parts of `bits` outside `set`.
    const auto outside = [](Bits bits, const Bits& set) {
        for (const auto& taken : set) {
            Bits rest;
            for (const auto& part : bits) {
                if (part.place != taken.place || taken.end <= part.begin
                    || part.end <= taken.begin) {
                    rest.push_back(part);
                    continue;
                }
                if (part.begin < taken.begin) {
                    rest.push_back({ part.place, part.begin, taken.begin });
                }
                if (taken.end < part.end) {
                    rest.push_back({ part.place, taken.end, part.end });
                }
            }
            bits = std::move(rest);
            if (bits.empty()) {
                break;
            }
        }
        return bits;
    };
    const auto common = [&](const Bits& left, const Bits& right) {
        return outside(left, outside(left, right));
    };
    const auto signal_width = [&](const SignalId signal) -> std::uint64_t {
        return impl_.get_signal(signal).initial_value.width();
    };
    // Bits [begin, end) of a signal, where the kernel or the host keeps them.
    const auto add = [&](Bits& bits, const SignalId signal,
                         const std::uint64_t begin, const std::uint64_t end) {
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            for (const auto& leaf : families_[family].leaves) {
                const auto low = std::max<std::uint64_t>(begin, leaf.offset);
                const auto high = std::min<std::uint64_t>(
                    end, std::uint64_t { leaf.offset } + leaf.width);
                if (low < high) {
                    bits.push_back({ leaf.slot, low - leaf.offset, high - leaf.offset });
                }
            }
        } else if (const auto slot = slot_of_signal_[signal]; slot != no_slot) {
            bits.push_back({ slot, begin, end });
        } else {
            bits.push_back({ slots_.size() + signal, begin, end });
        }
    };
    const auto& operations = member.operations();
    const auto& widths = member.compiled->register_widths;
    const auto width_of = [&](const RegisterId reg) -> std::uint64_t {
        return reg < widths.size() ? widths[reg] : 0U;
    };
    // How the body uses each register: as a whole, or through static
    // selections and copies into other registers (a copy selects all).
    struct Selection {
        RegisterId destination { };
        std::uint64_t offset { };
        std::uint64_t width { };
    };
    struct Use {
        bool whole { };
        std::vector<Selection> selections;
    };
    std::unordered_map<RegisterId, Use> uses;
    std::unordered_map<ContainerRegisterId, ContainerObjectId> arrays;
    std::vector<ContainerObjectId> arrays_written;
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    for (auto pc = member.body_begin; pc < member.body_end; ++pc) {
        const auto& operation = operations[pc];
        if (const auto* extract = operation_get_if<Extract>(&operation)) {
            uses[extract->source].selections.push_back(
                { extract->destination, extract->offset, extract->width });
        } else if (const auto* copy = operation_get_if<CopyRegister>(&operation)) {
            uses[copy->source].selections.push_back({ copy->destination, 0U,
                std::numeric_limits<std::uint64_t>::max() });
        } else {
            complete_operation_registers(operation, reads, write);
            for (const auto reg : reads) {
                uses[reg].whole = true;
            }
        }
        if (operation_holds<CodeCoverageHit>(operation)) {
            return "coverage";
        }
        if (const auto* array = operation_get_if<ReadContainerObject>(&operation)) {
            if (array->object.is_slot()
                || !arrays.emplace(array->destination, array->object.id()).second) {
                return "array";
            }
        } else if (const auto* element
                   = operation_get_if<WriteContainerObjectElement>(&operation)) {
            arrays_written.push_back(element->object);
        } else if (const auto* text
                   = operation_get_if<WriteContainerObjectString>(&operation)) {
            arrays_written.push_back(text->object);
        }
    }
    if (!arrays_written.empty() && !member.after_procedures) {
        return "array";
    }
    // Adds the bits of a signal read into `reg` that the body uses.
    const auto add_used = [&](Bits& bits, const SignalId signal, const RegisterId reg) {
        const auto width = signal_width(signal);
        // The registers that hold bits of the signal, with those bits. A
        // register written twice only adds uses.
        struct Held {
            RegisterId reg { };
            std::uint64_t begin { };
            std::uint64_t end { };
            bool operator==(const Held&) const = default;
        };
        std::vector<Held> held { { reg, 0U, width } };
        for (std::size_t at = 0U; at < held.size(); ++at) {
            const auto part = held[at];
            const auto found = uses.find(part.reg);
            if (found == uses.end()) {
                continue;
            }
            if (found->second.whole || held.size() > 256U) {
                add(bits, signal, part.begin, part.end);
                continue;
            }
            for (const auto& selection : found->second.selections) {
                const auto size = part.end - part.begin;
                if (selection.offset >= size) {
                    continue;
                }
                const auto begin = part.begin + selection.offset;
                const Held next { selection.destination, begin,
                    begin + std::min(selection.width, size - selection.offset) };
                if (std::ranges::find(held, next) == held.end()) {
                    held.push_back(next);
                }
            }
        }
    };
    // Adds what wakes a process that reads the array: the signal toggled at
    // its changes, or the signals that hold its elements.
    const auto add_array = [&](Bits& bits, const ContainerObjectId object) {
        bool known = false;
        const auto whole = [&](const SignalId signal) {
            add(bits, signal, 0U, signal_width(signal));
            known = true;
        };
        if (const auto signal = impl_.container_objects[object].change_signal) {
            whole(*signal);
        }
        if (object < impl_.container_signal_aliases.size()
            && impl_.container_signal_aliases[object]) {
            whole(impl_.container_signal_aliases[object]->signal);
        }
        if (object < impl_.container_aggregate_signal_aliases.size()
            && impl_.container_aggregate_signal_aliases[object]) {
            whole(impl_.container_aggregate_signal_aliases[object]->signal);
        }
        if (object < impl_.container_element_signal_aliases.size()) {
            for (const auto& alias : impl_.container_element_signal_aliases[object]) {
                if (alias) {
                    whole(alias->signal);
                }
            }
        }
        return known;
    };
    // What one operation reads and writes of signals. `assigned` takes only
    // the bits a blocking assignment is sure to have set.
    Bits written;
    Bits assigned;
    const auto add_writes = [&](const Operation& operation) {
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, WriteBlocking>
                || std::is_same_v<T, WriteUpdate>
                || std::is_same_v<T, WriteBlockingSlice>
                || std::is_same_v<T, WriteUpdateSlice>
                || std::is_same_v<T, WriteBlockingDynamicSlice>
                || std::is_same_v<T, WriteUpdateDynamicSlice>
                || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                const auto signal = op.signal.id();
                const auto width = signal_width(signal);
                std::uint64_t begin = 0U;
                std::uint64_t end = width;
                bool exact = true;
                if constexpr (std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdateSlice>) {
                    const auto count = width_of(op.source);
                    exact = count != 0U && op.offset + count <= width;
                    if (exact) {
                        begin = op.offset;
                        end = op.offset + count;
                    }
                } else if constexpr (!std::is_same_v<T, WriteBlocking>
                    && !std::is_same_v<T, WriteUpdate>) {
                    exact = false;
                }
                add(written, signal, begin, end);
                if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>) {
                    if (exact) {
                        add(assigned, signal, begin, end);
                    }
                }
            }
        }, operation);
    };
    for (auto pc = member.body_begin; pc < member.body_end; ++pc) {
        add_writes(operations[pc]);
    }
    for (const auto object : arrays_written) {
        // An element a signal also holds is written through the array.
        (void)add_array(written, object);
    }
    // One pass in program order: every jump goes forward (a body with a
    // loop is not grouped), so each operation is met after all that can run
    // before it.
    struct Reached {
        Bits bits;
        std::unordered_set<RegisterId> registers;
    };
    std::map<std::uint32_t, Reached> incoming;
    std::optional<Reached> now { Reached { } };
    const auto meet = [&](Reached& into, const Reached& from) {
        into.bits = common(into.bits, from.bits);
        std::erase_if(into.registers,
            [&](const RegisterId reg) { return !from.registers.contains(reg); });
    };
    bool backward = false;
    const auto go = [&](const std::uint32_t from, const std::uint32_t target) {
        backward = backward || target <= from;
        if (const auto [at, fresh] = incoming.try_emplace(target, *now); !fresh) {
            meet(at->second, *now);
        }
    };
    for (auto pc = member.body_begin; pc < member.body_end; ++pc) {
        if (const auto arrived = incoming.find(pc); arrived != incoming.end()) {
            if (now) {
                meet(*now, arrived->second);
            } else {
                now = std::move(arrived->second);
            }
            incoming.erase(arrived);
        }
        if (!now) {
            continue;
        }
        const auto& operation = operations[pc];
        complete_operation_registers(operation, reads, write);
        if (!std::ranges::all_of(reads,
                [&](const RegisterId reg) { return now->registers.contains(reg); })) {
            return "own_value";
        }
        Bits wanted;
        if (const auto* read = operation_get_if<ReadSignal>(&operation)) {
            add_used(wanted, read->signal.id(), read->destination);
        } else if (const auto* array = operation_get_if<ContainerRead>(&operation)) {
            const auto object = arrays.find(array->source);
            if (object == arrays.end()
                || std::ranges::find(arrays_written, object->second)
                    != arrays_written.end()
                || !add_array(wanted, object->second)) {
                return "array";
            }
        }
        const auto own = common(wanted, written);
        if (!outside(own, now->bits).empty()) {
            return "own_value";
        }
        if (!outside(outside(wanted, own), event_list).empty()) {
            return "event_list";
        }
        if (write) {
            now->registers.insert(*write);
        }
        assigned.clear();
        add_writes(operation);
        now->bits.insert(now->bits.end(), assigned.begin(), assigned.end());
        if (const auto* jump = operation_get_if<Jump>(&operation)) {
            go(pc, jump->target);
            now.reset();
        } else if (const auto* branch = operation_get_if<Branch>(&operation)) {
            go(pc, branch->when_true);
            go(pc, branch->when_false);
            now.reset();
        }
        if (backward) {
            return "loop";
        }
    }
    return nullptr;
}

void Interpreter::Impl::StaticKernel::build_partitions(
    const std::vector<std::vector<std::uint32_t>>& successors)
{
    // A combinational feedback cycle (a strongly connected component of
    // more than one member) with a member that assigns one signal more than
    // once per run is not partitioned. A partition runs its members in one
    // fixed order per pass and reruns when a member writes a signal an
    // earlier member reads; such a transient write (a_r = 0; ...; a_r = c in
    // one block) invalidates its own cycle on every pass and the partition
    // never settles. As separate levelized members they wake only on a net
    // value change and converge like any event-driven evaluation (IEEE
    // 1800-2023 4.7; 9.2.2.2.2 gives always_comb the same re-evaluation
    // rule). A cycle only at signal granularity (bit-sliced continuous
    // assignments to one vector) writes each signal once and stays
    // partitioned.
    std::vector<std::uint8_t> on_cycle(members_.size(), 0U);
    {
        constexpr auto unvisited = std::numeric_limits<std::uint32_t>::max();
        const auto node_total = static_cast<std::uint32_t>(members_.size());
        std::vector<std::uint32_t> order(node_total, unvisited);
        std::vector<std::uint32_t> low(node_total, 0U);
        std::vector<std::uint8_t> stacked(node_total, 0U);
        std::vector<std::uint32_t> stack;
        std::vector<std::uint32_t> component;
        std::uint32_t counter = 0U;
        struct Frame {
            std::uint32_t node;
            std::size_t next;
        };
        for (std::uint32_t root = 0U; root < node_total; ++root) {
            if (order[root] != unvisited || successors[root].empty()) {
                continue;
            }
            std::vector<Frame> frames { { root, 0U } };
            order[root] = low[root] = counter++;
            stack.push_back(root);
            stacked[root] = 1U;
            while (!frames.empty()) {
                auto& frame = frames.back();
                const auto node = frame.node;
                if (frame.next < successors[node].size()) {
                    const auto successor = successors[node][frame.next++];
                    if (order[successor] == unvisited) {
                        order[successor] = low[successor] = counter++;
                        stack.push_back(successor);
                        stacked[successor] = 1U;
                        frames.push_back({ successor, 0U });
                    } else if (stacked[successor] != 0U) {
                        low[node] = std::min(low[node], order[successor]);
                    }
                    continue;
                }
                if (low[node] == order[node]) {
                    component.clear();
                    for (;;) {
                        const auto top = stack.back();
                        stack.pop_back();
                        stacked[top] = 0U;
                        component.push_back(top);
                        if (top == node) {
                            break;
                        }
                    }
                    if (component.size() > 1U
                        && std::ranges::any_of(component,
                            [&](const std::uint32_t member) {
                                return members_[member].rewrites_signal;
                            })) {
                        for (const auto member : component) {
                            on_cycle[member] = 1U;
                        }
                    }
                }
                frames.pop_back();
                if (!frames.empty()) {
                    low[frames.back().node]
                        = std::min(low[frames.back().node], low[node]);
                }
            }
        }
    }
    // A continuous assignment that wakes itself (assign a = ~a) stays out
    // too: a partition pass runs each member once, so the update would not
    // wake it again and a loop that never settles would end silently
    // instead of reaching the delta-cycle limit.
    // A member with a loop in its body (a procedural for or while) stays
    // out: a partition pass runs every member of its component, and such a
    // member usually spans many otherwise separate cones (one per array
    // element it iterates over), joining them into one component.
    const auto loops = [](const Member& member) {
        for (auto pc = member.body_begin; pc < member.body_end; ++pc) {
            bool backward = false;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Jump>) {
                    backward = op.target <= pc;
                } else if constexpr (std::is_same_v<T, Branch>) {
                    backward = op.when_true <= pc || op.when_false <= pc;
                }
            }, member.operations()[pc]);
            if (backward) {
                return true;
            }
        }
        return false;
    };
    // Group compiled combinational members by key.
    std::vector<const char*> refused(members_.size(), "not_combinational");
    {
        const auto event_lists = member_event_lists();
        support::parallel_for(members_.size(),
            [&](const std::size_t, const std::size_t index) {
                const auto& member = members_[index];
                if (member.kind == StaticKernelMemberKind::combinational
                    && !member.vhdl && member.compiled
                    && member.partition_key != no_slot && on_cycle[index] == 0U
                    && !member.wakes_itself && !loops(member)) {
                    refused[index] = extra_run_shows(member, event_lists[index]);
                }
            }, 16U);
    }
    std::map<std::uint32_t, std::vector<std::uint32_t>> groups;
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (refused[index] == nullptr) {
            groups[members_[index].partition_key].push_back(index);
        }
    }
    if (profile_) {
        std::map<std::string_view, std::size_t> reasons;
        for (const auto* reason : refused) {
            ++reasons[reason == nullptr ? "grouped" : reason];
        }
        std::cerr << "fsim-kernel: partition candidates";
        for (const auto& [reason, count] : reasons) {
            std::cerr << ' ' << reason << '=' << count;
        }
        std::cerr << '\n';
    }
    // Split each group into its weakly connected components: a change then
    // runs only the cone it reaches. FSIM_STATIC_KERNEL_WHOLE_PARTITIONS
    // keeps one partition per key.
    std::vector<std::vector<std::uint32_t>> components;
    const bool split = std::getenv("FSIM_STATIC_KERNEL_WHOLE_PARTITIONS") == nullptr;
    // Position of a member within the group being processed (no_slot
    // outside it); reset after each group.
    std::vector<std::uint32_t> local(members_.size(), no_slot);
    const auto local_of = [&](const std::uint32_t member) {
        return member < local.size() ? local[member] : no_slot;
    };
    for (auto& [key, group] : groups) {
        (void)key;
        if (!split || group.size() < 2U) {
            components.push_back(std::move(group));
            continue;
        }
        for (std::uint32_t at = 0U; at < group.size(); ++at) {
            local[group[at]] = at;
        }
        std::vector<std::uint32_t> parent(group.size());
        for (std::uint32_t at = 0U; at < group.size(); ++at) {
            parent[at] = at;
        }
        const auto find = [&](std::uint32_t at) {
            while (parent[at] != at) {
                parent[at] = parent[parent[at]];
                at = parent[at];
            }
            return at;
        };
        for (std::uint32_t at = 0U; at < group.size(); ++at) {
            for (const auto successor : successors[group[at]]) {
                if (const auto found = local_of(successor); found != no_slot) {
                    const auto left = find(at);
                    const auto right = find(found);
                    if (left != right) {
                        parent[std::max(left, right)] = std::min(left, right);
                    }
                }
            }
        }
        for (const auto member : group) {
            local[member] = no_slot;
        }
        std::map<std::uint32_t, std::vector<std::uint32_t>> by_root;
        for (std::uint32_t at = 0U; at < group.size(); ++at) {
            by_root[find(at)].push_back(group[at]);
        }
        for (auto& [root, component] : by_root) {
            (void)root;
            components.push_back(std::move(component));
        }
    }
    for (auto& members : components) {
        if (members.size() < 2U) {
            continue;
        }
        // Partition-local topological order, ties in declaration order, so
        // instances of one module share one canonical program.
        {
            for (std::uint32_t at = 0U; at < members.size(); ++at) {
                local[members[at]] = at;
            }
            std::vector<std::uint32_t> indegree(members.size(), 0U);
            for (const auto member : members) {
                for (const auto successor : successors[member]) {
                    if (const auto found = local_of(successor);
                        found != no_slot && successor != member) {
                        ++indegree[found];
                    }
                }
            }
            std::priority_queue<std::uint32_t, std::vector<std::uint32_t>,
                std::greater<>> ready;
            for (std::uint32_t at = 0U; at < members.size(); ++at) {
                if (indegree[at] == 0U) {
                    ready.push(members[at]);
                }
            }
            std::vector<std::uint32_t> ordered;
            std::vector<std::uint8_t> done(members.size(), 0U);
            while (ordered.size() < members.size()) {
                if (ready.empty()) {
                    // A combinational loop: continue with the first pending
                    // member in declaration order.
                    for (std::uint32_t at = 0U; at < members.size(); ++at) {
                        if (done[at] == 0U) {
                            indegree[at] = 0U;
                            ready.push(members[at]);
                            break;
                        }
                    }
                }
                const auto member = ready.top();
                ready.pop();
                const auto at = local[member];
                if (done[at] != 0U) {
                    continue;
                }
                done[at] = 1U;
                ordered.push_back(member);
                for (const auto successor : successors[member]) {
                    if (const auto found = local_of(successor);
                        found != no_slot && done[found] == 0U
                        && successor != member && indegree[found] != 0U
                        && --indegree[found] == 0U) {
                        ready.push(successor);
                    }
                }
            }
            for (const auto member : members) {
                local[member] = no_slot;
            }
            members = std::move(ordered);
        }
        const auto partition = static_cast<std::uint32_t>(partitions_.size());
        Partition state;
        for (std::uint32_t position = 0U; position < members.size(); ++position) {
            members_[members[position]].partition = partition;
            members_[members[position]].position = position;
        }
        state.members = std::move(members);
        partitions_.push_back(std::move(state));
    }

    // Node levels over partitions and the remaining combinational members.
    const auto count = static_cast<std::uint32_t>(members_.size());
    const auto node_count = count + static_cast<std::uint32_t>(partitions_.size());
    const auto node_of = [&](const std::uint32_t member) {
        return members_[member].partition != no_slot
            ? count + members_[member].partition : member;
    };
    std::vector<std::vector<std::uint32_t>> node_successors(node_count);
    for (std::uint32_t member = 0U; member < count; ++member) {
        for (const auto successor : successors[member]) {
            const auto from = node_of(member);
            const auto to = node_of(successor);
            if (from != to) {
                node_successors[from].push_back(to);
            }
        }
    }
    for (auto& list : node_successors) {
        std::ranges::sort(list);
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    const auto node_level = static_kernel_detail::condensed_levels(
        node_successors).level;
    for (std::uint32_t member = 0U; member < count; ++member) {
        if (members_[member].partition == no_slot) {
            members_[member].level = node_level[member];
        }
    }

    // Concatenate member programs.
    // Slots by arena offset (load_slot names its slot by offset).
    std::unordered_map<std::uint32_t, std::uint32_t> slot_of_offset;
    slot_of_offset.reserve(slots_.size());
    for (std::uint32_t slot = 0U; slot < slots_.size(); ++slot) {
        slot_of_offset.emplace(slots_[slot].offset, slot);
    }
    // Each partition's program is built on the --jobs threads: it takes
    // only its own members, and the store-forwarding scratch and count are
    // per worker and per partition.
    std::vector<std::vector<std::uint32_t>> register_of_slot(
        support::parallel_workers(partitions_.size(), 4U));
    std::vector<std::size_t> forwarded(partitions_.size(), 0U);
    support::parallel_for(partitions_.size(),
        [&](const std::size_t worker, const std::size_t partition) {
        auto& state = partitions_[partition];
        state.level = node_level[count + partition];
        auto& program = state.program;
        concatenate_members(program, state.members, true);
        forwarded[partition] = forward_partition_stores(
            program, slot_of_offset, register_of_slot[worker], state.forwarded);
    }, 4U);
    for (const auto loads : forwarded) {
        forwarded_loads_ += loads;
    }

    if (profile_) {
        // Diagnostic: distinct programs modulo instance bindings.
        const auto canonical = [&](const CompiledBody& body) {
            std::string key;
            std::unordered_map<std::uint64_t, std::uint32_t> bindings;
            const auto bind = [&](const std::uint64_t value) {
                const auto [it, inserted] = bindings.emplace(
                    value, static_cast<std::uint32_t>(bindings.size()));
                return it->second;
            };
            for (auto inst : body.code) {
                switch (inst.op) {
                case KOp::load_slot:
                    inst.x = bind(inst.x);
                    break;
                case KOp::load_host:
                    inst.x = bind((std::uint64_t { 1 } << 40U) | inst.x);
                    break;
                case KOp::wide_load:
                    if (inst.sub < 4U) {
                        inst.x = bind((std::uint64_t { 5 } << 40U) | inst.x);
                    }
                    break;
                case KOp::store_slot:
                case KOp::store_slot_nba:
                case KOp::store_slot_dynamic:
                case KOp::store_slot_part:
                case KOp::wide_store:
                    inst.d = bind((std::uint64_t { 2 } << 40U) | inst.d);
                    break;
                case KOp::store_host:
                    inst.d = bind((std::uint64_t { 3 } << 40U) | inst.d);
                    break;
                case KOp::mem_read:
                    inst.x = bind((std::uint64_t { 4 } << 40U) | inst.x);
                    break;
                case KOp::mem_write:
                    inst.d = bind((std::uint64_t { 4 } << 40U) | inst.d);
                    break;
                case KOp::mem_copy:
                    inst.d = bind((std::uint64_t { 4 } << 40U) | inst.d);
                    inst.x = bind((std::uint64_t { 4 } << 40U) | inst.x);
                    break;
                case KOp::dyn:
                    inst.aux = bind((std::uint64_t { 4 } << 40U) | inst.aux);
                    if (inst.z != no_container) {
                        inst.z = bind((std::uint64_t { 4 } << 40U) | inst.z);
                    }
                    if (dyn_third_container(static_cast<DynOp>(inst.sub))) {
                        inst.y = bind((std::uint64_t { 4 } << 40U) | inst.y);
                    }
                    break;
                case KOp::str:
                    inst.aux = bind((std::uint64_t { 4 } << 40U) | inst.aux);
                    break;
                case KOp::shaped:
                    if ((inst.flags & shaped_inline) != 0U) {
                        inst.aux = bind((std::uint64_t { 4 } << 40U) | inst.aux);
                        if (inst.z != no_container) {
                            inst.z = bind((std::uint64_t { 4 } << 40U) | inst.z);
                        }
                    }
                    break;
                case KOp::mark:
                    inst.x = 0U;
                    break;
                default:
                    break;
                }
                KInst clean;
                std::memset(static_cast<void*>(&clean), 0, sizeof(clean));
                clean.op = inst.op;
                clean.sub = inst.sub;
                clean.flags = inst.flags;
                clean.width = inst.width;
                clean.d = inst.d;
                clean.x = inst.x;
                clean.y = inst.y;
                clean.z = inst.z;
                clean.offset = inst.offset;
                clean.aux = inst.aux;
                clean.imm_a = inst.imm_a;
                clean.imm_b = inst.imm_b;
                key.append(reinterpret_cast<const char*>(&clean), sizeof(clean));
            }
            return key;
        };
        std::unordered_map<std::string, std::size_t> partition_templates;
        std::size_t partition_ops = 0U;
        for (const auto& partition_state : partitions_) {
            ++partition_templates[canonical(partition_state.program)];
            partition_ops += partition_state.program.code.size();
        }
        std::size_t template_ops = 0U;
        for (const auto& [key, uses] : partition_templates) {
            template_ops += key.size() / sizeof(KInst);
        }
        std::unordered_map<std::string, std::size_t> member_templates;
        std::size_t member_ops = 0U;
        std::size_t member_template_ops = 0U;
        for (const auto& member : members_) {
            if (member.compiled && member.partition == no_slot) {
                const auto key = canonical(*member.compiled);
                if (member_templates[key]++ == 0U) {
                    member_template_ops += member.compiled->code.size();
                }
                member_ops += member.compiled->code.size();
            }
        }
        if (const char* left_name = std::getenv("FSIM_KERNEL_DIFF_A")) {
            const char* right_name = std::getenv("FSIM_KERNEL_DIFF_B");
            const CompiledBody* left = nullptr;
            const CompiledBody* right = nullptr;
            for (const auto& partition_state : partitions_) {
                const auto& name = profile_names_[partition_state.members.front()];
                if (left == nullptr && name.find(left_name) != std::string::npos) {
                    left = &partition_state.program;
                }
                if (right == nullptr && right_name != nullptr
                    && name.find(right_name) != std::string::npos) {
                    right = &partition_state.program;
                }
            }
            if (left != nullptr && right != nullptr) {
                const auto a = canonical(*left);
                const auto b = canonical(*right);
                std::cerr << "fsim-kernel-diff: sizes " << left->code.size() << ' '
                          << right->code.size() << '\n';
                for (std::size_t at = 0U; at * sizeof(KInst) < a.size()
                     && at * sizeof(KInst) < b.size(); ++at) {
                    if (a.compare(at * sizeof(KInst), sizeof(KInst), b,
                            at * sizeof(KInst), sizeof(KInst)) != 0) {
                        KInst x;
                        KInst y;
                        std::memcpy(&x, a.data() + at * sizeof(KInst), sizeof(KInst));
                        std::memcpy(&y, b.data() + at * sizeof(KInst), sizeof(KInst));
                        std::cerr << "fsim-kernel-diff: at " << at << " op "
                                  << static_cast<int>(x.op) << '/' << static_cast<int>(y.op)
                                  << " sub " << int(x.sub) << '/' << int(y.sub)
                                  << " d " << x.d << '/' << y.d << " x " << x.x << '/' << y.x
                                  << " y " << x.y << '/' << y.y << " z " << x.z << '/' << y.z
                                  << " off " << x.offset << '/' << y.offset << " w " << x.width
                                  << '/' << y.width << " aux " << x.aux << '/' << y.aux
                                  << " imm " << x.imm_a << '/' << y.imm_a << " flags "
                                  << int(x.flags) << '/' << int(y.flags) << '\n';
                        break;
                    }
                }
            }
        }
        std::cerr << "fsim-kernel: forwarded_loads=" << forwarded_loads_ << '\n';
        std::cerr << "fsim-kernel: partitions=" << partitions_.size()
                  << " partition_templates=" << partition_templates.size()
                  << " partition_ops=" << partition_ops
                  << " template_ops=" << template_ops
                  << " member_templates=" << member_templates.size()
                  << " member_ops=" << member_ops
                  << " member_template_ops=" << member_template_ops << '\n';
    }

    // Silent slots: no reader, or every writer and reader is in one
    // partition and every reader runs after every writer in its pass.
    std::unordered_map<ProcessId, std::uint32_t> member_of_process;
    for (std::uint32_t index = 0U; index < count; ++index) {
        member_of_process.emplace(members_[index].process, index);
    }
    for (std::uint32_t index = 0U; index < slots_.size(); ++index) {
        auto& slot = slots_[index];
        if (slot.output || !slot.edges.empty()
            || (index < slot_waitable_.size() && slot_waitable_[index] != 0U)
            || (index < slot_conversions_.size() && !slot_conversions_[index].empty())) {
            continue;
        }
        if (slot.readers.empty()) {
            // Nothing observes changes: materialize reads the value itself.
            slot.silent = true;
            continue;
        }
        if (slot.writers.empty() || slot.deferred_write) {
            continue;
        }
        std::uint32_t partition = no_slot;
        std::uint32_t last_writer = 0U;
        bool silent = true;
        for (const auto& writer : slot.writers) {
            const auto found = member_of_process.find(writer.process);
            if (found == member_of_process.end()
                || members_[found->second].partition == no_slot
                || (partition != no_slot
                    && members_[found->second].partition != partition)) {
                silent = false;
                break;
            }
            partition = members_[found->second].partition;
            last_writer = std::max(last_writer, members_[found->second].position);
        }
        for (const auto& reader : slot.readers) {
            if (!silent) {
                break;
            }
            silent = members_[reader.member].partition == partition
                && members_[reader.member].position > last_writer;
        }
        slot.silent = silent;
    }
}

} // namespace fsim::runtime::simir

#if defined(__MINGW32__)
extern "C" void ___chkstk_ms();
#endif

namespace fsim::runtime::simir {

void enumerate_static_kernel_imports(const StaticKernelNativeHelpers& helpers,
    void (*const add_import)(void* context, const char* name, const void* address),
    void* const context)
{
    const auto add = [&](const char* const name, auto* const function) {
        add_import(context, name, reinterpret_cast<const void*>(function));
    };
    const auto helper_name = [](const char* const prefix, const std::size_t op) {
        return prefix + std::to_string(op);
    };
        for (std::size_t op = 0U; op < helpers.evaluate_ops.size(); ++op) {
            if (helpers.evaluate_ops[op] != nullptr) {
                add(helper_name("fsim_sk_evaluate_", op).c_str(),
                    helpers.evaluate_ops[op]);
            }
            if (helpers.effect_ops[op] != nullptr) {
                add(helper_name("fsim_sk_effect_", op).c_str(),
                    helpers.effect_ops[op]);
            }
            if (helpers.wide_ops[op] != nullptr) {
                add(helper_name("fsim_sk_wide_", op).c_str(),
                    helpers.wide_ops[op]);
            }
        }
        add("fsim_sk_notify", helpers.notify);
        add("fsim_sk_notify_field", helpers.notify_field);
        add("fsim_sk_fail", helpers.fail);
        add("fsim_sk_member_due", helpers.member_due);
        add("fsim_sk_variable_store", helpers.variable_store);
        add("fsim_sk_flush_writes", helpers.flush_writes);
        add("fsim_sk_container_publish", helpers.container_publish);
        add("fsim_sk_net_delay", helpers.net_delay);
        add("fsim_sk_vital_delay", helpers.vital_delay);
        add("fsim_sk_vital_check", helpers.vital_check);
        add("fsim_sk_vital_memory", helpers.vital_memory);
        add("fsim_sk_host_attribute", helpers.host_attribute);
        add("fsim_sk_shaped", helpers.shaped);
        add("fsim_sk_shaped_create", helpers.shaped_create);
        add("fsim_sk_shaped_copy", helpers.shaped_copy);
        add("fsim_sk_program_call", helpers.program_call);
        add("fsim_sk_program_finish", helpers.program_finish);
        add("fsim_sk_program_prepare", helpers.program_prepare);
        add("fsim_sk_vhdl_assert", helpers.vhdl_assert);
        add("fsim_sk_sva_tick", helpers.sva_tick);
        add("fsim_sk_sva_ensure", helpers.sva_ensure);
        add("fsim_sk_sva_grow", helpers.sva_grow);
        add("fsim_sk_sva_post", helpers.sva_post);
        add("fsim_sk_sva_filter", helpers.sva_filter);
        add("fsim_sk_sva_check", helpers.sva_check);
        add("fsim_sk_sva_verify", helpers.sva_verify);
        add("fsim_sk_sva_bind", helpers.sva_bind);
        add("fsim_sk_sva_verify_outcome", helpers.sva_verify_outcome);
        add("fsim_sk_sva_report_grow", helpers.sva_report_grow);
        add("fsim_sk_dyn_grow", helpers.dyn_grow);
        add("fsim_sk_dyn_erase", helpers.dyn_erase);
        add("fsim_sk_dyn_reshape", helpers.dyn_reshape);
        add("fsim_sk_dyn_warn", helpers.dyn_warn);
        add("fsim_sk_str_reserve", helpers.str_reserve);
        add("fsim_sk_str_nba", helpers.str_nba);
        add("fsim_sk_string_object_load", helpers.string_object_load);
        add("fsim_sk_string_object_store", helpers.string_object_store);
        add("fsim_sk_plusarg", helpers.plusarg);
        add("fsim_sk_dyn_text_reserve", helpers.dyn_text_reserve);
        add("fsim_sk_dyn_scratch", helpers.dyn_scratch);
        add("fsim_sk_dyn_stream_wide", helpers.dyn_stream_wide);
        add("fsim_sk_scalar_fail", helpers.scalar_fail);
        add("fsim_sk_coverage_record", helpers.coverage_record);
        add("fsim_sk_str_format", helpers.str_format);
        add("fsim_sk_str_radix", helpers.str_radix);
        add("fsim_sk_str_method", helpers.str_method);
        // E2 K2: one helper per file operation, and the computed report.
        for (std::size_t op = 0U; op < helpers.file_ops.size(); ++op) {
            if (helpers.file_ops[op] != nullptr) {
                add((std::string { "fsim_sk_file_" } + static_kernel_detail::file_op_names[op]).c_str(),
                    helpers.file_ops[op]);
            }
        }
        add("fsim_sk_string_report", helpers.string_report);
        add("fsim_sk_report", helpers.report);
        add("fegetround", static_cast<int (*)()>(&::fegetround));
        // The math library (KOp::scalar; the reference's std:: calls, and
        // the library forms of rounding and remainder).
        using Unary = double (*)(double);
        using Binary = double (*)(double, double);
        add("log", static_cast<Unary>(&::log));
        add("log10", static_cast<Unary>(&::log10));
        add("exp", static_cast<Unary>(&::exp));
        add("sqrt", static_cast<Unary>(&::sqrt));
        add("pow", static_cast<Binary>(&::pow));
        add("floor", static_cast<Unary>(&::floor));
        add("ceil", static_cast<Unary>(&::ceil));
        add("round", static_cast<Unary>(&::round));
        add("trunc", static_cast<Unary>(&::trunc));
        add("fmod", static_cast<Binary>(&::fmod));
        add("sin", static_cast<Unary>(&::sin));
        add("cos", static_cast<Unary>(&::cos));
        add("tan", static_cast<Unary>(&::tan));
        add("asin", static_cast<Unary>(&::asin));
        add("acos", static_cast<Unary>(&::acos));
        add("atan", static_cast<Unary>(&::atan));
        add("atan2", static_cast<Binary>(&::atan2));
        add("hypot", static_cast<Binary>(&::hypot));
        add("sinh", static_cast<Unary>(&::sinh));
        add("cosh", static_cast<Unary>(&::cosh));
        add("tanh", static_cast<Unary>(&::tanh));
        add("asinh", static_cast<Unary>(&::asinh));
        add("acosh", static_cast<Unary>(&::acosh));
        add("atanh", static_cast<Unary>(&::atanh));
        // llvm.memcpy, llvm.memmove and llvm.memset of a run-time length
        // (KOp::str, wide associative inserts and deletes, program-call
        // string copies, windowed reads' masks): a cached object naming one
        // links without the code generator only when it resolves here.
        add("memcpy", static_cast<void* (*)(void*, const void*, std::size_t)>(&std::memcpy));
        add("memmove", static_cast<void* (*)(void*, const void*, std::size_t)>(&std::memmove));
        add("memset", static_cast<void* (*)(void*, int, std::size_t)>(&std::memset));
#if defined(__MINGW32__)
        add("___chkstk_ms", &___chkstk_ms);
#endif
        for (std::size_t kind = 0U; kind < helpers.generic_ops.size(); ++kind) {
            if (helpers.generic_ops[kind] != nullptr) {
                add(("fsim_sk_generic_" + std::to_string(kind)).c_str(),
                    helpers.generic_ops[kind]);
            }
            if (helpers.step_ops[kind] != nullptr) {
                add(("fsim_sk_step_" + std::to_string(kind)).c_str(),
                    helpers.step_ops[kind]);
            }
            if (helpers.thread_step_ops[kind] != nullptr) {
                add(("fsim_sk_thread_step_" + std::to_string(kind)).c_str(),
                    helpers.thread_step_ops[kind]);
            }
            if (helpers.hosted_step_ops[kind] != nullptr) {
                add(("fsim_sk_hosted_step_" + std::to_string(kind)).c_str(),
                    helpers.hosted_step_ops[kind]);
            }
            if (helpers.boundary_ops[kind] != nullptr) {
                add(("fsim_sk_boundary_" + std::to_string(kind)).c_str(),
                    helpers.boundary_ops[kind]);
            }
        }
}

} // namespace fsim::runtime::simir
