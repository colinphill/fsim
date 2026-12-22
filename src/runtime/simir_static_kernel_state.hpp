// SPDX-License-Identifier: Apache-2.0
//
// Engine v4 static kernel state, shared by the scheduler/generic evaluator
// (simir_static_kernel.cpp) and the compiled narrow tier
// (simir_static_kernel_compiled.cpp). Kernel-owned signal values live in one
// word arena: a slot of `words` 64-bit words stores its aval plane at
// `offset` and its bval plane at `offset + words`. Logic9 slots (VHDL delta
// mode) add the two upper Logic9 code planes after them.
#pragma once

#include "fsim/support/rare_vector.hpp"
#include "simir_internal.hpp"
#include "simir_kernel_word_ops.hpp"
#include "simir_operation_kinds.hpp"
#include "simir_static_kernel_dynamic.hpp"
#include "simir_static_kernel_edges.hpp"
#include "simir_static_kernel_ir.hpp"
#include "simir_static_kernel_native.hpp"
#include "simir_static_kernel_pool.hpp"
#include "simir_static_kernel.hpp"
#include "fsim/runtime/simir_interpreter.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::runtime {
class RunStateArchive;
class RunStateImage;
}

namespace fsim::runtime::simir {

namespace static_kernel_detail {

/// An unordered map that holds no table until something is stored: a
/// kernel member's slot maps are empty for nearly every member (C4 run
/// memory). Lookups are const, so reading one never allocates.
template <typename Key, typename Value>
class RareMap {
public:
    using Map = std::unordered_map<Key, Value>;
    using key_type = Key;
    using mapped_type = Value;
    using value_type = typename Map::value_type;
    using const_iterator = typename Map::const_iterator;

    RareMap() = default;
    RareMap(const RareMap& other)
        : map_(other.map_ ? std::make_unique<Map>(*other.map_) : nullptr)
    {
    }
    RareMap(RareMap&&) noexcept = default;
    RareMap& operator=(const RareMap& other)
    {
        if (this != &other) {
            map_ = other.map_ ? std::make_unique<Map>(*other.map_) : nullptr;
        }
        return *this;
    }
    RareMap& operator=(RareMap&&) noexcept = default;

    [[nodiscard]] bool empty() const noexcept { return !map_ || map_->empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return map_ ? map_->size() : 0U; }
    [[nodiscard]] const_iterator begin() const noexcept { return map().begin(); }
    [[nodiscard]] const_iterator end() const noexcept { return map().end(); }
    [[nodiscard]] const_iterator find(const Key& key) const { return map().find(key); }
    [[nodiscard]] bool contains(const Key& key) const { return map_ && map_->contains(key); }
    template <typename... Arguments>
    std::pair<typename Map::iterator, bool> emplace(Arguments&&... arguments)
    {
        return mutable_map().emplace(std::forward<Arguments>(arguments)...);
    }
    Value& operator[](const Key& key) { return mutable_map()[key]; }
    void clear() noexcept { map_.reset(); }

    friend bool operator==(const RareMap& left, const RareMap& right)
    {
        return left.map() == right.map();
    }

private:
    [[nodiscard]] const Map& map() const noexcept
    {
        static const Map empty_map;
        return map_ ? *map_ : empty_map;
    }
    [[nodiscard]] Map& mutable_map()
    {
        if (!map_) {
            map_ = std::make_unique<Map>();
        }
        return *map_;
    }

    std::unique_ptr<Map> map_;
};

} // namespace static_kernel_detail


namespace static_kernel_detail {

/// Identifies the StaticKernel constructor's build (part of
/// static_kernel_image_identity).
[[nodiscard]] std::string static_kernel_constructor_identity();

/// Drains a live queue for one pass: the queue's entries move into a spare
/// vector that keeps its capacity across passes (the live queue takes the
/// spare's empty storage), so a round does not free and regrow them. The
/// spare member is taken for the pass, so a re-entrant pass finds it empty
/// and allocates as before; the larger storage is handed back when the pass
/// ends, which also destroys the entries then.
template <typename T>
class QueueDrain {
public:
    explicit QueueDrain(std::vector<T>& spare)
        : spare_(spare)
        , items_(std::move(spare))
    {
        items_.clear();
        spare_.clear();
    }
    QueueDrain(std::vector<T>& live, std::vector<T>& spare)
        : QueueDrain(spare)
    {
        take(live);
    }
    ~QueueDrain()
    {
        items_.clear();
        if (items_.capacity() > spare_.capacity()) {
            spare_.swap(items_);
        }
    }
    QueueDrain(const QueueDrain&) = delete;
    QueueDrain& operator=(const QueueDrain&) = delete;
    /// Moves the live queue's entries in (only into an empty drain).
    void take(std::vector<T>& live) { items_.swap(live); }
    [[nodiscard]] std::vector<T>& items() noexcept { return items_; }

private:
    std::vector<T>& spare_;
    std::vector<T> items_;
};

constexpr auto no_slot = std::numeric_limits<std::uint32_t>::max();
constexpr auto no_container = std::numeric_limits<std::uint32_t>::max();
/// Container::object of a behavioral member's private array.
constexpr auto no_container_object
    = std::numeric_limits<ContainerObjectId>::max();
constexpr std::size_t run_step_limit = 100'000'000U;
constexpr std::size_t edge_iteration_limit = 100'000U;
constexpr std::uint32_t partition_tag = std::uint32_t { 1 } << 31U;
/// Member::bound_signals of a table entry with no design signal (a host
/// actual's attribute: the generic query asks the host).
constexpr SignalId no_signal_binding = std::numeric_limits<SignalId>::max();
/// Tags a dispatch group in edge readers and the triggered list.
constexpr std::uint32_t dispatch_group_tag = std::uint32_t { 1 } << 31U;

/// A numeric register an operation writes, and the width of the value it
/// gives it (0: the width the register has from its other definitions).
struct WrittenRegister {
    RegisterId reg { };
    std::uint32_t width { };
};

/// A copy of a slot's words taken before a write, for change detection. Up
/// to 16 words (1024 two-plane bits) live in the object; wider slots use the
/// heap. Local to one write, so worker lanes and nested writes never share it.
class WordSnapshot {
public:
    WordSnapshot(const std::uint64_t* first, const std::size_t count)
    {
        if (count <= inline_.size()) {
            std::copy(first, first + count, inline_.begin());
            data_ = inline_.data();
        } else {
            heap_.assign(first, first + count);
            data_ = heap_.data();
        }
        size_ = count;
    }
    WordSnapshot(const WordSnapshot&) = delete;
    WordSnapshot& operator=(const WordSnapshot&) = delete;

    [[nodiscard]] const std::uint64_t* data() const noexcept { return data_; }
    [[nodiscard]] const std::uint64_t* begin() const noexcept { return data_; }
    [[nodiscard]] const std::uint64_t* end() const noexcept
    {
        return data_ + size_;
    }

private:
    std::array<std::uint64_t, 16> inline_ { };
    std::vector<std::uint64_t> heap_;
    const std::uint64_t* data_ { };
    std::size_t size_ { };
};

/// Why the kernel's reference evaluator runs an operation (interpretation
/// census): a member without compiled code, a VHDL prologue, generic mode
/// after a deoptimization, the deoptimization's own resume, kernel bytecode,
/// a behavioral thread on the reference path, verify mode, specialization's
/// constant folding (kernel construction), or a slow-path fallback inside a
/// compiled instruction's helper (reference).
enum class InterpretedCause : std::uint8_t {
    reference,
    uncompiled,
    prologue,
    generic_mode,
    deopt,
    bytecode,
    thread,
    verify,
    specialize,
};
inline constexpr std::array<const char*, 9> interpreted_cause_names {
    "reference", "uncompiled", "prologue", "generic_mode", "deopt", "bytecode",
    "thread", "verify", "specialize"
};

struct Reader {
    std::uint32_t member { };
    std::uint32_t offset { };
    /// Zero means the complete signal.
    std::uint32_t width { };
};

struct WriterRegion {
    ProcessId process { };
    std::uint32_t offset { };
    std::uint32_t width { };
};

/// A narrow value as a Logic4 word: Logic9 values qualify when every element
/// is 0, 1, X or Z (where the Logic9 and Logic4 operations agree).
[[nodiscard]] inline std::optional<kernel_word::Word> exact_word(const PackedLogic4& value)
{
    const auto width = static_cast<std::uint32_t>(value.width());
    if (width == 0U || width > 64U) {
        return std::nullopt;
    }
    const auto m = kernel_word::mask(width);
    if (!value.is_logic9()) {
        const auto a = value.aval_words();
        const auto b = value.bval_words();
        return kernel_word::Word { a[0] & m, b[0] & m };
    }
    const auto plane = [&](const std::size_t index) {
        const auto words = value.logic9_plane_words(index);
        return words.empty() ? std::uint64_t { 0 } : words[0];
    };
    return kernel_word::logic9_word(plane(0U), plane(1U), plane(2U), plane(3U), width);
}

/// A narrow value as a Logic4 word plus 'U' and weak masks (every Logic9
/// code is representable; only a width outside 1 to 64 is not).
[[nodiscard]] inline std::optional<kernel_word::UWord> exact_uword(
    const PackedLogic4& value)
{
    const auto width = static_cast<std::uint32_t>(value.width());
    if (width == 0U || width > 64U) {
        return std::nullopt;
    }
    if (!value.is_logic9()) {
        const auto m = kernel_word::mask(width);
        return kernel_word::UWord {
            { value.aval_words()[0] & m, value.bval_words()[0] & m }, 0U };
    }
    const auto plane = [&](const std::size_t index) {
        const auto words = value.logic9_plane_words(index);
        return words.empty() ? std::uint64_t { 0 } : words[0];
    };
    return kernel_word::logic9_uword(plane(0U), plane(1U), plane(2U), plane(3U),
        width);
}

/// The debug points a debugger plan executes: all but the block entry
/// markers. A block exit marker is a probe point that tells the foreign
/// observers a thread left a disable target (IEEE 1800-2023 38.36.1), as the
/// reference evaluator raises it; the debugger never sees it.
[[nodiscard]] constexpr bool debug_point_executable(
    const DebugPointKind kind) noexcept
{
    return kind != DebugPointKind::block_entry;
}

/// The debug points only the execution probes use (frame entry and exit,
/// a completed constructor): a kernel without the debug plan drops them
/// from its operations, so its code is that of a program without them.
[[nodiscard]] inline bool probe_only_point(const Operation& operation) noexcept
{
    const auto* point = operation_get_if<DebugPoint>(&operation);
    return point != nullptr
        && (point->kind == DebugPointKind::frame_entry
            || point->kind == DebugPointKind::frame_exit
            || point->kind == DebugPointKind::class_constructed
            || point->kind == DebugPointKind::assertion_pass
            || point->kind == DebugPointKind::assertion_fail
            || point->kind == DebugPointKind::call_value);
}

/// Where operation `pc` of a program lies once the probe points are
/// dropped; `map` is empty when none was.
[[nodiscard]] inline std::uint32_t stripped_pc(
    const std::vector<std::uint32_t>& map, const std::uint32_t pc) noexcept
{
    return pc < map.size() ? map[pc] : pc;
}

/// Whether the program has probe points a kernel without the debug plan
/// drops.
[[nodiscard]] inline bool has_probe_points(const OperationList& operations)
{
    // Only a debug point can be one, and only debug points are expanded:
    // a list's pending binding record stays pending (C4 run memory).
    Operation scratch;
    for (std::size_t op = 0U; op < operations.size(); ++op) {
        if (operation_holds<DebugPoint>(operations.unbound(op))
            && probe_only_point(operations.expanded_ref(op, scratch))) {
            return true;
        }
    }
    return false;
}

/// Copy a program's operations (instance fields applied) into `out`,
/// leaving out the probe points unless `keep_probes`. The returned map
/// gives each original operation's new position (one more entry for the
/// end); it is empty when nothing was left out. Jump, branch, call, fork
/// and disable targets are renumbered.
[[nodiscard]] inline std::vector<std::uint32_t> copy_member_operations(
    const OperationList& operations, const bool keep_probes,
    std::vector<Operation>& out, Operation& scratch,
    std::vector<InstructionIndex>& original)
{
    out.reserve(operations.size());
    std::vector<std::uint32_t> map;
    for (std::size_t op = 0U; op < operations.size(); ++op) {
        const auto& expanded = operations.expanded_ref(op, scratch);
        if (!keep_probes && probe_only_point(expanded)) {
            if (map.empty()) {
                map.reserve(operations.size() + 1U);
                for (std::size_t kept = 0U; kept < op; ++kept) {
                    map.push_back(static_cast<std::uint32_t>(kept));
                }
            }
            map.push_back(static_cast<std::uint32_t>(out.size()));
            continue;
        }
        if (!map.empty()) {
            map.push_back(static_cast<std::uint32_t>(out.size()));
        }
        if (&expanded == &scratch) {
            out.push_back(std::move(scratch));
        } else {
            out.push_back(expanded);
        }
    }
    if (map.empty()) {
        return map;
    }
    map.push_back(static_cast<std::uint32_t>(out.size()));
    // The program operation each kept one stands for, for diagnostics.
    original.assign(out.size(), 0U);
    for (std::size_t op = 0U; op + 1U < map.size(); ++op) {
        if (map[op + 1U] != map[op]) {
            original[map[op]] = static_cast<InstructionIndex>(op);
        }
    }
    for (auto& operation : out) {
        visit_operation([&](auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, Jump>) {
                op.target = stripped_pc(map, op.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                op.when_true = stripped_pc(map, op.when_true);
                op.when_false = stripped_pc(map, op.when_false);
            } else if constexpr (std::is_same_v<T, Call>) {
                op.target = stripped_pc(map, op.target);
                op.return_target = stripped_pc(map, op.return_target);
            } else if constexpr (std::is_same_v<T, Fork>) {
                for (auto& branch : op.branches) {
                    branch = stripped_pc(map, branch);
                }
            } else if constexpr (std::is_same_v<T, DisableFork>) {
                if (op.site) {
                    op.site = stripped_pc(map, *op.site);
                }
            } else if constexpr (std::is_same_v<T, DisableBlock>) {
                op.begin = stripped_pc(map, op.begin);
                op.end = stripped_pc(map, op.end);
            }
        }, operation);
    }
    return map;
}

/// Whether a Logic9 value has an element 'H', 'L', 'W' or '-'.
[[nodiscard]] inline bool has_weak_codes(const PackedLogic4& value)
{
    if (!value.is_logic9()) {
        return false;
    }
    const auto p0 = value.logic9_plane_words(0U);
    const auto p1 = value.logic9_plane_words(1U);
    const auto p2 = value.logic9_plane_words(2U);
    const auto p3 = value.logic9_plane_words(3U);
    for (std::size_t word = 0U; word < p0.size(); ++word) {
        const auto upper = (word < p3.size() ? p3[word] : 0U)
            | ((word < p2.size() ? p2[word] : 0U)
                & ((word < p1.size() ? p1[word] : 0U) | p0[word]));
        if (upper != 0U) {
            return true;
        }
    }
    return false;
}

/// A word plus 'U' and weak masks (kernel_word::UWord) as a value of the
/// given kind.
[[nodiscard]] inline PackedLogic4 uword_value(const kernel_word::Word value,
    const std::uint64_t unknown, const std::uint32_t width,
    const ValueKind kind, const std::uint64_t weak = 0U)
{
    if (unknown == 0U && weak == 0U) {
        auto result = PackedLogic4::from_aval_bval(width, value.a, value.b);
        return kind == ValueKind::logic9 ? result.promoted_to_logic9() : result;
    }
    const auto planes = kernel_word::logic9_planes(value, width, unknown, weak);
    const std::uint64_t words[4] = { planes.p0, planes.p1, planes.p2, planes.p3 };
    return PackedLogic4::from_logic9_word_planes(width,
        std::span { &words[0], 1U }, std::span { &words[1], 1U },
        std::span { &words[2], 1U }, std::span { &words[3], 1U });
}

/// Levels of a combinational dependency graph: each node runs after every
/// node it depends on, condensed over strongly connected components. A
/// node outside every cycle takes its longest-path depth; the members of
/// one cycle take consecutive levels in index order, and the nodes after a
/// cycle start past its last level. `cyclic` counts the nodes on cycles.
struct NodeLevels {
    std::vector<std::uint32_t> level;
    std::uint32_t count { };
    std::uint32_t cyclic { };
};
[[nodiscard]] NodeLevels condensed_levels(
    const std::vector<std::vector<std::uint32_t>>& successors);

} // namespace static_kernel_detail

/// A pending transaction of a kernel-held projected output waveform, as the
/// host's driver queries see it.
struct StaticKernelProjectedPending {
    SimulationTick time { };
    Logic9 value { Logic9::x };
    /// A null transaction (a guarded driver's disconnection).
    bool null { };
};

class Interpreter::Impl::StaticKernel {
public:
    using Word = kernel_word::Word;
    using Reader = static_kernel_detail::Reader;
    using EdgeReader = static_kernel_detail::EdgeReader;
    using WriterRegion = static_kernel_detail::WriterRegion;
    using CompiledBody = static_kernel_detail::CompiledBody;

    StaticKernel(Impl& impl, StaticKernelRuntimeSpec spec);
    ~StaticKernel();
    /// Joins the kernel's own threads (the background lazy compiler): the
    /// side effect of the destructor an exit without teardown performs
    /// first (Interpreter::~Interpreter, support::retain_until_exit).
    void stop_background_work() noexcept
    {
        stop_lazy_compiler();
        if (codegen_) {
            codegen_->join_preload();
        }
        // An exit without teardown never runs the destructor's reports.
        if (!body_touch_probe_.empty()) {
            report_body_touch();
            body_touch_probe_.clear();
        }
    }
    /// Drops every concurrent assertion block base of the kernel's table (a
    /// restore replaced the monitors; the next tick or outcome pop binds
    /// them again, task #186).
    void reset_sva_blocks() noexcept;
    /// FSIM_PROFILE_KERNEL_MT (with FSIM_PROFILE_KERNEL): multi-threading
    /// Phase 0 plan report, from the compiled units and the observed runs.
    void report_mt_plan() const;
    StaticKernel(const StaticKernel&) = delete;
    StaticKernel& operator=(const StaticKernel&) = delete;

    /// Run-state image sections (simir_static_kernel_image.cpp). The
    /// "kernel.values" section holds the slot values (the arena and the
    /// published values of the design's outputs); threads, waiters, timers
    /// and the rest are the "kernel.state" section (run_state_io).
    /// restore_value_section is false, with the kernel unchanged, when the
    /// bytes do not fit this kernel's slots.
    void record_value_section(std::string& out) const;
    [[nodiscard]] bool restore_value_section(std::string_view bytes);
    /// After a restore: the outputs this run's own watches added (an
    /// observer that registered, or a value reference a client took, before
    /// the restore) publish the restored values. Their published values
    /// are not in the file, since the watches an observer asks for are not
    /// run state (the restored run's observers ask again).
    void resync_watched_outputs();

    /// Returns true when the kernel staged updates to its own inputs and
    /// must run again in the next delta.
    [[nodiscard]] bool activate();
    /// FSIM_STATIC_KERNEL_TIME_WARP=0 disables kernel-owned time.
    void set_time_warp(const bool allowed) noexcept
    {
        const char* text = std::getenv("FSIM_STATIC_KERNEL_TIME_WARP");
        time_warp_ = allowed
            && (text == nullptr || std::string_view { text } != "0");
    }
    void materialize(SignalId signal);
    /// Value-change observation (docs/engine-v4-semantics.md S19): the
    /// kernel-owned signals become boundary outputs for the rest of the run,
    /// so every change reaches the host in its writer's region. A slot whose
    /// stores were compiled plain (silent) gets its writer units' code again
    /// with notifying stores; nothing leaves compiled code. A request made
    /// inside an activation takes effect when the activation ends.
    void watch(std::span<const SignalId> requested);
    /// The slots of these signals queue every assignment, also one that
    /// leaves the value as it is, and commit_writes reports those as
    /// transactions (note_unchanged_transactions).
    void watch_transactions(std::span<const SignalId> signals);
    /// A foreign library observes delta cycles or time steps (a callback
    /// other than the start and end of simulation): every kernel round is a
    /// host delta from now on, as for a run with outputs (no closed time
    /// warp, no delta collapse).
    void open_boundary();
    /// A foreign library is about to write, force or release the signal
    /// through the host: a host input no process writes is scanned from now
    /// on and no longer mirrors a sole writer's updates, the host's commit
    /// to a kernel-owned signal is imported into its slot, and dead logic
    /// writing it runs again (so the written value lasts until its inputs
    /// change, as a live driver's would).
    void note_external_write(SignalId signal);
    /// The host's force or procedural assign layer of a kernel-owned signal
    /// changed (Impl::publish_override_change). While any bit is overridden
    /// the signal is watched (its stores take the general path) and every
    /// store has the overridden bits put back (restore_override), so the
    /// kernel's readers see the host's value and a write is hidden, as for
    /// a host signal. The slot takes the host's effective value now.
    void override_changed(SignalId signal, SignalChangeOrigin origin);
    /// A foreign release of a net: the combinational members writing the
    /// signal run again, so it returns to its drivers' value (IEEE 1800-2023
    /// 10.6.2); a released variable keeps the forced value.
    void rerun_writers(SignalId signal);
    /// The host committed a transaction on `signal` (note_signal_transaction):
    /// its history, when the kernel holds it, takes it.
    void note_host_transaction(SignalId signal);
    /// Interpreter::deposit_kernel_signal and kernel_signal_value.
    [[nodiscard]] bool deposit_owned(SignalId signal, const PackedLogic4& value);
    [[nodiscard]] std::optional<PackedLogic4> owned_value(SignalId signal);
    /// The resolution of an owned nettype net the kernel last published
    /// (Interpreter::Impl::queue_vhdl_conversion).
    [[nodiscard]] std::optional<PackedLogic4> published_nettype_value(
        SignalId signal) const;
    /// The slot of an owned signal whose value only the kernel holds.
    [[nodiscard]] std::uint32_t sole_owned_slot(SignalId signal) const;
    /// Runs the lazy writers of a slot, their lazy inputs' writers first.
    void refresh_lazy(std::uint32_t slot);
    /// The host committed a new value to the kernel-owned signal (a process
    /// outside the kernel wrote it): take the host value into the slot and
    /// run the ordinary change handling, so readers, waiters, edges and
    /// outputs behave as for a kernel write, and wake the kernel's host
    /// process so the affected members run in the Active region of this
    /// time step. Not called for the kernel's own publication or
    /// materialization (Impl::import_static_kernel_write filters those).
    void import_host_write(SignalId signal, SignalChangeOrigin origin);
    /// The host changed a signal's current value without a transaction or
    /// an event (Interpreter::deposit_current_value, IEEE 1076-2019 22.5.2):
    /// an owned slot or an input takes the value as a settling change, and
    /// no reader wakes.
    void settle_host_write(SignalId signal);
    /// Interpreter::publish_static_kernel_outputs: the Active-region outputs
    /// commit as before a hosted process runs; NBA-region values stay
    /// staged.
    void publish_pending_outputs();
    /// commit_writes: the transactions of watched signals whose value the
    /// round left as it was.
    void note_unchanged_transactions(std::uint32_t count);
    /// Reports each queued write of this round to the host's driver
    /// transaction hook: the member's drivers of the bits it writes are
    /// active in this update phase (IEEE 1076-2019 14.7.2, 14.7.3.1).
    void report_driver_writes(std::uint32_t count);
    /// Whether the kernel reports the transactions of `process`'s drivers
    /// of `signal`: a member's drivers of a signal the kernel owns.
    [[nodiscard]] bool reports_driver(ProcessId process, SignalId signal);
    /// Whether null transactions turned off `process`'s driver of every bit
    /// of [offset, offset + width) of `signal`, a resolved nine-state slot
    /// (its source codes 1110 or 1101, set_net_null); nullopt for a signal
    /// the kernel does not resolve.
    [[nodiscard]] std::optional<bool> driver_disconnected(ProcessId process,
        SignalId signal, std::uint32_t offset, std::uint32_t width) const;
    /// The current value of `process`'s driver of `signal` when it is a
    /// source of a resolved slot the kernel owns; nullopt otherwise.
    [[nodiscard]] std::optional<PackedLogic4> driver_value(ProcessId process,
        SignalId signal) const;
    /// Zero-delay logic that never settles: the scheduler's delta-cycle
    /// limit error, as each of its evaluations is a delta cycle of the
    /// reference (S19). `member` names the loop in a trace.
    [[noreturn]] void fail_unsettled(std::uint32_t member) const;
    /// Hosted tier: a wake of a hosted process, redirected from the host
    /// scheduler's queue_* entry points (Impl::static_kernel_enqueue_hosted).
    /// Runs the process to its next suspension on its hosted tier; false when
    /// it has none (the evaluator runs it).
    [[nodiscard]] bool run_hosted_tier(ProcessState& process);
    void enqueue_hosted(ProcessId process, StaticKernelHostedWake wake,
        SimulationTick time, StableOrder order);
    /// Hosted tier, region model (S25): a hosted process executing a
    /// WaitRegion resumes in `phase` of this time step. Returns false when
    /// the kernel does not run that region (the host scheduler does).
    [[nodiscard]] bool enqueue_hosted_region(
        ProcessId process, SchedulerPhase phase);
    /// Runs a hosted process to its first suspension during startup, before
    /// the first activation (package static initializers, static-wait
    /// prearming): the kernel invokes the reference evaluator itself.
    void execute_hosted_startup(ProcessId process);
    /// End of simulation (IEEE 1800-2023 9.2.3): drops what the host
    /// scheduler discarded (`discarded`) and schedules the hosted final
    /// blocks and the final members, each at its process's place among the
    /// host's. Final blocks the kernel neither hosts nor runs are the
    /// caller's.
    void run_finals(bool discarded);
    /// Runs a final member's procedure to its end (a host task of
    /// run_finals, or a hosted wake when the kernel hosts processes).
    void run_final_member(std::uint32_t member);
    /// The package static initializers that are members, with their startup
    /// orders: the host runs each at its startup action
    /// (run_startup_member), among the other initializers and callbacks.
    struct StartupMember {
        ProcessId process { };
        std::uint32_t member { };
        std::uint64_t order { };
    };
    [[nodiscard]] const std::vector<StartupMember>& startup_members() const noexcept
    {
        return startup_members_;
    }
    /// Runs a package static initializer member to its end, before time
    /// zero (IEEE 1800-2023 6.21).
    void run_startup_member(ProcessId process);
    /// Whether the resolver program `process` is a member (run_resolver).
    [[nodiscard]] bool resolver_member(const ProcessId process) const noexcept
    {
        return resolver_members_.contains(process);
    }
    /// A driver of a unidirectional switch's source changed
    /// (Impl::wake_switch_source_readers): the strength of the switch's
    /// output follows its source's (IEEE 1800-2023 28.13). When the reader
    /// `process` is a member, the kernel resumes it in the next delta, as
    /// the host queues a reader, and the call returns true.
    [[nodiscard]] bool wake_switch_reader(ProcessId process);
    /// A generic-origin deposit to a host signal (Interpreter::deposit_signal:
    /// the class services' $sv_class_heap_change, VPI, the debugger): the
    /// kernel's readers see it from the next delta, as the host wakes its
    /// processes (queue_next_delta).
    void host_deposit(SignalId signal);
    /// The waiters of the host's mailbox, semaphore and dynamic-event
    /// tables (Impl::run_synchronization) that are kernel threads, by their
    /// process order: whether `process` is one, whether its wait still
    /// stands, a mailbox value delivered to it (written when it resumes),
    /// and its resumption, at once in the current region, as the reference
    /// queues the process (queue_active_current).
    [[nodiscard]] bool synchronization_thread(ProcessId process) const;
    [[nodiscard]] bool synchronization_live(ProcessId process) const;
    void synchronization_deliver(ProcessId process, RegisterId destination,
        const PackedLogic4& value);
    void synchronization_deliver(ProcessId process, StringRegisterId destination,
        const std::string& value);
    void synchronization_deliver(ProcessId process,
        ContainerRegisterId destination, const ContainerValue& value);
    bool synchronization_wake(ProcessId process);
    /// A dynamic-event trigger: the thread resumes if it still waits on
    /// `handle`.
    void synchronization_event_wake(ProcessId process, std::uint64_t handle);
    /// One pass of an update-commit program (IEEE 1076-2019 14.7.3), as
    /// Impl::run_vhdl_resolver and run_vhdl_conversion_drivers run it:
    /// `driving` (a resolution function's connected drivers' values, when
    /// there is one) in register `input`, the program run to its halt over
    /// the host's current values of the signals it reads, the result from
    /// `output`.
    /// `count`, when set, is the driver count of a run-time-count program,
    /// written to the register after `input` (VhdlResolverVariant).
    [[nodiscard]] PackedLogic4 run_resolver(ProcessId process,
        const std::optional<PackedLogic4>& driving, RegisterId input,
        RegisterId output,
        const std::optional<PackedLogic4>& count = std::nullopt);
    /// Debugger plan: members stop at their debug points.
    [[nodiscard]] bool debug_points() const noexcept { return debug_points_; }
    /// The host process the kernel runs as, a member's or the synthetic one
    /// of a design whose processes are all hosted.
    [[nodiscard]] bool is_host(const ProcessId process) const noexcept
    {
        return process == host_process_;
    }
    /// The time step a closed kernel runs ahead of the scheduler while it
    /// runs it (activate's time warp); empty otherwise. Host services its
    /// members call stamp this time (Impl::current_time).
    [[nodiscard]] std::optional<SimulationTick> warped_now() const noexcept
    {
        return activating_ ? warp_time_ : std::nullopt;
    }
    [[nodiscard]] std::optional<std::uint64_t> warped_delta() const noexcept
    {
        return activating_ && warp_time_ ? std::optional { warp_delta_ }
                                         : std::nullopt;
    }
    /// The delta cycle of time step `time` in which the design stopped the
    /// run, when the kernel ran that step ahead of the scheduler (which then
    /// reaches it without running its deltas: schedule_stop_at); else 0.
    [[nodiscard]] std::uint64_t stopped_warp_delta(
        const SimulationTick time) const noexcept
    {
        return !activating_ && warp_stopped_ && warp_time_ && *warp_time_ == time
            ? warp_delta_ : 0U;
    }
    /// A SystemVerilog kernel's first member that starts a delta late
    /// (Member::start_late): Interpreter::start queues the late activation
    /// (queue_late_start) at that process's place among the late starters.
    [[nodiscard]] std::optional<ProcessId> first_late_process() const;
    void queue_late_start(ProcessId order);
    /// The members' time-zero starts are held (the first activation
    /// initializes the kernel but spawns no behavioral thread) until
    /// release_time_zero_hold(); a host runs a generated service member
    /// meanwhile (Interpreter::start_holding_time_zero).
    void hold_time_zero() noexcept { hold_time_zero_ = true; }
    /// Starts the held members as the first activation would have.
    void release_time_zero_hold();
    void start_late_members();
    /// Debugger: whether `process` is a native (thread) member, and the
    /// values of its registers. The registers are shared by the member's
    /// threads; a compiled member keeps them in its kernel register file.
    /// The readers throw std::logic_error for an unavailable register.
    [[nodiscard]] bool debug_member(ProcessId process) const noexcept;
    /// The original program of the host process when it is a member (its
    /// scheduler program is the kernel stub), for the time-zero start's
    /// late-start rule (systemverilog_late_starters), which the planner
    /// applies to the original programs, and for Interpreter::process_program;
    /// null for every other process.
    [[nodiscard]] const Process* startup_program(ProcessId process) const noexcept
    {
        return host_program_ && process == host_process_ ? &*host_program_
                                                         : nullptr;
    }
    /// A member the planner made inert has no static sensitivity in the
    /// interpreter's copy of its program (the kernel wakes it from its own
    /// tables). This is that program with the sensitivity the tables hold
    /// now (a lazy MIPD graft plans from it); null for a process that is
    /// not such a member, or has none. Valid until the next re-plan.
    [[nodiscard]] const Process* sensitive_program(ProcessId process);
    /// A member's own program: the host process's original, every other
    /// member's scheduler program.
    [[nodiscard]] ProcessProgramView member_program(const std::uint32_t member) const
    {
        // A shared subprogram program's member: the program over the
        // invoking process's (gate BF P1).
        if (const auto id = members_[member].subprogram;
            id != static_kernel_detail::no_slot) {
            return ProcessProgramView {
                impl_.processes.program_view(members_[member].process),
                *impl_.subprograms[id]
            };
        }
        const auto process = members_[member].process;
        if (const auto* original = startup_program(process)) {
            return ProcessProgramView { *original };
        }
        return impl_.processes.program_view(process);
    }
    [[nodiscard]] const Process* debug_program(ProcessId process) const noexcept
    {
        // The host member's scheduler program is the kernel stub, which has
        // no debug locals: its locals are the original program's, with or
        // without debug points.
        if (process != host_process_) {
            return nullptr;
        }
        return host_original_ ? &*host_original_
            : host_program_ ? &*host_program_ : nullptr;
    }
    /// `newer_activations` reads the register as an outer activation of its
    /// automatic callable held it: the value saved when the callable was
    /// entered again that many activations deeper.
    /// `frame` names a shared program's frame (gate BF P1): the activation at
    /// that depth of the running thread's program activations.
    [[nodiscard]] PackedLogic4 debug_register(ProcessId process,
        RegisterId reg, std::size_t width,
        std::size_t newer_activations = 0U, bool written_here = false,
        const DebugFrameProgram& frame = { }) const;
    /// Writes the register as an outer activation of its callable saved it
    /// (debug_register with `newer_activations`).
    void debug_write_saved_register(ProcessId process, RegisterId reg,
        const PackedLogic4& value, std::size_t newer_activations);
    [[nodiscard]] std::string debug_string_register(ProcessId process,
        StringRegisterId reg, std::size_t newer_activations = 0U,
        const DebugFrameProgram& frame = { }) const;
    [[nodiscard]] ContainerValue debug_container_register(
        ProcessId process, ContainerRegisterId reg,
        const DebugFrameProgram& frame = { }) const;
    /// Replaces a dynamic array, queue or associative array register of a
    /// thread member (vpi_put_value_array on a frame's automatic container,
    /// IEEE 1800-2023 38.34); a kernel fixed array throws.
    void debug_write_container_register(
        ProcessId process, ContainerRegisterId reg, const ContainerValue& value,
        const DebugFrameProgram& frame = { });
    /// Writes a string register of a thread member (a frame's automatic
    /// string, IEEE 1800-2023 37.43 with vpi_put_value, 38.34).
    void debug_write_string_register(ProcessId process, StringRegisterId reg,
        std::string_view value, std::size_t newer_activations = 0U,
        const DebugFrameProgram& frame = { });
    /// A design container object the kernel holds in its own element
    /// storage (a protected type's variable of a shared variable, an array
    /// no signal aliases) is current only there: a host read copies its
    /// elements into `value`, and a host deposit writes them (S19). False
    /// when the kernel does not hold the object so.
    [[nodiscard]] bool read_owned_container_object(
        ContainerObjectId object, ContainerValue& value) const;
    bool write_owned_container_object(
        ContainerObjectId object, const ContainerValue& value);
    /// One element of a container the kernel holds in element storage;
    /// none for any other container.
    [[nodiscard]] std::optional<PackedLogic4> owned_container_element(
        ContainerObjectId object, std::size_t ordinal) const;
    /// Write one element of a container the kernel holds in element
    /// storage; false for any other container.
    bool write_owned_container_element(
        ContainerObjectId object, std::size_t ordinal, const PackedLogic4& value);
    /// The thread member a debugger process id names: the member itself, or
    /// the member whose fork created the child with that id (children get the
    /// ids the reference evaluator would give them, in a debugger plan).
    [[nodiscard]] std::optional<ProcessId> debug_owner(
        ProcessId process) const noexcept;
    /// The Call instructions of the subprogram calls active in the thread
    /// member `process` (its return targets less one), outermost first;
    /// none when no member runs that process (InterpreterError::call_sites,
    /// F-K-V178).
    [[nodiscard]] std::optional<std::vector<InstructionIndex>> call_sites(
        ProcessId process);
    /// Writes a register of a thread member (a debugger local); throws
    /// std::invalid_argument when the width differs from the register's.
    /// The debug interface changed its variable forces or watches
    /// (Impl::debug_local_hooks): the members it names report their stores.
    void debug_local_hooks_changed();
    /// The members that have a hook on one of their variables are
    /// re-specialized with their variables pinned (specialize_member keeps
    /// every store to a debug local, and no copy or folded value stands in
    /// for its register): a deposit of the library lands in a register no
    /// compiled read bypasses. Members with no hook keep the folded body.
    /// A member stays pinned for the rest of the run, also once its last hook
    /// is released (until a restart rebuilds the kernel).
    void pin_members();
    void pin_member(std::uint32_t member_index);
    /// The host's update commit of a delta (events::UpdateCommit): the
    /// first simulation cycle's update phase commits the initialization's
    /// assignments first (schedule_initial_update).
    void run_initial_update();
    void debug_write_register(
        ProcessId process, RegisterId reg, const PackedLogic4& value,
        const DebugFrameProgram& frame = { });

private:
    struct NativeUnit {
        StaticKernelNativeEntry entry { };
        const CompiledBody* program { };
        std::vector<std::uint32_t> bindings;
        /// A lazily compiled template (lazy_templates_) until it has code.
        std::uint32_t lazy_template { static_kernel_detail::no_slot };
        /// The code is two-state (StaticKernelTemplate::two_state).
        bool two_state { };
        /// Full-semantics code of a two-state template, compiled once one of
        /// its members needs it (full_templates_).
        StaticKernelNativeEntry full_entry { };
        std::uint32_t full_template { static_kernel_detail::no_slot };
        /// The code has the observer hooks (StaticKernelTemplate::
        /// observer_hooks), or its body has none to generate.
        bool observed { };
    };

    /// A member's register file (Q-C4-7 s1): until a step of the member is
    /// interpreted its registers are the default values the image records
    /// as "empty", which a native run never reads; they are counted, not
    /// held, until an element is touched (SystemVerilog rs_thru_tb: 17.8 MB
    /// of 52,000 members' default registers).
    class MemberRegisterFile {
    public:
        using value_type = PackedLogic4;
        using iterator = std::vector<PackedLogic4>::iterator;
        using const_iterator = std::vector<PackedLogic4>::const_iterator;

        MemberRegisterFile() = default;
        MemberRegisterFile(std::vector<PackedLogic4> values) // NOLINT(google-explicit-constructor)
            : values_ { std::move(values) }
        {
        }
        MemberRegisterFile& operator=(std::vector<PackedLogic4> values)
        {
            values_ = std::move(values);
            count_ = 0U;
            held_ = true;
            return *this;
        }

        [[nodiscard]] std::size_t size() const noexcept { return held_ ? values_.size() : count_; }
        [[nodiscard]] bool empty() const noexcept { return size() == 0U; }
        /// Every register is the default value and none is held.
        [[nodiscard]] bool defaults() const noexcept { return !held_; }
        /// `count` default registers, not held.
        void assign_defaults(const std::size_t count)
        {
            std::vector<PackedLogic4> { }.swap(values_);
            count_ = count;
            held_ = false;
        }
        [[nodiscard]] std::vector<PackedLogic4>& values()
        {
            hold();
            return values_;
        }
        [[nodiscard]] const std::vector<PackedLogic4>& values() const
        {
            hold();
            return values_;
        }
        [[nodiscard]] PackedLogic4& operator[](const std::size_t index) { return values()[index]; }
        [[nodiscard]] const PackedLogic4& operator[](const std::size_t index) const
        {
            return values()[index];
        }
        [[nodiscard]] PackedLogic4& at(const std::size_t index) { return values().at(index); }
        [[nodiscard]] const PackedLogic4& at(const std::size_t index) const
        {
            return values().at(index);
        }
        [[nodiscard]] PackedLogic4* data() { return values().data(); }
        [[nodiscard]] const PackedLogic4* data() const { return values().data(); }
        [[nodiscard]] iterator begin() { return values().begin(); }
        [[nodiscard]] iterator end() { return values().end(); }
        [[nodiscard]] const_iterator begin() const { return values().begin(); }
        [[nodiscard]] const_iterator end() const { return values().end(); }
        void resize(const std::size_t count) { values().resize(count); }
        void resize(const std::size_t count, const PackedLogic4& value)
        {
            values().resize(count, value);
        }
        void assign(const std::size_t count, const PackedLogic4& value)
        {
            values_.assign(count, value);
            count_ = 0U;
            held_ = true;
        }
        template <typename Iterator>
        void assign(Iterator first, Iterator last)
        {
            values_.assign(first, last);
            count_ = 0U;
            held_ = true;
        }
        void push_back(const PackedLogic4& value) { values().push_back(value); }
        void reserve(const std::size_t count) { values().reserve(count); }
        template <typename... Args>
        iterator insert(Args&&... args)
        {
            return values().insert(std::forward<Args>(args)...);
        }
        void clear() noexcept
        {
            values_.clear();
            count_ = 0U;
            held_ = true;
        }
        [[nodiscard]] friend bool operator==(
            const MemberRegisterFile& left, const MemberRegisterFile& right)
        {
            if (left.defaults() && right.defaults()) {
                return left.size() == right.size();
            }
            return left.values() == right.values();
        }
        // A saved run state holds the registers as the vector they stand for.
        [[nodiscard]] friend auto archive_fields(MemberRegisterFile& file)
        {
            return std::tie(file.values());
        }

    private:
        void hold() const
        {
            if (!held_) {
                values_.assign(count_, PackedLogic4 { });
                count_ = 0U;
                held_ = true;
            }
        }
        mutable std::vector<PackedLogic4> values_;
        mutable std::size_t count_ { };
        mutable bool held_ { true };
    };

    struct Member {
        /// By operation: the invocation's lean_sites_ index plus one (0 not
        /// planned yet; lean_invocation).
        support::RareVector<std::uint32_t> lean_site_at;
        /// A contextual program's member (REPLAN R3 step 4): its signal
        /// slots, each named in its operations by a representative design
        /// signal (contextual_representatives[k], the actual of one
        /// invocation; plan passes and the compiler see a direct body).
        /// The operations that named slot k: read_slots (ReadSignal by
        /// position) and invoke_slots (an InvokeSubprogram's operands).
        /// Compiled code takes slot k's location from the running
        /// activation's bound_slots (CompiledBody::bound_fields), generic
        /// operations its signal from bound_signals.
        support::RareVector<SignalId> contextual_representatives;
        support::RareVector<std::uint32_t> read_slots;
        static_kernel_detail::RareMap<std::uint32_t, std::vector<std::uint32_t>> invoke_slots;
        /// The attribute queries ('EVENT, 'ACTIVE, 'LAST_VALUE, 'LAST_EVENT,
        /// 'LAST_ACTIVE) that named slot k, by position (REPLAN R3 step 4b).
        static_kernel_detail::RareMap<std::uint32_t, std::uint32_t> attribute_slots;
        /// Per slot, every actual an invocation may bind (through a
        /// contextual caller, that caller's actuals): the histories the
        /// queries need (build_histories).
        support::RareVector<std::vector<SignalId>> slot_actuals;
        /// Table entries after the slots (index slots + d): per queried
        /// (slot, selection), the actual's hidden last-value slot
        /// (last_value) or its history record (else).
        struct ContextualDerived {
            std::uint32_t slot { };
            std::optional<SignalSelection> selection;
            bool last_value { };
            /// The driver of a resolved slot the program assigns (owner
            /// 12-10, driver bound per activation): binding word 0 the
            /// activation's source of the actual, word 1 the actual's
            /// source count (detail::net_bound_bit); 0 and 0 for an actual
            /// that is not resolved.
            bool net { };
            /// (A net entry.) Every store to the slot is one generated code
            /// makes plain or resolved by the activation's source count, so
            /// the actual may be resolved or not whichever the
            /// representative is (bind_net_store).
            bool flexible { true };
        };
        support::RareVector<ContextualDerived> contextual_derived;
        /// The derived entry of each attribute query, by position.
        static_kernel_detail::RareMap<std::uint32_t, std::uint32_t> attribute_derived;
        /// The slot each entry of a wait names (no_slot: a design signal),
        /// by position (REPLAN R3 step 4c): the thread waits on the
        /// activation's actuals.
        static_kernel_detail::RareMap<std::uint32_t, std::vector<std::uint32_t>> wait_slots;
        /// The slot a signal assignment targets, by position (REPLAN R3
        /// step 4d), and the slots any assignment targets, ascending: the
        /// assignment drives the activation's actual.
        static_kernel_detail::RareMap<std::uint32_t, std::uint32_t> write_slots;
        support::RareVector<std::uint32_t> written_slots;
        /// The running activation's actual per slot, and per slot its
        /// kernel slot's arena offset and index.
        support::RareVector<SignalId> bound_signals;
        support::RareVector<std::uint32_t> bound_slots;
        /// A protected method program's running activation: the design
        /// object per container slot (REPLAN R4, InvokeSubprogram::
        /// containers), which its container operations name
        /// (container_object_of).
        support::RareVector<ContainerObjectId> bound_containers;
        /// H4(b) (owner 12-15, member-level copies): a member of a protected
        /// method's program for one tuple of objects, its container slots
        /// fixed to them (bound_containers) when the kernel is built; the
        /// kernel plans and compiles its slot operands as those objects
        /// (member_object). Its program's other members keep binding per
        /// activation.
        bool fixed_containers { };
        /// The mirrored inputs a resolver member reads (run_resolver), once
        /// known.
        support::RareOptional<std::vector<std::uint32_t>> resolver_inputs;
        support::RareVector<std::uint32_t> lazy_inputs;
        std::uint64_t lazy_stamp { };
        support::RareVector<std::uint32_t> collapse_inputs;
        support::RareVector<std::uint32_t> collapse_outputs;
        /// Operations (sorted positions) that expand_family_accesses made of a
        /// wide dynamic write's later 64-bit pieces: they continue the update
        /// of the piece before them (flag_continues).
        support::RareVector<std::uint32_t> piece_continuations;
        /// The member's operations (operations()). A member restored from
        /// the kernel image without changes to its program's copies them
        /// from operations_source's process table on first use.
        mutable std::vector<Operation> operations_;
        mutable const Impl* operations_source { };
        /// Per operation, the index in dpi_sites_ of an imported DPI call
        /// (plan_dpi_sites), else no_slot; empty when the member has none.
        support::RareVector<std::uint32_t> dpi_site_at;
        /// A program member whose operations are its program's stored ones
        /// (no instance fields, nothing left out, no edit yet) reads them
        /// there (OperationList::plain_storage, REPLAN C2): the first
        /// mutable access copies them (operations_ then holds them).
        /// Readers take the const accessor, which never copies.
        std::shared_ptr<const std::vector<Operation>> operations_shared;
        /// The operations to edit: a shared program's are copied first.
        /// Reads take operations(), which never copies.
        [[nodiscard]] std::vector<Operation>& edit_operations()
        {
            if (operations_source != nullptr) [[unlikely]] {
                materialize_operations();
            }
            if (operations_shared) [[unlikely]] {
                unshare_operations();
            }
            return operations_;
        }
        [[nodiscard]] const std::vector<Operation>& operations() const
        {
            if (operations_source != nullptr) [[unlikely]] {
                materialize_operations();
            }
            if (operations_shared) [[unlikely]] {
                return *operations_shared;
            }
            return operations_;
        }
        /// The operation count without materializing (operations_source)
        /// or copying shared operations.
        [[nodiscard]] std::size_t stored_operation_count() const noexcept
        {
            return operations_shared ? operations_shared->size() : operations_.size();
        }
        /// Replace the operations (no copy of shared ones first).
        void replace_operations(std::vector<Operation> operations)
        {
            operations_source = nullptr;
            operations_shared.reset();
            operations_ = std::move(operations);
        }
        /// The operation count, without materializing a restored member's
        /// operations (operations_source) or copying shared ones.
        [[nodiscard]] std::size_t operation_count() const;
        /// Whether `predicate` holds for some operation of type `Kind`, a
        /// restored member's read in place rather than materialized: only
        /// operations of that kind are expanded (an instance field never
        /// changes an operation's kind).
        template <typename Kind, typename Predicate>
        [[nodiscard]] bool any_operation(Predicate&& predicate) const
        {
            const auto holds = [&](const Operation& operation) {
                const auto* value = operation_get_if<Kind>(&operation);
                return value != nullptr && predicate(*value);
            };
            if (operations_source == nullptr) {
                return std::ranges::any_of(operations(), holds);
            }
            const auto& stored
                = operations_source->processes.program_view(process).operations();
            Operation scratch;
            for (std::size_t at = 0U; at < stored.size(); ++at) {
                if (operation_holds<Kind>(stored.unbound(at))
                    && holds(stored.expanded_ref(at, scratch))) {
                    return true;
                }
            }
            return false;
        }
        void materialize_operations() const;
        void unshare_operations()
        {
            operations_.assign(operations_shared->begin(), operations_shared->end());
            operations_shared.reset();
        }
        MemberRegisterFile registers;
        /// Register value kinds (VHDL delta mode; empty means Logic4).
        support::RareVector<ValueKind> register_kinds;
        support::RareVector<std::uint32_t> container_registers;
        /// Per container register: the private storage a ReadContainerObject
        /// binding copies its memory into (a register the member writes
        /// elements of), or no_container; empty when there is none.
        support::RareVector<std::uint32_t> copy_storage;
        /// Per container register: 1 when a VHDL member's register is the
        /// one object it loads and stores whole (no copy storage: its
        /// element writes are the object's, its write-back publishes it).
        /// Empty when there is none.
        support::RareVector<std::uint8_t> object_aliases;
        [[nodiscard]] bool object_alias(const ContainerRegisterId id) const
        {
            return id < object_aliases.size() && object_aliases[id] != 0U;
        }
        /// Per container register: its reference-format value (a dynamic
        /// array, queue, associative array or other shape the arena does
        /// not hold), copy-on-write as the reference's register file keeps
        /// it; null for the kernel's arrays. Empty when there is none.
        support::RareVector<SharedContainerValue> dynamic_containers;
        /// Per container register (plan_reference_containers): 1 when the
        /// compiled member keeps it in the reference's format (a type the
        /// kernel holds no native container for, a binding of a host
        /// object, or a register an operation moves values between with
        /// such a register); 2 for a register of a kernel array bound to
        /// several objects, which the reference's binding rebinds at run
        /// time (container_registers). The operations naming either run
        /// through KOp::generic. Empty for a member never planned.
        support::RareVector<std::uint8_t> reference_containers;
        [[nodiscard]] bool dynamic_container(const ContainerRegisterId id) const
        {
            return id < dynamic_containers.size() && dynamic_containers[id];
        }
        [[nodiscard]] bool reference_container(const ContainerRegisterId id) const
        {
            return id < reference_containers.size() && reference_containers[id] == 1U
                && dynamic_container(id);
        }
        /// A reference-format or rebound register (reference_containers).
        [[nodiscard]] bool generic_container(const ContainerRegisterId id) const
        {
            return id < reference_containers.size() && reference_containers[id] != 0U;
        }
        /// The program's shared operation body while `operations` still
        /// expands it (null once specialization rewrote them); members
        /// with equal bodies share prune_operations results.
        const void* body_identity { };
        /// The specializer's recipe this member applied (one a member of the
        /// same stored body may share), or null: not specialized, or by a
        /// recipe of its own (compile_or_copy_body keys copies by it).
        const void* specialize_recipe { };
        /// Runtime-owned call stack and automatic callable frames.
        support::RareVector<InstructionIndex, true> call_stack;
        struct Frame {
            std::uint32_t identity { };
            /// The call-stack depth of the call it saves for (the number of
            /// return targets before that call), so a disable that ends the
            /// call restores it (IEEE 1800-2023 9.6.2).
            std::uint32_t depth { };
            std::vector<RegisterId> ids;
            std::vector<PackedLogic4> values;
            /// Behavioral members also save string values and container
            /// register bindings.
            std::vector<StringRegisterId> string_ids;
            std::vector<KernelString> strings;
            std::vector<ContainerRegisterId> container_ids;
            std::vector<std::uint32_t> containers;
            /// Per container_ids entry: the saved reference-format value,
            /// or null.
            std::vector<SharedContainerValue> dynamic;
            std::size_t bytes { };
        };
        /// A compiled body whose recursive callables keep real frames
        /// (CompiledBody::frame_stack_base) holds their registers on its
        /// frame stack; the frames here are then the runtime's part of the
        /// frames that list strings or containers (frame_storage), without
        /// registers, one per such compiled frame in the same order, merged
        /// into the reference's frames when the member leaves compiled code
        /// (export_compiled_frames).
        support::RareVector<Frame, true> frames;
        std::size_t frame_bytes { };
        /// Contents of private arrays an automatic frame lists, saved at
        /// CallableFramePush and restored at CallableFramePop of the
        /// callables in private_frame_identities (sorted); those frame
        /// operations run this bookkeeping, compiled code included. The
        /// running thread owns the stack.
        struct SavedArray {
            ContainerRegisterId id { };
            std::uint32_t container { };
            std::vector<std::uint64_t> words;
        };
        support::RareVector<SavedArray, true> saved_arrays;
        /// Where each private frame's arrays start in saved_arrays, and the
        /// call-stack depth of its call (as Frame::depth).
        struct ArrayMark {
            std::size_t mark { };
            std::uint32_t depth { };
        };
        support::RareVector<ArrayMark, true> saved_array_marks;
        support::RareVector<std::uint32_t> private_frame_identities;
        [[nodiscard]] bool private_frame(const std::uint32_t identity) const
        {
            return std::ranges::binary_search(private_frame_identities, identity);
        }
        /// Out of line (C4): most members of a large SV design run from
        /// their operations (rs_thru_tb: 1852 of 51959 compiled), and an
        /// inline CompiledBody (832 B) made every member carry it.
        support::RareOptional<CompiledBody> compiled;
        NativeUnit native;
        /// Behavioral members: string registers shared by the member's
        /// threads (fsim's KernelString, which generated code reads and
        /// writes in place), and the signal/edge list of WaitSensitivity.
        support::RareVector<KernelString> strings;
        support::RareVector<Sensitivity> wait_sensitivity;
        /// VHDL members with a specialized body (specialize_member): the
        /// original operation each operation stands for; empty otherwise.
        support::RareVector<InstructionIndex> origin;
        /// Without the debug plan, the operations that stand for the program
        /// operations left out (copy_member_operations); empty otherwise.
        support::RareVector<InstructionIndex> stripped_origin;
        /// Whether operation `pc` begins a statement: a debug point (every
        /// statement has one), which a kernel without the debug plan runs
        /// as a no-op.
        [[nodiscard]] bool statement_start(const InstructionIndex pc) const
        {
            const auto& ops = operations();
            return pc < ops.size() && operation_holds<DebugPoint>(ops[pc]);
        }
        /// The program operation operation `pc` stands for.
        [[nodiscard]] InstructionIndex original_instruction(
            const InstructionIndex pc) const noexcept
        {
            if (pc < origin.size()) {
                return origin[pc];
            }
            return pc < stripped_origin.size() ? stripped_origin[pc] : pc;
        }
        /// The debug points (by operation) some thread of the member has
        /// reached.
        support::RareVector<std::uint8_t> debug_hit;
        mutable support::RareVector<std::uint64_t> debug_defined;
        // (Scalars last, 4-byte then 1-byte, so the struct has no
        // padding holes: about 52k members on the SV rs_thru_tb run, Q-C4-7b.)
        ProcessId process { };
        /// A shared subprogram program's member (gate BF P1): its
        /// SubprogramId, else no_slot. Nothing schedules it: an invoking
        /// thread runs it to its ReturnSubprogram (invoke_subprogram), and
        /// `process` names the invoking process meanwhile, whose reports
        /// and failures the program's are.
        std::uint32_t subprogram { static_kernel_detail::no_slot };
        /// A program member specialized on constant arguments (REPLAN R7
        /// S7): its program_specializations_ entry, else no_slot.
        std::uint32_t program_specialization { static_kernel_detail::no_slot };
        /// A program that drives signals (step 4d) runs as one member per
        /// invoking process, whose drivers its assignments edit (IEEE
        /// 1076-2008 10.5.2.1: a procedure executes in its caller's
        /// process): the scheduled member of that process, else no_slot.
        std::uint32_t driver { static_kernel_detail::no_slot };
        /// The thread the member started as (spawn_thread without a parent).
        std::uint32_t root_thread { static_kernel_detail::no_slot };
        /// A non-final process of a program (program_members_), and whether
        /// its thread has ended (the reference's halted program process).
        std::optional<std::uint32_t> program_owner;
        std::uint32_t body_begin { };
        std::uint32_t body_end { };
        /// Where expand_family_accesses appended its operations to a member
        /// that is not compiled whole (0: none); the operations between
        /// body_end and here are not part of the compiled body.
        std::uint32_t family_expansion_begin { };
        std::uint32_t exit_alt { static_kernel_detail::no_slot };
        std::uint32_t level { };
        /// Handovers to full code (FastRun::two_state_runs counts the runs);
        /// a member that keeps meeting X or 'U' values stops running
        /// two-state code.
        std::uint32_t two_state_deopts { };
        /// While two-state code is off: full runs since it went off, and
        /// the count at which known registers turn it back on (doubling
        /// each time; X before a reset need not last).
        std::uint32_t off_runs { };
        std::uint32_t off_retry { 256U };
        std::uint32_t partition_key { static_kernel_detail::no_slot };
        std::uint32_t partition { static_kernel_detail::no_slot };
        std::uint32_t position { };
        /// split_gate_delay took the member out of this partition's pass: the
        /// partition still polls its inputs (DissolvedPartition::retired)
        /// and schedules it, so a graft that moves its reads moves that
        /// polling too.
        std::uint32_t retired_partition { static_kernel_detail::no_slot };
        /// VHDL: where the process prologue enters the body (the original
        /// body_begin, before specialization).
        std::uint32_t prologue_end { };
        /// The thread whose call stack the compiled body still holds since
        /// its last run (Thread::stack_resident), or no_slot.
        std::uint32_t resident_thread { static_kernel_detail::no_slot };
        /// The kernel container record of storage `strings` through which
        /// compiled code reaches `strings` (KOp::str), and the scratch
        /// string register a concatenation that reads its destination after
        /// the first operand builds its result in (always left empty); both
        /// no_slot until hold_string_file.
        std::uint32_t string_file { static_kernel_detail::no_slot };
        std::uint32_t string_scratch { static_kernel_detail::no_slot };
        /// Debugger plan: the operation of the last debug point any thread
        /// of the member reached, and the registers that may have been
        /// written before it (debug_register_defined).
        std::uint32_t debug_pc { static_kernel_detail::no_slot };
        /// The operation of the last debug point of any kind a thread of the
        /// member reached, a frame's entry included: where the registers that
        /// may have been written are taken (a frame's formals and locals are
        /// written before its entry point, IEEE 1800-2023 37.43).
        std::uint32_t debug_reached_pc { static_kernel_detail::no_slot };
        mutable std::uint32_t debug_defined_pc { static_kernel_detail::no_slot };
        StaticKernelMemberKind kind { };
        /// Its program runs an activation (a recursive invocation keeps
        /// that activation's state aside).
        bool subprogram_active { };
        /// A program member whose activations may run without a thread
        /// (direct_activation): 0 not decided yet, 1 yes, 2 no.
        std::uint8_t direct_activation { };
        /// The representatives name distinct kernel slots none of its
        /// operations names directly: compiled fields map back to slots.
        bool contextual_compilable { };
        /// Its operations invoke a program with window registers (REPLAN R4
        /// static link), which the kernel passes as copies
        /// (add_subprogram_members): its operations are not its program's.
        bool binds_windows { };
        /// A VHDL process (delta rounds); otherwise SystemVerilog.
        bool vhdl { };
        /// A VHDL-2019 process: reports and assertions follow the std.env
        /// controls (report_vhdl).
        bool vhdl_2019 { };
        bool run_at_start { };
        /// A behavioral thread that starts in the delta after time zero's.
        bool start_late { };
        /// A behavioral thread armed at its first static wait before the
        /// once members run (prepare_behavioral).
        bool prearmed { };
        /// A behavioral process that is not initialized (an implicit
        /// signal's driver): armed on its static sensitivity without
        /// running, then run from its first operation (prepare_behavioral).
        bool start_waiting { };
        /// always_comb/always_latch (ProcessStartupPhase::after_procedures):
        /// starts after the initial and always procedures.
        bool after_procedures { };
        /// A final procedure (IEEE 1800-2023 9.2.3): never starts with the
        /// others; run_finals schedules it at the end of simulation.
        bool final_block { };
        /// A package static initializer (run_startup_member).
        bool package_startup { };
        /// A VHDL update-commit program (run_resolver): never starts; the
        /// host's update commit runs one pass per resolution or conversion.
        bool resolver { };
        /// The scheduler region its threads resume in (IEEE 1800-2023 4.4.2):
        /// a concurrent assertion's process runs in the Observed region, a
        /// program's in the Reactive region. Such threads run from the
        /// hosted region lists (ready_thread), outside the kernel's rounds.
        SchedulerPhase phase { SchedulerPhase::active };
        /// Runs assertion operations (sampled reads, SvaOperation) or leaves
        /// the Active region (WaitRegion). Such a member compiles like any
        /// other behavioral member (the monitor step and the sampled read
        /// are effect calls into the assertion services); the flag keeps the
        /// kernel from closing over the host's regions (`closed_`).
        bool assertion { };
        bool program_ended { };
        /// Dead logic: never scheduled; materialize evaluates it from the
        /// slots in lazy_inputs (its whole sensitivity) when a slot it
        /// writes is read. lazy_stamp is the lazy_epoch_ of its last run.
        bool lazy { };
        /// VHDL delta collapsing (plan_delta_collapse): the planner admitted
        /// the member; collapse_inputs are its sensitivity slots (they cover
        /// every read) and collapse_outputs the slots it drives.
        bool collapse { };
        /// StaticKernelMemberSpec::first_delta: what it writes changes at
        /// most once per time step, by the update phase of its first delta.
        bool first_delta { };
        /// A port-association conversion (StaticKernelMemberSpec::
        /// conversion_target): never scheduled; run_conversions runs it in
        /// the update phase that changes one of its sources.
        bool conversion { };
        /// build_fresh inlined the calls of the body (static_kernel_inline_calls).
        bool inlined_calls { };
        /// The kernel holds this compiled member's reference-format
        /// registers (commit_dynamic_containers): a run of its reference
        /// operations borrows them (HeldContainerLoan).
        bool holds_kernel_dynamic { };
        /// Those registers are lent to a run of its reference operations
        /// (HeldContainerLoan). A compiled member's reference-format
        /// registers (reference_containers) stay so all the time (their
        /// operations run through KOp::generic), so `dynamic_containers`
        /// is not empty between loans.
        bool kernel_dynamic_lent { };
        /// Every register's X plane and 'U' mask is zero, so two-state code
        /// may run; rechecked after any other run.
        bool registers_known { };
        bool two_state_off { };
        /// The body assigns one signal more than once in a run, so an
        /// intermediate value is visible to the members it wakes.
        bool rewrites_signal { };
        /// An Active-region update of a slot it reads wakes it again
        /// (build_fresh); it is not partitioned.
        bool wakes_itself { };
        /// VHDL delta mode: the next run starts at operation 0.
        bool fresh { };
        /// VHDL delta mode: a register holds a value compiled code cannot
        /// represent, so the member runs on the reference evaluator.
        bool generic_mode { };
        /// Automatic frames are no-ops (isolated callables, no recursion);
        /// both tiers skip them so a deoptimization can continue mid-call.
        bool frames_elided { };
        /// Threads of this member can hold an automatic callable frame
        /// across a suspension (static_kernel_fork_holds_suspended_frame):
        /// each thread keeps its callable contexts (Thread::contexts), and
        /// the member runs on the operation tier.
        bool thread_contexts { };
        /// A Fork gives its children copies of the register frame
        /// (isolate_register_frame: an assertion attempt's locals): each
        /// such child keeps its own frame (Thread::isolated), and the member
        /// runs on the operation tier, whose registers are the frame.
        bool isolated_forks { };
    };

    struct Partition {
        std::vector<std::uint32_t> members;
        std::uint32_t level { };
        CompiledBody program;
        NativeUnit native;
        /// The loads forward_partition_stores made register copies, as
        /// (instruction, arena offset) pairs: dissolve_member restores those
        /// of its member's stores.
        std::vector<std::uint32_t> forwarded;
    };

    /// A partition with members a foreign write gated (dissolve_member):
    /// a gated member runs in a pass only when an entry of its sensitivity
    /// changed since it last ran. Readers of position p are
    /// readers[begin[p], begin[p + 1]); seen holds their values at its last
    /// run, and due marks a member to run regardless (the partition was
    /// queued when it was gated).
    struct DissolvedPartition {
        std::vector<std::uint32_t> begin;
        /// Reader::member is a slot, or an input | partition_tag.
        std::vector<Reader> readers;
        std::vector<PackedLogic4> seen;
        std::vector<std::uint8_t> due;
        std::vector<std::uint8_t> gated;
        /// A member split_gate_delay moved out of the partition: it never
        /// runs in a pass; when it is due the kernel schedules it as a
        /// member of its own (empty until the first split).
        std::vector<std::uint8_t> retired;
    };

    /// A deduplicated scheduling target for whole-slot readers: a member, or
    /// a partition (tagged) with the earliest reader position in it.
    struct ScheduleTarget {
        std::uint32_t id { };
        std::uint32_t min_position { };
    };

    /// Ranged readers [begin, end) of one slot that schedule the same
    /// target: a partition (id | partition_tag) or a member.
    struct RangedGroup {
        std::uint32_t id { };
        std::uint32_t begin { };
        std::uint32_t end { };
    };

    struct Slot {
        SignalId signal { };
        std::uint32_t width { };
        std::uint32_t words { };
        /// Two planes (aval, bval) or four (Logic9 codes).
        std::uint32_t planes { 2U };
        std::uint32_t offset { };
        /// After build_schedule_targets: only ranged readers, ordered by
        /// `ranged` group.
        std::vector<Reader> readers;
        std::vector<RangedGroup> ranged;
        /// Slots with many ranged readers index them by bit chunk of
        /// 1 << chunk_shift bits: chunk c holds the ascending reader indices
        /// chunk_readers[chunk_begin[c], chunk_begin[c + 1]). Empty
        /// otherwise; reader_group is each indexed reader's group id.
        std::uint32_t chunk_shift { };
        std::vector<std::uint32_t> chunk_begin;
        std::vector<std::uint32_t> chunk_readers;
        std::vector<std::uint32_t> reader_group;
        std::vector<ScheduleTarget> targets;
        std::vector<EdgeReader> edges;
        Logic4 edge_seen { Logic4::x };
        bool trigger_pending { };
        std::uint32_t trigger_position { };
        bool output { };
        bool output_pending { };
        /// Changed during or after this activation's NBA commit: published
        /// in the NBA region; otherwise in the Active region.
        bool publish_nba { };
        /// Written by VHDL members: published in the generic domain.
        bool vhdl_written { };
        /// The offset of the slot's published value in published_: fixed by
        /// the build for the design's outputs, by the order of the watches
        /// for an output a watch added.
        std::uint32_t published { static_kernel_detail::no_slot };
        std::vector<WriterRegion> writers;
        bool disjoint_writers { true };
        /// No reader, output or edge needs to hear about writes: every reader
        /// runs later in the writers' own partition pass.
        bool silent { };
        /// The lazy members that write the slot.
        std::vector<std::uint32_t> lazy_writers;
        /// A combinational member writes the slot in the NBA region
        /// (IEEE 1800-2023 4.5): readers see the value only after the commit,
        /// so no reader can be ordered after the writer within one pass.
        bool deferred_write { };
        /// The first writer; the run's last one is last_writer_[slot].
        ProcessId last_writer { };
        /// Writes record their member's process in last_writer_: the slot has
        /// several writer processes and publish and materialize commit its
        /// value as the last one's (their regions overlap or are not known;
        /// disjoint writers commit each their own region).
        bool tracks_writer { };
        /// A mirror of a host signal members read; refreshed by scan_inputs.
        bool mirror { };
        /// A SystemVerilog net on a VHDL inout whose sources overlap: the slot
        /// holds four states, the resolution of the sources' values, and
        /// every write resolves it (resolve_net_words, and generated code).
        /// Also a std_logic VHDL signal that several processes drive over
        /// common elements (IEEE 1076-2019 14.7.3.2): the slot then holds
        /// nine states (planes 4, the code planes of an unresolved
        /// nine-value slot), the std_logic_1164 resolution of the values of
        /// the sources that drive each element.
        bool resolved { };
        /// A resolved VHDL signal of two planes whose resolution function
        /// is the design's own (IEEE 1076-2019 4.6): its sources are its
        /// drivers in the resolver's order (VhdlSignalResolver::drivers),
        /// and the update phase runs the function over them
        /// (resolve_user_slot).
        bool user { };
        /// An inout formal that takes its effective value from its actual
        /// (a wire) and gives the actual its driving value (IEEE 1076-2019
        /// 14.7.3.2, 14.7.3.3): the slot of its driving-value mirror, which
        /// the resolution of this slot's sources (the formal's own drivers)
        /// writes instead of this slot's value (resolve_user_slot). The
        /// maximum for any other slot.
        std::uint32_t driving_slot { std::numeric_limits<std::uint32_t>::max() };
        /// The position of this slot in the chain of split formals: the
        /// depth below the slot that holds the resolved actual (zero for
        /// any other slot). The update phase resolves the deeper ones first.
        std::uint32_t level { };
        /// The driving-value mirror of a split formal (driving_slot of
        /// another slot): the host's copy takes each value at once, in the
        /// order the kernel computes them (the formals' order, innermost
        /// first), as the host's own drain commits them.
        bool split_mirror { };
        /// A resolved slot of nine states (a std_logic signal).
        [[nodiscard]] bool nine() const noexcept
        {
            return resolved && planes == 4U;
        }
        /// A resolved slot's sources, in the host's driver order: source k's
        /// value is four Logic9 code planes of `words` words each at arena
        /// offset + (P + 4 k) * words, right after the slot's P value planes
        /// (two, or four for a slot of nine states). With K sources these
        /// (P + 4 K) * words words are the slot's current block; the next
        /// block of the same layout follows at offset + (P + 4 K) * words,
        /// and one flag word after it, at offset + 2 * (P + 4 K) * words
        /// (the pending flag). A VHDL assignment resolves into the next
        /// block at the write (the flag copies the current block there
        /// first); the update phase copies the next block over the current
        /// one (commit_writes). A SystemVerilog write lands in the current
        /// block and, while the flag is set, in the next one. In a slot of
        /// nine states, and in a split formal of two planes, a source's
        /// element that its process does not drive holds the code 1111 (no
        /// driver): the resolution skips it, and the driver's public value
        /// reads 'Z' there (net_source_value).
        std::vector<ProcessId> net_processes;
    };

    struct Input {
        SignalId signal { };
        PackedLogic4 cached;
        std::uint32_t mirror { static_kernel_detail::no_slot };
        /// Host value revision at the last scan.
        std::uint64_t revision { };
        /// The host's event stamp of the signal at the last scan. A VHDL
        /// signal that changed and returned to the scanned value inside one
        /// update phase (two forces in one cycle) still had an event.
        std::optional<std::pair<SimulationTick, std::uint64_t>> event_seen;
        /// The time and delta of a host deposit (Interpreter::deposit_signal,
        /// generic origin): the host wakes SystemVerilog readers in the
        /// next delta, so a scan of that delta leaves the change for later.
        std::optional<std::pair<SimulationTick, std::uint64_t>> deposited;
        /// The host's transaction stamp of the signal at the last scan, for
        /// threads that wait on its transactions (transaction_inputs_).
        std::optional<std::pair<SimulationTick, std::uint64_t>> transaction_seen;
        std::vector<Reader> readers;
        std::vector<EdgeReader> edges;
        /// No process writes the signal (StaticKernelRuntimeSpec::
        /// unwritten_inputs).
        bool unwritten { };
        /// One member process drives the signal (StaticKernelRuntimeSpec::
        /// sole_writer_inputs).
        bool sole_writer { };
        /// The sole writer's Active update is in `cached` ahead of the host's
        /// commit (deliver_host_write): the commit's revision bump is that
        /// update, which already woke the readers, not a new event.
        bool mirrored_ahead { };
    };

    struct Container {
        ContainerObjectId object { };
        ContainerType type;
        std::uint32_t count { };
        StaticKernelContainerStorage storage {
            StaticKernelContainerStorage::elements
        };
        std::uint32_t element_words { };
        std::uint32_t element_offset { };
        /// Storage elements: the planes of each element word (2: aval and
        /// bval; 4 with the 'U' and weak masks of nine-valued elements,
        /// ContainerType::logic9_elements), each element_words words, an
        /// element element_stride() words.
        std::uint32_t element_planes { 2U };
        [[nodiscard]] std::uint32_t element_stride() const noexcept
        {
            return element_planes * element_words;
        }
        std::vector<std::uint32_t> element_slots;
        std::uint32_t packed_slot { static_kernel_detail::no_slot };
        /// Storage dynamic: the container's entry in dynamic_headers_.
        std::uint32_t dynamic_header { static_kernel_detail::no_slot };
        /// Storage strings: the member whose string registers it is.
        std::uint32_t string_member { static_kernel_detail::no_slot };
        /// Storage packed_signal of a flat aggregate: an element's bits
        /// (its leaves' widths).
        std::uint32_t element_bits { };
    };

    struct FamilyLeaf {
        std::uint32_t slot { };
        std::uint32_t offset { };
        std::uint32_t width { };
    };

    struct Family {
        SignalId proxy { };
        std::uint32_t width { };
        std::vector<FamilyLeaf> leaves;
    };

    enum class PendingKind : std::uint8_t {
        whole,
        slice,
        element,
        element_part,
        /// A host signal's NBA update from an Active member (queue_host_update):
        /// `target` is the signal, `offset` the slice's (host_slice).
        host,
        host_slice,
        /// An Active member's other NBA-region event the host performs
        /// (queue_host_task): a `->>` trigger of an event object (IEEE
        /// 1800-2023 15.5.1), a string variable's update or a host-kept
        /// array's or array element's update (10.4.2). `task`
        /// performs it, `target` is the stable order and `offset` the
        /// scheduler phase it would take as the host's own event.
        host_task,
    };
    /// A host entry: committed by commit_host_update, in its queue place.
    [[nodiscard]] static constexpr bool host_pending(const PendingKind kind) noexcept
    {
        return kind == PendingKind::host || kind == PendingKind::host_slice
            || kind == PendingKind::host_task;
    }

    struct Pending {
        PendingKind kind { };
        std::uint32_t member { };
        InstructionIndex instruction { };
        std::uint32_t target { };
        std::uint32_t offset { };
        PackedLogic4 value;
        PackedLogic4 index;
        PackedLogic4 base;
        bool signed_index { };
        bool linear_index { };
        DynamicPartIndex part;
        /// The event a host_task entry performs.
        Scheduler::Task task;
        /// The host_task writes a host object the kernel's inputs may read:
        /// they are scanned again once it has (host_object_written).
        bool host_object { };
        /// A VHDL null transaction of a resolved slot's driver (1 bus, 2
        /// register; set_net_null); `value` only gives its width.
        std::uint8_t null { };
    };

    /// One deferred nonblocking write, in program order. Narrow slot and
    /// memory element writes are plain data; others refer to a generic
    /// Pending by index.
    enum class NbaKind : std::uint8_t {
        slot,
        element,
        element_part,
        generic,
    };

    struct NbaEntry {
        NbaKind kind { };
        bool linear_index { };
        std::uint32_t member { };
        std::uint32_t target { };
        std::uint32_t offset { };
        std::uint32_t width { };
        std::uint32_t index_width { };
        InstructionIndex instruction { };
        Word value { };
        Word index { };
        Word base { };
        const DynamicPartIndex* part { };
        /// VHDL slot writes: 'U' elements of value; element writes of a
        /// four-plane array also its weak elements.
        std::uint64_t unknown { };
        std::uint64_t weak { };
    };

    // Storage access.
    [[nodiscard]] Word slot_word(std::uint32_t slot) const noexcept
    {
        const auto offset = slots_[slot].offset;
        return { arena_[offset], arena_[offset + 1U] };
    }
    [[nodiscard]] PackedLogic4 slot_value(std::uint32_t slot) const;
    void write_slot_word(std::uint32_t slot, Word value, std::uint32_t offset,
        std::uint32_t width, std::uint32_t member);
    /// The value of a flat aggregate the host bridges to a kernel slot
    /// (storage packed_signal), and its blocking write (the reference's
    /// binding and write-back; DynOp::aggregate_unpack, aggregate_pack).
    [[nodiscard]] ContainerValue bridged_aggregate_value(std::uint32_t container) const;
    /// A flat aggregate or packed memory in a kernel variable's two-plane
    /// slot (storage packed_signal), whose binding into a kernel container
    /// unpacks the slot's fields (DynOp::aggregate_unpack) and whose
    /// blocking write from one packs them (aggregate_pack).
    [[nodiscard]] bool bridged_object(std::uint32_t container) const noexcept;
    /// KOp::mem_copy's form for these arrays (KInst::sub): 1 the arena words
    /// of two kernel-held arrays, 2 two packed memories' slot fields, 3 the
    /// elements between a kernel-held array and a packed memory, 0 the
    /// runtime's copy.
    [[nodiscard]] std::uint8_t memory_copy_form(std::uint32_t destination,
        std::uint32_t source) const noexcept;
    /// KInst::width of a mem_copy of that form: the slot's width (2), the
    /// element width (3), else 0.
    [[nodiscard]] std::uint32_t copy_form_width(std::uint8_t form,
        std::uint32_t destination) const noexcept;
    void set_bridged_aggregate_value(std::uint32_t container, const ContainerValue& value,
        std::uint32_t member, InstructionIndex instruction);
    /// DynOp::aggregate_unpack / aggregate_pack on the bytecode tier.
    void aggregate_slot_transfer(const CompiledBody& body,
        const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    void write_slot_value(std::uint32_t slot, const PackedLogic4& value,
        std::optional<std::uint32_t> offset, std::uint32_t member,
        InstructionIndex instruction);
    /// `changed_mask` holds the changed bits starting at `field_offset`.
    void slot_changed(std::uint32_t slot, std::uint64_t changed_mask,
        const std::uint64_t* before, std::uint32_t field_offset = 0U);
    /// slot_changed's work beyond the notify targets (ranged readers,
    /// outputs, waiters, edges).
    void slot_changed_general(std::uint32_t slot, std::uint64_t changed_mask,
        const std::uint64_t* before, std::uint32_t field_offset);
    /// A write reached a slot whose signal a foreign library forced or
    /// assigned (override_changed): puts the overridden bits back, which the
    /// write hid (IEEE 1800-2023 10.6.2, 10.6.1), and returns `changed_mask`
    /// without them. `before` is slot_changed's: a change of the whole slot
    /// when not null.
    [[nodiscard]] std::uint64_t restore_override(std::uint32_t slot,
        std::uint64_t changed_mask, std::uint32_t field_offset,
        const std::uint64_t* before);
    /// restore_override for one 64-bit field of a wide slot (a wide write
    /// notifies its fields one at a time): hands the field to the host's
    /// stored layer as a slice of the writer's and puts back only the
    /// field's overridden bits.
    [[nodiscard]] std::uint64_t restore_override_field(std::uint32_t slot,
        std::uint64_t changed_mask, std::uint32_t field_offset);
    /// The bits [offset, offset + width) of an output slot as slices of its
    /// writers' values (publish_slot's commit or staging, for a field).
    void publish_slot_field(std::uint32_t slot, std::uint32_t offset,
        std::uint32_t width);
    /// Builds the slot's chunk index of its ranged readers.
    static void index_ranged_readers(Slot& slot);
    [[nodiscard]] Logic4 slot_edge_bit(std::uint32_t slot) const noexcept;
    void store_slot_bits(std::uint32_t slot, const PackedLogic4& value,
        std::uint32_t offset);
    /// The VHDL update phase: commit_writes, then the collapsed members its
    /// changes woke, each set of them committed in turn (run_collapsed).
    void commit_round();
    /// Applies the queued VHDL assignments and reports the changed slots;
    /// then runs the conversions the changes queued (run_conversions).
    void commit_writes();
    void run_collapsed();
    /// FSIM_PROFILE_KERNEL cone census: profile_cone_of_ and its cones.
    void profile_cone_census_setup();
    /// The members a change of `slot` wakes (after notify planning: the
    /// whole-slot targets and the ranged readers); a partition target is
    /// passed as no_slot.
    template <typename Visit>
    void for_each_wake_reader(const std::uint32_t slot, Visit&& visit) const
    {
        for (const auto& target : slots_[slot].targets) {
            visit((target.id & static_kernel_detail::partition_tag) != 0U
                    ? static_kernel_detail::no_slot : target.id);
        }
        for (const auto& reader : slots_[slot].readers) {
            visit(reader.member);
        }
    }
    /// Port-association conversions (IEEE 1076-2008 14.7.3.3), as the
    /// host's update commit runs them (drain_vhdl_resolutions): first in,
    /// first out, each committed before the next runs and each at most once
    /// per update phase.
    void run_conversions();
    /// The conversions' initial values (14.7.5.2), with the wires', before
    /// any activation: no events; the host's copies of the formals follow.
    void settle_conversions();
public:
    /// Give the host's copies of the signals the kernel initialized at its
    /// build (resolved, split, converted and GUARD signals, IEEE 1076-2019
    /// 14.7.5.2) their initialized values, as the host's own initialization
    /// leaves its signals: what the host, a trace and the foreign interfaces
    /// read before the first cycle. Not an event.
    void publish_initialized_values();
private:
    /// Each slot's conversion members, in the host's dependents order.
    std::vector<std::vector<std::uint32_t>> slot_conversions_;
    std::vector<std::uint32_t> conversion_members_;
    /// The member of each shared subprogram program a member invokes, by
    /// SubprogramId (no_slot for the others; gate BF P1), and the widths of
    /// its interface registers the invocations copy (SubprogramCopy::width,
    /// 0 when they differ or one is unknown).
    std::vector<std::uint32_t> subprogram_members_;
    /// Per program, 1 when it drives signals (a signal assignment, or an
    /// invocation of such a program): it runs as one member per invoking
    /// process (Member::driver), found by SubprogramId << 32 | ProcessId.
    std::vector<std::uint8_t> subprogram_drives_;
    std::unordered_map<std::uint64_t, std::uint32_t> driving_members_;
    /// Per program, the slots its assignments make later transactions on
    /// (a delay, rejection, transport or waveform; directly or through an
    /// invocation passing the slot on; REPLAN R3 step 4d-2): its invoking
    /// process's driver of the actual may hold pending transactions
    /// (member_projects).
    std::vector<std::vector<std::uint32_t>> subprogram_projected_slots_;
    std::vector<std::vector<std::pair<RegisterId, std::uint32_t>>>
        subprogram_interface_widths_;
    /// Per program and container register, 1 when an invocation copies it
    /// in or out with a caller register of another type (or one of no
    /// known type): both registers stay reference-format and share the
    /// value, as the reference's invoke_subprogram does. Every other copy
    /// converts between the two registers' formats (REPLAN R7 S3b,
    /// invocation_copy_in, store_container_result).
    std::vector<std::vector<std::uint8_t>> subprogram_shared_containers_;
    /// Per program and container register, 1 when every invocation of the
    /// program copies a value in (SubprogramCopy, not out): an activation
    /// starts from that value, not its type's default (run_activation_body).
    std::vector<std::vector<std::uint8_t>> subprogram_copied_in_;
    [[nodiscard]] bool shared_subprogram_container(const SubprogramId program,
        const std::uint32_t reg) const
    {
        return program >= subprogram_shared_containers_.size()
            || (reg < subprogram_shared_containers_[program].size()
                && subprogram_shared_containers_[program][reg] != 0U);
    }
    /// Per program, 1 when the kernel may hold its container registers
    /// natively as a process's (plan_reference_containers): no
    /// activation of it is ever set aside, as a recursive or suspending
    /// program's is (capture_activation keeps only reference values).
    std::vector<std::uint8_t> subprogram_native_containers_;
    /// Each program's container registers as an activation starts: the
    /// default value of each register's type (copy-on-write, as the
    /// reference's invoke_subprogram makes them).
    std::vector<std::vector<Impl::SharedContainerValue>>
        subprogram_container_defaults_;
    /// The ReturnSubprogram of the running activation was reached; the
    /// activations nested on the host stack.
    bool subprogram_returned_ { };
    std::uint32_t subprogram_depth_ { };
    /// Whether a program (or one it invokes) may suspend the invoking
    /// thread (a VHDL procedure's wait, STOP, FINISH: IEEE 1076-2008 10.2,
    /// 16.5); its invocations are thread boundaries.
    /// The programs that may reach a STOP or FINISH, themselves or through
    /// those they invoke (Q-H4-OWNER-3).
    std::vector<std::uint8_t> subprogram_stops_;
    std::vector<std::uint8_t> subprogram_suspends_;
    [[nodiscard]] bool subprogram_suspends(const SubprogramId id) const noexcept
    {
        return id < subprogram_suspends_.size() && subprogram_suspends_[id] != 0U;
    }
    /// A shared program's member specialized on the constant arguments of
    /// some of its invocations (REPLAN R7 S7, machine code only: the
    /// program stays one generic body): the operation its activation ends
    /// at (the ReturnSubprogram), the constants its in copies give it
    /// (sorted by register), and the registers its out copies read there.
    struct ProgramSpecialization {
        std::uint32_t stop { };
        std::vector<std::pair<RegisterId, PackedLogic4>> constants;
        std::vector<std::uint64_t> live_at_stop;
        /// The registers its packed in copies write (an activation's only
        /// writes into its register file: container defaults are its
        /// containers'), constant arguments included.
        std::vector<RegisterId> copied_in;
        /// Those of them the copy writes and no operation reads (its
        /// compiled body reads the others first, live_at_entry): a
        /// two-state run clears the X and 'U' marks the in copy left in them
        /// (an argument passed to be written, as a function result's
        /// default), which two-state code does not write.
        std::vector<RegisterId> unread;
        /// REPLAN R7 S5 packed actuals: a container in copy of one of its
        /// sites whose actual the invoking operations build in the site's
        /// block from a packed register (a create of constant bounds, a
        /// from_packed of that register, copies of the container).
        struct PackedActual {
            std::uint32_t caller { };
            std::uint32_t at { };
            ContainerRegisterId actual { };
            ContainerRegisterId formal { };
            RegisterId value { };
            /// The actual's width in bits (its elements' whole width, which
            /// every operation writing `value` writes).
            std::uint32_t width { };
            /// Its index range and element width (the create's constant
            /// bounds): a copy's formal of this shape holds `width` bits.
            std::int64_t left { };
            std::int64_t right { };
            bool descending { };
            std::uint32_t element_width { };
            /// The operations that build the actual, and their containers.
            std::vector<std::uint32_t> builds;
            std::vector<ContainerRegisterId> containers;
        };
        std::vector<PackedActual> packed_actuals;
        /// Its sites (every one needs a packed actual for a formal to be
        /// passed packed: apply_packed_actuals).
        std::size_t sites { };
    };
    /// REPLAN R7 S5: specializes the program copies before the members are
    /// compiled, and passes packed the in formals a copy only reads whole
    /// (one to_packed): their sites' invocations copy the packed register the
    /// actual was built from, whose building operations go when nothing
    /// else reads them. Per member: 0 not done, else 1 + specialized, and
    /// the operation count before specialization.
    /// A specialized program copy's local arrays of one constant shape
    /// (owner 12-10, gate BF C1) become packed registers: a create of
    /// constant bounds and element is a constant, an element access at a
    /// constant index in range an insert or extract, an attribute a
    /// constant, a whole read a copy. A local any other operation names
    /// stays a container.
    void pack_constant_locals(std::uint32_t member_index);
    /// Per program, the container registers any invocation copies in or
    /// out (pack_constant_locals; filled on first use).
    std::vector<std::vector<ContainerRegisterId>> program_bound_containers_;
    bool program_bound_containers_ready_ { };
    void apply_packed_actuals(std::vector<std::uint8_t>& done,
        std::vector<std::uint32_t>& original_size);
    std::vector<ProgramSpecialization> program_specializations_;
    /// A program copy's (Member::program_specialization) in copied
    /// registers: those an operation reads are live at the body's entry
    /// (CompiledBody::live_at_entry), those it only writes unread
    /// (ProgramSpecialization::unread, run_behavioral_code).
    void note_program_copy_reads(const Member& member, CompiledBody& body);
    /// Of `candidates`, the registers every path from the member's entry
    /// to its ReturnSubprogram writes whole (note_program_copy_reads).
    [[nodiscard]] static std::vector<RegisterId> always_written_at_return(
        const Member& member, std::vector<RegisterId> candidates);
    /// Each program's (SubprogramId) registers the packed in copies of its
    /// invocations write. A member of the program that is no program copy
    /// keeps no entry liveness: before its two-state code runs, these hold
    /// known values (run_behavioral_code, a site's live checks), else the
    /// full code runs, which keeps an unknown argument unknown (audit r26
    /// F1: a 'U' or 'X' argument after a known call read as 0 or 1).
    /// Filled once the members' bodies are given (compile_once).
    std::vector<std::vector<RegisterId>> program_in_copies_;
    bool program_in_copies_ready_ { };
    void note_program_in_copies();
    /// The registers of program_in_copies_ two-state code reads as
    /// one-word values of `body` (the others are no two-state input).
    template <typename Each>
    void each_program_entry_input(const Member& member, const CompiledBody& body,
        Each&& each) const
    {
        if (member.subprogram >= program_in_copies_.size()
            || member.program_specialization < program_specializations_.size()) {
            return;
        }
        for (const auto reg : program_in_copies_[member.subprogram]) {
            if (reg < body.registers.size() && reg < body.register_widths.size()
                && body.register_widths[reg] != 0U && body.register_widths[reg] <= 64U
                && !(reg < body.wide_base.size() && body.wide_base[reg] != 0U)) {
                each(reg);
            }
        }
    }
    /// The specialized member an invocation activates: by (invoking member
    /// << 32 | the invocation's operation before specialization).
    std::unordered_map<std::uint64_t, std::uint32_t> specialized_callees_;
    void add_program_specializations(bool keep_names);
    /// A program member's activation state: its compiled register file and
    /// call stack, its reference registers, strings and containers.
    struct SubprogramActivationState {
        // A copy set aside and restored (heap memory reused across parks,
        // not the body's zero pages: every park would map fresh ones).
        std::vector<Word> registers;
        std::vector<PackedLogic4> wide;
        std::vector<std::uint64_t> call_entries;
        std::vector<std::uint64_t> frame_entries;
        std::vector<PackedLogic4> reference;
        std::vector<KernelString> strings;
        std::vector<Impl::SharedContainerValue> containers;
        bool generic_mode { };
        /// A contextual program's binding (Member::bound_signals, bound_slots).
        std::vector<SignalId> bound_signals;
        std::vector<std::uint32_t> bound_slots;
        /// A protected method program's container binding
        /// (Member::bound_containers).
        std::vector<ContainerObjectId> bound_containers;
        /// A restored parked activation (run state): `reference` holds the
        /// exact register values and `registers`/`wide` nothing; loading it
        /// builds the compiled register file from them (load_activation).
        bool reference_only { };
    };
    void capture_activation(const Member& member, SubprogramActivationState& state) const;
    /// A member's reference register.
    [[nodiscard]] PackedLogic4& member_packed(const std::uint32_t member_index,
        const std::uint32_t pc, const RegisterId id)
    {
        auto& member = members_[member_index];
        if (id >= member.registers.size()) {
            fail(member_index, pc, "invalid register ID");
        }
        return member.registers[id];
    }
    [[nodiscard]] KernelString& member_text(const std::uint32_t member_index,
        const std::uint32_t pc, const StringRegisterId id)
    {
        auto& member = members_[member_index];
        if (id >= member.strings.size()) {
            fail(member_index, pc, "invalid string register ID");
        }
        return member.strings[id];
    }
    /// A reference-format container register's value, or null when the
    /// register holds none (a kernel array).
    [[nodiscard]] Impl::SharedContainerValue* member_dynamic(
        const std::uint32_t member_index, const ContainerRegisterId id)
    {
        auto& member = members_[member_index];
        return member.dynamic_container(id) ? &member.dynamic_containers[id]
                                            : nullptr;
    }
    /// The program activations of the running thread, outermost first: a
    /// debug frame of depth d (DebugFrameProgram::activation_depth) is entry
    /// d - 1 (gate BF P1, kernel debug half). `state` holds an activation
    /// that does not run on its member's own state (a parked ancestor of a
    /// resumed one); `set_aside` is the state of the member's previous
    /// activation this one set aside on entry (a recursive invocation's
    /// outer one), which holds that activation's frame meanwhile.
    struct LiveActivation {
        std::uint32_t member { static_kernel_detail::no_slot };
        SubprogramActivationState* state { };
        SubprogramActivationState* set_aside { };
    };
    std::vector<LiveActivation> live_activations_;
    /// The member a debug frame of `process` reads, and the state holding
    /// it when that is not the member's own (null).
    struct DebugFrameTarget {
        std::uint32_t member { static_kernel_detail::no_slot };
        SubprogramActivationState* state { };
    };
    [[nodiscard]] DebugFrameTarget debug_frame_target(
        ProcessId process, const DebugFrameProgram& frame) const;
    /// A program member's points name its program and the depth of its
    /// running activation; none for any other member.
    [[nodiscard]] std::optional<DebugFrameProgram> point_frame_program(
        std::uint32_t member) const;
    /// A register of an activation set aside (debug_frame_target), as the
    /// member's own would read and take it.
    [[nodiscard]] PackedLogic4 saved_register(std::uint32_t member,
        const SubprogramActivationState& state, RegisterId reg,
        std::size_t width) const;
    void write_saved_register(std::uint32_t member,
        SubprogramActivationState& state, RegisterId reg,
        const PackedLogic4& value);
    /// The design object a member's container operand denotes: a program's
    /// slot through its running activation's binding (REPLAN R4).
    [[nodiscard]] static ContainerObjectId container_object_of(
        const Member& member, const ContainerRef ref)
    {
        if (!ref.is_slot()) [[likely]] {
            return ref.id();
        }
        const auto slot = ref.slot_index().index;
        if (slot >= member.bound_containers.size()) {
            throw std::invalid_argument(
                "static kernel container slot without a binding");
        }
        return member.bound_containers[slot];
    }
    [[nodiscard]] static ContainerObjectId container_object_of(
        const Member&, const ContainerObjectId object) noexcept
    {
        return object;
    }
    void load_activation(Member& member, SubprogramActivationState& state);
    /// An activation's out values, in the order of its out copies.
    /// A narrow compiled register's value word and mask word (unknown,
    /// weak), copied as they are into a register of another body of the
    /// same width and kind (direct_word).
    struct CompiledWord {
        Word value { };
        Word shadow { };
        bool direct { };
    };
    struct SubprogramResults {
        std::vector<PackedLogic4> packed;
        /// By packed out copy: the compiled word stored directly into the
        /// invoking body (CompiledWord::direct), with no packed value.
        std::vector<CompiledWord> words;
        std::vector<KernelString> strings;
        std::vector<Impl::SharedContainerValue> containers;
        /// By container out copy: the kernel container whose header holds
        /// the program's value (native_held_container), with no value in
        /// `containers`; else no_container. (A program whose registers the
        /// kernel holds natively never parks, so the header is unchanged
        /// until the results are stored.)
        std::vector<std::uint32_t> container_headers;
        /// By container copy with a header: 1 when the value moves (an in
        /// copy that comes back out, subprogram_copy_moves; a dead
        /// register's out copy, out_copy_moves), so the two headers trade
        /// contents instead of copying them (store_container_result).
        std::vector<std::uint8_t> container_moves;
    };
    /// By subprogram depth (subprogram_depth_ when the invocation starts):
    /// the actuals run_activation_body reads before an activation, and the
    /// results an invoking body takes back (invoke_compiled,
    /// invoke_subprogram), kept so the vectors' capacity is reused; each
    /// nesting level has its own (a deque keeps them in place as it grows).
    std::deque<SubprogramResults> activation_actuals_;
    std::deque<SubprogramResults> activation_results_;
    [[nodiscard]] SubprogramResults& depth_vectors(std::deque<SubprogramResults>& pool)
    {
        if (pool.size() <= subprogram_depth_) {
            pool.resize(subprogram_depth_ + 1U);
        }
        return pool[subprogram_depth_];
    }
    /// Register `from_reg` of `from` as register `to_reg` of `to` holds it,
    /// when both are narrow registers of one width and kind and `to` can
    /// hold its unknown and weak elements; else not direct.
    [[nodiscard]] static CompiledWord direct_word(const CompiledBody& from,
        const Word* from_registers, RegisterId from_reg, ValueKind from_kind,
        const CompiledBody& to, RegisterId to_reg, ValueKind to_kind);
    static void store_direct_word(const CompiledBody& to, Word* to_registers,
        RegisterId reg, const CompiledWord& word);
    /// A compiled member's InvokeSubprogram (KOp::generic): the actuals
    /// come from, and the results go to, its compiled register file
    /// directly (direct_word) where they can.
    bool invoke_compiled(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const InvokeSubprogram& operation, bool two_state_code);
    /// The results of a compiled invocation (`results`, collected from the
    /// program's member) into the invoking compiled register file: whether
    /// two-state code stops (a result with X or 'U' bits).
    bool store_compiled_results(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const InvokeSubprogram& operation, SubprogramResults& results, bool two_state_code);
    /// An invocation site a compiled member runs without the activation
    /// vectors (REPLAN R7 S5b, invoke_lean): its program member and copies,
    /// planned at its first run. Packed copies are (caller, callee) register
    /// pairs, container copies (caller, callee) registers the kernel holds
    /// natively on both sides.
    /// A packed copy's registers in the two register files: the value word,
    /// and the shadow word (shadow_base + register) of a tracked register
    /// (0: untracked), whether that body keeps weak masks (direct_word's
    /// inputs, fixed once both are compiled).
    struct LeanWord {
        RegisterId from { };
        RegisterId to { };
        std::uint32_t from_shadow { };
        std::uint32_t to_shadow { };
        bool from_weak { };
        bool to_weak { };
    };
    /// A wide (chunked) register copy of a lean invocation: storage indices
    /// in the two register files, chunks per plane, and whether each keeps
    /// 'U' and weak mask chunks after its value (wide_base's flag).
    struct LeanWide {
        std::uint32_t from { };
        std::uint32_t to { };
        std::uint32_t chunks { };
        bool from_masks { };
        bool to_masks { };
    };
    struct LeanInvocation {
        std::uint32_t callee { static_kernel_detail::no_slot };
        bool lean { };
        /// Why not (FSIM_PROFILE_KERNEL).
        const char* refused { };
        /// The program has container defaults / string registers to reset.
        bool defaults { };
        bool strings { };
        /// In: caller -> callee; out: callee -> caller (`from` -> `to`).
        std::vector<LeanWord> packed_in;
        std::vector<LeanWord> packed_out;
        std::vector<std::pair<ContainerRegisterId, ContainerRegisterId>> containers_in;
        std::vector<std::pair<ContainerRegisterId, ContainerRegisterId>> containers_out;
        /// Per `containers_in` entry: copied in and back, so a reference
        /// value moves (subprogram_copy_moves), as run_activation_body's.
        std::vector<std::uint8_t> containers_in_moves;
        /// Per `containers_out` entry: the callee's value moves to the
        /// caller (out_copy_moves).
        std::vector<std::uint8_t> containers_out_moves;
        /// String registers copied by value (REPLAN C3d), as the packed ones.
        std::vector<std::pair<std::uint32_t, std::uint32_t>> strings_in;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> strings_out;
        /// Wide packed copies (chunked registers of one width and kind).
        std::vector<LeanWide> wide_in;
        std::vector<LeanWide> wide_out;
        /// Per container in-copy, the out-copy that takes the same
        /// registers back (no_slot: none): a pair both members hold natively
        /// swaps the headers in and back out (invoke_lean).
        std::vector<std::uint32_t> containers_back;
    };
    /// The planned sites (a deque: a site stays in place while the
    /// activation it runs plans nested ones; Member::lean_site_at).
    std::deque<LeanInvocation> lean_sites_;
    [[nodiscard]] const LeanInvocation& lean_invocation(std::uint32_t member,
        std::uint32_t pc, const InvokeSubprogram& operation);
    /// Runs a lean site's activation (run_activation_body's work for a
    /// program member that runs directly with every actual a direct word):
    /// false when this activation cannot (nothing changed), the general path
    /// then runs it; `stop` as invoke_compiled returns it.
    /// A lean invocation whose callee code generated code already ran
    /// (StaticKernelProgramSite) and that ended other than at its return:
    /// the callee's frame and the code's status.
    struct NativeResume {
        StaticKernelNativeFrame* frame { };
        std::uint32_t status { };
    };
    /// With `resume`, the activation's code has run: its end is finished
    /// as run_program_direct would (native_program_finish).
    bool invoke_lean(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const InvokeSubprogram& operation, const LeanInvocation& site, bool two_state_code,
        bool& stop, const NativeResume* resume = nullptr);
    /// Program-call sites generated code calls through (REPLAN C1 B1;
    /// StaticKernelNativeFrame::program_sites): rows by member, sized once
    /// per member from its program calls.
    StaticKernelProgramSiteTable program_site_table_ { };
    std::vector<StaticKernelProgramSite*> program_site_rows_;
    std::vector<std::vector<StaticKernelProgramSite>> program_site_storage_;
    std::deque<std::vector<std::uint32_t>> program_site_copies_;
    /// StaticKernelProgramSite::strings tables (string header addresses).
    std::deque<std::vector<std::uint64_t>> program_site_string_pairs_;
    /// Every site is planned again (bodies or members changed).
    void reset_program_sites();
    /// Plans every site whose callee has code (after build_native): a call
    /// made once runs natively too.
    void plan_program_sites();
    /// Native units were rebound: planned sites go back to the helper,
    /// which plans them again.
    void invalidate_program_sites() noexcept
    {
        ++program_site_table_.generation;
    }
    /// Profiled runs: per (member, ordinal) program-call site, the calls
    /// that ran through the helper and through the bytecode (the kernel
    /// profile's "program call not direct" lines).
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint64_t, std::uint64_t>>
        program_site_indirect_;
    /// Plans the site of the invocation `inst` of member `caller` running
    /// on `instance` (native_program_call): native when the invocation is
    /// lean, copies narrow registers without unknown or weak marks, and the
    /// callee runs its full code directly without the activation's other
    /// bookkeeping.
    void plan_program_site(std::uint32_t caller, const static_kernel_detail::KInst& inst,
        const InvokeSubprogram& operation, const CompiledBody* instance);
    [[nodiscard]] bool program_sites_enabled() const noexcept
    {
        return shadow_ == nullptr && !verify_ && !debug_points_ && !trace_
            && !observe_pending_ && program_site_table_.rows != nullptr;
    }
    /// A program member's container registers at an activation's start: its
    /// program's defaults (subprogram_container_defaults_).
    void reset_program_containers(Member& callee, SubprogramId program);
    /// Adds the invocation (by the invoking member's program, or its
    /// process's call sites) to an error raised in an activation.
    void note_invocation_error(InterpreterError& error, std::uint32_t caller_index,
        std::uint32_t pc, const InvokeSubprogram& operation);
    /// An activation whose thread suspended inside the program: its state
    /// while other activations use the member, the invoking process, and
    /// the invoking thread, which waits at its InvokeSubprogram.
    struct ParkedActivation {
        SubprogramActivationState state;
        SubprogramResults results;
        ProcessId process { };
        std::uint32_t callee_member { };
        std::uint32_t caller_member { };
        std::uint32_t caller_pc { };
        std::uint32_t caller_thread { };
        bool returned { };
        bool ended { };
        /// Parked from a direct activation (park_stopped_activation): its
        /// kernel-held containers are values of `state`.
        bool lent { };
    };
    std::vector<std::unique_ptr<ParkedActivation>> parked_activations_;
    std::vector<std::uint32_t> free_parked_activations_;
    /// Runs an activation for `caller_thread` of member `member` (no_slot:
    /// the activation may not suspend); the parked activation's index when
    /// the program's thread suspended, else no_slot with `results` filled.
    /// `caller_body`: the actuals are read from that compiled register file
    /// (`caller_registers`), and results the body can hold come back as
    /// SubprogramResults::words.
    /// A contextual program's activation binding from an invocation's
    /// operands (each the caller's own signal, or the caller's slot):
    /// false when an actual's kernel slot differs from the representative's
    /// in what compiled code bakes (the activation runs generically).
    bool bind_activation(const Member& caller, std::uint32_t caller_pc,
        const InvokeSubprogram& operation, std::uint32_t callee);
    /// Makes `member` (a program's, its operations copied) a contextual
    /// program's: chooses representatives from `sites` (invocations as
    /// (member, position)) and names them in place of its slots.
    void contextual_member(Member& member,
        const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sites);
    /// Writes the member's activation table into its native unit's first
    /// bindings (canonicalize_unit binds contextual slot k as binding k).
    void install_native_binding(Member& member);
    /// A contextual member's compiled body: slot fields naming a
    /// representative's slot become bound fields (CompiledBody::bound_fields);
    /// false when some other field names one (the body is not used).
    bool bind_contextual_fields(Member& member, CompiledBody& body) const;
    /// bind_contextual_fields for a store to a bound slot: a resolved
    /// slot's source and source count become the activation's (false: a
    /// store generated code cannot bind so).
    bool bind_net_store(Member& member, static_kernel_detail::KInst& inst) const;
    /// One activation of `operation`'s program for the caller member; an
    /// error leaving it records the invocation (InterpreterError::
    /// add_invocation: the failing statement is found through it).
    std::uint32_t run_activation(std::uint32_t member, std::uint32_t caller_thread,
        std::uint32_t pc, const InvokeSubprogram& operation, SubprogramResults& results,
        const CompiledBody* caller_body = nullptr, const Word* caller_registers = nullptr);
    std::uint32_t run_activation_body(std::uint32_t member, std::uint32_t caller_thread,
        std::uint32_t pc, const InvokeSubprogram& operation, SubprogramResults& results,
        const CompiledBody* caller_body, const Word* caller_registers);
    /// The out values of the program member's finished activation.
    /// The kernel container whose dynamic header holds container register
    /// `id` of `member` now (held natively, not lent to a reference run),
    /// or no_container (its value is dynamic_containers[id]).
    [[nodiscard]] std::uint32_t native_held_container(const Member& member,
        ContainerRegisterId id) const;
    /// Stores an out copy's result in register `id` of `member`: a value
    /// (`value`), or the header of kernel container `header`, converted to
    /// the register's format.
    void store_container_result(Member& member, ContainerRegisterId id,
        Impl::SharedContainerValue&& value, std::uint32_t header, bool moves = false);
    void collect_activation_results(std::uint32_t callee_index, std::uint32_t caller,
        std::uint32_t pc, const InvokeSubprogram& operation, SubprogramResults& results,
        const CompiledBody* caller_body = nullptr);
    /// Stores `results` into the invoking member's reference registers.
    void store_activation_results(std::uint32_t member, const InvokeSubprogram& operation,
        SubprogramResults& results);
    /// The thread runner's part for a program thread with a parked
    /// activation: loads it, runs the thread, parks it again or ends it and
    /// runs the invoking thread on.
    void resume_parked_activation(std::uint32_t thread);
    /// Adds the members of the shared subprogram programs the members
    /// invoke (build_fresh).
    void add_subprogram_members(bool keep_names);
    /// Runs an InvokeSubprogram of the member's thread at `pc`: copies the
    /// actuals into the program's member, runs it to its ReturnSubprogram
    /// on a thread of its own, and copies the results back into the
    /// member's reference registers.
    void invoke_subprogram(std::uint32_t member, std::uint32_t pc,
        const InvokeSubprogram& operation);
    /// An invoked program's activation ended without its ReturnSubprogram
    /// (a halt): the invoking thread ends at the invocation, as the
    /// reference's invoke_subprogram ends its process (run_thread).
    struct SubprogramHalted { };
    std::vector<std::uint32_t> conversion_queue_;
    std::vector<std::uint8_t> conversion_queued_;
    bool running_conversions_ { };
    /// settle_conversions: commit_writes counts changed slots instead of
    /// reporting them.
    bool quiet_commit_ { };
    std::uint32_t quiet_changes_ { };
    /// FSIM_PROFILE_KERNEL: commit_writes' writes, unchanged untouched
    /// writes, calls and touched slots.
    std::array<std::uint64_t, 4> profile_commit_writes_ { };
    /// Keeps the planner's collapsed members whose compiled code is pure,
    /// closes the set under the reader rule and levels it.
    void plan_delta_collapse();
    /// How collapse_impurity treats an assertion whose condition is not a
    /// constant true. none: the member is impure. guard: the assertion is
    /// a check proven under the known-value guard (every slot the member
    /// reads holds strong 0/1 values), which also proves every value it
    /// assigns known; *guarded tells whether the member has one. preserve:
    /// only that proof, for a member upstream of a guarded one.
    enum class CollapseGuard : std::uint8_t {
        none,
        guard,
        preserve,
    };
    /// Why a collapsed member's compiled code is not pure (null when it
    /// is); rejected_op names an operation it cannot run, and rejected_at
    /// (when given) receives the instruction of a check, assertion or
    /// dynamic insert that made it impure.
    /// collapse_impurity of a shared program's member as one invocation
    /// runs it (REPLAN C1 B2): its code starts at instruction 0 and ends at
    /// its ReturnSubprogram; `formals` (sorted) are the registers this
    /// invocation copies in, data on entry; `interface` (sorted) every
    /// register any invocation of the program copies in, which a run may
    /// read before it writes only when it is one of `formals` (the member's
    /// registers are shared by all invocations).
    /// `result` is the register its one 32- or 64-bit result is copied
    /// out of (none otherwise); a run that proves its ranges
    /// (prove_collapse_ranges) records the integers that register holds at
    /// the return in every run (`ranged`, `low`, `high`).
    struct CollapseProgram {
        std::vector<std::uint32_t> formals;
        std::vector<std::uint32_t> interface;
        std::uint32_t result { std::numeric_limits<std::uint32_t>::max() };
        mutable bool ranged { };
        mutable std::int64_t low { };
        mutable std::int64_t high { };
    };
    [[nodiscard]] const char* collapse_impurity(const Member& member,
        static_kernel_detail::KOp& rejected_op,
        std::uint32_t* rejected_at = nullptr,
        CollapseGuard guard = CollapseGuard::none, bool* guarded = nullptr,
        const CollapseProgram* program = nullptr) const;
    /// Null when the shared program invocation at operation `pc` of
    /// `caller` (a KOp::generic program call) computes its one result from
    /// its actuals and does nothing else, so a collapsed member may make it:
    /// its program member is collapse-pure as that invocation runs it
    /// (collapse_impurity with a CollapseProgram). Otherwise why not: the
    /// program's own reason (and rejected_op, the operation it cannot run),
    /// as the same code inline in the member would give, or why the
    /// invocation's bindings make it impure.
    /// program_call_impurity's verdicts by (program member, formals); a
    /// program being checked holds "recursion". A pure program's result of
    /// `width` (32 or 64) bits is an integer in [low, high] when `ranged`.
    struct ProgramCallPurity {
        const char* reason { };
        static_kernel_detail::KOp rejected_op { };
        bool ranged { };
        std::uint32_t width { };
        std::int64_t low { };
        std::int64_t high { };
    };
    /// `summary`, when given, is set to the invocation's verdict.
    [[nodiscard]] const char* program_call_impurity(const Member& caller,
        std::uint32_t pc, static_kernel_detail::KOp& rejected_op,
        const ProgramCallPurity** summary = nullptr) const;
    mutable std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, ProgramCallPurity>
        program_call_purity_;
    /// The program member an invocation at operation `pc` of member
    /// `caller` activates (its program's, or the site's specialized copy;
    /// no_slot when none).
    [[nodiscard]] std::uint32_t invocation_callee(std::uint32_t caller, std::uint32_t pc,
        const InvokeSubprogram& operation) const;
    /// collapse_impurity's range certificate: every pending check (a range
    /// or integer check, or a dynamic insert's base, that may read slot
    /// values) passes in every run. An abstract execution of the flow graph
    /// (nodes, with call contexts expanded) follows static branches with
    /// their exact values, so loops run their time-zero trip counts, and
    /// runs both sides of a data branch, joining them at its immediate
    /// postdominator; values are exact words, integer intervals, known
    /// words or unknown. With `known`, every slot read is a known word, a
    /// pending assertion's condition must be exactly true and every
    /// assigned value must be known (the known-value guard).
    [[nodiscard]] const char* prove_collapse_ranges(const Member& member,
        const std::vector<std::uint8_t>& pending, std::uint32_t nodes,
        const std::vector<std::uint32_t>& node_at,
        const std::vector<std::array<std::uint32_t, 2>>& successor,
        const std::vector<std::uint32_t>& ipdom,
        const std::vector<std::uint8_t>& controlled,
        const std::vector<std::uint8_t>& data, bool known,
        int* failed = nullptr, const CollapseProgram* program = nullptr) const;
    /// FSIM_KERNEL_COLLAPSE_CENSUS: what an impure instruction computes (its
    /// operand definitions, three levels deep) and, for an assertion, its
    /// severity and message.
    [[nodiscard]] std::string collapse_census_detail(const Member& member,
        std::uint32_t at) const;
    void write_slot_immediate(std::uint32_t slot, PackedLogic4 value,
        std::optional<std::uint32_t> offset, std::uint32_t member,
        InstructionIndex instruction);
    /// write_slot_immediate of a null transaction of a resolved slot
    /// (set_net_null).
    void write_slot_null(std::uint32_t slot, std::uint32_t offset,
        std::uint32_t width, std::uint8_t kind, std::uint32_t member);
    /// Stores a Logic4 word into any slot (Logic9 slots get its codes, with
    /// 'U' for the `unknown` elements and 'H', 'L', 'W', '-' for the `weak`
    /// ones; Logic4 slots read 'U', 'W' and '-' as X).
    void store_planes_word(std::uint64_t* base, std::uint32_t words,
        std::uint32_t planes, Word value, std::uint32_t offset,
        std::uint32_t width, std::uint64_t unknown, std::uint64_t weak = 0U);
    void store_slot_word(std::uint32_t slot, Word value, std::uint32_t offset,
        std::uint32_t width, std::uint64_t unknown = 0U,
        std::uint64_t weak = 0U);
    /// VHDL delta mode: compiled execution met an unrepresentable value;
    /// the reference evaluator finishes the activation.
    void handle_deopt(std::uint32_t member, CompiledBody& body,
        const static_kernel_detail::KernelDeopt& deopt);
    /// Runs the reference evaluator from pc to the wait, or to `until`;
    /// returns where it stopped.
    std::uint32_t run_generic_from(std::uint32_t member, std::uint32_t pc,
        std::uint32_t until = static_kernel_detail::no_slot);
    void verify_run(std::uint32_t member);
    // FSIM_KERNEL_VERIFY: the reference replay at `pc` takes the result the
    // compiled run recorded for its generic-bridge operation there, when
    // the next record is that operation's; a differing operand sets
    // `mismatch`.
    [[nodiscard]] bool replay_generic_record(std::uint32_t member,
        std::uint32_t pc, std::string& mismatch);
    // FSIM_KERNEL_VERIFY: the registers of a compiled SystemVerilog member
    // read before written in an activation (its operations' liveness), by
    // member, computed once.
    [[nodiscard]] const std::vector<std::uint64_t>& verify_operation_liveness(
        std::uint32_t member);
    /// An element write of a kernel memory as its commit applies it
    /// (resolve_element_write): the element, the bits it sets (offset and
    /// Logic9 image; none for a part-select outside the element), or the
    /// error the commit reports.
    struct VerifyElementWrite {
        std::uint32_t container { };
        std::size_t element { };
        std::uint32_t offset { };
        std::string value;
        std::string error;
    };
    /// Writes appended by a run: slot writes as (slot, offset, Logic9-exact
    /// value), and element writes of kernel memories, in order.
    struct VerifyWrites {
        std::vector<std::tuple<std::uint32_t, std::uint32_t, std::string>> slots;
        std::vector<VerifyElementWrite> elements;
    };
    [[nodiscard]] VerifyWrites verify_writes(std::size_t first);
    [[nodiscard]] std::vector<std::pair<std::uint32_t, std::vector<std::uint64_t>>>
    verify_net_image();
    [[nodiscard]] std::vector<std::string> verify_register_images(
        const CompiledBody& body);
    [[nodiscard]] std::string verify_effect_mismatch(
        const VerifyWrites& compiled_writes, const VerifyWrites& reference_writes,
        const std::vector<std::uint32_t>& marks);
    /// Copies the reference registers into the compiled register file, or
    /// keeps the member on the reference evaluator. `all_live`: every
    /// register may be read next (an activation resumed mid-body), not only
    /// those live at the body's entry.
    void sync_compiled_registers(std::uint32_t member, bool all_live = false);
    /// A behavioral member's register, from its compiled body when it runs
    /// compiled; and its write, kept coherent with that body.
    [[nodiscard]] PackedLogic4 member_register(std::uint32_t member, RegisterId reg);
    void set_member_register(std::uint32_t member, RegisterId reg,
        const PackedLogic4& value);
    [[nodiscard]] Word read_field(std::uint32_t slot, std::uint32_t offset,
        std::uint32_t width) const noexcept;
    [[nodiscard]] bool owned(SignalId signal) const noexcept
    {
        return slot_of_signal_[signal] != static_kernel_detail::no_slot
            || family_of_signal_[signal] != static_kernel_detail::no_slot;
    }
    /// The signal's current value in its own kind (Logic9 for VHDL signals).
    [[nodiscard]] PackedLogic4 read_signal(SignalId signal);
    [[nodiscard]] PackedLogic4 assemble(const Family& family) const;
    void write_signal_owned(SignalId signal, PackedLogic4 value,
        std::optional<std::uint32_t> offset, std::uint32_t member,
        InstructionIndex instruction);
    [[nodiscard]] PackedLogic4 container_element(
        const Container& container, std::size_t ordinal) const;
    /// Whether writing `element` to element `ordinal` of `container`
    /// (write_container_element) would change nothing: for element storage,
    /// its plane words against the arena's as the write stores them, with
    /// no value built; else the elements compared.
    [[nodiscard]] bool container_element_unchanged(const Container& container,
        std::size_t ordinal, const PackedLogic4& element) const;
    /// Element storage: the element whose words start at `base`, and its
    /// store (a nine-valued element keeps its 'U' and weak masks when the
    /// container has four planes).
    [[nodiscard]] PackedLogic4 load_arena_element(const Container& container,
        std::size_t base) const;
    void store_arena_element(const Container& container, std::size_t base,
        const PackedLogic4& value);
    /// A four-plane element's 'U' and weak masks (none otherwise).
    [[nodiscard]] std::pair<std::uint64_t, std::uint64_t> container_element_masks(
        const Container& container, std::size_t ordinal) const noexcept;
    [[nodiscard]] Word container_element_word(
        const Container& container, std::size_t ordinal) const;
    void write_container_element(Container& container, std::size_t ordinal,
        const PackedLogic4& value, std::uint32_t member,
        InstructionIndex instruction);
    /// Arena storage for an elements-storage container, holding `initial`.
    void place_elements(Container& container, const ContainerValue& initial);
    void write_element(const Pending& pending);
    /// Where an element write lands when it commits: the element, its value
    /// with the write applied, and the bits the write sets (`width` 0: a
    /// part-select wholly outside the element). None when it writes nothing
    /// (an unknown or out-of-range fixed-size index, IEEE 1800-2023 7.4.6); a
    /// malformed write fails.
    struct ElementWrite {
        std::size_t element { };
        PackedLogic4 value;
        std::uint32_t offset { };
        std::uint32_t width { };
    };
    [[nodiscard]] std::optional<ElementWrite> resolve_element_write(
        const Pending& pending);
    /// The reference form of a queued element write (write_element_entry).
    [[nodiscard]] static Pending element_pending(const NbaEntry& entry);
    /// Narrow element write; false when the reference path must report an
    /// error or handle an unsupported shape.
    [[nodiscard]] bool write_element_narrow(const NbaEntry& entry);
    void write_element_entry(const NbaEntry& entry);
    void push_generic_pending(Pending pending);
    /// Queues a nonblocking memory element write (SystemVerilog).
    void push_element_write(const NbaEntry& entry);
    /// Queues the nonblocking write of element `ordinal` of kernel array
    /// `target`: a whole-array `a <= b` lands element by element in the NBA
    /// region.
    void push_container_element(std::uint32_t target, std::uint32_t ordinal,
        PackedLogic4 value, std::uint32_t member, InstructionIndex instruction);
    /// A whole-array copy between private containers of one type.
    void copy_container(std::uint32_t destination, std::uint32_t source,
        std::uint32_t member, InstructionIndex instruction);
    /// A nonblocking whole-array write (IEEE 1800-2023 10.4.2): each
    /// element's value now, queued for the target's NBA update.
    void push_container_copy(std::uint32_t destination, std::uint32_t source,
        std::uint32_t member, InstructionIndex instruction);
    /// A four-plane element of one word: its value and 'U' and weak masks.
    void write_container_element_masked(Container& container, std::size_t ordinal,
        Word value, std::uint64_t unknown, std::uint64_t weak) noexcept;
    void write_container_element_word(Container& container,
        std::size_t ordinal, Word value, std::uint32_t member);
    void write_host(std::uint32_t member, SignalId signal, PackedLogic4 value,
        std::optional<std::uint32_t> offset, bool blocking,
        SignalUpdateDomain domain);
    /// write_host's commit or staged update (no verify shadow); true when
    /// the kernel mirrors a sole writer's update at once (its input's
    /// mirror takes the value the host will commit).
    bool deliver_host_write(std::uint32_t member, SignalId signal,
        PackedLogic4 value, std::optional<std::uint32_t> offset, bool blocking,
        SignalUpdateDomain domain);
    /// An Active member's NBA update of a host signal: queued with the
    /// kernel's own NBA updates, so that it lands in execution order among
    /// them (IEEE 1800-2023 4.6 b)); commit_host_update applies it.
    void queue_host_update(std::uint32_t member, SignalId signal,
        PackedLogic4 value, std::optional<std::uint32_t> offset);
    /// An NBA-region event the host performs (a `->>` trigger of an event
    /// object, a string variable's update, a host-kept array's update): an
    /// Active member's joins the kernel's queue in execution order with its
    /// updates (IEEE 1800-2023 4.6 b)); another member's is scheduled in the
    /// host's region. `host_object`: the event writes a host object.
    void queue_host_task(std::uint32_t member, ProcessId order,
        Scheduler::Task task, bool host_object = false);
    /// A delayed update of a host signal (WriteAfter): a zero-delay NBA
    /// update of an Active member is the NBA region's update in its
    /// execution place (queue_host_update); the host schedules the others.
    void schedule_host_after(std::uint32_t member, SignalId signal,
        PackedLogic4 value, std::optional<std::uint32_t> offset,
        SignalUpdateDomain domain, SimulationTick delay);
    /// Applies a queued host update in its place in the NBA commit: the
    /// outputs the batch's earlier updates changed reach the host first.
    void commit_host_update(Pending& entry);
    /// Whether the queued NBA updates include a host entry.
    [[nodiscard]] bool host_updates_queued() const noexcept;
    /// A VHDL signal assignment to a host signal: the member's driver of it
    /// is the host's projected driver (IEEE 1076-2019 10.5.2.2, 14.7.2).
    void write_host_projected(std::uint32_t member, SignalId signal,
        std::span<const ProjectedWaveformValue> elements,
        std::optional<std::size_t> offset, SimulationTick rejection,
        ProjectedDelayMode mode);

    // Scheduling.
    void schedule(std::uint32_t member);
    /// Schedules an edge reader: a member, or a tagged dispatch group.
    void schedule_edge(std::uint32_t id);
    void schedule_target(const ScheduleTarget& target);
    /// schedule_target for the leader thread without profiling: returns
    /// early for a target that is already pending.
    void schedule_target_serial(const ScheduleTarget& target);
    void enqueue(std::uint32_t level, std::uint32_t entry);
    void build_schedule_targets();
    void build_dispatch_groups();
    /// Runs the triggered sequential members in index order.
    void run_triggered();
    void run_triggered_round();
    [[nodiscard]] bool target_pending(std::uint32_t id) const;
    void run(std::uint32_t member);
    void run_member(std::uint32_t member);
    /// Whether a member's first run (the process prologue) is the same as
    /// an ordinary activation: its activations enter at a jump to operation
    /// 0, so both run the original operations from 0 to the wait.
    [[nodiscard]] static bool first_run_is_activation(const Member& member);
    /// A VHDL member whose compiled code runs its prologue (operations 0 to
    /// prologue_end) on the first run, then continues at the activation
    /// entry: a specialized member's prologue_end is the original body, so
    /// the compiled code jumps from there to the specialized body.
    [[nodiscard]] static bool native_prologue(const Member& member);
    void run_generic(std::uint32_t member);
    [[nodiscard]] std::uint32_t step_generic(std::uint32_t member,
        std::uint32_t pc);
    /// step_generic's semantics of one operation kind.
    template <typename Op>
    [[nodiscard]] std::uint32_t step_operation(std::uint32_t member,
        std::uint32_t pc, const Op& op);
    /// `start` static_kernel_prologue_entry: a VHDL process's first run,
    /// from operation 0 (its prologue).
    void run_compiled(std::uint32_t member, std::uint32_t start = 0U);
    void execute(CompiledBody& body, std::uint32_t member);
    void execute_body(CompiledBody& body, std::uint32_t member);
    /// FSIM_PROFILE_KERNEL: a bytecode run of `member` (by path and reason).
    void note_bytecode_run(std::uint32_t member, const char* path);
    /// build_partitions: forwards slot stores to later loads in a partition
    /// pass; returns the loads forwarded.
    [[nodiscard]] std::size_t forward_partition_stores(CompiledBody& program,
        const std::unordered_map<std::uint32_t, std::uint32_t>& slot_of_offset,
        std::vector<std::uint32_t>& register_of_slot,
        std::vector<std::uint32_t>& forwarded) const;
    std::size_t forwarded_loads_ { };
    /// The imported DPI call sites of the members' operations, in member and
    /// operation order (Member::dpi_site_at); part of the kernel image.
    std::vector<DpiSitePlan> dpi_sites_;
    /// A site's binding to the loaded C symbol, made once at load
    /// (bind_dpi_sites) or on its first call: the service's site, null when
    /// the call takes the generic hooks.
    struct DpiBinding {
        const void* site { };
        bool resolved { };
        bool planned { };
    };
    std::vector<DpiBinding> dpi_bound_;
    /// Numbers the imported DPI calls of the members' operations
    /// (build_fresh).
    void plan_dpi_sites();
    /// Binds each DPI site to the service's resolved import, when the
    /// service is installed; a site that does not bind takes the generic
    /// path, which reports the import without an implementation at its call.
    void bind_dpi_sites();
    [[nodiscard]] DpiBinding& dpi_binding(std::uint32_t site);
    /// One imported DPI call through its site: the planned call reads the
    /// argument registers straight into the C argument buffer.
    [[nodiscard]] const char* run_dpi_site(ContainerRegisterAccess& access,
        const ClassStaticMethodCall& operation, std::uint32_t site,
        ProcessId process);
    /// Returns whether a two-state caller got a result with X or U bits.
    /// execute_generic's in-place path for a narrow field written into a
    /// wide register; false when the reference path must run instead.
    bool wide_part_insert(CompiledBody& body, const Word* registers,
        const DynamicPartInsert& insert, std::uint32_t base,
        bool logic9_source);
    bool execute_generic(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code = false);
    /// The in-place element read of execute_generic_kind<VhdlShaped>;
    /// nullopt when the instruction takes the generic bridge.
    std::optional<bool> shaped_element_read_in_place(CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member_index, const VhdlShaped& op, bool two_state_code);
    /// The in-place query of execute_generic_kind<VhdlShaped> on a value in
    /// a reference-format register; nullopt when the instruction takes the
    /// generic bridge.
    std::optional<bool> shaped_query_in_place(CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member_index, const VhdlShaped& op, bool two_state_code);
    struct ObjectView;
    std::vector<ObjectView>& object_views_of(std::uint32_t member_index);
    void note_object_view(std::uint32_t shared, std::uint32_t member_index,
        ContainerRegisterId id);
    [[nodiscard]] bool writes_object_in_place(std::uint32_t member_index,
        ContainerRegisterId id, const Impl::SharedContainerValue& storage);
    std::optional<bool> object_read_in_place(std::uint32_t member_index, std::uint32_t pc,
        const ReadContainerObject& op);
    std::optional<bool> object_write_in_place(std::uint32_t member_index, std::uint32_t pc,
        const WriteContainerObject& op);
    /// The in-place element read and write of execute_generic_kind<
    /// ContainerRead / ContainerWrite> on a fixed array in a reference-format
    /// register; nullopt when the instruction takes the generic bridge.
    std::optional<bool> container_read_in_place(CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member_index, const ContainerRead& op, bool two_state_code);
    bool store_read_element(static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member_index,
        RegisterId destination, const PackedLogic4& element, bool two_state_code);
    std::optional<std::size_t> associative_entry_in_place(const static_kernel_detail::CompiledBody& body,
        const Word* registers, std::uint32_t base, std::uint32_t member_index,
        const ContainerValue& source, RegisterId index, bool& present);
    std::optional<bool> associative_read_in_place(static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member_index, const ContainerRead& op,
        bool two_state_code);
    std::optional<bool> associative_exists_in_place(static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member_index, const ContainerExists& op,
        bool two_state_code);
    std::optional<bool> container_write_in_place(static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member_index, const ContainerWrite& op);
    [[nodiscard]] bool out_copy_moves(const Member& callee,
        const InvokeSubprogram& operation, std::size_t index) const;
    /// The ordinal of the element a known index selects in a fixed dense
    /// array (as execute_container_operation's), from the index register's
    /// compiled word; nullopt for an unknown, nine-valued or out-of-range
    /// index (the bridge reads or reports it).
    [[nodiscard]] std::optional<std::size_t> fixed_ordinal_in_place(
        const CompiledBody& body, const Word* registers, std::uint32_t base,
        const Member& member, RegisterId index, bool linear,
        const ContainerValue& value) const;
    /// execute_generic for operation kind K (generated code's per-kind
    /// helper native_generic_kind<K>): no dispatch over operation kinds.
    template <std::size_t K>
    bool execute_generic_kind(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code);
    template <std::size_t K>
    static void native_generic_kind(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// A shared program's call from generated code (KOp::generic aux
    /// generic_program_call, REPLAN R7 S5): invoke_compiled, which runs the
    /// program's compiled code (a verified run takes the generic route,
    /// which records the reads and writes).
    static void native_program_call(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    static std::uint32_t native_program_prepare(StaticKernelNativeFrame* frame,
        std::uint32_t at);
    static void native_program_finish(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at, StaticKernelNativeFrame* callee,
        std::uint32_t status);
    /// Register `reg` of the member's body at storage index base + reg, as
    /// the reference holds its value: narrow with its 'U' mask, chunked
    /// wide, or a wide register of the reference store.
    [[nodiscard]] PackedLogic4 register_operand(
        const static_kernel_detail::CompiledBody& body, const Word* registers,
        std::uint32_t member, std::uint32_t base, RegisterId reg) const;
    /// KOp::net_delay: the delayed write (net_delay_write) of operation y
    /// with register x.
    void execute_net_delay(const static_kernel_detail::CompiledBody& body,
        const Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    /// fsim_sk_net_delay: execute_net_delay for instruction `at`, with the
    /// caller's register file.
    static void native_net_delay(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    // E2 K1: the VITAL operations and the history attributes of host
    // signals as dedicated kernel instructions (KOp::vital_delay,
    // vital_check, vital_memory, host_attribute): x the SimIR operation of
    // the member, y its register base. The helper reads the operation's
    // registers, runs the operation's own routine and writes its result
    // back; no operation dispatch, no generic bridge.
    /// The instruction of kind K: its operands from the register file, its
    /// routine (run_vital_delay, run_vital_check, run_vital_memory,
    /// run_host_attribute), its result back. Returns whether a two-state
    /// caller got a result with X or U bits.
    template <static_kernel_detail::KOp K>
    bool execute_dedicated(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code = false);
    /// The VITAL operations at `pc` on the member's reference-format
    /// registers: the shared core of simir_vital.cpp, schedules through
    /// projected_write (the host's driver of a host signal, the kernel's
    /// projected waveform of a kernel signal), reports through the host's
    /// report hook, per-call state in the member process's ProcessVitalState
    /// (the run state's "process.vital" entries) keyed by the original
    /// instruction, as the interpreter keys it.
    void run_vital_delay(std::uint32_t member, std::uint32_t pc);
    /// Fails unless every signal of the VITAL call at `pc` is a host signal.
    void vital_host_signals_check(std::uint32_t member, std::uint32_t pc);
    void run_vital_check(std::uint32_t member, std::uint32_t pc);
    void run_vital_memory(std::uint32_t member, std::uint32_t pc);
    /// The STD.ENV assertion control or query at `pc` (KOp::vhdl_assert;
    /// IEEE 1076-2019 16.5.6): the reference's run_vhdl_assert_api on the
    /// member's reference-format registers.
    void run_vhdl_assert(std::uint32_t member, std::uint32_t pc);
    /// The reference executor's VITAL call or STD.ENV assertion control:
    /// run_vital_* or run_vhdl_assert with its verify record, or in the
    /// verify replay the compiled run's recorded results.
    void run_dedicated_reference(std::uint32_t member, std::uint32_t pc);
    /// 'EVENT, 'ACTIVE, 'LAST_VALUE, 'LAST_EVENT or 'LAST_ACTIVE of a host
    /// signal at `pc` from the host's history (IEEE 1076-2019 16.2.4).
    void run_host_attribute(std::uint32_t member, std::uint32_t pc);
    /// fsim_sk_vital_delay, fsim_sk_vital_check, fsim_sk_vital_memory and
    /// fsim_sk_host_attribute: execute_dedicated<K> for instruction `at`.
    template <static_kernel_detail::KOp K>
    static void native_dedicated(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// KOp::shaped (REPLAN R7 S1): VhdlShaped operation x (or a
    /// CopyContainerRegister) of the member on its kernel rank-1 VHDL arrays
    /// (Member::container_registers, dynamic_shaped_flag), its registers at
    /// base y. Throws KernelDeopt where the reference reports a check or a
    /// result needs a 'U' or weak mask the register does not keep. Returns
    /// whether a two-state caller got a result with X or U bits.
    bool execute_shaped(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code = false);
    /// fsim_sk_shaped: execute_shaped for instruction `at`.
    static void native_shaped(StaticKernelNativeFrame* frame, Word* registers,
        std::uint32_t at);
    /// fsim_sk_shaped_create and fsim_sk_shaped_copy (StaticKernelNativeHelpers).
    static std::uint32_t native_shaped_create(StaticKernelNativeFrame* frame, std::uint32_t at,
        StaticKernelDynamicContainer* array, std::int64_t left, std::int64_t right,
        std::uint64_t mode, std::uint64_t a, std::uint64_t b, std::uint64_t unknown,
        std::uint64_t weak);
    static std::uint32_t native_shaped_copy(StaticKernelNativeFrame* frame, std::uint32_t at,
        StaticKernelDynamicContainer* target, const StaticKernelDynamicContainer* source);
    /// The memories VitalDeclareMemory made, per member (the handle a
    /// declaration returns counts them, as the process frame's do).
    std::vector<std::vector<VitalMemoryState>> vital_memories_;
    // E2 K2: file operations and computed reports as kernel instructions
    // (KOp::file, KOp::string_report), each run by its own helper; no
    // dispatch over operation kinds and no generic bridge.
    /// KOp::file on the bytecode tier: the helper of FileOp inst.sub.
    /// Returns whether a two-state caller got a result with X or U bits.
    bool execute_file(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code = false);
    /// KOp::file of file operation T (operation inst.x, registers at base
    /// inst.y): its operands from the register file, the reference's
    /// run_file (run_member_file), every register it wrote back.
    template <typename T>
    bool execute_file_operation(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code);
    /// `fsim_sk_file_<name>`: execute_file_operation of FileOp F for
    /// instruction `at`, with the caller's register file.
    template <std::size_t F>
    static void native_file(StaticKernelNativeFrame* frame, Word* registers,
        std::uint32_t at);
    /// KOp::string_report: the severity register from the register file,
    /// the message string register, run_string_report.
    bool execute_string_report(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        bool two_state_code = false);
    /// `fsim_sk_string_report`: execute_string_report for instruction `at`.
    static void native_string_report(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// The KOp::file and KOp::string_report helpers of generated code.
    static void set_file_helpers(StaticKernelNativeHelpers& helpers);
    /// The reference's file operation `op` (run_file) on the member's
    /// registers: the behavioral step's and KOp::file's one implementation.
    template <typename T>
    void run_member_file(std::uint32_t member, std::uint32_t pc, const T& op);
    /// A StringReport with the severity register's value `encoded` and the
    /// message: the behavioral step's and KOp::string_report's one
    /// implementation (IEEE 1076-2019 10.8, 10.9).
    void run_string_report(std::uint32_t member, std::uint32_t pc,
        const StringReport& op, const PackedLogic4& encoded,
        const std::string& message);
    /// KOp::string_report sub string_report_constant: the report statement
    /// (Report) operation inst.x names, run_report; it reads and writes no
    /// register.
    void execute_report(const static_kernel_detail::KInst& inst, std::uint32_t member);
    /// `fsim_sk_report`: execute_report for instruction `at`.
    static void native_report(StaticKernelNativeFrame* frame, Word* registers,
        std::uint32_t at);
    /// A report statement (IEEE 1076-2019 10.9; a SystemVerilog severity
    /// message) of the member at `pc`: the behavioral step's, the operation
    /// step's and KOp::string_report's one implementation. A non-behavioral
    /// member's message waits in a worker's lane for the replay, and is not
    /// repeated by the replay (LaneOutput).
    void run_report(std::uint32_t member, std::uint32_t pc, const Report& op);
    /// The message of a Report, in place or for a worker's lane in the
    /// replay (LaneOutput::Kind::report): report_vhdl (VHDL-2019), else the
    /// report hook and a failure's AssertionError of `instruction`.
    void emit_report(std::uint32_t member, std::uint32_t pc, const Report& op,
        InstructionIndex instruction);
    // Concurrent assertions in compiled members (task #186; IEEE 1800-2023
    // 16.14, 39.4.2). A directive's monitor publishes its attempt block's
    // base in sva_blocks_ (StaticKernelSvaTable::blocks), at the entry
    // sva_member_base_[member] + the directive's ordinal in the member; the
    // inline outcome pop (KOp::sva_outcome) and the tick read it there.
    /// KOp::sva_tick: one clock tick of the directive of instruction `inst`
    /// (its SvaOperation at inst.x), guards, start and disabled read from the
    /// caller's register file; writes the pending outcome count to d.
    void execute_sva_tick(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    /// KOp::sva_tick with sub 1, 2 or 3: a local-variable request of the
    /// directive's last tick (IEEE 1800-2023 16.10): the expression it asks
    /// for, a local of the request's valuation, or the answer.
    void execute_sva_memo(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    /// The block base of the directive of instruction `inst` of `member`:
    /// binds the monitor to its table entry when it exists; null when no
    /// monitor exists yet (no tick has run).
    [[nodiscard]] std::int64_t* sva_block(
        const static_kernel_detail::KInst& inst, std::uint32_t member);
    /// KOp::sva_outcome on the bytecode tier: the inline ring pop.
    void execute_sva_outcome(Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member);
    /// KOp::sva_report on the bytecode tier: the row generated code
    /// appends.
    void execute_sva_report(const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    /// The KOp::sva_report row words, for both tiers: the largest pop
    /// serial among the member's `sites` directive blocks gives the start
    /// and fail words.
    void append_sva_report(std::uint32_t member, std::uint32_t pc,
        std::uint32_t sites);
    /// Room for one more KOp::sva_report row (fsim_sk_sva_report_grow).
    void grow_sva_reports();
    static void native_sva_report_grow(StaticKernelNativeFrame* frame);
public:
    /// Whether KOp::sva_report rows wait for the host.
    [[nodiscard]] bool sva_reports_pending() const noexcept
    {
        return sva_reports_.count != 0U;
    }
    /// Appends the KOp::sva_report rows, in order, as host request events
    /// and empties the buffer.
    void take_sva_reports(std::vector<HostRequestEvent>& rows);
    /// Whether compiled code holds a KOp::sva_report.
    [[nodiscard]] bool sva_reports_used() const noexcept
    {
        return sva_reports_used_;
    }
private:
    /// KOp::sva_sampled_load on the bytecode tier.
    void execute_sva_sampled_load(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    struct MemberAssertionStorage;
    /// The monitor of the directive of instruction `inst`, created at its
    /// first tick (reading the bounds from the registers) and bound to its
    /// table entry.
    [[nodiscard]] sva::Monitor& sva_tick_monitor(
        const static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        MemberAssertionStorage& storage);
    /// FSIM_KERNEL_SVA_CHECK: phase 0 copies the directive's block into a
    /// reference monitor; phase 1 ticks the reference on the same inputs and
    /// compares the blocks (throws on a difference).
    void sva_check_run(const static_kernel_detail::CompiledBody& body,
        const static_kernel_detail::CompiledBody& program, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        std::uint32_t phase);
    std::map<const sva::Monitor*, std::unique_ptr<sva::Monitor>> sva_check_refs_;
    /// fsim_sk_sva_tick / fsim_sk_sva_bind for generated code.
    static void native_sva_tick(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// The generated automaton's host calls (KOp::sva_tick with a plan):
    /// the block base after creating and binding the monitor, growth of a
    /// block region (sva::AttemptStorage::reserve_region), the attempt-start
    /// and step reports after a tick, the $assertoff filter, and the
    /// differential check.
    static std::int64_t* native_sva_ensure(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// fsim_sk_dyn_grow: room for `needed` elements in a kernel queue or
    /// dynamic array (KOp::dyn); nonzero with the frame's status set when
    /// the memory is not available.
    static std::uint32_t native_dyn_grow(StaticKernelNativeFrame* frame,
        std::uint32_t at, StaticKernelDynamicContainer* container,
        std::uint64_t needed);
    /// fsim_sk_dyn_erase: a wide associative delete whose front gap has
    /// no room left (erase_dynamic_key).
    static void native_dyn_erase(StaticKernelNativeFrame* frame,
        StaticKernelDynamicContainer* container, std::uint64_t at);
    /// fsim_sk_dyn_warn: the warning of a completed KOp::dyn
    /// (`reason` - dyn_fail_first is a DynFailure that dyn_warning holds).
    static void native_dyn_warn(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint32_t reason);
    /// fsim_sk_dyn_reshape: a sparse array's storage for a whole copy.
    static std::uint32_t native_dyn_reshape(StaticKernelNativeFrame* frame,
        std::uint32_t at, StaticKernelDynamicContainer* target,
        const StaticKernelDynamicContainer* source);
    /// `s <= v` of string variable `object` (IEEE 1800-2023 10.4.2, 4.9.4):
    /// the update waits in the NBA queue among the member's others, in
    /// execution order (4.6 b)).
    // A member's blocking write of a string variable: its change reaches
    // the waiters (Impl::store_string_object). A verification replay only
    // stores: the compiled run published the change.
    void store_string_object(std::uint32_t member, StringObjectId object,
        std::string_view value);
    void queue_string_update(std::uint32_t member, StringObjectId object,
        std::string value);
    /// fsim_sk_str_nba: StrOp::write_object_nba of instruction `at`, the
    /// value the string register `source`.
    static void native_str_nba(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint64_t object, const StaticKernelString* source);
    /// fsim_sk_str_reserve: capacity for `needed` bytes in a member's
    /// string register (KOp::str), its bytes kept.
    static std::uint32_t native_str_reserve(StaticKernelNativeFrame* frame,
        std::uint32_t at, StaticKernelString* target, std::uint64_t needed);
    /// fsim_sk_string_object_load: StrOp::read_object of instruction `at`,
    /// string variable `object` into the string register `target`.
    static std::uint32_t native_string_object_load(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t object, StaticKernelString* target);
    /// fsim_sk_string_object_store: StrOp::write_object of instruction
    /// `at`, string variable `object` = the string register `source`.
    static std::uint32_t native_string_object_store(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t object, const StaticKernelString* source);
    /// fsim_sk_plusarg: StrOp::plusarg of instruction `at` (select_plusarg).
    static std::uint64_t native_plusarg(StaticKernelNativeFrame* frame, std::uint32_t at,
        const StaticKernelString* query, StaticKernelString* selected);
    /// fsim_sk_dyn_text_reserve: room for `needed` bytes in a text slot
    /// (a string element of a kernel container), its bytes kept.
    static std::uint32_t native_dyn_text_reserve(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t* slot, std::uint64_t needed);
    /// fsim_sk_dyn_scratch: a whole-array operation's scratch words (the
    /// thread's own block, grown as needed).
    static std::uint64_t* native_dyn_scratch(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t words);
    /// fsim_sk_dyn_stream_wide: the failure of a bit stream wider than its
    /// packed target.
    static void native_dyn_stream_wide(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint64_t bits, std::uint64_t width);
    /// fsim_sk_scalar_fail: a KOp::scalar failure.
    static void native_scalar_fail(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint64_t error, std::uint64_t fields);
    /// fsim_sk_coverage_record: KOp::coverage's reference update.
    static void native_coverage_record(StaticKernelNativeFrame* frame,
        std::uint32_t position, std::uint64_t counter);
    /// fsim_sk_str_format: KOp::str format by the reference formatter.
    static std::uint64_t native_str_method(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint64_t operation, std::uint32_t flags, StaticKernelString* source,
        const StaticKernelString* argument, std::uint64_t first_a, std::uint64_t first_b,
        std::uint64_t second_a, std::uint64_t second_b, StaticKernelString* destination);
    static void native_str_radix(StaticKernelNativeFrame* frame, StaticKernelString* destination,
        const StaticKernelString* source, std::uint32_t flags);
    static void native_str_format(StaticKernelNativeFrame* frame, std::uint32_t at,
        const std::uint64_t* record, StaticKernelString* destination, const std::uint64_t* value,
        const void* registers, std::uint32_t entry, std::uint32_t bits,
        const StaticKernelString* argument, const std::uint64_t* field,
        std::uint32_t field_bits);
    /// One counter update as the reference makes it (CodeCoverageHit of
    /// member `member_index` at operation `pc`).
    void record_coverage(std::uint32_t member_index, std::uint32_t pc,
        CodeCoverageCounterId counter);
    static void native_sva_grow(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint32_t region, std::uint64_t needed);
    static void native_sva_post(StaticKernelNativeFrame* frame, std::uint32_t at);
    static std::uint32_t native_sva_filter(StaticKernelNativeFrame* frame,
        std::uint32_t at);
    static void native_sva_check(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at, std::uint32_t phase);
    /// FSIM_KERNEL_VERIFY: records the generated tick for the reference
    /// replay (the same VerifySvaTick execute_sva_tick records).
    static void native_sva_verify(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t at);
    /// FSIM_KERNEL_VERIFY: records the outcome pop just made by generated
    /// code (`value` the outcome code) for the reference replay.
    static void native_sva_verify_outcome(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t value);
    static std::int64_t* native_sva_bind(StaticKernelNativeFrame* frame,
        std::uint32_t at);
    /// Lays out sva_blocks_ and sva_member_base_ from the members'
    /// SvaOperation sites (compile_members) and points the table at the
    /// host's sampled words.
    void plan_sva_table();
    /// Marks the SVA table used (frame.sva) when member `index`'s compiled
    /// body has an SVA operation: for bodies restored without the lowering
    /// that marks it (restored bodies, a kernel image).
    void note_sva_code(std::size_t index);
    /// A generic instruction's operands into the member's reference
    /// registers, and its result back (true: two-state code got X or 'U').
    void generic_load_operands(CompiledBody& body, const Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const std::vector<RegisterId>& reads);
    void generic_load_written(CompiledBody& body, const Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const std::vector<RegisterId>& reads,
        const std::vector<static_kernel_detail::WrittenRegister>& writes);
    bool generic_store_results(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const std::vector<static_kernel_detail::WrittenRegister>& writes,
        bool two_state_code);
    bool generic_store_result(CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        std::optional<RegisterId> write, bool two_state_code);
    void note_generic_profile(const CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t member,
        const char* mangled, const std::vector<RegisterId>& reads,
        std::optional<RegisterId> write, std::string_view detail = { });
    /// step_operation and behavioral_operation by operation ordinal
    /// (simir_static_kernel.cpp, simir_static_kernel_behavioral.cpp).
    using OperationStep = std::uint32_t (StaticKernel::*)(std::uint32_t member,
        std::uint32_t pc);
    using BehavioralOperationStep = bool (StaticKernel::*)(std::uint32_t member,
        std::uint32_t pc);
    [[nodiscard]] static const std::array<OperationStep,
        static_kernel_detail::operation_kind_count>& operation_steps();
    [[nodiscard]] static const std::array<BehavioralOperationStep,
        static_kernel_detail::operation_kind_count>& behavioral_operation_steps();
    template <typename Op>
    std::uint32_t step_operation_at(std::uint32_t member, std::uint32_t pc);
    template <typename Op>
    bool behavioral_operation_at(std::uint32_t member, std::uint32_t pc);
    /// The slow semantics of one instruction kind; native code reaches them
    /// through that kind's helper. The untemplated forms select the kind at
    /// run time (kernel bytecode only).
    template <static_kernel_detail::KOp Op>
    [[nodiscard]] Word evaluate_slow_op(const CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t at,
        std::uint32_t member, std::uint32_t body_begin, Word x, Word y, Word z,
        std::uint32_t resolved, const std::vector<PackedLogic4>* wide);
    template <static_kernel_detail::KOp Op>
    void effect_slow_op(const CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t at,
        std::uint32_t member, std::uint32_t body_begin, Word x, Word y, Word z,
        std::uint32_t resolved);
    [[nodiscard]] Word evaluate_slow(const CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t at,
        std::uint32_t member, std::uint32_t body_begin, Word x, Word y, Word z,
        std::uint32_t resolved, const std::vector<PackedLogic4>* wide);
    void effect_slow(const CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t at,
        std::uint32_t member, std::uint32_t body_begin, Word x, Word y, Word z,
        std::uint32_t resolved);
    void run_partition(std::uint32_t partition);
    /// A foreign write to the slot: the partition members that write it
    /// are gated (once per slot).
    void dissolve_writers(std::uint32_t slot);
    /// Gates a partition member and compiles the partition's code again.
    void dissolve_member(std::uint32_t member);
    /// Whether a gated member at this position of the running partition
    /// runs in this pass; records its sensitivity values.
    [[nodiscard]] bool dissolved_member_due(
        std::uint32_t partition, std::uint32_t position);
    void build_partitions(
        const std::vector<std::vector<std::uint32_t>>& successors);
    /// A range of one signal's bits: the kernel slot that holds them, or
    /// slots_.size() plus the signal for a host signal.
    struct SignalBits {
        std::uint64_t place { };
        std::uint64_t begin { };
        std::uint64_t end { };
    };
    /// What each member's event list names, by member (the readers of the
    /// slots and the inputs).
    [[nodiscard]] std::vector<std::vector<SignalBits>> member_event_lists() const;
    /// Why an activation that none of the member's own events caused could
    /// show, or null when it cannot: see the definition.
    [[nodiscard]] const char* extra_run_shows(const Member& member,
        const std::vector<SignalBits>& event_list) const;
    void concatenate_members(CompiledBody& program,
        const std::vector<std::uint32_t>& members, bool take);
    /// FSIM_CYCLE_DRIVER (Phase 7 P3 driver v0): each SystemVerilog
    /// dispatch group's member bodies concatenated into one program, run
    /// as one native call when the group triggers alone.
    void build_fused_groups();
    /// A fused dispatch group is running (finish_native refuses a deopt).
    bool fused_running_ { };
    /// FSIM_PROFILE_KERNEL: dispatch groups by fusion outcome, and fused runs.
    std::map<std::string, std::uint32_t> profile_fused_groups_;
    std::uint64_t profile_fused_runs_ { };
    /// FSIM_PROFILE_KERNEL: partition pass instructions (all, before the
    /// earliest woken member, passes without a recorded wake) and each
    /// queued partition's earliest woken position.
    std::vector<std::uint64_t> profile_partition_pass_ops_;
    std::vector<std::uint32_t> profile_partition_first_wake_;
    void note_partition_wake(std::uint32_t partition, std::uint32_t position);
    void build_native(StaticKernelCodegen& codegen);
    /// watch's work on the requested signals' slots.
    void apply_watches();
    /// StaticKernelContainerInfo::flags bits 2 and 3 for these element
    /// slots: blocking writes store in place when the slots agree on whether
    /// a change is announced.
    [[nodiscard]] std::uint32_t container_store_flags(
        std::span<const std::uint32_t> element_slots) const;
    /// Compiles the units writing the given (no longer silent) slots with
    /// notifying stores in place of plain ones.
    void respecialize_silent(const std::vector<std::uint8_t>& unsilenced);
    /// Re-plans the running kernel at a scheduler safe point (ReplanRequest):
    /// the delayed-copy graft of a late split (Interpreter::graft_net_delay).
public:
    [[nodiscard]] ReplanResult replan_at_safe_point(const ReplanRequest& request);
    /// The run added host signals the kernel has no slot for (the delayed
    /// copy of a switch's control, which the host's network reads): the
    /// kernel's signal tables cover them as signals it does not own.
    void note_late_signals();
private:
    /// One delayed copy a graft adds (graft_net_delay): the net it follows,
    /// the load members that read it instead of the net, and its drivers.
    struct GraftCopy {
        SignalId net_signal { };
        SignalId copy_signal { };
        std::uint32_t net_slot { };
        std::uint32_t copy_slot { };
        /// Members whose reads of the net move to the copy, ascending.
        std::vector<std::uint32_t> loads;
        /// The new members that write the copy.
        std::vector<std::uint32_t> drivers;
    };
    /// Appends the copies' slots and driver members to the running kernel,
    /// points the load members at the copies and rebuilds the tables that
    /// derive from them; nothing changes when the graft is refused.
    [[nodiscard]] ReplanResult graft_net_delay(const NetDelayGraft& graft);
    /// ReplanRequest::Kind::split_gate_delay: rewrites the member's delay-free
    /// writes of its output in place (the operation count and positions are
    /// kept), recompiles it and rebinds its native unit; nothing changes when
    /// the split is refused.
    [[nodiscard]] ReplanResult split_gate_delay(
        ProcessId process, const Process& rewritten, bool dry_run);
    /// Moves the sensitivity, readers, edges, waiters and operations of a
    /// copy's load members from the net to the copy. `groups` collects the
    /// dispatch groups whose fused program must be built again.
    void graft_move_loads(const GraftCopy& copy, std::vector<std::uint32_t>& groups);
    /// Rebinds the native units of the load members, their partitions and
    /// groups to the copies, and binds the drivers' new units.
    void graft_rebind_native(const std::vector<GraftCopy>& copies,
        const std::vector<std::uint32_t>& groups);
    /// Slots whose changes a member now has to hear: their stores announce
    /// them from now on (apply_watches does the same for a watched slot).
    void unsilence_slots(const std::vector<std::uint32_t>& slots);
    /// The notify tables derived from the slots' targets (build_schedule_targets).
    void rebuild_notify_tables();
    /// The level queues over the members and partitions (build_schedule_targets).
    void build_level_queues();
    /// Orders a slot's ranged readers by the target that wakes them, groups
    /// them (Slot::ranged) and indexes them.
    void group_ranged_readers(Slot& slot, std::vector<Reader> ranged);
    /// Slot::last_writer, tracks_writer and disjoint_writers from its writers.
    static void classify_writers(Slot& slot, std::vector<WriterRegion>& scratch);
    /// A unit's canonical template body and bindings: slots, host signals,
    /// memories and marks become bindings (build_native).
    void canonicalize_unit(const CompiledBody& instance,
        const std::unordered_map<std::uint32_t, std::uint32_t>& slot_of_offset,
        std::unique_ptr<CompiledBody>& body, std::vector<std::uint32_t>& bindings,
        std::unordered_map<std::uint64_t, std::uint32_t>& binding_of) const;
    /// Gives `unit` the template with `canonical`'s body and its native code:
    /// an equal template that exists shares its units' code, else a new
    /// template is compiled. `observed` code has the observer hooks; a
    /// `source` template gives a new one its tier and VHDL prologue.
    /// A unit whose template still needs code (bind_native_unit given a
    /// `deferred` list): compile_deferred_units compiles them together.
    struct DeferredUnit {
        NativeUnit* unit { };
        std::uint32_t template_index { };
    };
    void bind_native_unit(NativeUnit& unit, std::unique_ptr<CompiledBody> canonical,
        std::vector<std::uint32_t> bindings, bool partition_like,
        bool observed = false, const StaticKernelTemplate* source = nullptr,
        std::vector<DeferredUnit>* deferred = nullptr);
    /// One compile, split over the codegen's jobs, for every template the
    /// deferred units need; units of one template share its code.
    void compile_deferred_units(const std::vector<DeferredUnit>& deferred);
    /// The units an observer needs hooked code in get it (at a point
    /// between activations): a member that writes a watched slot
    /// (watched_slot_), or whose VHDL variables the debug interface forces
    /// or watches (variable_hook_members_), and the partitions and dispatch
    /// groups that run such a member's code. Every other unit keeps the
    /// code compiled without hooks.
    void observe_units();
    /// Recompiles `unit` with the observer hooks; false when it has no code
    /// or nothing to hook.
    bool observe_unit(NativeUnit& unit, bool partition_like,
        std::vector<DeferredUnit>& deferred);
    /// Whether an operation of the member stores a watched slot.
    [[nodiscard]] bool member_writes_watched(std::uint32_t member) const;
    /// The slots observers watch (apply_watches), by slot.
    std::vector<std::uint8_t> watched_slot_;
    /// A member's VHDL variables got hooked during an activation (a
    /// debugger stop, a foreign callback): the members observe_units
    /// selects get their hooked code before any of them runs again
    /// (observe_pending_units; no member takes the fast path meanwhile).
    bool observe_pending_ { };
    void observe_pending_units();
    /// Takes `unit` off the lazy and full template lists.
    void detach_native_unit(NativeUnit& unit);
    /// Fills the lazy and full templates' unit lists again from the units'
    /// own records (members_ and dispatch_groups_ moved their units).
    void rebuild_unit_lists();
    /// Whether every register's X plane and 'U' mask is zero (clearing them
    /// for registers each activation writes before reading).
    [[nodiscard]] static bool registers_known(CompiledBody& body) noexcept;
    /// Counts a run of a lazily compiled template, compiling the templates
    /// that became frequent once enough of them are waiting.
    void note_lazy_run(std::uint32_t lazy_template);
    void compile_lazy_templates();
    /// The lazy templates waiting in lazy_pending_ go to the background
    /// compiler (lazy_compiler_), or are compiled now when there is none
    /// (FSIM_STATIC_KERNEL_SYNC_LAZY, an ahead-of-time build).
    void request_lazy_templates();
    /// Code the background compiler finished goes to the units still
    /// waiting for it (a unit an observer or respecialization recompiled
    /// meanwhile left the template's list and keeps its own).
    void install_lazy_templates();
    /// Ends the background compiler, discarding work not yet installed.
    void stop_lazy_compiler() noexcept;
    /// Stops and joins `compiler`'s worker (the process-wide registry's
    /// exit hook, and stop_lazy_compiler).
    static void stop_lazy_worker(void* compiler) noexcept;
    /// A behavioral template is compiled once its threads have interpreted
    /// about as many instructions as compiling it costs (200 + size / 10
    /// per template instruction). Testbench code is large and mostly cold;
    /// compiling an instruction costs about 10 µs in a small function and
    /// 25 µs or more in a large one, against about 25-40 ns to interpret
    /// one, so waiting until the interpretation has cost that much is never
    /// more than about twice the better choice.
    void note_lazy_work(std::uint32_t lazy_template, std::size_t steps);
    /// Compiles the full-semantics code of a two-state template.
    void compile_full_template(std::uint32_t full_template);
    void run_native(NativeUnit& unit, CompiledBody& body,
        std::uint32_t member,
        bool full = false, std::uint32_t start = 0U);
    /// The part of run_native after the call returns something other than
    /// 0 with frame status 0.
    void finish_native(NativeUnit& unit, CompiledBody& body,
        std::uint32_t member, StaticKernelNativeFrame& frame,
        std::uint32_t status, bool full);
    /// What an ordinary run of a member needs, packed so the run does not
    /// touch the member record: set when the member runs native code with
    /// no check beyond the call (refresh_fast_run), else `entry` is null.
    struct FastRun {
        StaticKernelNativeEntry entry { };
        /// body->registers.data(), kept here so a run does not load the
        /// body first (one dependent cache miss per member run).
        kernel_word::Word* registers { };
        const std::uint32_t* bindings { };
        const void* program { };
        CompiledBody* body { };
        bool two_state { };
        std::uint32_t two_state_runs { };
    };
    std::vector<FastRun> fast_runs_;
    void refresh_fast_run(std::uint32_t member);
    /// A member whose two-state code is off (two_state_off) counts a full
    /// run; at off_retry runs (doubling) it checks its registers, and
    /// known values turn two-state code back on.
    void retry_two_state(std::uint32_t member);
    template <static_kernel_detail::KOp Op>
    static void native_evaluate(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t xa, std::uint64_t xb, std::uint64_t ya,
        std::uint64_t yb, std::uint64_t za, std::uint64_t zb,
        std::uint64_t* out);
    template <static_kernel_detail::KOp Op>
    static void native_effect(StaticKernelNativeFrame* frame,
        std::uint32_t at, std::uint64_t xa, std::uint64_t xb, std::uint64_t ya,
        std::uint64_t yb, std::uint64_t za, std::uint64_t zb,
        std::uint64_t* out);
    /// Fills `helpers.evaluate_ops` and `effect_ops`: one helper per
    /// instruction kind with slow semantics.
    static void set_instruction_helpers(StaticKernelNativeHelpers& helpers);
    static void native_notify(StaticKernelNativeFrame* frame,
        std::uint32_t slot, std::uint64_t changed);
    static void native_notify_field(StaticKernelNativeFrame* frame,
        std::uint32_t slot, std::uint64_t changed, std::uint32_t field_offset);
    static std::uint32_t native_member_due(
        StaticKernelNativeFrame* frame, std::uint32_t position);
    static std::uint32_t native_variable_store(StaticKernelNativeFrame* frame,
        Word* registers, std::uint32_t reg);
    static void native_flush_writes(StaticKernelNativeFrame* frame);
    static void native_container_publish(StaticKernelNativeFrame* frame,
        std::uint32_t container);
    void move_wide(const static_kernel_detail::CompiledBody& body,
        const static_kernel_detail::KInst& inst, std::uint32_t at,
        std::uint32_t member_index, std::uint32_t source_slot, Word base,
        std::uint32_t target_slot);
    /// Wide-register instructions (KOp::wide_load .. wide_part_insert) on
    /// the register file `registers`, with narrow operands y (its 'U' and
    /// weak masks y_masks) and z; `resolved` is the slot of a load or store.
    void execute_wide(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t at, std::uint32_t member_index, std::uint32_t body_begin,
        Word y, Word y_masks, Word z, std::uint32_t resolved);
    /// KOp::mem_read sub 2 and mem_write sub 2 (inst's container resolved):
    /// a part of a kernel arena element read or written in place; false
    /// where the reference evaluator must run the original operation (a
    /// deopt).
    [[nodiscard]] bool read_part_in_place(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst);
    [[nodiscard]] bool write_part_in_place(const static_kernel_detail::CompiledBody& body,
        Word* registers, const static_kernel_detail::KInst& inst, Word masks);
    /// fsim_sk_wide_<op>: a wide-register instruction, or a selection from a
    /// wide register (sub 3), with the caller's register file.
    template <static_kernel_detail::KOp Op>
    static void native_wide(StaticKernelNativeFrame* frame, Word* registers,
        std::uint32_t at, std::uint64_t xa, std::uint64_t xb, std::uint64_t ya,
        std::uint64_t yb, std::uint64_t za, std::uint64_t zb,
        std::uint64_t* out);
    /// The value of wide register `reg` (storage CompiledBody::wide_base)
    /// as the reference holds it, and back (every Logic9 code has a register
    /// representation: the word, its 'U' mask and its weak mask).
    [[nodiscard]] static PackedLogic4 wide_value(const CompiledBody& body,
        const Word* registers, std::uint32_t reg, ValueKind kind);
    static void set_wide_value(const CompiledBody& body, Word* registers,
        std::uint32_t reg, const PackedLogic4& value);
    /// The same for chunks named by their storage index `entry` (with
    /// wide_unknown_flag when they have masks) and width, as the wide_alu
    /// instruction names its operands.
    [[nodiscard]] static PackedLogic4 wide_value_at(const Word* registers,
        std::uint32_t entry, std::uint32_t width, ValueKind kind);
    static void set_wide_value_at(const CompiledBody& body, Word* registers,
        std::uint32_t entry, std::uint32_t width, const PackedLogic4& value);
    /// KOp::wide_alu on the register file `registers`, through the reference
    /// value functions (the bytecode tier; generated code computes it over
    /// the chunks).
    /// Returns the error message of an invalid dynamic_insert (strict), else
    /// null.
    [[nodiscard]] const char* execute_wide_alu(
        const static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst);
    /// execute_wide_alu's extract, insert and dynamic part select into a
    /// wide register, a word at a time over the value words and masks
    /// (REPLAN R7 S4b). False, with nothing written, where the reference
    /// value functions decide (a 'U' or weak bit bound for a register
    /// without masks, an insert of such bits into a Logic4 value).
    [[nodiscard]] bool wide_field_alu(
        const static_kernel_detail::CompiledBody& body, Word* registers,
        const static_kernel_detail::KInst& inst);
    static void native_fail(StaticKernelNativeFrame* frame, std::uint32_t at,
        std::uint32_t reason);
    void compile_members();
    /// REPLAN R5 E4 (owner 12-08 answer C): the members of one stored body
    /// (an instance list sharing its operations with others) compile it once
    /// for the kernel tier; each later member gets a copy of the first
    /// member's body with its slot operands patched to its own slots
    /// (copy_compiled_body). A member whose instance list, planning state or
    /// signal layouts differ compiles its own. Verify mode
    /// (FSIM_VERIFY_LOOKUP_INDEXES=1) also compiles every copied member and
    /// compares the bodies.
    using BodyShareKey = std::pair<const void*, const void*>;
    /// A shared body's first compiled member: its instance list's override
    /// positions, and by design signal the positions it reads that signal
    /// at without an override (a member that does not override one of them
    /// reads the same signal there: an absolute name, never rebound).
    struct BodyTemplate {
        std::uint32_t member { };
        std::vector<OperationList::size_type> overrides;
        std::unordered_map<SignalId, std::vector<OperationList::size_type>> shared_positions;
    };
    void compile_or_copy_body(std::uint32_t index, bool shareable,
        std::map<BodyShareKey, BodyTemplate>& templates);
    /// The pieces of compile_or_copy_body, which compile_members also runs
    /// on several threads (Q-C4-4). The key a member shares its body by.
    [[nodiscard]] std::optional<BodyShareKey> body_share_key(std::uint32_t index,
        bool shareable) const;
    /// Copy counts of one member (applied to body_copies_ and the others in
    /// member order).
    struct BodyCopyTally {
        std::size_t copies { };
        std::size_t refusals { };
        const char* refused { };
    };
    /// Gives member `index` the template's body: false when the copy is
    /// refused (verify mode compiles it too and keeps its own on a
    /// difference).
    bool copy_body(std::uint32_t index, const BodyTemplate& source, BodyCopyTally& tally);
    /// Compiles member `index`'s own body (CompileFailure propagates);
    /// true when the body can be its key's template.
    bool compile_body(std::uint32_t index);
    [[nodiscard]] BodyTemplate make_body_template(std::uint32_t index) const;
    /// FSIM_KERNEL_DUMP: a compiled member's operations and instructions.
    void dump_compiled_member(std::uint32_t index) const;
    void apply_copy_tally(const BodyCopyTally& tally);
    /// `refused` names the first difference found (profile output).
    [[nodiscard]] std::optional<static_kernel_detail::CompiledBody> copy_compiled_body(
        const BodyTemplate& source, std::uint32_t index, const char*& refused) const;
    /// Whether the design can hold 'H', 'L', 'W' or '-' in a register: a
    /// VHDL constant, an initial value, a driver strength, a conversion or
    /// attribute that makes Logic9 values at run time, a file read, or a
    /// foreign library can make one (design_may_hold_weak lists them).
    /// Decided once, before any body compiles; without it no code carries a
    /// weak mask and no weak element can arise.
    [[nodiscard]] bool design_may_hold_weak();
    std::optional<bool> weak_possible_;
    /// The constructor's work up to the native code; `stage` times its
    /// steps (FSIM_PROFILE_PHASES).
    void build_fresh(StaticKernelRuntimeSpec& spec,
        const std::function<void(const char*)>& stage);
    /// The native view of containers_ (container_info_, container_elements_).
    void build_container_info();
    /// Why a member's container registers keep it off the compiled tier
    /// ("dynamic_containers:<cause>"): nullptr when every one is a container
    /// the kernel holds (native_dynamic_type) and every operation naming one
    /// is a KOp::dyn operation.
    [[nodiscard]] const char* dynamic_containers_reason(const Member& member) const;
    /// Fills Member::reference_containers before dynamic_containers_reason.
    void plan_reference_containers(Member& member) const;
    /// FSIM_PROFILE_KERNEL: the first member a reason keeps off the
    /// compiled tier, with its operations.
    void profile_not_compiled_example(std::size_t index,
        const std::string& reason) const;
    /// The kernel dynamic object (storage dynamic) container register `id`
    /// of `member` is bound to, or no_container.
    [[nodiscard]] std::uint32_t dynamic_object_binding(
        const Member& member, ContainerRegisterId id) const;
    /// The design object a container operand of `member` names for the
    /// kernel's plans and compiles: a direct one's, a slot's of a member
    /// with fixed containers, else past every object (planned_object: a
    /// slot is bound per activation).
    [[nodiscard]] static ContainerObjectId member_object(
        const Member& member, const ContainerRef ref) noexcept
    {
        if (ref.is_slot() && member.fixed_containers
            && ref.slot_index().index < member.bound_containers.size()) {
            return member.bound_containers[ref.slot_index().index];
        }
        return planned_object(ref);
    }
    /// Per container register of `member`, 1 when the register can be the
    /// storage of the kernel dynamic object its ReadContainerObject binds:
    /// it is only read, or its one binding, its changes and its write-back
    /// to the object run in one straight run of register operations. A
    /// register with 0 holds its own copy, read in at the binding and
    /// written back whole (IEEE 1800-2023 7.6, 7.10).
    /// `arena`: objects held as kernel arena elements (storage elements)
    /// count too (apply_program_arena_aliases).
    [[nodiscard]] std::vector<std::uint8_t> dynamic_object_aliases(
        const Member& member, bool arena = false) const;
    /// A VHDL program member's register bound to one kernel arena object
    /// and written back only to it (dynamic_object_aliases) is that object
    /// (Member::object_aliases, as a process's): no reference-format copy
    /// per activation (owner 12-15, H4).
    void apply_program_arena_aliases();
    /// Container traffic that changes nothing (VHDL behavioral bodies): a
    /// forward dataflow of (container, register, index) equalities makes a
    /// whole-element write-back of a value the single-element container
    /// already holds, or a reload of one the register already holds, a nop;
    /// in a process, a load no instruction reads becomes a nop too
    /// (CompiledBody::elided_loads, refreshed when the reference evaluator
    /// takes over). Protected methods write back and reload their private
    /// variables around every call (flush/reload_hir_vhdl_protected_caches).
    void elide_container_round_trips(std::uint32_t member_index, CompiledBody& body);
    /// A wide-layout associative read (a VHDL heap object) whose register's
    /// one reader is the extract right after it loads only the chunks that
    /// extract reads (dyn_read_window_shift; H5-A): a field of a heap object
    /// without copying the object.
    void window_wide_reads(std::uint32_t member_index, CompiledBody& body);
    std::size_t windowed_reads_ { };
    /// The kernel containers member `index` (and the programs it invokes)
    /// may read or write, sorted; nullopt: any (a slot bound per
    /// activation, a cycle).
    [[nodiscard]] const std::optional<std::vector<std::uint32_t>>&
    member_touched_containers(std::uint32_t index);
    std::vector<std::uint8_t> touched_state_;
    std::vector<std::optional<std::vector<std::uint32_t>>> touched_containers_;
    std::size_t elided_round_trips_ { };
    /// Instructions the in-place element parts changed (H5-E,
    /// elide_container_round_trips): loads gone, part selects and inserts
    /// on the element.
    std::size_t in_place_parts_ { };
    /// Of them, wide part selects fused with the narrow field extract that
    /// alone reads their result: one read of the field from the element.
    std::size_t fused_field_reads_ { };
    /// The callee registers the out copies of the invocations of program
    /// `id` read after it returns (results, out and inout formals), sorted
    /// (add_subprogram_members).
    [[nodiscard]] const std::vector<RegisterId>& program_out_registers(SubprogramId id) const;
    std::vector<std::vector<RegisterId>> program_out_registers_;
    /// Marked write-backs run (FSIM_STATIC_KERNEL_TEST_DEOPT).
    std::uint64_t test_deopt_seen_ { };
    /// Members compile in parallel (compile_members): the touched sets and
    /// the count are shared.
    std::mutex round_trip_mutex_;
    /// Gives member `index` kernel containers of storage dynamic for its
    /// reference-format registers (container_registers); the values move
    /// into them at commit_dynamic_containers, or the member lets them go
    /// (release_dynamic_containers: they stay unused, so the ids do not
    /// depend on which members compile).
    void hold_dynamic_containers(std::uint32_t index);
    void commit_dynamic_containers(std::uint32_t index);
    /// A directly invoked program that parked at a STOP on `thread`: its
    /// activation becomes a parked one the invoking thread (or, for an
    /// invoking direct activation, the thread its deoptimization starts)
    /// waits for at the invocation `pc` (Q-H4-OWNER-3).
    /// capture_activation with the member's kernel-held containers (but
    /// object aliases) as values of `state`; the member keeps its headers.
    void capture_lent_activation(Member& member, SubprogramActivationState& state);
    /// A lean invocation's wide register copy (LeanWide).
    static void copy_lean_wide(const LeanWide& wide, const Word* from_registers,
        Word* to_registers) noexcept;
    /// Whether `thread` parked a program that only a STOP suspends.
    [[nodiscard]] bool stop_parked(std::uint32_t thread) const;
    void park_stopped_activation(std::uint32_t callee, std::uint32_t caller,
        std::uint32_t pc, std::uint32_t thread, std::uint32_t caller_thread);
    /// The same for the registers a partial loan lent.
    void commit_dynamic_containers(std::uint32_t index,
        std::span<const ContainerRegisterId> registers);
    void release_dynamic_containers(std::uint32_t index);
    /// A behavioral member's string file (Member::string_file) for the
    /// compile, given back with the dynamic containers; false when the
    /// member has no string registers.
    bool hold_string_file(std::uint32_t index);
    /// A port-association conversion's resolver program as a member body
    /// (build_fresh).
    static void rewrite_conversion(Member& member, SignalId target,
        RegisterId output);
    /// Conversion members per source slot and wired formals, and the host
    /// resolvers they replace (erased from the Impl), after the members and
    /// mirrors exist; the wired formals start at their sources' values.
    void plan_conversions_and_wires(const StaticKernelRuntimeSpec& spec);
    /// Kernel images (StaticKernelRuntimeSpec::kernel_image;
    /// simir_static_kernel_image.cpp). image_scope: the kernel may record or
    /// restore one. record_image: the image of the state build_fresh made,
    /// false outside the scope. restore_image: that state from
    /// spec.kernel_image, false (and the state as before) when there is
    /// none, it is out of scope, or it does not fit this specification.
    [[nodiscard]] bool image_scope(const StaticKernelRuntimeSpec& spec) const;
    [[nodiscard]] bool record_image(
        const StaticKernelRuntimeSpec& spec, std::string& out) const;
    [[nodiscard]] bool restore_image(StaticKernelRuntimeSpec& spec);
    [[nodiscard]] static std::uint64_t image_spec_digest(
        const StaticKernelRuntimeSpec& spec);
    /// FSIM_PROFILE_PHASES: `static-kernel-image ACTION=OUTCOME bytes=N`.
    static void note_image(const char* action, const char* outcome,
        std::size_t bytes);
    /// Calls visit(field) for each field a kernel image holds, in order.
    template <typename Self, typename Visit>
    static void visit_image_fields(Self& self, Visit&& visit);
    class ImageWriter;
    class ImageReader;
public:
    /// Run-state save and restart (#128; IEEE 1800-2023 D.9, IEEE 1076-2019
    /// 20.7-20.9; simir_run_state_kernel.cpp). The kernel's sections are
    /// "kernel.values" (slot values) and "kernel.state" (registers, thread
    /// slots, waiters, timers, pending writes and the dissolved partitions).
    /// audit_run_state() lists what keeps the kernel from a save point,
    /// save_run_state() and restore_run_state() write and read the sections,
    /// and rearm_run_state() re-creates the doorbell events the save left out
    /// (kernel.timer, kernel.vhdl_timer, kernel.hosted_timer, kernel.vhdl_round,
    /// kernel.late_start, kernel.hosted_region). None of them is reachable from
    /// a kernel step.
    void audit_run_state(std::vector<std::string>& messages) const;
    [[nodiscard]] bool save_run_state(
        RunStateImage& image, std::vector<std::string>& errors);
    [[nodiscard]] bool restore_run_state(
        const RunStateImage& image, std::vector<std::string>& errors);
    void rearm_run_state();
    void run_state_io(RunStateArchive& archive);

private:
    /// Storage of restored not_compiled_reason_ texts.
    std::vector<std::string> image_reasons_;
    /// Appends a VHDL member's body specialized on its constant control
    /// flow and enters it from then on; false when not applicable.
    bool specialize_member(std::uint32_t member);
    void track_unknowns(CompiledBody& body, std::uint32_t member) const;
    /// With `constant_fills`, also marks each VhdlShaped create that takes
    /// its filler from the constant loaded just before it (that load is
    /// then skipped; KOp::shaped shaped_fill_constant).
    void prune_operations(std::uint32_t member,
        std::vector<std::uint8_t>& skip,
        std::vector<std::uint64_t>& live_at_entry,
        std::vector<std::uint8_t>* constant_fills = nullptr) const;
    struct PruneResult {
        std::vector<std::uint8_t> skip;
        std::vector<std::uint64_t> live_at_entry;
        std::vector<std::uint8_t> constant_fills;
    };
    /// prune_operations results by (body identity, body begin, body end).
    std::map<std::tuple<const void*, std::uint32_t, std::uint32_t>, PruneResult>
        prune_cache_;
    [[nodiscard]] std::optional<CompiledBody> compile(std::uint32_t member);
    [[nodiscard]] std::optional<CompiledBody> compile_family(std::uint32_t member);
    [[nodiscard]] std::optional<CompiledBody> compile_once(std::uint32_t member);
    /// Gives each call site of a VHDL member its own copy of the callee and
    /// splits the registers the copies share into one per web, so registers
    /// that several sites give values of different widths have a static
    /// width (split_polymorphic_calls, simir_static_kernel_specialize.cpp).
    bool split_polymorphic_calls(std::uint32_t member);
    /// Replaces the accesses of family proxies that compile_once would run
    /// generically with accesses of the leaves (expand_family_accesses).
    bool expand_family_accesses(std::uint32_t member);
    /// Set by compile_once when a proxy access went generic, with the
    /// register widths and the registers read in place. Per compiling
    /// thread: compile_members compiles members in parallel (Q-C4-4).
    static thread_local bool family_generic_;
    static thread_local std::vector<std::uint32_t> family_widths_;
    static thread_local std::vector<std::uint8_t> family_in_place_;
    /// Guards what concurrent compiles share (compile_members, Q-C4-4):
    /// prune_cache_, member_projects_cache_, the assertion table flags and
    /// the host request drain, the wide-member and generic-operation counts.
    mutable std::mutex compile_shared_;
    /// Marks the assertion table used (and its reports) for compiled code.
    void mark_sva_table(bool reports);
    /// Runs the queued members until none is queued, then the queued
    /// resolutions of nets of user-defined nettypes (drain_nettype_
    /// resolutions), whose changes may queue members again.
    void settle();
    void settle_members();
    /// Whether slot `slot` is a net of a user-defined nettype (IEEE
    /// 1800-2023 6.6.7): a user-resolved slot whose drivers are
    /// SystemVerilog members.
    [[nodiscard]] bool nettype_slot(std::uint32_t slot) const;
    /// A driver of nettype slot `slot` changed: its resolution function
    /// runs once the members of the round settle, as the host drains its
    /// resolutions after the round's updates (an update event of the net,
    /// IEEE 1800-2023 6.6.7).
    void queue_nettype_resolution(std::uint32_t slot);
    /// Resolves the queued nettype slots, in slot order, and reports each
    /// that changed; false when none was queued.
    bool drain_nettype_resolutions();
    /// Drains pending nettype resolutions at the end of an Active round.
    bool finish_nettype_resolutions();
    void note_edge_change(std::uint32_t slot);
    void check_owned_edges();
    void schedule_passed_edge(std::uint32_t id, ProcessId writer);
    void commit_pending();
    /// `immediate` commits Active-region values at once. `ending` (the end
    /// of simulation, where no later region runs and the scheduler may have
    /// discarded what earlier publishes staged) commits every output's
    /// current value at once, in every domain.
    void publish(bool immediate = false, bool ending = false);
    /// One output slot of publish: hands its value to the host unless the
    /// host already holds it (or `ending`).
    void publish_slot(std::uint32_t slot_index, bool immediate, bool ending);
    /// Debugger plan, or a watched signal (watch_writes_): a write of an
    /// activation changed an output slot. The
    /// value reaches the host when the write is complete (flush_debug_writes):
    /// a wide write lands as several field stores, each notifying its own
    /// bits, and the observers hear one change of the whole value.
    void note_debug_write(std::uint32_t slot_index);
    /// Hand the outputs that completed writes changed to the host, in the
    /// order of their first write since the last flush. The flush points are
    /// the boundaries of a write: the next debug point of the thread (every
    /// statement has one, and while watch_writes_ a kernel without the
    /// debug plan stops there too, Member::statement_start), its
    /// suspension, each NBA update, and the end of the activation.
    void flush_debug_writes()
    {
        debug_write_flag_ = 0U;
        if (!debug_writes_.empty()) [[unlikely]] {
            drain_debug_writes();
        }
    }
    /// flush_debug_writes with writes queued: publishes them in order.
    void drain_debug_writes();
    void initialize();
    [[nodiscard]] bool scan_inputs(bool all = true);
    /// Take one input's committed host value into its mirror and wake its
    /// readers; false when it is unchanged. Under FSIM_KERNEL_VERIFY the
    /// mirror is then checked against the host's value.
    bool refresh_input(Input& input);
    /// refresh_input without the check.
    bool refresh_input_from_host(Input& input);
    /// Take a new value into an input's mirror and wake its readers.
    void apply_input(Input& input, PackedLogic4 value, bool event = false);
    [[noreturn]] void fail(std::uint32_t member, InstructionIndex instruction,
        const std::string& message) const;
    /// A failed language check of generated code (RunTimeCheck).
    [[noreturn]] void fail(std::uint32_t member, InstructionIndex instruction,
        const std::string& message, RunTimeCheck check) const;
    /// A run-time warning of member `member`'s process; the run continues.
    void warn(std::uint32_t member, std::string_view message) const;
    /// Makes room for a call at `depth` on a compiled body's call stack
    /// (the capacity-growth helper of generated code).
    void grow_call_stack(static_kernel_detail::NativeCallStack& stack,
        std::uint64_t depth, std::uint32_t member, std::uint32_t instruction);
    void grow_frame_stack(static_kernel_detail::NativeCallStack& stack,
        std::uint64_t depth, std::uint64_t pairs, std::uint32_t member,
        std::uint32_t instruction);

    Impl& impl_;
    /// sensitive_program's programs.
    std::unordered_map<ProcessId, Process> sensitive_programs_;
    std::vector<Member> members_;
    std::vector<Partition> partitions_;
    /// The sensitivity entries of partition members (build_schedule_targets
    /// keeps only ranged readers in the slots), for dissolve_member:
    /// Reader::member is the member, offset and width as in the slot's
    /// reader, and the slot follows in partition_reader_slots_.
    std::vector<Reader> partition_readers_;
    std::vector<std::uint32_t> partition_reader_slots_;
    /// By partition: null unless a member is gated.
    std::vector<std::unique_ptr<DissolvedPartition>> dissolved_;
    /// Slots dissolve_writers has handled; members to gate once the
    /// running pass ends.
    std::vector<std::uint8_t> dissolve_checked_;
    std::vector<std::uint32_t> pending_dissolves_;
    /// (process, member) pairs ordered by process, built on first use.
    std::vector<std::pair<ProcessId, std::uint32_t>> member_of_process_;
    /// Per slot, 1 while the host overrides some bit of its signal
    /// (override_changed); sized on the first override, so a run with none
    /// pays one counter test in slot_changed_general.
    std::vector<std::uint8_t> slot_override_;
    std::uint32_t overrides_active_ { };

    /// Hot scheduling state, packed apart from the large member and
    /// partition records; filled by build_schedule_targets.
    struct MemberSchedule {
        std::uint32_t partition { static_kernel_detail::no_slot };
        std::uint32_t position { };
        std::uint32_t level { };
        StaticKernelMemberKind kind { };
        bool queued { };
        bool triggered { };
        bool vhdl { };
        /// Mixed kernels: queued for the next VHDL round, or held for the
        /// next delta (a SystemVerilog member woken by a VHDL commit).
        bool round { };
        bool deferred { };
        /// A collapsed member (plan_delta_collapse): woken during an update
        /// phase it runs in that phase, at collapse_level.
        bool collapse { };
        bool collapse_queued { };
        std::uint32_t collapse_level { };
        /// Position in its level's queue (LevelQueue::entries).
        std::uint32_t queue_slot { static_kernel_detail::no_slot };
    };
    /// Whole-slot targets [begin, end) in notify_targets_. `general` marks
    /// a slot that also has ranged readers, an output, edges, waiters or
    /// which slot_changed handles from the full Slot record. `tracks` marks
    /// a slot whose writes record their process (Slot::tracks_writer).
    struct SlotNotify {
        std::uint32_t begin { };
        std::uint32_t end { };
        bool general { };
        bool tracks { };
    };
    /// Per slot, the process of its last write where Slot::tracks_writer
    /// (publish and materialize commit the value as that process's).
    std::vector<ProcessId> last_writer_;
    std::vector<MemberSchedule> member_schedule_;
    std::vector<std::uint8_t> partition_queued_;
    std::vector<std::uint32_t> partition_level_;
    std::vector<std::uint32_t> partition_queue_slot_;
    std::vector<SlotNotify> slot_notify_;
    /// StaticKernelNativeFrame::fast_notify: two words per slot, the
    /// partition of its one whole-slot target (when nothing else needs the
    /// notify helper) and the target's earliest reader position.
    std::vector<std::uint32_t> fast_notify_;
    /// Gives generated code the fast_notify table where the notify helper
    /// would take its leader fast path (StaticKernelNativeFrame::fast_notify).
    void bind_fast_notify(StaticKernelNativeFrame& frame) noexcept
    {
        const bool leader = worker_lane_ == nullptr;
        if (leader && !profile_ && !committing_round_) {
            frame.fast_notify = fast_notify_.data();
            frame.partition_queued = partition_queued_.data();
            frame.running_partition = scratch_.running_partition;
        }
        bind_write_marks(frame, leader);
    }
    /// Kernels whose code has an SVA operation (a directive's tick or
    /// outcome, or an inline sampled or $time read, which procedural code has
    /// too): the arena holding the kernel's sampled words and rings may have
    /// moved (a late allocation), and the time step. The leader refreshes it before worker
    /// lanes run, which only read it.
    void refresh_sva_table() noexcept
    {
        sva_table_.rings = arena_.data();
        sva_table_.sampled = arena_.data();
        sva_table_.controls = impl_.assertion_controls.data();
        sva_table_.history = history_words_.data();
        sva_now_ = static_cast<std::int64_t>(kernel_now());
        sva_delta_ = kernel_delta();
    }
    /// Gives generated code the write marks where its writes go to writes_
    /// (StaticKernelNativeFrame::write_marks).
    void bind_write_marks(StaticKernelNativeFrame& frame) noexcept
    {
        bind_write_marks(frame, worker_lane_ == nullptr);
    }
    /// bind_write_marks where the caller knows whether it runs on the
    /// leader (no worker lane).
    void bind_write_marks(
        StaticKernelNativeFrame& frame, const bool leader) noexcept
    {
        // Every frame of a member's code takes the environment fields
        // (assertion_starts .. coverage, without the call and frame stacks
        // the caller set). Worker lanes only read environment_frame_: the
        // leader refreshes it before a parallel batch.
        if (leader && environment_revision_ != impl_.kernel_environment_revision)
            [[unlikely]] {
            refresh_environment();
        }
        frame.assertion_starts = environment_frame_.assertion_starts;
        frame.assertion_filter = environment_frame_.assertion_filter;
        std::memcpy(&frame.variable_hooks, &environment_frame_.variable_hooks,
            environment_bytes);
        frame.program_sites
            = leader && program_sites_enabled() ? &program_site_table_ : nullptr;
        if (sva_table_used_) {
            refresh_sva_table();
            frame.sva = &sva_table_;
        }
        if (leader && !write_marks_.empty()) {
            frame.write_round = write_round_;
            frame.write_marks = write_marks_.data();
        }
    }
    /// The environment fields of every member's frame (bind_write_marks),
    /// as of Impl::kernel_environment_revision environment_revision_.
    static constexpr std::uint64_t stale_environment
        = std::numeric_limits<std::uint64_t>::max();
    static constexpr std::size_t environment_bytes
        = offsetof(StaticKernelNativeFrame, coverage)
        + sizeof(StaticKernelNativeFrame::coverage)
        - offsetof(StaticKernelNativeFrame, variable_hooks);
    StaticKernelNativeFrame environment_frame_ { };
    std::uint64_t environment_revision_ { stale_environment };
    void refresh_environment() noexcept
    {
        auto& frame = environment_frame_;
        frame.assertion_starts = impl_.assertion_starts_bound ? 1U : 0U;
        frame.assertion_filter = impl_.fork_spawn_filter ? 1U : 0U;
        frame.variable_hooks
            = variable_hooks_active_ ? variable_hook_members_.data() : nullptr;
        frame.watch_writes = watch_writes_ ? &debug_write_flag_ : nullptr;
        frame.random_states = random_state_table();
        frame.system_random_seed = &impl_.system_random_seed;
        frame.reset_count = &impl_.reset_count_result;
        frame.reset_value = &impl_.reset_value_result;
        frame.coverage = refresh_coverage_table();
        environment_revision_ = impl_.kernel_environment_revision;
    }
    /// StaticKernelNativeFrame::write_marks: VHDL kernels without a worker
    /// pool. Every write queued in the leader's writes_ marks its slot.
    std::vector<std::uint32_t> write_marks_;
    std::uint32_t write_round_ { 1U };
    /// VHDL signal history of kernel-owned slots (IEEE 1076-2019 16.2.4):
    /// the signals, and the selections of them, that a member queries with
    /// 'EVENT, 'ACTIVE, 'LAST_VALUE, 'LAST_EVENT or 'LAST_ACTIVE. Each
    /// history keeps the time and update cycle of its latest event and
    /// transaction (history_words_) and the value before the latest event
    /// (a hidden slot, which 'LAST_VALUE reads as an ordinary signal); the
    /// slot keeps the value its histories last saw (history_current_), which
    /// tells an event from a repeated notice. slot_changed records the
    /// events (the update phase's commit, projected-waveform maturation,
    /// wiring copies, imports of host writes: every path reports its change
    /// there), commit_writes and projected_mature the transactions.
    struct SlotHistory {
        std::uint32_t slot { };
        /// The bit range of the slot; `whole` for the signal itself (a
        /// selection of its full width is a history of its own).
        std::uint32_t offset { };
        std::uint32_t width { };
        bool whole { };
        /// The hidden slot of the value before the latest event.
        std::uint32_t last_value_slot { };
    };
    /// Grouped by slot: the histories of slot s are histories_[
    /// slot_history_[s], slot_history_end_[s]) (no_slot: none).
    std::vector<SlotHistory> histories_;
    std::vector<std::uint32_t> slot_history_;
    std::vector<std::uint32_t> slot_history_end_;
    /// The slots with histories, ascending (mark_transaction_slots).
    std::vector<std::uint32_t> history_slots_;
    /// Per slot with histories, the value they last saw.
    std::vector<std::vector<std::uint64_t>> history_current_;
    /// Generated code's view of the stamps (StaticKernelSvaTable::history):
    /// word 0 counts the update cycles that have begun (commit_round, and
    /// the update phase of a time step that releases VHDL timers), then
    /// eight words per history: flags (bit 0 an event happened, bit 1 a
    /// transaction did), the time and cycle of the latest event, the time
    /// and cycle of the latest transaction. A stamp with the current time
    /// and cycle is of the cycle the running processes belong to.
    std::vector<std::uint64_t> history_words_;
    /// Builds histories_ from the attribute operations of the members and
    /// gives 'LAST_VALUE its hidden signal.
    void build_histories();
    /// The hidden signal of a history's value before its latest event (a
    /// late signal of the host, which the kernel's image restores too).
    [[nodiscard]] SignalId push_history_signal(const SlotHistory& history);
    /// Rewrites each member's 'LAST_VALUE of a history as a read of its
    /// hidden signal.
    void rewrite_last_value_reads();
    /// The history a query names, or no_slot.
    [[nodiscard]] std::uint32_t history_index(SignalId signal,
        const std::optional<SignalSelection>& selection) const;
    /// A new update cycle begins.
    void history_new_cycle() noexcept
    {
        if (!history_words_.empty()) {
            ++history_words_[0];
        }
    }
    /// The scheduler delta (time, delta) whose update phase the kernel's own
    /// update (commit_round, vhdl_timer_due) last began a cycle in, and the
    /// one a host write imported in an update phase began it in ahead of
    /// that update (import_host_write). Both are compared with the running
    /// delta only, so a value of an earlier delta never matches.
    std::optional<std::pair<SimulationTick, std::uint64_t>> history_update_key_;
    std::optional<std::pair<SimulationTick, std::uint64_t>> history_import_key_;
    /// The kernel's update of the running scheduler delta begins its cycle
    /// (IEEE 1076-2019 14.7.5.3 c), d)), unless a host write the update
    /// phase applied first began it (begin_import_cycle): that update and
    /// this one are the same cycle's.
    void begin_update_cycle() noexcept;
    /// A host write imported in a scheduler update phase, outside an
    /// activation (a VHPI propagating deposit, 22.5.2), is an update of that
    /// phase's cycle: it begins the cycle if the kernel's update has not.
    void begin_import_cycle() noexcept;
    /// A change of a history slot (slot_changed); `before` is the slot's
    /// planes of words before the change, when the caller has them.
    void history_event(std::uint32_t slot, const std::uint64_t* before);
    /// A settling change that is no event: the histories take the value.
    void history_sync(std::uint32_t slot);

    // Kernel-owned sampled state of SystemVerilog members (IEEE 1800-2023
    // 4.4.2.1, 16.5.1, 16.9.3). The kernel holds, in arena regions, the
    // Preponed value of every signal its members' sampled reads name and
    // the history ring of every clocked key they read (Impl::SampledRing's
    // layout), and the inline loads (KOp::sva_sampled_load, KOp::wide_load
    // sub 4 and 5) read them through StaticKernelSvaTable::sampled and
    // rings, which point at the arena. A signal the kernel owns (a slot it
    // writes, not a mirror) is snapshot by the kernel at the start of each
    // time slot (KOp::sampled_snapshot in sampled_.snapshot) and its rings
    // are appended by the kernel at the clock's edge; a host signal's
    // Preponed words and rings are the host's values, copied in at the
    // slot start and appended when the host records the clock's event.
    struct SampledValueEntry {
        SignalId signal { };
        /// The kernel slot whose value is snapshot (no_slot: host-sourced).
        std::uint32_t slot { static_kernel_detail::no_slot };
        /// Arena offset of the Preponed words: the aval plane, then the
        /// bval plane, `words` words each (Logic4; a Logic9 host value reads
        /// as its Logic4 counterpart, 21.2.1.3).
        std::uint32_t offset { };
        std::uint32_t words { };
        std::uint32_t width { };
        /// A host-sourced entry: the start of its words in
        /// Impl::sampled_value_words.
        std::uint32_t host_offset { };
    };
    struct SampledRingEntry {
        Impl::SampledHistoryKey key;
        /// Arena offset of the ring (Impl::SampledRing).
        std::uint32_t offset { };
        /// The Preponed entry of key.signal (kernel-sourced rings), and of
        /// key.gate (no_slot without a gate).
        std::uint32_t value { static_kernel_detail::no_slot };
        std::uint32_t gate { static_kernel_detail::no_slot };
        /// The kernel slot of the clock (no_slot: a host clock, whose
        /// events the host reports, Impl::kernel_sampled_clock_event).
        std::uint32_t clock_slot { static_kernel_detail::no_slot };
        /// Arena offset of the clock's value at its last notice (the slot's
        /// two planes), the edge test's previous value.
        std::uint32_t seen { };
        /// The signal is a kernel slot: the ring takes the kernel's
        /// Preponed words; otherwise the host's sampled value.
        bool kernel_sourced { };
    };
    struct SampledState {
        std::vector<SampledValueEntry> values;
        std::vector<SampledRingEntry> rings;
        /// By signal: its entry in `values`, or no_slot.
        std::vector<std::uint32_t> value_of_signal;
        /// By slot: the rings whose clock it is, rings[slot_rings[begin[s]
        /// .. begin[s + 1])]; empty without a kernel-clocked ring.
        std::vector<std::uint32_t> slot_ring_begin;
        std::vector<std::uint32_t> slot_rings;
        /// By host clock signal: the rings it clocks, the same way.
        std::vector<std::uint32_t> clock_ring_begin;
        std::vector<std::uint32_t> clock_rings;
        /// Arena offset of the snapshot stamp: 1 + the time step of the
        /// last snapshot, 0 before the first.
        std::uint32_t stamp { };
        /// The arena words [region_begin, region_end) hold all of it.
        std::uint32_t region_begin { };
        std::uint32_t region_end { };
        /// The snapshot unit: one KOp::sampled_snapshot per kernel-sourced
        /// entry.
        static_kernel_detail::CompiledBody snapshot;
    };
    SampledState sampled_;
    /// The snapshot unit's generated code (null: the bytecode loop runs).
    StaticKernelNativeEntry sampled_snapshot_entry_ { };
    /// FSIM_KERNEL_SVA_CHECK: the reference rings, kept by the host's
    /// append rule (Impl::append_sampled_ring) on the values the kernel's
    /// rings take, compared with them word for word after each append.
    bool sampled_check_ { };
    std::vector<std::vector<std::uint64_t>> sampled_check_rings_;
    /// The reference rings start as the kernel's (after the build and a
    /// restore).
    void reset_sampled_check();
    /// Lays out sampled_ (after build_histories, before the members
    /// compile): the Preponed entries and rings of the members' sampled
    /// reads, and the snapshot unit.
    void plan_sampled_state();
    /// Compiles the snapshot unit (after build_native) and publishes the
    /// kernel-owned signals to the host (Impl::sampled_kernel_owned).
    void bind_sampled_state(StaticKernelCodegen* codegen);
    /// The arena offset of a signal's Preponed words, or of a key's ring.
    [[nodiscard]] std::optional<std::uint32_t> sampled_words_offset(
        SignalId signal) const;
    [[nodiscard]] std::optional<std::uint32_t> sampled_ring_offset(
        const Impl::SampledHistoryKey& key) const;
    /// Runs the snapshot unit: its generated code, or the bytecode loop.
    void run_sampled_snapshot();
    /// A change of a slot that clocks kernel rings (slot_changed).
    void sampled_clock_changed(std::uint32_t slot);
    /// Appends the ring's sample of this time step (IEEE 1800-2023 16.9.3)
    /// unless it holds one.
    void sampled_append(std::uint32_t ring);
    /// The Preponed value of an entry.
    [[nodiscard]] PackedLogic4 sampled_entry_value(std::uint32_t entry) const;
public:
    // The host's side of the sampled state (Impl::kernel_sampled_*): the
    // slot start, a host clock's event, and the sampled-read service's
    // reads (Impl::run_kernel_sampled_read).
    /// The start of a time slot: the Preponed snapshot (once per time step;
    /// `force` takes it again, as at initialization).
    void sampled_slot_start(bool force = false);
    /// The host recorded an event on a host clock of kernel rings.
    void sampled_host_clock_event(SignalId clock, const PackedLogic4& previous,
        const PackedLogic4& current);
    /// The time step of the sampled state: the kernel's time warp's while
    /// it runs one, else the scheduler's (warp_time_ outlives the
    /// activation that warped).
    [[nodiscard]] SimulationTick sampled_time() const noexcept
    {
        const auto warped = warped_now();
        return warped ? *warped : impl_.scheduler.now();
    }
    [[nodiscard]] bool sampled_value_owned(SignalId signal) const noexcept
    {
        return signal < sampled_.value_of_signal.size()
            && sampled_.value_of_signal[signal] != static_kernel_detail::no_slot
            && sampled_.values[sampled_.value_of_signal[signal]].slot
                != static_kernel_detail::no_slot;
    }
    [[nodiscard]] PackedLogic4 sampled_value(SignalId signal) const
    {
        return sampled_entry_value(sampled_.value_of_signal[signal]);
    }
    /// The ring of `key`, or null when the kernel holds none.
    [[nodiscard]] const std::uint64_t* sampled_ring(
        const Impl::SampledHistoryKey& key) const;
    [[nodiscard]] bool has_host_sampled_clock(SignalId clock) const noexcept
    {
        return clock + 1U < sampled_.clock_ring_begin.size()
            && sampled_.clock_ring_begin[clock] != sampled_.clock_ring_begin[clock + 1U];
    }
    /// The current value of a kernel-owned signal (its slot).
    [[nodiscard]] PackedLogic4 sampled_current_value(SignalId signal) const;
private:
    /// The transactions of the round's assignments (commit_writes), and of
    /// one matured transaction on bits [offset, offset + width) of a slot.
    void note_history_transactions(std::uint32_t count);
    void history_transaction(std::uint32_t slot, std::uint32_t offset,
        std::uint32_t width);
    /// The reads of a history (16.2.4), for the operation step.
    [[nodiscard]] bool history_event_now(std::uint32_t history) const;
    [[nodiscard]] bool history_active_now(std::uint32_t history) const;
    [[nodiscard]] SimulationTick history_elapsed(std::uint32_t history, bool active) const;
    [[nodiscard]] PackedLogic4 history_last_value(std::uint32_t slot) const;
    /// watch_transactions' slots, sorted.
    std::vector<std::uint32_t> transaction_slots_;
    /// Marks transaction_slots_ queued in this round, so that the
    /// generated code queues their unchanged writes too.
    void mark_transaction_slots() noexcept
    {
        for (const auto slot : transaction_slots_) {
            mark_write(slot);
        }
        // An assignment that leaves a history slot's value is a transaction
        // on it too (IEEE 1076-2019 14.7.3.1, 16.2.4).
        for (const auto slot : history_slots_) {
            mark_write(slot);
        }
    }
    void mark_write(const std::uint32_t slot) noexcept
    {
        if (slot < write_marks_.size()) {
            write_marks_[slot] = write_round_;
        }
    }
    /// A queued element write of memory `container` (its index resolved at
    /// the commit) marks the slots of a memory held as kernel signals.
    void mark_element_write(const std::uint32_t container) noexcept
    {
        if (write_marks_.empty() || container >= containers_.size()) {
            return;
        }
        const auto& memory = containers_[container];
        if (memory.storage == StaticKernelContainerStorage::packed_signal) {
            mark_write(memory.packed_slot);
        } else if (memory.storage == StaticKernelContainerStorage::element_signals) {
            for (const auto slot : memory.element_slots) {
                mark_write(slot);
            }
        }
    }

    /// Behavioral tier. A thread is one resumable execution context of a
    /// behavioral member; fork children are threads of the same member and
    /// share its registers.
    /// One activation of an automatic callable (IEEE 1800-2023 13.4.2): the
    /// values of its packed and string registers while the threads inside it
    /// are suspended. Once a fork runs inside it, the activation escapes:
    /// the fork's children share it with their parent (6.21, 9.3.2), as the
    /// reference's escaping callable contexts.
    struct CallableContext {
        std::uint32_t identity { };
        std::vector<RegisterId> ids;
        std::vector<PackedLogic4> values;
        std::vector<StringRegisterId> string_ids;
        std::vector<KernelString> strings;
        /// Private arrays of the activation (arguments and locals) and their
        /// arena words; registers bound to design arrays are not saved.
        std::vector<ContainerRegisterId> container_ids;
        std::vector<std::vector<std::uint64_t>> arrays;
        /// Per container_ids entry: the reference-format value, or null.
        std::vector<SharedContainerValue> dynamic;
        bool stored { };
        bool escaping { };
    };
    struct Thread {
        std::uint32_t member { };
        std::uint32_t pc { };
        std::vector<InstructionIndex> call_stack;
        std::vector<Member::Frame> frames;
        std::size_t frame_bytes { };
        std::vector<Member::SavedArray> saved_arrays;
        std::vector<Member::ArrayMark> saved_array_marks;
        /// The forking thread and the fork group this child belongs to.
        std::uint32_t parent { static_kernel_detail::no_slot };
        std::uint32_t group { static_kernel_detail::no_slot };
        /// A fork child's Fork operation (the reference's fork_site), for
        /// disable (IEEE 1800-2023 9.6.2).
        std::uint32_t fork_site { static_kernel_detail::no_slot };
        /// The forking thread's call depth at the fork: a child forked inside
        /// a task a disabled block called ends with it.
        std::uint32_t fork_depth { };
        /// thread_contexts members: the callable activations the thread is
        /// inside (the escaping ones inherited from its forking parent, then
        /// its own frames, innermost last); stored when it parks, loaded
        /// when it resumes.
        std::vector<std::shared_ptr<CallableContext>> contexts;
        /// A child of an isolating Fork: its own copy of the member's whole
        /// register frame, loaded while it runs (the frame the other threads
        /// share is set aside meanwhile) and stored when it parks.
        std::shared_ptr<CallableContext> isolated;
        /// Live children; the parent of a join-all fork resumes at zero.
        std::uint32_t children { };
        /// Fork children whose records exist (alive, or ended with
        /// descendants of their own): an ended thread keeps its record while
        /// this is non-zero, as the reference keeps a halted process's, so
        /// a disable fork reaches every descendant (IEEE 1800-2023 9.6.3).
        std::uint32_t child_records { };
        /// Ended, its record kept for its descendants (child_records).
        bool ended_record { };
        /// Suspended in wait fork (9.6.1) until its children end.
        bool waiting_children { };
        /// A pending update (a clocking drive with a cycle delay, Fork's
        /// detached), which disable fork and wait fork leave alone (IEEE
        /// 1800-2023 9.6.1, 9.6.3).
        bool detached { };
        /// The process generation of its handle (IEEE 1800-2023 9.7): the
        /// member process's for a root thread, else the reference's next
        /// one, as Interpreter::spawn_fork numbers its children.
        std::uint32_t generation { };
        /// Its handle was taken (process::self): it has a ProcessRecord.
        bool handle { };
        /// Suspended through its handle (IEEE 1800-2023 9.7): a wake that
        /// reaches it is held until resume (suspended_wake), as is its run
        /// when it was running or queued (suspended_running).
        bool suspended { };
        bool suspended_wake { };
        bool suspended_running { };
        /// Probe plan: the thread has run once, so its next run resumes it
        /// (cbEnterThread, IEEE 1800-2023 38.36.1).
        bool entered { };
        /// A fork child's random stream (IEEE 1800-2023 18.14: each thread
        /// has its own), seeded as the reference seeds the child process.
        std::uint64_t random_state { };
        /// Bumped whenever the thread resumes, so stale waiter and timer
        /// entries from an earlier wait are ignored.
        std::uint64_t epoch { };
        bool alive { };
        bool queued { };
        /// Killed while a ready list still names it: the slot is freed when
        /// that entry is taken (take_ready), never reused before.
        bool reclaim { };
        /// VHDL wait with timeout (IEEE 1076-2019 10.2): the absolute
        /// deadline of the current wait statement (kept across the re-waits
        /// of a wait-until condition) and the register that receives
        /// whether the resumption was the timeout.
        std::optional<SimulationTick> deadline;
        std::optional<RegisterId> timeout_result;
        /// A shared subprogram program's thread suspended inside its
        /// activation: the parked activation (parked_activations_) its run
        /// loads; an invoking thread waiting for that activation: the one it
        /// waits for. no_slot otherwise (gate BF P1).
        std::uint32_t parked_activation { static_kernel_detail::no_slot };
        std::uint32_t awaited_activation { static_kernel_detail::no_slot };
        /// Mailbox values delivered while it waited (IEEE 1800-2023 15.4),
        /// written to its registers when it resumes.
        struct DeliveredResult {
            std::optional<RegisterId> destination;
            std::optional<StringRegisterId> string_destination;
            PackedLogic4 value;
            std::string text;
            std::optional<ContainerRegisterId> container_destination;
            ContainerValue container;
        };
        std::vector<DeliveredResult> delivered;
        /// Compiled members: the call stack saved while the thread is
        /// suspended: {depth, frame pairs}, the depth return targets, then
        /// the frame pairs (CompiledBody::frame_entries).
        std::vector<Word> stack;
        /// The call stack is still in its member's compiled body (the
        /// thread ran last, Member::resident_thread): `stack` is stale until
        /// spill_resident_stack.
        bool stack_resident { };
        /// The last debug point the thread passed (a source position for
        /// its process_suspend notification); no_slot before the first.
        std::uint32_t last_point { static_kernel_detail::no_slot };
        /// The member whose operations last_point indexes: the thread's own
        /// (no_slot), or a shared program's whose activation ran last in
        /// the thread's step (run_activation), as the reference's process
        /// state passes the program's statements.
        std::uint32_t last_point_member { static_kernel_detail::no_slot };
        /// Debugger plan: the process id of a fork child (as the reference
        /// evaluator numbers them); no_slot for a member's own threads.
        std::uint32_t debug_process { static_kernel_detail::no_slot };
        /// The thread's stable order as a reference process: its member's
        /// process, or for a fork child the number the reference evaluator
        /// gives the child it spawns, after the processes that exist.
        ProcessId order { };
    };
    struct ForkGroup {
        std::uint32_t parent { };
        ForkJoinKind join { ForkJoinKind::all };
        std::uint32_t remaining { };
        bool resumed { };
    };
    struct Waiter {
        std::uint32_t thread { };
        std::uint64_t epoch { };
        EdgeKind edge { EdgeKind::any };
        /// LSB-normalized any-change range; zero width means the whole signal
        /// (IEEE 1800-2023 9.4.2: a part-select event control observes only
        /// the selected bits).
        std::uint32_t offset { };
        std::uint32_t width { };
    };
    /// What a signal change tells wake_waiters about the selected bits: a
    /// slot's changed mask or pre-change words, or an input's old and new
    /// values.
    struct WaitChange {
        Logic4 before { };
        Logic4 after { };
        const std::uint64_t* slot_before { };
        const PackedLogic4* input_before { };
        const PackedLogic4* input_after { };
        std::uint32_t slot { };
        std::uint32_t field_offset { };
        std::uint64_t changed_mask { };
        bool event { };
    };
    /// A delay's resumption. Those due at one time resume in their
    /// threads' stable order, first-queued first among equal orders, as the
    /// reference queues each process's timeout at its own order (IEEE
    /// 1800-2023 4.7).
    struct Timer {
        SimulationTick time { };
        ProcessId order { };
        std::uint64_t sequence { };
        std::uint32_t thread { };
        std::uint64_t epoch { };
        /// A delayed write's maturity (net_delay_write): `thread` is the
        /// site (net_delay_sites_), `order` its writer's process, so the
        /// matured bits are written in the writer's stable order among the
        /// threads that resume at the same time (IEEE 1800-2023 4.7).
        bool net_delay { };
        /// A projected transaction's maturity (projected_edit): `thread` is
        /// the site (projected_sites_). It lives in vhdl_timers_ and expires
        /// in the update phase of its time (IEEE 1076-2019 14.7.5.3).
        bool projected { };
        friend bool operator>(const Timer& left, const Timer& right)
        {
            if (left.time != right.time) {
                return left.time > right.time;
            }
            return left.order != right.order ? left.order > right.order
                                              : left.sequence > right.sequence;
        }
    };
    std::vector<Thread> threads_;
    std::vector<std::uint32_t> free_threads_;
    /// Fork children by process number (Thread::order).
    std::unordered_map<ProcessId, std::uint32_t> child_threads_;
    std::vector<ForkGroup> fork_groups_;
    std::vector<std::uint32_t> free_fork_groups_;
    std::vector<std::uint32_t> ready_threads_;
    std::vector<std::uint32_t> ready_threads_spare_;
    std::vector<std::uint32_t> inactive_threads_;
    std::vector<std::vector<Waiter>> slot_waiters_;
    std::vector<std::vector<Waiter>> input_waiters_;
    /// WaitOn's sensitivity list, rebuilt per suspension in place (wait_on
    /// copies out of it).
    std::vector<Sensitivity> wait_entries_;
    /// bind_activation's signal actuals, read before the callee's bindings
    /// change (a recursive invocation's caller is the callee's member).
    std::vector<SignalId> bind_actuals_;
    /// Inputs a thread waits on for transactions (an implicit signal's
    /// driver, IEEE 1076-2019 16.2.4): a scan wakes those waiters when the
    /// host's transaction stamp moved, whether or not the value changed.
    std::vector<std::uint32_t> transaction_inputs_;
    /// The members that are unidirectional switches (MOS gates), by process
    /// (wake_switch_reader).
    std::unordered_map<ProcessId, std::uint32_t> switch_members_;
    /// Switch members the host woke, with the time and delta of the wake:
    /// a scan of a later delta resumes them.
    struct SwitchWake {
        std::uint32_t member { };
        SimulationTick time { };
        std::uint64_t delta { };
    };
    std::vector<SwitchWake> switch_wakes_;
    void resume_switch_readers();
    /// Threads that yielded (Yield: the reference's queue_next_delta),
    /// with the time and delta they yielded in: a scan of a later delta
    /// resumes them.
    struct YieldWake {
        std::uint32_t thread { };
        std::uint64_t epoch { };
        SimulationTick time { };
        std::uint64_t delta { };
    };
    std::vector<YieldWake> yield_wakes_;
    void resume_yielded();
    std::priority_queue<Timer, std::vector<Timer>, std::greater<>> timers_;
    std::uint64_t timer_sequence_ { };
    /// One WriteNetDelay operation of a member (IEEE 1364-2005 16.2.4): the
    /// target run it drives and the changes of its bits that wait to mature.
    /// The sites are made at the operation's first execution; they hold run
    /// time state only (a kernel image restores none).
    struct NetDelaySite {
        std::uint32_t member { };
        std::uint32_t pc { };
        /// Which leaf part of the operation's run this site holds: 0 for a
        /// run in one slot, the leaf's place in the run over several leaves
        /// of a vector alias.
        std::uint32_t part { };
        std::uint32_t slot { };
        /// The run's first bit in the slot, and its width.
        std::uint32_t offset { };
        std::uint32_t width { };
        PendingNetDelayWrites pending;
    };
    std::vector<NetDelaySite> net_delay_sites_;
    /// One transaction of a scalar element's projected output waveform
    /// (IEEE 1076-2019 14.7.2): its time and its value as a std_logic code
    /// character ('U', 'X', '0', '1', 'Z', 'W', 'L', 'H', '-').
    struct ProjectedTransaction {
        SimulationTick time { };
        std::uint8_t code { };
    };
    /// The code of a null transaction (10.5.2.2) of a resolved slot's bus
    /// driver, and of any register driver: no value. A plain slot's bus
    /// null is the value 'Z', the resolution of no sources.
    static constexpr std::uint8_t projected_null_bus = 'N';
    static constexpr std::uint8_t projected_null_register = 'R';
    /// The projected output waveforms of one member's driver of one kernel
    /// slot, a list per bit (every bit is a scalar element, a multi-bit VHDL
    /// scalar keeps and rejects its transactions together, 10.5.2.2).
    struct ProjectedSite {
        std::uint32_t member { };
        std::uint32_t slot { };
        std::vector<std::vector<ProjectedTransaction>> bits;
    };
    std::vector<ProjectedSite> projected_sites_;
    /// Site by member << 32 | slot.
    std::unordered_map<std::uint64_t, std::uint32_t> projected_site_of_;
public:
    /// The pending (not yet matured) transactions of `process`'s projected
    /// output waveform of kernel signal `signal`, per bit of the signal and
    /// in time order (for VHPI driver queries).
    [[nodiscard]] std::vector<std::vector<StaticKernelProjectedPending>>
    projected_pending(ProcessId process, SignalId signal) const;
private:
    /// Whether `member` assigns `signal` with a delayed, transport or
    /// waveform assignment (so every assignment of it goes through the
    /// projected waveform, which a later assignment preempts, 10.5.2.2).
    [[nodiscard]] bool member_projects(std::uint32_t member, SignalId signal) const;
    mutable std::unordered_map<std::uint64_t, bool> member_projects_cache_;
    /// The projected assignment of operation `pc` of `member`, whose
    /// registers `read` returns: edits the driver's projected output waveform
    /// (kernel-owned target, projected_edit) or the host driver's (host
    /// target, write_host_projected).
    void projected_operation(std::uint32_t member, std::uint32_t pc,
        const std::function<PackedLogic4(RegisterId)>& read);
    /// Records a projected assignment for FSIM_KERNEL_VERIFY; true when the
    /// reference replay must not make it.
    [[nodiscard]] bool shadow_projected(SignalId signal,
        std::optional<std::uint32_t> offset,
        std::span<const ProjectedWaveformValue> elements,
        SimulationTick rejection, ProjectedDelayMode mode);
    void projected_write(std::uint32_t member, std::uint32_t pc, SignalId signal,
        std::span<const ProjectedWaveformValue> elements,
        std::optional<std::uint32_t> offset, SimulationTick rejection,
        ProjectedDelayMode mode);
    void projected_edit(std::uint32_t member, std::uint32_t pc, SignalId signal,
        std::span<const ProjectedWaveformValue> elements,
        std::optional<std::uint32_t> offset, SimulationTick rejection,
        ProjectedDelayMode mode);
    /// The zero-delay first element of a projected assignment: a Pending
    /// update of this round (a null element's too, Pending::null).
    void push_projected_pending(std::uint32_t member, std::uint32_t pc,
        SignalId signal, std::optional<std::uint32_t> offset,
        const ProjectedWaveformValue& element);
    /// The transactions of site `site` that reach their time: the driver's
    /// new values, written in this update phase.
    void projected_mature(std::uint32_t site, SimulationTick now);
    /// A slot updated outside the round's commit (a matured projected
    /// transaction): its wired formals follow it and its conversions are
    /// queued, as commit_round does for the round's writes.
    void follow_slot_update(std::uint32_t slot);
    [[nodiscard]] bool projected_timer_live(const Timer& timer) const;
    /// KOp::net_delay with sub 1: projected_operation of the operation y,
    /// reading the register file.
    void execute_projected_write(const static_kernel_detail::CompiledBody& body,
        const Word* registers, const static_kernel_detail::KInst& inst,
        std::uint32_t member);
    /// Site by part << 56 | member << 32 | operation index.
    std::unordered_map<std::uint64_t, std::uint32_t> net_delay_site_of_;
    [[nodiscard]] static std::uint64_t net_delay_site_key(
        const std::uint32_t member, const std::uint32_t pc,
        const std::uint32_t part) noexcept
    {
        return (std::uint64_t { part } << 56U) | (std::uint64_t { member } << 32U) | pc;
    }
    /// The write of a WriteNetDelay operation of `member` at `pc` with
    /// `source`: each bit's change matures after the delay of its own
    /// transition, any number pending, with the pulse limits of the shared
    /// algorithm (Impl::PendingNetDelayWrites). Maturities are timers in
    /// timers_, so they take part in warp mode and in activation like the
    /// threads' delays.
    void net_delay_write(std::uint32_t member, std::uint32_t pc,
        const WriteNetDelay& operation, const PackedLogic4& source);
    /// Writes the bits of a site that mature by `now` as a write by its
    /// member (the update event of a delayed net, IEEE 1800-2023 4.4.2.2).
    void net_delay_mature(std::uint32_t site, SimulationTick now);
    /// The value the member's driver last wrote to the site's slot: the
    /// slot itself, or the member's source of a resolved slot.
    [[nodiscard]] PackedLogic4 net_delay_driver_value(
        std::uint32_t slot, ProcessId process) const;
    /// Whether a delayed-write timer still has a change waiting at its time.
    [[nodiscard]] bool net_delay_timer_live(const Timer& timer) const;
    /// Drops the lapsed delayed-write timers at the top of timers_ (a wake
    /// whose changes were all deleted).
    void drop_lapsed_net_delay_timers();
    /// The wake time of the scheduler task that will activate the kernel.
    std::optional<SimulationTick> armed_timer_;
    /// VHDL behavioral threads (IEEE 1076-2019 14.7.5.3): threads ready to
    /// run in the next VHDL round; their timers, which expire in the update
    /// phase of their time and resume the process in the following delta;
    /// the wake times of the update-phase tasks that release them (every
    /// task scheduled and not yet run: one per time, so an update phase
    /// begins one cycle, 16.2.4); and
    /// whether that task has run (collect_timers then takes the due timers).
    std::vector<std::uint32_t> vhdl_ready_threads_;
    std::vector<std::uint32_t> vhdl_ready_threads_spare_;
    std::priority_queue<Timer, std::vector<Timer>, std::greater<>> vhdl_timers_;
    std::set<SimulationTick> armed_vhdl_timers_;
    bool vhdl_timers_released_ { };
    /// Some member is a VHDL behavioral member: kernel-owned time is off
    /// (a VHDL time step is a sequence of host deltas).
    bool vhdl_threads_ { };
    bool behavioral_ { };
    bool stopped_ { };
    /// The thread that executed $stop (Pause); it resumes at the next
    /// kernel activation, like the reference process the scheduler requeues.
    std::uint32_t paused_thread_ { static_kernel_detail::no_slot };
    /// Mixed-language kernel state (activate_mixed): VHDL members of the
    /// next round, SystemVerilog work held until the next delta while a VHDL
    /// round commits, and the parked write queue of the inactive language.
    bool mixed_ { };
    /// Mixed mode: host processes read kernel outputs or write kernel
    /// inputs, so each delta round is also a host delta.
    bool host_boundary_ { };
    /// Kernel-owned time (see activate): enabled for a closed kernel the
    /// application does not observe between time steps.
    bool time_warp_ { };
    /// One per materialize: a lazy member runs at most once in it.
    std::uint64_t lazy_epoch_ { };
    /// No host process, output or host-written input.
    bool closed_ { };
    /// A member runs outside the Active region (a VHDL postponed process):
    /// its wakes join the host's region lists at the host's time, so the
    /// kernel does not run time steps of its own (activate_vhdl_warp).
    bool region_members_ { };
    static constexpr std::size_t max_warp_steps = 4096U;
    /// The time step the kernel runs when it advanced past the scheduler.
    std::optional<SimulationTick> warp_time_;
    /// The delta cycle of warp_time_ the kernel runs: 0 for a SystemVerilog
    /// warped step; a VHDL one begins with its update phase (delta 0) and
    /// runs its processes from delta 1 (activate_vhdl_warp).
    std::uint64_t warp_delta_ { };
    /// The last activation stopped the run in warp_time_ (schedule_stop_at).
    bool warp_stopped_ { };
    std::uint64_t profile_warps_ { };
    /// The kernel's time: a warped step's while the activation that warped
    /// runs; the scheduler's otherwise (a task the host runs after the warp,
    /// vhdl_timer_due say, is at the scheduler's time, which the warp's
    /// armed events keep ahead of the steps the kernel ran).
    [[nodiscard]] SimulationTick kernel_now() const noexcept
    {
        return activating_ && warp_time_ ? *warp_time_ : impl_.scheduler.now();
    }
    /// The delta of kernel_now.
    [[nodiscard]] std::uint64_t kernel_delta() const noexcept
    {
        return activating_ && warp_time_ ? warp_delta_ : impl_.scheduler.delta();
    }
    void activate_step();
    /// Whether a closed VHDL kernel may run delta cycles and time steps
    /// itself: nothing outside the kernel runs between them or observes
    /// them (the time warp's conditions, activate).
    [[nodiscard]] bool vhdl_warp_allowed() const noexcept;
    /// Runs the kernel's next VHDL time steps itself (activate): each one
    /// whose next event is the kernel's own VHDL timer, with nothing on the
    /// host pending up to it.
    void activate_vhdl_warp();
    /// The earliest live VHDL timer (a thread's timeout or a projected
    /// transaction), the lapsed ones ahead of it dropped.
    [[nodiscard]] std::optional<SimulationTick> next_vhdl_timer();
    /// The update phase of kernel_now (IEEE 1076-2019 14.7.5.3): the
    /// projected transactions that reach their time mature.
    void mature_projected_due();
    /// Schedules a no-op host event at warp_time_ when the last warped step
    /// left nothing scheduled, so the run completes at its last event's time.
    void arm_warp_end();
    std::uint64_t profile_delta_warps_ { };
    /// Whether the pending NBA commit must wait for the host's NBA region;
    /// arms the tasks that perform it: the commit at the batch's
    /// execution-order key (IEEE 1800-2023 4.6 b)) and the settling after
    /// every update of the region.
    [[nodiscard]] bool defer_nonblocking();
    /// The deferred batch's updates at their execution-order key, without
    /// settling (defer_nonblocking).
    void commit_nonblocking_at_key();

    [[nodiscard]] std::optional<SimulationTick> next_timer();
    void schedule_stop_at(SimulationTick time);
    /// Inputs some process writes (scan_inputs within an activation).
    std::vector<std::uint32_t> written_inputs_;
    /// scan_inputs' reused list of the inputs it refreshes.
    std::vector<std::uint32_t> scan_order_;
    bool committing_round_ { };
    /// A mixed kernel drains SystemVerilog regions (sv_drain): the VHDL
    /// members and threads that SystemVerilog writes wake run in the drain's
    /// Active region, before its nonblocking updates (S16), from
    /// sv_woken_round_ and sv_woken_threads_.
    bool sv_draining_ { };
    std::vector<std::uint32_t> sv_woken_round_;
    std::vector<std::uint32_t> sv_woken_threads_;
    /// Their writes wait in the round's queue for the next commit_round.
    bool sv_woken_writes_ { };
    /// Collapsed members exist (plan_delta_collapse); collapsing_ while an
    /// update phase after time zero runs, when their wakes go to
    /// collapse_buckets_ (by level) instead of the next round.
    bool collapse_enabled_ { };
    bool collapsing_ { };
    std::vector<std::vector<std::uint32_t>> collapse_buckets_;
    std::vector<std::uint32_t> collapse_batch_;
    std::size_t collapse_pending_ { };
    std::uint32_t collapse_low_ { };
    /// While run_collapsed commits a level, the lowest level its changes
    /// may wake (the planner orders every reader above its writers).
    std::uint32_t collapse_floor_ { };
    /// Known-value guards (decide_delta_collapse): per member its group + 1
    /// (0 when none); per group its input slots, the step (guard_epoch_)
    /// and commit_round (guard_commit_) of its last activation, and whether
    /// that step runs it collapsed (open) or in the delta schedule.
    struct GuardGroup {
        std::vector<std::uint32_t> inputs;
        std::uint64_t epoch { };
        std::uint64_t commit { };
        bool open { };
    };
    std::vector<std::uint32_t> member_guard_;
    std::vector<GuardGroup> guard_groups_;
    SimulationTick guard_time_ { };
    std::uint64_t guard_epoch_ { };
    std::uint64_t guard_commit_ { };
    /// True when the member's guard group runs in the delta schedule in
    /// this step.
    [[nodiscard]] bool guard_closed(std::uint32_t member) const;
    /// Decides a guard group at its first activation in a step: open when
    /// every input slot holds only strong 0/1 values.
    bool open_guard(std::uint32_t group);
    /// A slot holds no unknown (or, for Logic9, no non-strong) element.
    [[nodiscard]] bool slot_known(std::uint32_t slot) const;
    /// FSIM_KERNEL_VERIFY's reference replay of a compiled run
    /// (verify_run): its reports repeat the compiled run's and are not
    /// emitted again.
    bool replaying_ { };
    /// What plan_delta_collapse decided: per member its level + 1 (0 when
    /// not collapsed), and the counts FSIM_PROFILE_PHASES reports. A kernel
    /// image holds it after build_fresh's state; restore_image keeps it in
    /// restored_collapse_, and a recorded image gets it appended
    /// (recording_image_, set while the constructor records one).
    struct CollapsePlan {
        std::uint32_t planned { };
        std::uint32_t kept { };
        std::uint32_t levels { };
        bool allowed { };
        std::map<std::string, std::size_t> impurities;
        std::vector<std::uint32_t> member_levels;
        /// Known-value guard groups: per member its group + 1 (0 when
        /// none), each group's input slots, and the guarded members.
        std::vector<std::uint32_t> member_guards;
        std::vector<std::vector<std::uint32_t>> guard_inputs;
        std::uint32_t guarded { };
    };
    std::optional<CollapsePlan> restored_collapse_;
    std::shared_ptr<std::string> recording_image_;
    /// What the constructor's scan of the members' operations found. A
    /// recorded image holds it before the collapse plan, so a restored
    /// kernel need not read the operations (Member::operations_source).
    struct HostScan {
        bool host_written { };
        bool host_delayed_writes { };
        bool vhdl_host_cycles { };
    };
    std::optional<HostScan> restored_host_scan_;
    /// The members whose signal writes are SystemVerilog Active-region
    /// update events (continuous assignments, IEEE 1800-2023 10.3.2): the
    /// update matures after the member suspends, so a change of an operand
    /// it writes wakes it again. A process's blocking writes happen while it
    /// runs and never wake it. The constructor's scan finds them; a restored
    /// image holds them after the host scan.
    std::vector<std::uint32_t> update_writers_;
    std::optional<std::vector<std::uint32_t>> restored_update_writers_;
    std::vector<std::uint8_t> self_waking_;
    void record_host_scan(const HostScan& scan,
        const std::vector<std::uint32_t>& update_writers);
    /// plan_delta_collapse's parts: deciding (the analysis), applying, and
    /// appending the plan to the image being recorded.
    [[nodiscard]] CollapsePlan decide_delta_collapse();
    void apply_delta_collapse(const CollapsePlan& plan);
    void record_collapse_plan(const CollapsePlan& plan);
    std::vector<std::uint32_t> next_round_;
    /// The round being run (swapped with next_round_ to keep capacity).
    std::vector<std::uint32_t> round_;
    /// sort_round's member bitmap, all zero between rounds.
    std::vector<std::uint64_t> round_bits_;
    void sort_round();
    std::vector<ScheduleTarget> deferred_targets_;
    /// Swapped with deferred_targets_ to keep capacity.
    std::vector<ScheduleTarget> deferred_buffer_;
    std::vector<std::uint32_t> deferred_threads_;
    StaticKernelWriteQueue parked_writes_ { };
    std::vector<StaticKernelWrite> parked_storage_;
    std::vector<Pending> parked_pending_;
    void swap_write_queues();
    void sv_drain();
    /// sv_drain outside a round of a mixed kernel: the VHDL members and
    /// threads it wakes are held for the next host delta at a host boundary,
    /// or when VHDL work was ready for this delta before the drain, which
    /// it returns.
    bool sv_drain_outside_round();
    /// Runs the VHDL work woken by SystemVerilog writes in this drain; false
    /// when there is none.
    [[nodiscard]] bool run_sv_woken_vhdl();
    /// Hosted VHDL processes are ready in the Active region (woken by
    /// SystemVerilog writes, S16).
    [[nodiscard]] bool hosted_vhdl_pending() const;
    std::vector<std::uint32_t> held_round_;
    std::vector<std::uint32_t> held_threads_;
    void activate_mixed();
    ProcessId host_process_ { };
    /// Slots a behavioral thread may wait on: never silent, always on the
    /// general notify path; the edge bit last seen by dynamic waiters.
    std::vector<std::uint8_t> slot_waitable_;
    std::vector<Logic4> slot_wait_seen_;
    void timer_due(SimulationTick time);
    // Activates the kernel from a due timer's host task (its own and its
    // hosted processes'), in that task's Active round.
    void activate_for_due_timer();
    void vhdl_timer_due(SimulationTick time);
    void arm_vhdl_timer();
    /// Runs the VHDL threads of this round; false when none was ready.
    [[nodiscard]] bool run_vhdl_threads();

    /// redirect: the thread continues at redirect_pc_ (a disabled block's
    /// end); killed: a disable ended the running thread itself.
    /// wait_invocation: the thread waits, at the operation, for the program
    /// activation it invoked to return (a parked activation, gate BF P1).
    enum class Boundary : std::uint8_t { none, advance, suspend, finish, redirect,
        killed, wait_invocation };
    /// The InvokeSubprogram boundary of a suspending program (gate BF P1).
    Boundary invoke_boundary(std::uint32_t thread, std::uint32_t pc,
        const InvokeSubprogram& operation);
    std::uint32_t redirect_pc_ { };
    /// Behavioral: the thread and position compiled code starts at, and the
    /// suspension operation it stopped at.
    std::uint32_t behavioral_entry_ { };
    std::optional<std::uint32_t> behavioral_suspended_;
    /// Loop entry (on-stack replacement): a behavioral VHDL run on bytecode
    /// whose template's native code became ready during the run stops at a
    /// loop header that is a native entry (CompiledBody::resume_entries),
    /// and the run goes on in native code there (run_behavioral_code).
    /// The header, while the hand-over is pending.
    std::optional<std::uint32_t> loop_entry_;
    /// The bytecode steps that run already reported (note_lazy_work).
    std::size_t loop_entry_reported_ { };
    /// Set by run_behavioral_code for the one execute_body it calls (taken
    /// at its start): only that run may hand over or report work; the runs
    /// nested in it (programs it invokes on bytecode) never do.
    bool loop_entry_allowed_ { };
    std::uint32_t deopt_resume_ { };
    [[nodiscard]] bool behavioral_step(std::uint32_t member, std::uint32_t pc);
    /// A container operation of a delta-mode member's reference run on its
    /// lent reference-format registers (HeldContainerLoan; REPLAN R7 S1c), as
    /// behavioral_step runs it, without noting the store (step_generic does);
    /// false when operation `pc` is no such operation.
    [[nodiscard]] bool reference_container_step(std::uint32_t member, std::uint32_t pc);
    /// behavioral_step's semantics of one operation kind; false when the
    /// kind is not a behavioral runtime-library operation.
    template <typename Op>
    [[nodiscard]] bool behavioral_operation(std::uint32_t member,
        std::uint32_t pc, const Op& op);
    /// A member's registers and blocking writes as the reference's file
    /// operations (run_file) use them.
    struct MemberFileStorage;
    struct MemberContainerAccess;
    /// A member's string registers as the std::string the reference's
    /// routines read and write in place (MemberFileStorage,
    /// MemberContainerAccess).
    class StringRegisterLoan;
    struct MemberRandomizeStorage;
    struct MemberVhdlApiStorage;
    /// A VHDL-2019 member's report or assertion violation (Impl::report_vhdl)
    /// at the kernel's time.
    void report_vhdl(std::uint32_t member, std::uint32_t pc,
        std::string_view message, AssertionSeverity severity,
        const SourceLocation& source, bool standalone);
    /// An Assert operation on its condition (IEEE 1800-2023 16.3, IEEE
    /// 1076-2019 10.3): a condition other than a known 1 reports, a failure
    /// severity throws. A verified run's replay leaves a non-failure report
    /// to the compiled run, which made it.
    void check_assert(std::uint32_t member, std::uint32_t pc, const Assert& op,
        const PackedLogic4& condition);
    /// A WriteAfter*, WriteDelayed or WriteInertial* operation of a member
    /// on the member's registers: the host's delayed update of a host signal.
    void delayed_host_write(std::uint32_t member, std::uint32_t pc);
    [[nodiscard]] Boundary behavioral_boundary(std::uint32_t thread,
        std::uint32_t pc);
    /// behavioral_boundary for one operation kind (Boundary::none for kinds
    /// that are not thread boundaries), and by operation ordinal.
    template <typename Op>
    [[nodiscard]] Boundary behavioral_boundary_op(std::uint32_t thread,
        std::uint32_t pc, const Op& op);
    template <typename Op>
    [[nodiscard]] Boundary behavioral_boundary_at(std::uint32_t thread,
        std::uint32_t pc);
    using BoundaryStep = Boundary (StaticKernel::*)(std::uint32_t thread,
        std::uint32_t pc);
    [[nodiscard]] static const std::array<BoundaryStep,
        static_kernel_detail::operation_kind_count>& boundary_steps();

    /// Operation tier: native code that runs a member's SimIR operations on
    /// its reference register file through one helper per operation kind
    /// (KOp::step; build_operation_tier). It runs what compiled code does
    /// not: members without compiled bodies, VHDL threads, generic mode and
    /// the rest of a deoptimized activation.
    struct OperationTier {
        CompiledBody body;
        StaticKernelNativeEntry entry { };
    };
    /// Per member: the member variant (a run ends at the member's wait or
    /// leaves its body) and the thread variant; built on first use. Members
    /// with one shared operation body (body_identity) and equal bounds share
    /// their tier.
    std::vector<std::array<OperationTier*, 2>> operation_tiers_;
    std::vector<std::unique_ptr<OperationTier>> operation_tier_store_;
    std::map<std::tuple<const void*, std::uint32_t, std::uint32_t, std::uint32_t,
                 bool>,
        OperationTier*>
        shared_operation_tiers_;
    /// Specialized members' tiers by content (hash, then equal code).
    std::unordered_map<std::uint64_t, std::vector<OperationTier*>>
        operation_tiers_by_content_;
    /// The member's tier slot, built (not compiled) when it is new.
    [[nodiscard]] OperationTier& operation_tier_slot(std::uint32_t member, bool thread);
    [[nodiscard]] std::unique_ptr<OperationTier> build_operation_tier(
        std::uint32_t member, bool thread) const;
    [[nodiscard]] StaticKernelTemplate operation_template(
        const OperationTier& tier) const;
    [[nodiscard]] OperationTier* operation_tier(std::uint32_t member, bool thread);
    /// Tiered start (as nvc interprets before it compiles): whether this
    /// entry of a member's tier should run compiled code. A member runs on
    /// the reference steps until it has interpreted
    /// `operation_tier_threshold_` times its operation count (scaled up
    /// for programs over 1024 operations): the code generator's cost grows
    /// with the program's size, the gain with the steps run (a prologue or
    /// a run-once report never reaches it). A shared tier compiled for one
    /// member is bound to every member sharing it.
    /// FSIM_KERNEL_TIER_THRESHOLD sets the factor (0 compiles at once).
    [[nodiscard]] bool operation_tier_due(std::uint32_t member, bool thread);
    /// Reference steps each member ran (step_generic, behavioral_step).
    std::vector<std::uint64_t> member_interpreted_steps_;
    /// FSIM_PROFILE_KERNEL: reference steps by member and pc, reported by
    /// the source statement (the preceding DebugPoint) that holds them.
    std::vector<std::vector<std::uint64_t>> profile_pc_steps_;
    void profile_pc_step(std::uint32_t member, std::uint32_t pc)
    {
        if (profile_pc_steps_.size() <= member) {
            profile_pc_steps_.resize(member + 1U);
        }
        auto& steps = profile_pc_steps_[member];
        if (steps.size() <= pc) {
            steps.resize(pc + 1U, 0U);
        }
        ++steps[pc];
    }
    std::uint32_t operation_tier_threshold_ { 64U };
    /// Runs the operation tier from `pc`: the position it stopped at
    /// (operation_tier_stop: a thread boundary, operation_tier_boundary_ at
    /// operation_tier_pc_), or nothing when the member has no tier code.
    [[nodiscard]] std::optional<std::uint32_t> run_operation_tier(
        std::uint32_t member, std::uint32_t pc, bool thread);
    /// Hosted tier: the operation tier of a process the evaluator would run
    /// (hosted processes and the programs the kernel's host runs): one
    /// `fsim_sk_hosted_step_<ordinal>` per operation, the evaluator's own
    /// semantics for that kind (Impl::hosted_step). Programs with equal step
    /// code (fork children, instances of one body) share one tier; built for
    /// the hosted processes ahead of time, else on first use. A process
    /// remembers its tier (ProcessColdState::hosted_tier).
    std::vector<std::unique_ptr<OperationTier>> hosted_tier_store_;
    std::unordered_map<std::uint64_t, std::vector<OperationTier*>>
        hosted_tiers_by_content_;
    /// The tier of each design subprogram program (gate BF P1) by its id,
    /// shared by every process that runs it: a process's own slot holds one
    /// list, and a process that alternates between programs found its tier
    /// again only by rebuilding and hashing the step code.
    std::vector<OperationTier*> hosted_subprogram_tiers_;
    [[nodiscard]] OperationTier& hosted_tier_slot(const OperationList& operations);
    [[nodiscard]] OperationTier* hosted_tier(ProcessState& process,
        const OperationList& operations);
    void build_hosted_tiers();
    template <std::size_t K>
    static std::uint32_t native_hosted_step_kind(StaticKernelNativeFrame* frame,
        std::uint32_t pc);
    template <std::size_t K>
    static std::uint32_t native_boundary_kind(void* kernel, std::uint32_t thread,
        std::uint32_t pc);
    /// The boundary helper native code stored at the last compiled thread
    /// suspension (StaticKernelNativeFrame::boundary).
    void* behavioral_boundary_helper_ { };
    /// The thread a thread-variant run belongs to.
    std::uint32_t operation_tier_thread_ { };
    std::size_t operation_tier_steps_ { };
    Boundary operation_tier_boundary_ { };
    std::uint32_t operation_tier_pc_ { };
    template <std::size_t K>
    static std::uint32_t native_step_kind(StaticKernelNativeFrame* frame,
        std::uint32_t pc);
    template <std::size_t K>
    static std::uint32_t native_thread_step_kind(StaticKernelNativeFrame* frame,
        std::uint32_t pc);
    [[nodiscard]] std::optional<std::uint32_t> run_behavioral_compiled(
        std::uint32_t thread, std::uint32_t start);
    /// The compiled code (native, else kernel bytecode) of a behavioral
    /// member from `start` to its next suspension; a deoptimization is left
    /// in scratch().pending_deopt.
    void run_behavioral_code(std::uint32_t member_index, std::uint32_t start);
    /// Whether a program member's activations may run in the invoking
    /// frame without a thread (run_program_direct, REPLAN R7 S5b).
    [[nodiscard]] bool direct_activation(std::uint32_t member_index);
    /// Runs an activation of program member `member_index` in this frame;
    /// no_slot when it returned, else the thread that continues it on the
    /// reference evaluator after a deoptimization.
    [[nodiscard]] std::uint32_t run_program_direct(std::uint32_t member_index,
        const NativeResume* resume = nullptr);
    /// FSIM_KERNEL_VERIFY for threads: the state a compiled activation (from
    /// a resume entry to the next suspension) starts from, so that the same
    /// activation can be replayed on the reference evaluator.
    /// FSIM_KERNEL_VERIFY: the values of a member's queues and dynamic
    /// arrays the kernel holds (storage dynamic), by container register.
    using NativeContainerValues
        = std::vector<std::pair<ContainerRegisterId, ContainerValue>>;
    [[nodiscard]] NativeContainerValues native_container_values(const Member& member) const;
    /// The values of the kernel dynamic objects (design queues, dynamic,
    /// associative and sparse arrays of storage dynamic) a member reaches,
    /// by container index.
    using NativeObjectValues = std::vector<std::pair<std::uint32_t, ContainerValue>>;
    [[nodiscard]] NativeObjectValues native_object_values(const Member& member) const;
    /// FSIM_KERNEL_VERIFY: while a reference replay runs, the values of the
    /// kernel dynamic objects it reads and writes in place of the kernel's.
    NativeObjectValues* verify_objects_ { };
    /// Per member (built on first use), per container register: the object
    /// (ContainerRef word) the register is the one view of in the member's
    /// operations, read from and written back to it, else no view
    /// (writes_object_in_place).
    struct ObjectView {
        std::uint32_t object { };
        std::uint8_t flags { };
        /// The shared-value object this register was last noted holding
        /// (note_object_view), else no_container.
        std::uint32_t noted { static_kernel_detail::no_container };
    };
    struct ViewHolder {
        std::uint32_t member { };
        ContainerRegisterId reg { };
        /// The register is a view in its member (view_flags_view).
        bool view { };
    };
    static constexpr std::uint8_t view_flag_read = 1U;
    static constexpr std::uint8_t view_flag_written = 2U;
    static constexpr std::uint8_t view_flag_conflict = 4U;
    static constexpr std::uint8_t view_flags_view = view_flag_read | view_flag_written;
    std::vector<std::vector<ObjectView>> object_views_;
    /// Per shared-value object (references_): the (member, container
    /// register) pairs that read it or wrote it back, the holders
    /// writes_object_in_place may count besides the object
    /// (note_object_view).
    std::vector<std::vector<ViewHolder>> view_holders_;
    /// The value of kernel dynamic object container `container` (the
    /// replay's when one runs), and its replacement.
    [[nodiscard]] ContainerValue dynamic_object_value(std::uint32_t container) const;
    void set_dynamic_object_value(std::uint32_t container, const ContainerValue& value);
    /// The kernel's index of a design object it holds as a shared value
    /// (reference_of_object_), or no_container.
    [[nodiscard]] std::uint32_t reference_of(const ContainerObjectId object) const noexcept
    {
        return object < reference_of_object_.size() ? reference_of_object_[object]
                                                    : static_kernel_detail::no_container;
    }
    /// A replay's (verify_objects_) entries for shared-value objects carry
    /// this bit on their references_ index.
    static constexpr std::uint32_t reference_entry_bit = 0x80000000U;
    /// Takes the shared-value objects of `spec` from the host's values
    /// (build_fresh and an image restore); an object the kernel cannot hold
    /// so stays the host's.
    void build_references(const StaticKernelRuntimeSpec& spec);
    /// Holds `object` as one shared value unless the host must see its
    /// writes as they happen (build_references).
    void share_reference(ContainerObjectId object);
    void share_slot_bound_program_heaps(const StaticKernelRuntimeSpec& spec);
    /// Gives a shared-value object back to the host: its value becomes the
    /// host's copy and the host's paths take it from then on.
    void release_reference(ContainerObjectId object);
    /// The replay runs the reference's operations on `values` as the
    /// member's reference-format registers, which exist while the scope
    /// lives.
    struct ReferenceContainerScope {
        Member& member;
        bool active { };
        // The replay's values are the member's loan (HeldContainerLoan stays
        // inactive inside it, REPLAN R7 S1c); the loan state before.
        bool lent_before { };
        /// The enclosing loan's changes (loan_changes_): the replay's own
        /// end with it.
        std::vector<std::pair<std::uint32_t, ContainerRegisterId>>& changes;
        std::size_t changes_before { };
        ReferenceContainerScope(StaticKernel& kernel, Member& owner,
            const NativeContainerValues& values);
        ReferenceContainerScope(const ReferenceContainerScope&) = delete;
        ReferenceContainerScope& operator=(const ReferenceContainerScope&) = delete;
        ~ReferenceContainerScope();
    };
    /// A run of a compiled member's reference operations (a VHDL process's
    /// first run, generic mode, a deopt's resumption) on the containers the
    /// kernel holds for it (Member::holds_kernel_dynamic): their values
    /// become its reference-format registers while the loan lives and go
    /// back to the kernel when it ends. Inactive when the member already
    /// has them (an enclosing loan, a verify replay) or holds none.
    struct HeldContainerLoan {
        StaticKernel& kernel;
        std::uint32_t member;
        bool active { };
        int exceptions { };
        /// A partial loan's registers (commit_dynamic_containers goes back
        /// over these alone, not every container register of the member).
        bool partial { };
        support::RareVector<ContainerRegisterId> lent;
        HeldContainerLoan(StaticKernel& owner, std::uint32_t index);
        /// Lends only `registers` (the container actuals of an invocation,
        /// in and out): the reference code an activation runs reads and
        /// writes those of the caller's containers alone (owner 12-14 heap
        /// work H1: a whole loan per call converted every container).
        HeldContainerLoan(StaticKernel& owner, std::uint32_t index,
            std::span<const ContainerRegisterId> registers);
        HeldContainerLoan(const HeldContainerLoan&) = delete;
        HeldContainerLoan& operator=(const HeldContainerLoan&) = delete;
        ~HeldContainerLoan();
    };
    /// The first difference between the kernel's containers and the
    /// replay's reference-format registers, or empty.
    [[nodiscard]] std::string native_container_mismatch(const Member& member,
        const NativeContainerValues& values) const;
    /// The replay runs the reference's string operations on `values` as
    /// the member's string registers; the compiled run's strings are put
    /// back when the scope ends.
    struct ReferenceStringScope {
        Member& member;
        std::vector<KernelString> compiled;
        ReferenceStringScope(Member& owner, const std::vector<KernelString>& values);
        ReferenceStringScope(const ReferenceStringScope&) = delete;
        ReferenceStringScope& operator=(const ReferenceStringScope&) = delete;
        ~ReferenceStringScope();
        /// The first string register whose replay value differs from the
        /// compiled run's, or empty.
        [[nodiscard]] std::string mismatch() const;
    };
    struct VerifyThreadState {
        decltype(CompiledBody::registers) registers;
        NativeContainerValues containers;
        NativeObjectValues objects;
        std::vector<KernelString> strings;
        /// The string variables the body writes in place (StrOp::
        /// write_object), with their values at the start: the replay starts
        /// from these and must leave the values the compiled run left.
        std::vector<std::pair<StringObjectId, std::string>> string_objects;
        decltype(CompiledBody::wide_registers) wide;
        /// The random stream the thread draws from (KOp::random) and the
        /// system seed ($random): the replay draws again from these.
        std::uint64_t random { };
        std::int32_t system_seed { };
        /// The host's $timeformat (20.4.2), which the replay's formatting
        /// reads; the replay starts from it.
        SystemVerilogTimeFormat time_format;
        /// The call stack's return targets at the start.
        std::vector<std::uint64_t> stack;
        /// The frame stack's words (two per pair) and its pairs.
        std::vector<std::uint64_t> frames;
        std::uint64_t frame_pairs { };
        std::vector<std::uint64_t> arena;
        std::vector<std::uint32_t> marks;
        std::size_t writes { };
        std::size_t generic { };
        /// Queued memory element writes (nba_).
        std::size_t elements { };
        /// The private arrays the thread's open private frames saved.
        std::vector<Member::SavedArray> saved_arrays;
        std::vector<Member::ArrayMark> saved_array_marks;
        /// The runtime's part of the thread's open frames (frame_storage:
        /// their strings and container bindings), which the replay's
        /// frames restore as the compiled ones do.
        std::vector<Member::Frame> runtime_frames;
    };
    /// The reason a member's activations are not replayed (named under
    /// FSIM_PROFILE_KERNEL), or null when they are.
    [[nodiscard]] const char* verify_thread_skip_reason(std::uint32_t member);
    void verify_thread_activation(std::uint32_t member, std::uint32_t start,
        std::uint32_t stopped, VerifyThreadState& before);
    /// Per member: the decided skip reason (null: replayed) and whether it
    /// is decided.
    std::vector<const char*> verify_thread_reason_;
    std::vector<std::optional<std::vector<std::uint64_t>>> verify_operation_live_;
    std::vector<std::uint8_t> verify_thread_decided_;
    /// Per member: the registers that are live across its suspensions (read
    /// before written after some resume point), the only ones whose values
    /// at a suspension matter.
    std::vector<std::vector<std::uint64_t>> verify_live_registers_;
    [[nodiscard]] const std::vector<std::uint64_t>& verify_live_registers(
        std::uint32_t member);
    /// Per member: the role of each operation in its compiled body's
    /// replay (verify_thread_activation: 1 a suspension, 2 or 3 a generic
    /// operation, 4..6 an assertion's), for the body `code` names.
    struct VerifyRoles {
        const void* code { };
        std::size_t size { };
        std::vector<std::uint8_t> role;
    };
    std::vector<VerifyRoles> verify_roles_;
    [[nodiscard]] const std::vector<std::uint8_t>& verify_roles(std::uint32_t member);
    /// Arena copies a verified activation borrows (the state before it,
    /// the compiled run's after it) and gives back: verified runs nest (a
    /// call a replay makes), so a pool, not one buffer; each keeps its
    /// capacity across activations.
    std::vector<std::vector<std::uint64_t>> verify_arena_pool_;
    [[nodiscard]] std::vector<std::uint64_t> verify_arena_copy();
    void verify_arena_release(std::vector<std::uint64_t>&& copy);
    /// Members skipped per reason, for the profile.
    std::map<std::string, std::uint32_t> verify_skipped_members_;
    /// Compiled thread activations that deoptimized: their compiled prefix
    /// is not replayed (the replay cannot tell which arrival at the deopt
    /// point the compiled run made: a loop reaches it once per iteration,
    /// and the reference suffix's bridged operations have no compiled
    /// records), so the verify line counts them.
    std::uint64_t verify_skipped_deopted_activations_ { };
    /// The effects a replayed activation has outside the kernel's slots,
    /// recorded as the compiled run makes them and as the shadowed reference
    /// replay would (host writes, delayed writes, and the results of
    /// operations the compiled run executes through the generic bridge).
    struct VerifyHostWrite {
        std::uint32_t kind { };
        SignalId signal { };
        std::int64_t offset { -1 };
        std::uint32_t domain { };
        std::string value;
        friend bool operator==(const VerifyHostWrite&, const VerifyHostWrite&)
            = default;
    };
    struct VerifyGenericRecord {
        std::uint32_t pc { };
        std::vector<std::string> reads;
        std::vector<std::pair<RegisterId, PackedLogic4>> results;
        /// A container the operation wrote (a $fread into an array): its
        /// index in containers_ and its elements afterwards.
        std::uint32_t container { static_kernel_detail::no_container };
        std::vector<PackedLogic4> elements;
        /// Immediate writes of signals the operation made (a $fscanf or
        /// $value$plusargs into a variable, commit_file_target); the replay
        /// makes them too (a host signal's as a recorded host write), so
        /// later operations read them.
        std::vector<std::pair<SignalId, PackedLogic4>> commits;
        /// Host entries the operation queued (queue_host_update,
        /// queue_host_task); the replay queues them too.
        std::vector<Pending> host_updates;
        /// The string registers the operation changed, as it left them.
        std::vector<std::pair<StringRegisterId, std::string>> strings;
        /// The string variables it stored ($sscanf's and $fscanf's targets),
        /// in order; the replay stores them too.
        std::vector<std::pair<StringObjectId, std::string>> string_stores;
        /// An invocation's out container copies: the container registers
        /// they wrote, as it left them (the replay takes them, as its
        /// registers).
        std::vector<std::pair<ContainerRegisterId, ContainerValue>> containers;
        /// The member's random stream before and after the operation (a
        /// class allocation draws the new object's seed from it, IEEE
        /// 1800-2023 18.14.1); the replay checks the first and takes the
        /// second.
        std::uint64_t random_before { };
        std::uint64_t random_after { };
        /// The host's $timeformat after a TimeFormatControl (20.4.2): the
        /// replay takes it, so later formatting reads what the compiled
        /// run's did.
        std::optional<SystemVerilogTimeFormat> time_format;
        /// A force or release of a host signal: the words of the signal's
        /// mirror slot as the operation's refresh left them (its arena
        /// offset and words), which the replay takes, so its later reads
        /// see the forced value as the compiled run's did.
        std::uint32_t mirror_offset { };
        std::vector<std::uint64_t> mirror;
        /// The same force's or release's signal as the host holds it after
        /// the operation: the replay's view of it from then on (host_values;
        /// shadow_note_reads gave the view before it).
        std::optional<std::pair<SignalId, PackedLogic4>> host_value;
    };
    /// A concurrent assertion's monitor tick of the compiled run (IEEE
    /// 1800-2023 16.14): the operation, the operand registers it read and the
    /// pending count it returned; the replay does not tick the monitor again.
    struct VerifySvaTick {
        std::uint32_t pc { };
        std::vector<std::string> operands;
        PackedLogic4 result;
    };
    /// A store of a VHDL variable the compiled run reported while the
    /// debug interface hooked a variable of the member (note_variable_store):
    /// the member, the stored register and the registers the store left
    /// changed, the forced elements put back and every variable of the
    /// member the interface's callbacks deposited or forced during it
    /// (IEEE 1076-2019 22.5.2, 21.3.2.2), with their values after them.
    struct VerifyVariableStore {
        std::uint32_t member { };
        RegisterId reg { };
        std::vector<std::pair<RegisterId, PackedLogic4>> left;
    };
    struct VerifyShadow {
        /// The reference replay is running: its effects are recorded, not
        /// made.
        bool reference { };
        std::vector<VerifyGenericRecord> generic;
        std::size_t consumed { };
        /// The operand images of the generic operation about to run (taken
        /// before it runs: it may write a register it reads).
        std::vector<std::string> pending_reads;
        std::vector<std::pair<SignalId, PackedLogic4>> pending_commits;
        std::vector<Pending> pending_host_updates;
        std::vector<std::pair<StringObjectId, std::string>> pending_string_stores;
        /// The member's string registers before the generic operation.
        std::vector<KernelString> pending_strings;
        std::uint64_t pending_random { };
        /// The compiled run is inside a generic operation (between
        /// shadow_note_reads and shadow_record_generic).
        bool in_generic { };
        std::vector<VerifySvaTick> sva;
        std::size_t sva_consumed { };
        /// The result of each inline outcome pop of the compiled run, in
        /// order (a directive's loop pops once per pending outcome): the
        /// replay takes the next one for the pop of the same operation.
        std::vector<std::pair<std::uint32_t, PackedLogic4>> sva_outcomes;
        std::size_t sva_outcomes_consumed { };
        std::vector<VerifyHostWrite> compiled_host;
        std::vector<VerifyHostWrite> reference_host;
        /// Per compiled host write: the words the signal's mirror slot
        /// holds after it, when the write changed them; empty otherwise.
        /// They are the host's value (a blocking write's commit), or the
        /// update the host will commit (a sole writer's, mirrored at once),
        /// encoded from the host's store, and the compiled mirror was
        /// checked against them (verify_host_write_mirror).
        std::vector<std::vector<std::uint64_t>> host_mirrors;
        /// Host signals' values as the replay sees them: before the
        /// compiled run's blocking writes, then the replay's own.
        std::map<SignalId, PackedLogic4> host_values;
        std::vector<std::uint32_t> changed;
        /// Each variable store the compiled run reported while the
        /// member's variables were hooked (note_variable_store), in order.
        /// The replay reports the same stores (note_reference_store) and
        /// takes their values instead of running the interface's callbacks
        /// again (replay_variable_store).
        std::vector<VerifyVariableStore> variable_stores;
        std::size_t variable_stores_consumed { };
    };
    VerifyShadow* shadow_ { };
    /// Records a host write; true when the reference replay must not make it.
    [[nodiscard]] bool shadow_host_write(VerifyHostWrite record, bool blocking,
        const PackedLogic4* value);
    /// FSIM_KERNEL_VERIFY: the mirrors of host signals checked against the
    /// host's store, which computes their values (resolution and all)
    /// without the kernel's mirror code. A mirrored signal's host write
    /// (write_host) makes it, and returns the words the mirror must hold
    /// after it (for the reference replay: VerifyShadow::host_mirrors).
    [[nodiscard]] std::vector<std::uint64_t> verify_host_write_mirror(
        std::uint32_t member, SignalId signal, PackedLogic4 value,
        std::optional<std::uint32_t> offset, bool blocking,
        SignalUpdateDomain domain);
    /// At the end of a verified activation, before its replay: the mirror
    /// of each host signal the activation wrote.
    void verify_activation_mirrors(const std::vector<VerifyHostWrite>& writes);
    /// The words `value` takes in a mirror slot (write_mirror's layout:
    /// aval and bval, or the four Logic9 code planes, of `slot.words` words
    /// each).
    [[nodiscard]] std::vector<std::uint64_t> mirror_image(const Slot& slot,
        const PackedLogic4& value) const;
    /// Whether the host holds a staged SystemVerilog update of `signal` it
    /// has not committed yet.
    [[nodiscard]] bool host_update_pending(SignalId signal) const;
    /// Fails the run (an fsim-kernel-verify report) unless the mirror of
    /// `input` holds `expected`, the host's value (or the update the host
    /// will commit) at `when`.
    void verify_mirror(const Input& input, const PackedLogic4& expected,
        std::string_view when) const;
    /// Per input whose mirror holds a sole writer's update the host has not
    /// committed yet: that update's value, as the host will commit it, or
    /// none when a later write the kernel does not mirror at once follows
    /// it. The host's commit (refresh_input) checks the mirror against the
    /// committed value and ends the entry.
    std::map<std::uint32_t, std::optional<PackedLogic4>> verify_mirror_ahead_;
    void shadow_note_reads(std::uint32_t member, std::uint32_t pc,
        const std::vector<RegisterId>& reads);
    /// A file operation's immediate write of a signal target (commit_driver
    /// for a host signal), as the member's blocking writes make it.
    void commit_file_target(std::uint32_t member, std::uint32_t pc, SignalId signal,
        PackedLogic4 value);
    void shadow_record_generic(std::uint32_t member, std::uint32_t pc,
        const std::vector<static_kernel_detail::WrittenRegister>& writes);
    void sync_behavioral_registers(std::uint32_t member, std::uint32_t keep);
    /// The registers of compiled behavioral members to and from the reference
    /// registers the run-state image holds.
    /// `out` holds the frames compiled code keeps without registers (the
    /// runtime's part, Member::frames); they are merged into the exported
    /// frames of their identities.
    void export_compiled_frames(std::uint32_t member_index,
        const CompiledBody& body, std::span<const Word> image,
        const std::uint64_t* words, std::uint64_t pairs,
        std::vector<Member::Frame>& out) const;
    /// Automatic callable frames (CallableFramePush, CallableFramePop): the
    /// private arrays' contents, the strings and container registers of a
    /// frame, the push and pop of Member::frames and the values the call's
    /// results keep; the reference's frame operations and the runtime's
    /// part of a compiled recursive callable's frame (frame_storage, at
    /// operation `pc`) share them.
    struct FrameResults {
        std::vector<KernelString> strings;
        std::vector<std::uint32_t> containers;
        std::vector<SharedContainerValue> dynamic;
    };
    void save_frame_storage(std::uint32_t member_index, std::uint32_t pc,
        const CallableFramePush& op, Member::Frame& frame);
    void push_frame(std::uint32_t member_index, std::uint32_t pc,
        Member::Frame frame);
    Member::Frame pop_frame(std::uint32_t member_index, std::uint32_t pc,
        const CallableFramePop& op, FrameResults& kept);
    void keep_frame_results(std::uint32_t member_index, std::uint32_t pc,
        const CallableFramePop& op, FrameResults& kept);
    /// With `instance`, `program` and `save` (the frame instruction's
    /// FrameSave), also the frame's registers held as reference values
    /// (CompiledBody::frame_wide).
    void frame_storage(std::uint32_t member_index, std::uint32_t pc, bool push,
        CompiledBody* instance = nullptr, const CompiledBody* program = nullptr,
        std::uint32_t save = 0U);
    [[nodiscard]] std::uint32_t compiled_frame_count(const CompiledBody& body,
        const std::uint64_t* words, std::uint64_t pairs) const;
    [[nodiscard]] std::optional<PackedLogic4> exact_register(
        const CompiledBody& body, std::uint32_t member, RegisterId reg,
        const Word* registers = nullptr) const;
    /// Whether a save keeps the member's compiled register file as its
    /// reference registers (save_thread_registers), and a restore puts them
    /// back (restore_thread_registers).
    [[nodiscard]] bool saves_compiled_registers(const Member& member) const noexcept;
    void save_thread_registers();
    void restore_thread_registers();
    /// Sizes the wait tables of a behavioral kernel.
    void prepare_behavioral();
    /// Takes the edge baselines and arms the processes that begin at their
    /// static wait, after the declaration initializers ran.
    void arm_behavioral();
    [[nodiscard]] bool start_after_procedures();
    /// Runs the declaration initializers that are thread members, before
    /// the once members and threads of time zero.
    void run_behavioral_initializers();
    void start_behavioral();
    [[nodiscard]] std::uint32_t spawn_thread(std::uint32_t member,
        std::uint32_t pc, std::uint32_t parent, std::uint32_t group,
        std::uint32_t fork_site = static_kernel_detail::no_slot,
        bool isolated = false);
    /// A thread taken from a ready list: false when it is not alive (a
    /// killed thread's slot is freed here).
    [[nodiscard]] bool take_ready(std::uint32_t thread);
    /// disable of a named block of the running thread's process (IEEE
    /// 1800-2023 9.6.2), as Interpreter::Impl::handle_fork_boundary.
    [[nodiscard]] Boundary disable_block(std::uint32_t thread, std::uint32_t pc,
        const DisableBlock& op);
    /// Interpreter::Impl::disable_process_interval on kernel threads; the
    /// running thread's position is `running_pc`.
    /// With `include_end`, an owner waiting right at the block's end is
    /// inside it too (a block of another process).
    void disable_thread_interval(std::uint32_t running, std::uint32_t running_pc,
        std::uint32_t owner, std::uint32_t begin, std::uint32_t end,
        std::optional<std::uint32_t>& running_redirect, bool include_end = false);
    /// The depth of the outermost call of a thread made from [begin, end)
    /// that has not returned (its return target is in (begin, end]).
    [[nodiscard]] std::optional<std::uint32_t> call_inside(std::uint32_t thread,
        std::uint32_t begin, std::uint32_t end) const;
    /// End a thread's calls from depth `depth` on: restore their automatic
    /// frames and private arrays and drop their return targets.
    void unwind_thread_calls(std::uint32_t thread, std::uint32_t depth);
    /// The running thread's call-stack depth.
    [[nodiscard]] std::uint32_t running_call_depth(const Member& member) const;
    /// A private frame's arrays (an automatic callable's unpacked arrays
    /// belong to its call, IEEE 1800-2023 6.21): the push saves the caller's
    /// words, the pop restores those it does not keep. The frame operations
    /// run this arena bookkeeping, and so does a verify replay of them.
    void save_private_arrays(Member& member, const CallableFramePush& op);
    void restore_private_arrays(std::uint32_t member, std::uint32_t pc,
        const CallableFramePop& op);
    /// disable of a block or task named by hierarchical name (IEEE 1800-2023
    /// 9.6.2), as Interpreter::Impl::disable_named_scope: the first name
    /// that a member's program declares ends that interval in each of the
    /// member's threads. The planner keeps every process declaring a
    /// disabled name a member when the disabling process is one.
    [[nodiscard]] Boundary disable_named_scope(std::uint32_t thread,
        std::uint32_t pc, const std::vector<std::string>& scopes);
    /// A named block_entry..block_exit interval of a member's program.
    struct ScopeInterval {
        std::uint32_t member { };
        std::uint32_t begin { };
        std::uint32_t end { };
    };
    /// A member disables a block named by hierarchical name: compiled
    /// members resume at their block ends.
    bool named_disable_ { };
    /// The members' named intervals by scope name, built at the first
    /// named disable.
    std::optional<std::unordered_map<std::string, std::vector<ScopeInterval>>>
        named_scopes_;
    /// The live fork children of a thread, in process order.
    [[nodiscard]] std::vector<std::uint32_t> live_children(std::uint32_t thread) const;
    /// The process a member's operation runs for (class services, report
    /// process): the running fork child's own number, else the member's.
    [[nodiscard]] ProcessId running_process(std::uint32_t member) const;
    /// A thread whose handle was taken (IEEE 1800-2023 9.7), kept after it
    /// ends as the reference keeps a halted process's state: its status
    /// and random state, and the threads awaiting it.
    struct ProcessRecord {
        std::uint32_t generation { };
        std::uint32_t thread { static_kernel_detail::no_slot };
        bool ended { };
        ProcessStatus status { ProcessStatus::running };
        std::uint64_t random_state { };
        std::vector<std::pair<std::uint32_t, std::uint64_t>> awaiting;
    };
    std::unordered_map<ProcessId, ProcessRecord> process_records_;
    /// A kernel thread blocked in a synchronization operation, by its
    /// process order (Impl::SynchronizationClient::wait).
    struct SynchronizationWait {
        std::uint32_t thread { static_kernel_detail::no_slot };
        std::uint64_t epoch { };
        std::optional<std::uint64_t> dynamic_event;
    };
    std::unordered_map<ProcessId, SynchronizationWait> synchronization_waits_;
    /// The input took a host deposit in this delta (host_deposit): its
    /// readers see it from the next one.
    [[nodiscard]] bool deposited_now(const Input& input) const;
    struct MemberSynchronizationClient;
    /// A member register as the thread runner holds it (compiled body or
    /// reference register file).
    [[nodiscard]] PackedLogic4 thread_register(std::uint32_t member,
        std::uint32_t pc, RegisterId reg) const;
    void set_thread_register(std::uint32_t member, std::uint32_t pc,
        RegisterId reg, const PackedLogic4& value);
    /// The running thread's handle (process::self), recording it.
    [[nodiscard]] std::uint64_t take_handle(std::uint32_t thread);
    /// The record a handle register names; fails as the reference's
    /// process_from_handle does.
    [[nodiscard]] std::pair<ProcessId, ProcessRecord*> handle_record(
        std::uint32_t member, std::uint32_t pc, const PackedLogic4& handle);
    [[nodiscard]] ProcessStatus record_status(const ProcessRecord& record) const;
    /// The random state a record's process draws from.
    [[nodiscard]] std::uint64_t& record_random_state(ProcessId id,
        ProcessRecord& record);
    /// A thread with a record ends: the record keeps its status and wakes
    /// the threads awaiting it.
    void end_record(std::uint32_t thread, ProcessStatus status);
    /// The next draw of the stream RandomValue draws from: a running fork
    /// child's own, else the member process's (IEEE 1800-2023 18.14).
    [[nodiscard]] std::uint32_t next_member_random(std::uint32_t member);
    /// Per member, the stream it draws from (random_states_), built on
    /// first use: its process's state (which never moves) until a fork
    /// child of it runs.
    [[nodiscard]] std::uint64_t* const* random_state_table()
    {
        if (random_states_.size() == members_.size()) [[likely]] {
            return random_states_.data();
        }
        return build_random_state_table();
    }
    [[nodiscard]] std::uint64_t* const* build_random_state_table();
    /// The code coverage counters as they are now (KOp::coverage): a reset
    /// may have replaced their storage and a control switched counters.
    [[nodiscard]] const StaticKernelCoverageTable* refresh_coverage_table() noexcept
    {
        auto& counters = impl_.code_coverage_counters;
        const auto values = counters.direct_values();
        coverage_table_.values = values.data();
        coverage_table_.enabled = counters.enabled_flags().data();
        coverage_table_.count = counters.configured() ? values.size() : 0U;
        coverage_table_.all_enabled = counters.enabled() ? 1U : 0U;
        return &coverage_table_;
    }
    StaticKernelCoverageTable coverage_table_;
    /// A thread's random state: while it runs as a fork child, the live
    /// copy generated code draws from (random_live_).
    [[nodiscard]] std::uint64_t& thread_random_state(std::uint32_t thread);
    /// While a fork child runs, its state lives in random_live_[member]
    /// (threads_ may grow under it) and random_states_[member] points there;
    /// random_live_thread_[member] names the thread.
    std::vector<std::uint64_t*> random_states_;
    std::vector<std::uint64_t> random_live_;
    std::vector<std::uint32_t> random_live_thread_;
    /// Whether every live child is detached (none counts).
    [[nodiscard]] bool only_detached_children(std::uint32_t thread) const;
    /// The fork children with records, live or ended (Thread::child_records),
    /// in stable order.
    [[nodiscard]] std::vector<std::uint32_t> child_records(std::uint32_t thread) const;
    void cancel_thread_descendants(std::uint32_t thread);
    /// disable fork (IEEE 1800-2023 9.6.3) of one fork site.
    void disable_fork_site(std::uint32_t thread, std::uint32_t site);
    /// Ends a fork child as killed (complete_fork_child): its fork group
    /// counts it, its waits lapse.
    void kill_thread(std::uint32_t thread);
    void release_thread(std::uint32_t thread);
    /// Moves the call stack a member's compiled body holds for its resident
    /// thread into that thread's `stack` (before another thread runs the
    /// body, the body changes, or anything reads the thread's stack).
    void spill_resident_stack(std::uint32_t member);
    /// Copies the running thread's innermost activation of each callable
    /// between the member's registers and its contexts (load: only the
    /// escaping ones when `escaping_only`).
    void store_contexts(std::uint32_t thread);
    void load_contexts(std::uint32_t thread, bool escaping_only = false);
    void store_context(const Member& member, CallableContext& context);
    void load_context(Member& member, const CallableContext& context);
    void free_thread_slot(std::uint32_t index);
    [[nodiscard]] std::optional<std::uint32_t> child_thread(ProcessId process) const;
public:
    /// A live (or recorded) fork child's design process and the child of
    /// its member's thread it descends from (Interpreter::design_process,
    /// dynamic_process_root); nothing for another process number.
    [[nodiscard]] std::optional<ProcessId> child_design_process(
        ProcessId process) const;
    [[nodiscard]] std::optional<ProcessId> child_dynamic_root(
        ProcessId process) const;
    /// Interpreter::kill_dynamic_processes for the kernel's fork children.
    void kill_member_children(std::span<const ProcessId> design_processes);
    /// Appends the wake time of every live timer of the kernel (the
    /// threads' delays, delayed-write maturities, VHDL timers and hosted
    /// timers); a debug query (IEEE 1800-2023 37.81).
    void append_timer_times(std::vector<SimulationTick>& times) const;
private:
    /// A context covering every register, string and private array of the
    /// member, holding their current values.
    [[nodiscard]] CallableContext whole_frame(const Member& member);
    void ready_thread(std::uint32_t thread);
    /// Resumes a thread in a later region of this time step (WaitRegion),
    /// or in its member's region (ready_thread), through the hosted region
    /// lists.
    void ready_thread_in(std::uint32_t thread, SchedulerPhase phase);
    [[nodiscard]] bool run_ready_threads();
    void run_thread(std::uint32_t thread);
    /// run_thread's loop for a thread whose member state is in place.
    void run_thread_body(std::uint32_t thread);
    void wait_on(std::uint32_t thread, std::span<const Sensitivity> entries);
    void finish_thread(std::uint32_t thread);
    /// A program's members (IEEE 1800-2023 24.7), as the reference's
    /// complete_program_process and exit_program: the program ends when the
    /// last of its members' threads ends, or at $exit, which ends them all;
    /// the simulation ends with the last program.
    void complete_program_member(std::uint32_t member);
    /// A member's blocking write of a host object changed the signals its
    /// elements alias: like a blocking write of a host signal (write_host),
    /// it is visible to the kernel's readers at once (IEEE 1800-2023
    /// 10.4.1).
    void host_object_written();
    /// Where a member's nonblocking write of a host-kept array goes: the
    /// kernel's NBA queue (queue_host_task) for a SystemVerilog member.
    [[nodiscard]] Impl::NonblockingSink host_object_sink(std::uint32_t member);
    void exit_program(std::uint32_t owner);
    /// The non-final members of each program, in process order.
    std::map<std::uint32_t, std::vector<std::uint32_t>> program_members_;
    /// A fork child of `parent` in fork group `group` ended: the parent
    /// resumes as its join requires.
    void fork_child_done(std::uint32_t parent, std::uint32_t group);
    void wake_waiters(std::vector<Waiter>& waiters, const WaitChange& change);
    /// Wakes the transaction waiters of the inputs whose host transaction
    /// stamp moved since the last scan.
    void wake_transaction_waiters();
    [[nodiscard]] bool waiter_range_changed(const Waiter& waiter,
        const WaitChange& change) const;
    void collect_timers();
    void arm_timer();
    void behavioral_output(std::uint32_t member, std::string_view text,
        bool newline);
    [[nodiscard]] std::string format_display_text(const FormatDisplay& op,
        const PackedLogic4& value) const;
    [[nodiscard]] std::string time_display_text(const TimeDisplay& op) const;
    std::vector<ScheduleTarget> notify_targets_;
    std::vector<std::unique_ptr<CompiledBody>> templates_;
    /// Owns the generated code.
    std::shared_ptr<StaticKernelCodegen> codegen_;
    /// Cold member templates are compiled when they have run
    /// lazy_threshold_ times (by default at their first run).
    struct LazyTemplate {
        StaticKernelTemplate code;
        std::vector<NativeUnit*> units;
        std::uint32_t runs { };
        /// Behavioral templates: instructions interpreted so far
        /// (note_lazy_work).
        std::uint64_t work { };
    };
    std::vector<LazyTemplate> lazy_templates_;
    /// Per lazy template: the lazy templates of the programs its code calls,
    /// queued with it (queue_lazy_template), and whether it was queued.
    std::vector<std::vector<std::uint32_t>> lazy_callees_;
    std::vector<std::uint8_t> lazy_due_;
    /// Per lazy template: 1 its optimizing-backend code is compiling, 2
    /// installed (install_lazy_templates, H5-B tier-up).
    std::vector<std::uint8_t> lazy_tier_up_;
    /// FSIM_STATIC_KERNEL_TIER_UP_MAX (0: no tier-up).
    [[nodiscard]] static std::size_t tier_up_max_size();
    void queue_lazy_template(std::uint32_t lazy_template);
    /// Two-state templates' full-semantics code, compiled on demand.
    std::vector<LazyTemplate> full_templates_;
    /// Per template: how build_native compiled it (tier, VHDL), for the
    /// templates respecialize_silent derives from it.
    std::vector<StaticKernelTemplate> template_codes_;
    /// Per template: the instructions its full code continues two-state
    /// code at (StaticKernelTemplate::resume_points); sized once.
    std::vector<std::vector<std::uint32_t>> continuations_;
    /// Per template: the registers read after its runs
    /// (StaticKernelTemplate::post_run_reads); sized once, with
    /// continuations_.
    std::vector<std::vector<std::uint32_t>> post_run_reads_;
    std::vector<std::uint32_t> lazy_pending_;
    /// Tiered like nvc (BF, owner 12-05): lazy templates are compiled on a
    /// thread of their own while the kernel goes on interpreting them, and
    /// installed when the code is ready (install_lazy_templates). The
    /// kernel's results do not depend on which tier ran (FSIM_KERNEL_VERIFY
    /// checks the code against the reference), so neither does the run.
    struct LazyCompiler {
        std::mutex mutex;
        std::condition_variable wake;
        /// Templates (by lazy_templates_ index) to compile, with their code.
        std::vector<std::pair<std::uint32_t, StaticKernelTemplate>> requests;
        /// Tier-up recompilations (install_lazy_templates): one at a time
        /// and only while no request waits, so the end of a run waits on
        /// one small compilation at most (the rest are dropped).
        std::vector<std::pair<std::uint32_t, StaticKernelTemplate>> upgrades;
        /// Compiled: the template and its entry (null: none built).
        std::vector<std::pair<std::uint32_t, StaticKernelNativeEntry>> done;
        std::exception_ptr failure;
        /// The generator's profile lines from compiled batches
        /// (compile_reporting), written by the kernel's thread.
        std::string report;
        std::atomic<bool> ready { false };
        bool stop { false };
        std::thread worker;
        LazyCompiler() = default;
        LazyCompiler(const LazyCompiler&) = delete;
        LazyCompiler& operator=(const LazyCompiler&) = delete;
        /// Leaves the registry and joins the worker, whatever destroys it:
        /// the kernel's destructor, or a constructor that throws after the
        /// first lazy batch started the worker.
        ~LazyCompiler();
    };
    std::unique_ptr<LazyCompiler> lazy_compiler_;
    /// The generator compiled on the kernel's thread (its module and LLVM
    /// are loaded): the background compiler may start without a first
    /// batch here (request_lazy_templates).
    bool generator_loaded_ { };
    std::uint32_t lazy_threshold_ { };
    /// Instructions the last execute_body run interpreted.
    std::size_t executed_steps_ { };
    StaticKernelNativeHelpers native_helpers_;
    std::size_t native_units_ { };
    /// What native code running on one thread reads and writes besides the
    /// arena and its unit's registers: the leader's is scratch_, a worker's
    /// lives in its lane (multithread proposal §2.3).
    struct RunScratch {
        std::uint32_t running_position { };
        /// The combinational member settle() is running, and the partition
        /// running (no_slot otherwise).
        std::uint32_t running_member { static_kernel_detail::no_slot };
        std::uint32_t running_partition { static_kernel_detail::no_slot };
        /// slot_changed_general's indexed readers of a change spanning chunks.
        std::vector<std::uint32_t> ranged_candidates;
        /// The native code running now is two-state.
        bool two_state_running { };
        /// 'U' mask of the last slow-path result (U-aware instructions).
        std::uint64_t last_unknown { };
        /// The weak mask beside last_unknown.
        std::uint64_t last_weak { };
        /// The register file sub 3 selections read (evaluate_slow_op).
        const Word* wide_file { };
        std::exception_ptr native_exception;
        std::optional<static_kernel_detail::KernelDeopt> pending_deopt;
        /// A parked activation the next thread a direct activation's
        /// deoptimization starts waits for (park_stopped_activation).
        std::uint32_t pending_await { static_kernel_detail::no_slot };
        /// KOp::wide_move value planes.
        std::vector<std::uint64_t> wide_move;
        /// wide_field_alu result planes (value a, value b, 'U' mask, weak
        /// mask).
        std::vector<std::uint64_t> wide_field;
        /// KOp::wide_concat result (aval, bval and 'U' words).
        std::vector<std::uint64_t> wide_concat;
        /// The operand registers of the generic instruction running.
        std::vector<RegisterId> generic_reads;
        /// The registers the generic instruction running writes.
        std::vector<static_kernel_detail::WrittenRegister> generic_writes;
        /// E2 K1: the signals of the VITAL call running
        /// (vital_host_signals_check).
        std::vector<SignalId> vital_signals;
    };
    /// Output a worker's unit made, which the leader emits in the replay at
    /// the unit's place in the serial order: text, a %t argument (formatted
    /// at the replay, after any earlier $timeformat), a $time display, or a
    /// severity message (the member's Report at `pc`), or an interconnect
    /// delay's write of `value` (the member's WriteNetDelay at `pc`).
    struct LaneOutput {
        enum class Kind : std::uint8_t {
            text,
            format,
            time,
            report,
            net_delay,
            host_request,
        };
        Kind kind { Kind::text };
        bool newline { };
        std::uint32_t member { };
        std::uint32_t pc { };
        std::string text;
        PackedLogic4 value;
    };
    void emit_lane_output(const LaneOutput& output);
    /// A change notification made on a worker; the leader replays it.
    struct LaneChange {
        std::uint64_t changed { };
        std::uint32_t slot { };
        std::uint32_t field_offset { };
        std::uint32_t position { };
        /// Where Lane::words holds the slot's words before and after the
        /// change, for notifications that pass the old words; else no_slot.
        std::uint32_t words { static_kernel_detail::no_slot };
        /// The slot's edge bit right after the change, plus one (0: the slot
        /// is not waitable).
        std::uint8_t edge { };
    };
    /// One thread's share of a parallel batch: its run state and the
    /// effects its units logged instead of applying.
    struct alignas(64) Lane {
        RunScratch scratch;
        std::vector<LaneChange> changes;
        std::vector<std::uint64_t> words;
        std::vector<StaticKernelWrite> write_storage;
        StaticKernelWriteQueue writes;
        std::vector<NbaEntry> elements;
        std::vector<Pending> generic;
        std::vector<LaneOutput> outputs;
        /// The domain this lane is settling (no_slot: a level or triggered
        /// batch, whose units schedule nothing).
        std::uint32_t domain { static_kernel_detail::no_slot };
        /// A triggered batch: the writes the lane queued to domains'
        /// private queues, and those domains (bit per domain below 64;
        /// private_more: others).
        std::uint32_t private_count { };
        std::uint64_t private_domains { };
        bool private_more { };
        /// The batch items it ran, as it left them: 1 serial (the leader
        /// runs it), 2 something to replay.
        std::vector<std::uint8_t> item_state;
        /// The dispatch (lane_epoch_) its logs belong to.
        std::uint64_t epoch { };
    };
    /// A unit of a parallel batch: where its records are and how its native
    /// run ended (a nonzero status is finished by the leader in the replay).
    struct alignas(64) LaneRun {
        std::uint32_t lane { };
        std::uint32_t changes_begin { };
        std::uint32_t changes_end { };
        std::uint32_t writes_begin { };
        std::uint32_t writes_end { };
        std::uint32_t outputs_begin { };
        std::uint32_t outputs_end { };
        /// Not eligible: the leader runs it at its place in the replay.
        bool serial { };
        /// A batch item with something for the leader's replay: logged
        /// changes or writes, or a status to finish.
        bool effects { };
        std::uint32_t status { };
        StaticKernelNativeFrame frame;
        std::optional<static_kernel_detail::KernelDeopt> deopt;
        std::exception_ptr exception;
    };
    RunScratch scratch_;
    /// The lane of the parallel batch this thread is running; null outside
    /// one (the leader's serial path).
    // constinit: reads need no dynamic-initialization guard.
    FSIM_STATIC_KERNEL_TLS static constinit thread_local Lane* worker_lane_;
    /// Counts the pool's dispatches: a lane clears its logs when it first
    /// runs in one (the leader does not touch the workers' lines).
    std::uint64_t lane_epoch_ { };
    void prepare_lane(Lane& lane) noexcept
    {
        if (lane.epoch != lane_epoch_) {
            lane.epoch = lane_epoch_;
            lane.changes.clear();
            lane.words.clear();
            lane.elements.clear();
            lane.generic.clear();
            lane.outputs.clear();
            lane.writes.count = 0U;
            lane.private_count = 0U;
            lane.private_domains = 0U;
            lane.private_more = false;
        }
    }
    [[nodiscard]] RunScratch& scratch() noexcept
    {
        auto* const lane = worker_lane_;
        return lane != nullptr ? lane->scratch : scratch_;
    }
    /// Where a run's queued writes go: the lane's in a parallel batch.
    [[nodiscard]] StaticKernelWriteQueue& write_queue() noexcept
    {
        auto* const lane = worker_lane_;
        return lane != nullptr ? lane->writes : writes_;
    }
    std::unique_ptr<static_kernel_detail::KernelPool> pool_;
    std::vector<Lane> lanes_;
    std::vector<LaneRun> lane_runs_;
    /// The level snapshot settle() is running, in canonical order.
    std::vector<std::uint32_t> batch_;
    /// Per unit (members by index, then partitions): may run in a parallel
    /// level batch (build_parallel_plan), and its code size.
    std::vector<std::uint8_t> unit_parallel_;
    std::vector<std::uint32_t> unit_cost_;
    bool parallel_planned_ { };
    /// FSIM_KERNEL_THREADS: lanes for parallel batches (1: serial).
    std::uint32_t mt_threads_ { 1U };
    static_kernel_detail::KernelPool::Body parallel_body_;
    /// The slot's last words of a batch while a replayed change sees the
    /// words its write left.
    std::vector<std::uint64_t> replay_words_;
    /// The entry may run on a worker now: eligible and on native code.
    [[nodiscard]] bool parallel_now(std::uint32_t entry) const noexcept;
    /// FSIM_KERNEL_MT_MIN: the least code size of a batch's eligible units
    /// that runs in parallel; FSIM_KERNEL_MT_FORCE: every batch with two.
    std::uint64_t mt_min_cost_ { };
    bool mt_force_ { };
    /// FSIM_KERNEL_MT_SHUFFLE: workers take a batch's units in a random
    /// order and pause at random, to expose any dependence on the order.
    bool mt_shuffle_ { };
    std::vector<std::uint32_t> shuffle_order_;
    std::uint64_t shuffle_state_ { 0x9e3779b97f4a7c15ULL };
    /// Replay of a logged change: its edge bit plus one (slot_changed_general).
    std::uint8_t replay_edge_ { };
    void build_parallel_plan();
    /// Domain components grouped by instance: each component root's cluster
    /// representative, and each sequential member's (no_slot: none).
    struct Clusters {
        std::vector<std::uint32_t> of_root;
        std::vector<std::uint32_t> of_member;
    };
    /// component_of maps a unit to its component root (no_slot: not a
    /// domain unit).
    [[nodiscard]] Clusters cluster_components(
        const std::vector<std::uint32_t>& component_of) const;
    /// FSIM_KERNEL_MT_STATS: per batch phase, the batches offered, those run
    /// in parallel, their units and eligible units, and the time on the pool
    /// and in the replay.
    struct MtStats {
        bool enabled { };
        std::array<std::uint64_t, 3> offered { };
        std::array<std::uint64_t, 3> batches { };
        std::array<std::uint64_t, 3> units { };
        std::array<std::uint64_t, 3> eligible { };
        std::array<std::uint64_t, 3> run_ns { };
        std::array<std::uint64_t, 3> replay_ns { };
        /// Batches run serially: their units, eligible units and cost.
        std::array<std::uint64_t, 3> declined_units { };
        std::array<std::uint64_t, 3> declined_eligible { };
        std::array<std::uint64_t, 3> declined_cost { };
        /// Eligible units each lane ran.
        std::vector<std::uint64_t> lane_units;
        /// Domain settles: count, active domains, records, logged changes,
        /// time on the pool and in the merge.
        std::uint64_t domain_settles { };
        std::uint64_t domain_active { };
        std::uint64_t domain_records { };
        std::uint64_t domain_changes { };
        std::uint64_t domain_run_ns { };
        std::uint64_t domain_merge_ns { };
        std::uint64_t domain_declined { };
        /// Per settle, the longest domain run (the critical path) and the
        /// sum of the domain runs.
        std::uint64_t domain_critical_ns { };
        std::uint64_t domain_merges { };
        /// The leader's time in settle(), run_triggered() and activations.
        std::array<std::uint64_t, 3> phase_ns { };
        std::uint64_t domain_work_ns { };
        /// Commits offered to the domains, declined (too few domain entries,
        /// or a leader write a committing domain reads), run; their domain
        /// and leader entries and the leader's commit merge time.
        std::uint64_t commit_offered { };
        std::uint64_t commit_small { };
        std::uint64_t commit_read { };
        std::uint64_t commit_parallel { };
        std::uint64_t commit_domain_entries { };
        std::uint64_t commit_leader_entries { };
        std::uint64_t commit_private_entries { };
        std::uint64_t commit_merge_ns { };
    } mt_stats_;
    /// Adds the scope's time to one of MtStats::phase_ns.
    struct MtPhaseTimer {
        MtStats& stats;
        std::size_t phase;
        std::chrono::steady_clock::time_point started;
        MtPhaseTimer(MtStats& owner, const std::size_t index)
            : stats(owner)
            , phase(index)
            , started(owner.enabled ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point { })
        {
        }
        ~MtPhaseTimer()
        {
            if (stats.enabled && started != std::chrono::steady_clock::time_point { }) {
                stats.phase_ns[phase] += static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - started).count());
            }
        }
        MtPhaseTimer(const MtPhaseTimer&) = delete;
        MtPhaseTimer& operator=(const MtPhaseTimer&) = delete;
    };
    void report_mt_stats() const;
    /// What batch_ holds: a settle snapshot, or a triggered round's members
    /// in run order, from merged dispatch groups (batch_groups_ names each
    /// member's group) or from member flags.
    enum class BatchPhase : std::uint8_t { settle, merged, flagged };
    /// Runs batch_ on the pool and replays it; false when the batch is not
    /// worth it (the caller runs it serially).
    [[nodiscard]] bool run_parallel_batch(BatchPhase phase, std::size_t& evaluations,
        std::size_t limit);
    void run_in_lane(Lane& lane, std::uint32_t entry, LaneRun& run);
    void replay(std::uint32_t entry, LaneRun& run, bool settle);
    void log_change(Lane& lane, std::uint32_t slot, std::uint64_t changed,
        const std::uint64_t* before, std::uint32_t field_offset);
    /// Runs one settle entry (a member or partition | partition_tag).
    void run_settle_entry(std::uint32_t entry, std::size_t& evaluations,
        std::size_t limit);
    std::vector<std::uint64_t> arena_;
    /// Outputs' last published values (Slot::published offsets): apart from
    /// the arena, so watch can add outputs during the run.
    std::vector<std::uint64_t> published_;
    /// The size of published_ when the kernel was built: the design's
    /// outputs. A watch during the run adds its outputs after it.
    std::size_t published_design_ { };
    /// Signals watch was asked for inside an activation.
    std::vector<SignalId> pending_watches_;
    /// Slots whose dead writers come alive (note_external_write), and an
    /// open_boundary request, waiting for apply_watches.
    std::vector<std::uint32_t> pending_revivals_;
    bool boundary_requested_ { };
    /// A boundary was opened (open_boundary or a watch): it survives the
    /// initialization's own choice of host_boundary_ and closed_.
    bool boundary_opened_ { };
    /// Inside activate() (watch defers its work).
    bool activating_ { };
    /// VHDL delta mode (StaticKernelRuntimeSpec::vhdl).
    bool vhdl_ { };
    /// Debugger plan (StaticKernelRuntimeSpec::debug_points).
    bool debug_points_ { };
    /// StaticKernelRuntimeSpec::weak_sources (or a debugger plan).
    bool weak_sources_ { };
    /// StaticKernelRuntimeSpec::time_resolution_femtoseconds (0: the
    /// interpreter's time_format).
    std::uint64_t time_resolution_ { };
    /// Debugger plan: the program the host member ran before its scheduler
    /// program became the kernel stub.
    std::optional<Process> host_original_;
    /// The program the host member ran before its scheduler program became
    /// the kernel stub (startup_program).
    std::optional<Process> host_program_;
    [[nodiscard]] ProcessProgramView program_of(const Member& member) const
    {
        return host_original_ && member.process == host_process_
            ? ProcessProgramView { *host_original_ }
            : impl_.processes.program_view(member.process);
    }
    /// The debugger stopped the run at a thread's debug point or at its
    /// suspension; the next activation clears the kernel's stop.
    bool debug_stopped_ { };
    /// Debugger plan: fork children by their reference-style process id, and
    /// the next id to hand out.
    std::unordered_map<ProcessId, std::uint32_t> debug_children_;
    std::size_t next_child_process_ { };
    /// The thread running now (no_slot outside one): its host updates are
    /// its process's (write_host).
    std::uint32_t running_thread_ { static_kernel_detail::no_slot };
    /// Whether the interpreter would show `reg` of `member` as written at the
    /// member's last debug point (else its debug local is <uninitialized>).
    [[nodiscard]] bool debug_register_defined(
        const Member& member, RegisterId reg) const;
    /// Raises the execution-point hook for operation `pc` of the thread's
    /// member; true when the run must stop after it (hook set and the
    /// scheduler's stop is requested).
    [[nodiscard]] bool debug_point(std::uint32_t thread, std::uint32_t pc);
    /// process_suspend of the thread at `pc` (a wait, join or halt).
    void debug_suspend(std::uint32_t thread, std::uint32_t pc);
    /// Probe plan: a thread was created, deleted or resumed (IEEE 1800-2023
    /// 37.44, 38.36.1); the foreign observers hear of it.
    void notify_thread(std::uint32_t thread, ExecutionPointKind kind);
    /// Stops the run after the current thread step: `paused` resumes first.
    void debug_stop(std::uint32_t paused);
    std::vector<std::uint32_t> touched_;
    std::vector<std::uint64_t> round_before_;
    /// A word of a wide slot before the round wrote it (commit_touch_field).
    struct RoundWord {
        std::uint32_t next { };
        std::uint32_t word { };
        std::array<std::uint64_t, 4U> planes { };
    };
    std::vector<RoundWord> round_words_;
    /// VHDL delta mode: the round's assignments (word writes and references
    /// to pending_generic_), in program order.
    std::vector<StaticKernelWrite> write_storage_;
    StaticKernelWriteQueue writes_;
    void push_write(const StaticKernelWrite& write);
    std::uint64_t profile_deopts_ { };
    /// Contextual activations run generically (bind_activation: an actual
    /// stored unlike its representative, or no compiled body).
    std::uint64_t profile_contextual_generic_ { };
    /// Activations binding container slots (REPLAN R4).
    std::uint64_t profile_container_slot_activations_ { };
    /// Activations of programs with window registers (passed as copies).
    std::uint64_t profile_window_activations_ { };
    std::uint64_t profile_contextual_activations_ { };
    /// Behavioral runs of members with two-state code (a specialized program
    /// copy, R7 S7c): in that code, and in the full code because the
    /// registers were not known, two-state was off, or an input register
    /// held an X or 'U'.
    std::uint64_t profile_two_state_runs_ { };
    std::uint64_t profile_full_registers_unknown_ { };
    std::uint64_t profile_full_two_state_off_ { };
    std::uint64_t profile_full_inputs_unknown_ { };
    /// Runs of members' operation tiers (a member the compiled tier does not
    /// take, e.g. dynamic_containers:type:vhdl_shaped) and the steps they ran
    /// through a per-operation helper (inline steps are not counted).
    std::uint64_t profile_operation_tier_runs_ { };
    std::uint64_t profile_operation_tier_steps_ { };
    std::uint64_t profile_generic_runs_ { };
    /// HeldContainerLoan: loans made and the held containers they lent (each
    /// converted to the reference format and back).
    std::uint64_t profile_container_loans_ { };
    std::uint64_t profile_loaned_containers_ { };
    /// Delegation census (always counted; InterpretationCounts).
    std::uint64_t delegated_operations_ { };
    std::uint64_t delegated_container_operations_ { };
    std::uint64_t container_loans_ { };
    /// The lent registers (HeldContainerLoan) that are a design object
    /// (dynamic_object_aliases) and that a reference operation changed since
    /// the register last took or gave the object's value, as (member,
    /// register): the change is the object's, and the loan's commit puts it
    /// there. A register not listed stays as lent, and the object may have
    /// changed meanwhile (a program the member invoked): nothing goes back.
    std::vector<std::pair<std::uint32_t, ContainerRegisterId>> loan_changes_;
    /// Notes that a reference operation changes (or, `synced`, that it just
    /// read or wrote whole) a lent register.
    void note_loan_change(std::uint32_t member, ContainerRegisterId id);
    void note_loan_synced(std::uint32_t member, ContainerRegisterId id);
    /// Whether the register's change is the object's (and forgets it).
    [[nodiscard]] bool take_loan_change(std::uint32_t member, ContainerRegisterId id);
    std::uint64_t loaned_containers_ { };
    std::array<std::uint64_t, static_kernel_detail::operation_kind_count>
        delegated_by_kind_ { };
    /// Operations the generic bridge ran on the kernel's per-operation step
    /// (step_operation: a register-at-a-time evaluation, not generated
    /// code), counted apart from delegations.
    std::uint64_t stepped_operations_ { };
    std::uint64_t stepped_container_operations_ { };
    std::array<std::uint64_t, static_kernel_detail::operation_kind_count>
        stepped_by_kind_ { };
public:
    template <typename Op>
    void note_delegated_operation() noexcept
    {
        ++delegated_operations_;
        ++delegated_by_kind_[static_kernel_detail::operation_kind_of<Op>];
        if constexpr (static_kernel_delegated_container_operation<Op>) {
            ++delegated_container_operations_;
        }
    }
    /// Native-helper census (owner 12-15: generated code calls the runtime
    /// only on a slow path): every call generated code makes into a runtime
    /// helper, by helper, and by instruction or operation kind for the
    /// per-instruction ones. Always counted (InterpretationCounts).
    enum class NativeHelper : std::uint8_t {
        evaluate, effect, wide, dedicated, generic, program_call, program_finish,
        shaped, net_delay, notify, notify_field, container_publish, flush_writes,
        dyn, string_text, coverage, scalar_fail, fail, sva, member_due,
        variable_store, program_prepare, plusarg, string_object, allocation,
        file, report, string_report, count_
    };
    static constexpr std::array<std::string_view,
        static_cast<std::size_t>(NativeHelper::count_)> native_helper_names {
        "evaluate", "effect", "wide", "dedicated", "generic", "program_call",
        "program_finish", "shaped", "net_delay", "notify", "notify_field",
        "container_publish", "flush_writes", "dyn", "string_text", "coverage",
        "scalar_fail", "fail", "sva", "member_due", "variable_store",
        "program_prepare", "plusarg", "string_object", "allocation", "file",
        "report", "string_report"
    };
    std::array<std::uint64_t, static_cast<std::size_t>(NativeHelper::count_)>
        native_helper_calls_ { };
    /// evaluate, effect, wide and dedicated helper calls by instruction.
    std::array<std::array<std::uint64_t, static_kernel_detail::kop_names.size()>, 4U>
        native_helper_ops_ { };
    std::array<std::uint64_t, static_kernel_detail::operation_kind_count>
        native_generic_by_kind_ { };
    void note_native_helper(const NativeHelper helper) noexcept
    {
        ++native_helper_calls_[static_cast<std::size_t>(helper)];
    }
    void note_native_helper_op(const NativeHelper helper,
        const static_kernel_detail::KOp op) noexcept
    {
        ++native_helper_calls_[static_cast<std::size_t>(helper)];
        const auto family = static_cast<std::size_t>(helper)
            - static_cast<std::size_t>(NativeHelper::evaluate);
        const auto index = static_cast<std::size_t>(op);
        if (family < native_helper_ops_.size() && index < native_helper_ops_[family].size()) {
            ++native_helper_ops_[family][index];
        }
    }
    [[nodiscard]] std::vector<std::pair<std::string, std::uint64_t>>
    native_helper_report() const;
    template <typename Op>
    void note_stepped_operation() noexcept
    {
        ++stepped_operations_;
        ++stepped_by_kind_[static_kernel_detail::operation_kind_of<Op>];
        if constexpr (static_kernel_delegated_container_operation<Op>) {
            ++stepped_container_operations_;
        }
    }
private:
    /// store_container_result by path: kernel header into a kernel header
    /// (copy_shaped), kernel header into a reference value (dynamic_value),
    /// reference value into a kernel header (assign_dynamic_value), value
    /// into value.
    std::array<std::uint64_t, 4U> profile_container_stores_ { };
    /// FSIM_KERNEL_VERIFY: thread activations replayed on the reference.
    std::uint64_t verified_thread_runs_ { };
    /// FSIM_KERNEL_VERIFY: member activations replayed on the reference.
    std::uint64_t verified_member_runs_ { };
    /// FSIM_KERNEL_VERIFY: container copies between subprogram activations
    /// (store_container_result) checked against the reference's conversion
    /// (verify_container_copy).
    std::uint64_t verified_container_copies_ { };
    void verify_container_copy(const Member& member, ContainerRegisterId id,
        std::uint32_t target, const ContainerValue& expected);
    /// FSIM_KERNEL_VERIFY_SAMPLE=N (with FSIM_KERNEL_VERIFY): a member's
    /// first N thread activations are replayed, then every
    /// verify_sample_period th; 0 replays all (verify_thread_sampled).
    std::uint64_t verify_sample_ { };
    static constexpr std::uint64_t verify_sample_period { 256U };
    /// Per member: its thread activations so far (verify_sample_).
    std::vector<std::uint64_t> verify_activation_counts_;
    /// Thread activations the sample left out, for the profile.
    std::uint64_t verify_sampled_out_ { };
    [[nodiscard]] bool verify_thread_sampled(std::uint32_t member);
    /// Interpretive work, always counted (engine v4 gate: all zero in a
    /// compiled simulation): bytecode member runs, operations stepped by the
    /// reference evaluator, and deoptimizations.
    std::uint64_t interpreted_bytecode_runs_ { };
    std::uint64_t interpreted_operations_ { };
    std::uint64_t interpreted_deopts_ { };
    std::array<std::uint64_t, static_kernel_detail::interpreted_cause_names.size()>
        interpreted_by_cause_ { };
    static_kernel_detail::InterpretedCause interpreting_ {
        static_kernel_detail::InterpretedCause::reference
    };
    /// Sets the cause of the reference evaluator's operations for a scope.
    struct InterpretingScope {
        StaticKernel& kernel;
        static_kernel_detail::InterpretedCause saved;
        InterpretingScope(StaticKernel& owner,
            const static_kernel_detail::InterpretedCause cause)
            : kernel(owner)
            , saved(std::exchange(owner.interpreting_, cause))
        {
        }
        ~InterpretingScope() { kernel.interpreting_ = saved; }
        InterpretingScope(const InterpretingScope&) = delete;
        InterpretingScope& operator=(const InterpretingScope&) = delete;
    };
    /// Why each member has no compiled body (compile_members), for the
    /// interpreted-site census.
    std::vector<const char*> not_compiled_reason_;
    /// FSIM_PROFILE_PHASES census: every site whose run would interpret
    /// (`static-kernel-interpreted reason= count= example=` rows).
    void report_interpreted_sites() const;
    /// A per-kind census array (delegated_by_kind_, stepped_by_kind_) by
    /// operation type name, nonzero kinds only.
    [[nodiscard]] static std::vector<std::pair<std::string, std::uint64_t>>
    operation_kind_names(const std::array<std::uint64_t,
        static_kernel_detail::operation_kind_count>& by_kind);

public:
    [[nodiscard]] InterpretationCounts interpretation_counts() const
    {
        using static_kernel_detail::InterpretedCause;
        const auto folded = interpreted_by_cause_[static_cast<std::size_t>(
            InterpretedCause::specialize)];
        InterpretationCounts counts;
        counts.kernel_bytecode_runs = interpreted_bytecode_runs_;
        counts.kernel_operations = interpreted_operations_ - folded;
        counts.kernel_deopts = interpreted_deopts_;
        counts.delegated_operations = delegated_operations_;
        counts.delegated_container_operations = delegated_container_operations_;
        counts.container_loans = container_loans_;
        counts.loaned_containers = loaned_containers_;
        counts.delegated_operations_by = operation_kind_names(delegated_by_kind_);
        counts.stepped_operations = stepped_operations_;
        counts.stepped_container_operations = stepped_container_operations_;
        counts.stepped_operations_by = operation_kind_names(stepped_by_kind_);
        for (std::size_t helper = 0U; helper < native_helper_calls_.size(); ++helper) {
            counts.native_helper_calls += native_helper_calls_[helper];
            // Helpers that reach the outside world (file operations,
            // reports) are not slow paths of a computation.
            if (helper < static_cast<std::size_t>(NativeHelper::file)) {
                counts.native_helper_compute_calls += native_helper_calls_[helper];
            }
        }
        counts.native_helpers_by = native_helper_report();
        for (std::size_t cause = 0U; cause < interpreted_by_cause_.size();
             ++cause) {
            if (interpreted_by_cause_[cause] != 0U) {
                counts.kernel_operations_by.emplace_back(
                    static_kernel_detail::interpreted_cause_names[cause],
                    interpreted_by_cause_[cause]);
            }
        }
        return counts;
    }

private:
    std::vector<std::uint64_t> profile_member_deopts_;
    /// Diagnostic (FSIM_KERNEL_VERIFY): every compiled VHDL run is replayed
    /// on the reference evaluator and compared.
    bool verify_ { };
    /// Diagnostic (FSIM_KERNEL_CHECK_INPUTS): compare every input value and
    /// report changes the host made without a revision bump.
    bool check_inputs_ { };
    std::vector<Slot> slots_;
    /// What a VHDL round's commit needs of each slot, 16 bytes apiece so
    /// four share a cache line (commit_round touches nothing else for a
    /// slot that does not change).
    enum class CommitTouch : std::uint8_t { none, whole, words };
    struct CommitSlot {
        std::uint32_t offset { };
        /// Where the round saved the slot's prior value: the whole value in
        /// round_before_ (CommitTouch::whole), or the last of its saved words
        /// in round_words_ (CommitTouch::words).
        std::uint32_t before { };
        std::uint32_t words { };
        std::uint8_t planes { };
        CommitTouch touched { CommitTouch::none };
        bool tracks_writer { };
        bool resolved { };
    };
    std::vector<CommitSlot> commit_slots_;
    /// Saves the slot's value before the round's first write to it.
    void commit_touch(std::uint32_t slot);
    /// The same for a write of `width` bits at `offset`: a wide slot (a
    /// memory held in a signal) saves the words written, not its value.
    void commit_touch_field(std::uint32_t slot, std::uint32_t offset, std::uint32_t width);
    /// Turns a slot's saved words into its whole prior value.
    void commit_save_whole(CommitSlot& slot);
    /// Whether the round left the slot's value as it was.
    [[nodiscard]] bool commit_unchanged(const CommitSlot& slot) const;
    /// The source of `process` on a resolved slot (Slot::net_processes).
    [[nodiscard]] std::uint32_t net_source_index(std::uint32_t slot,
        ProcessId process) const;
    /// The codes of a kind 3 write (StaticKernelWrite).
    [[nodiscard]] kernel_word::Logic9Planes net_constant_codes(
        const StaticKernelWrite& write) const;
    /// Records bits [offset, offset + width) of `process`'s source value on
    /// a resolved slot (Logic9 code planes, one word each, or `value`) and
    /// resolves the slot's words they touch in the arena: the sv_wire
    /// resolution, with the VHDL 'L', 'H' and 'W' weak (logic mapping). A
    /// SystemVerilog write (`vhdl` false) lands in the current block, and
    /// in the next one while the slot is pending; a VHDL assignment lands
    /// in the next block, which it starts first when the slot is not
    /// pending (Slot::net_processes).
    void set_net_bits(std::uint32_t slot, ProcessId process, std::uint32_t offset,
        std::uint32_t width, const kernel_word::Logic9Planes& codes,
        bool vhdl = false);
    void set_net_value(std::uint32_t slot, ProcessId process, std::uint32_t offset,
        const PackedLogic4& value, bool vhdl = false);
    /// A null transaction of `process`'s driver of bits [offset, offset +
    /// width) of a resolved nine-state slot (IEEE 1076-2019 10.5.2.2): its
    /// source codes become the null code of a bus (kind 1, 1110) or a
    /// register (kind 2, 1101), no source of the resolution
    /// (resolve_nine_word); landed like set_net_value.
    void set_net_null(std::uint32_t slot, ProcessId process, std::uint32_t offset,
        std::uint32_t width, std::uint8_t kind, bool vhdl = false);
    /// Resolves words [first, last] of a resolved slot's current or next
    /// block over that block's sources. A user-resolved slot (Slot::user)
    /// resolves its whole current block (resolve_user_slot); its next block
    /// waits for the update phase.
    void resolve_net_words(std::uint32_t slot, std::uint32_t first,
        std::uint32_t last, bool next = false);
    /// The value of a user-resolved slot's current block: one pass of the
    /// signal's resolver member (run_resolver) over the block's sources, the
    /// first in the leftmost (most significant) position (IEEE 1076-2019
    /// 14.7.3.2).
    void resolve_user_slot(std::uint32_t slot);
    /// Word `word` of the value planes at `value` (`words` words per plane)
    /// of a resolved slot of nine states, resolved over its `count` sources,
    /// whose planes follow the `rows` value planes (Slot::net_processes).
    static void resolve_nine_word(std::uint64_t* value, std::uint32_t words,
        std::uint32_t rows, std::uint32_t count, std::uint32_t word,
        std::uint32_t width);
    /// A resolved slot's blocks: words of one block, the first word of the
    /// next block, and its pending flag (Slot::net_processes).
    [[nodiscard]] std::size_t net_block_words(const Slot& slot) const noexcept
    {
        return (slot.planes + 4U * slot.net_processes.size()) * slot.words;
    }
    [[nodiscard]] std::uint64_t& net_pending(const Slot& slot) noexcept
    {
        return arena_[slot.offset + 2U * net_block_words(slot)];
    }
    /// Starts a VHDL assignment round on a resolved slot: the next block
    /// takes the current one unless the slot is pending already.
    void begin_net_pending(const Slot& slot);
    /// The update phase: the next block becomes the current one.
    void commit_net_pending(const Slot& slot) noexcept;
    /// Commits (or, with `domain`, stages) each source of a resolved slot as
    /// its process's driver value, so the host resolves the slot's value.
    void publish_net_sources(std::uint32_t slot,
        std::optional<SignalUpdateDomain> domain);
    /// The public driver value of source `source` of a resolved slot, from
    /// the current block ('Z' where it has no driver).
    [[nodiscard]] PackedLogic4 net_source_value(std::uint32_t slot,
        std::uint32_t source) const;

    /// Kernel wiring (static_kernel_wiring): the update phase that changes
    /// `source` copies its bits [offset, offset + width) into `target` at
    /// `target_offset` in the same delta cycle, so an input formal
    /// associated with an element or slice of a signal follows it, and an
    /// output formal so associated drives that part of its actual, without
    /// a host round trip (IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.3.3).
    struct Wire {
        std::uint32_t source { };
        std::uint32_t target { };
        std::uint32_t offset { };
        std::uint32_t width { };
        std::uint32_t target_offset { };
        /// Not the maximum: the target is a resolved slot and the wire
        /// feeds the source of the process at this index of
        /// Slot::net_processes with the copied bits, a conversion driver of
        /// the target's (the driving value of a split formal, IEEE 1076-2019
        /// 14.7.3.2). Such a wire runs in the resolving part of the update
        /// phase (feed_source_wire), not with the value wires.
        std::uint32_t target_source { std::numeric_limits<std::uint32_t>::max() };
        /// Not the maximum: a port association's conversion function or
        /// type conversion (IEEE 1076-2019 6.5.7.1). The wire's value is the
        /// result register `convert_output` of this resolver member, run
        /// over the source (a pure program of its source signal), not a
        /// copy of the source's bits; `width` is the target part's width.
        ProcessId convert { std::numeric_limits<ProcessId>::max() };
        RegisterId convert_output { };
    };
    /// The value a wire carries: the source's bit range, or the result of
    /// its conversion program.
    [[nodiscard]] PackedLogic4 wire_value(const Wire& wire);
    /// Sorted by source slot; `slot_wires_` holds each slot's [begin, end).
    std::vector<Wire> wires_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> slot_wires_;
    /// Copies the wire's bit range; true when the target changed. A wire
    /// that feeds a source row (Wire::target_source) is not copied here.
    bool copy_wire(const Wire& wire);
    /// copy_wire of a wire with a conversion function (kept out of line so
    /// the plain copy inlines into its callers).
    [[gnu::noinline]] bool copy_converted_wire(const Wire& wire);
    /// Lands the bits of a source-feeding wire in the target's next block
    /// (the update phase resolves the target after); `now` writes the
    /// current block too (time zero).
    void feed_source_wire(const Wire& wire, bool now);
    /// Resolves a split formal's own drivers into its mirror; true when the
    /// mirror changed.
    bool resolve_split(std::uint32_t slot);
    /// As resolve_split for a write that landed at once: the changed mirror
    /// and what it feeds follow (resolve_net_words).
    void resolve_split_now(std::uint32_t slot);
    /// The body of resolve_split_now: the mirror, what it feeds and the
    /// actuals that change.
    void propagate_split(std::uint32_t slot);
    /// Resolves the formals that transactions maturing in one time step
    /// changed, deepest first, then reports their actuals' changes.
    void flush_split_updates();
    bool defer_splits_{ };
    std::vector<std::uint32_t> pending_splits_;
    std::vector<std::pair<std::uint32_t, std::vector<std::uint64_t>>> changed_actuals_;
    bool settling_splits_{ };
    /// Time zero: the split formals' mirrors, the actuals' resolution and
    /// the formals' effective values, repeated until none changes (IEEE
    /// 1076-2019 14.7.5.2).
    void settle_splits();
    /// Whether any wire feeds a source row.
    bool has_source_wires_{ };
    /// Whether any wire carries a conversion program (Wire::convert).
    bool has_convert_wires_{ };
    /// Whether any split formal is a std_logic one, whose sources resolve
    /// natively into its mirror.
    bool has_native_splits_{ };
    /// The slots the update phase resolves, deepest split formal first.
    std::vector<std::uint32_t> resolve_work_;
    /// The program of each split formal's driving value, by its slot
    /// (Slot::driving_slot): the resolver variant over its drivers, absent
    /// when the formal has none (the mirror then holds its default).
    std::unordered_map<std::uint32_t, VhdlResolverVariant> split_programs_;
    std::vector<std::uint32_t> slot_of_signal_;
    std::vector<std::uint32_t> family_of_signal_;
    std::vector<Family> families_;
    std::vector<Input> inputs_;
    std::vector<std::uint32_t> input_of_signal_;
    /// Mirror slot of each mirrored host signal (no_slot otherwise).
    std::vector<std::uint32_t> mirror_of_signal_;
    void write_mirror(const Input& input);
    void write_mirror(const Input& input, const PackedLogic4& value);
    std::vector<Container> containers_;
    /// Native view of containers_ (StaticKernelContainerInfo) and the
    /// element tables it points into.
    std::vector<StaticKernelContainerInfo> container_info_;
    std::vector<std::uint32_t> container_elements_;
    /// The headers of the containers of storage dynamic (KOp::dyn).
    static_kernel_detail::DynamicHeaders dynamic_headers_;
    /// A kernel container's default as a header of its own (per containers_
    /// index, default_header): a subprogram activation starts its local
    /// containers by copying it (copy_shaped, copy_elements) instead of
    /// converting the default value on every call (IEEE 1076-2008 14.6:
    /// the variables are initialized by each call).
    static_kernel_detail::DynamicHeaders default_headers_;
    std::vector<std::uint32_t> container_default_header_;
    [[nodiscard]] const StaticKernelDynamicContainer& default_header(
        std::uint32_t container, const ContainerValue& value);
    /// The concurrent assertion tables (StaticKernelSvaTable), null in a
    /// kernel without a compiled directive. The monitors publish their
    /// block bases into *sva_blocks_ while it lives (sva::BlockSlot).
    std::shared_ptr<std::vector<std::int64_t*>> sva_blocks_;
    std::vector<std::uint32_t> sva_member_base_;
    /// Per member, the first control site of its process
    /// (StaticKernelSvaTable::control_base; 0 for a process without one).
    std::vector<std::uint32_t> sva_control_base_;
    StaticKernelSvaTable sva_table_;
    /// Whether compiled code reads sva_table_ (frame.sva): set when
    /// compile_members emits KOp::sva_tick, sva_outcome or sva_sampled_load.
    bool sva_table_used_ { };
    /// The time step generated code reads for the $past sample test.
    std::int64_t sva_now_ { };
    /// The delta of sva_now_ (StaticKernelSvaTable::delta).
    std::uint64_t sva_delta_ { };
    /// While a behavioral thread runs: (member + 1) << 32 | its process
    /// (StaticKernelSvaTable::thread_process); 0 otherwise.
    std::int64_t sva_thread_process_ { };
    /// KOp::sva_report rows (StaticKernelSvaReports over these words).
    std::vector<std::int64_t> sva_report_words_;
    StaticKernelSvaReports sva_reports_;
    /// Whether compile_members emitted a KOp::sva_report.
    bool sva_reports_used_ { };
    /// members_[i].process, dense: hot paths record slot writers without
    /// touching the large member records.
    std::vector<ProcessId> member_process_;
    std::vector<std::uint32_t> container_of_object_;
    /// The design objects the kernel holds as shared values
    /// (StaticKernelRuntimeSpec::reference_objects): the index of each in
    /// references_ (no_container: not one), its value, and its object.
    std::vector<std::uint32_t> reference_of_object_;
    std::vector<SharedContainerValue> references_;
    std::vector<ContainerObjectId> reference_objects_;
    std::vector<NbaEntry> nba_;
    std::vector<Pending> pending_generic_;
    std::vector<std::uint32_t> output_queue_;
    static_kernel_detail::PendingEdges trigger_queue_;
    std::vector<static_kernel_detail::PendingEdge> checked_edges_;
    std::vector<std::uint32_t> triggered_;
    /// Spare storage the drained queues above swap with (QueueDrain).
    std::vector<NbaEntry> nba_spare_;
    std::vector<Pending> pending_generic_spare_;
    std::vector<std::uint32_t> output_queue_spare_;
    std::vector<std::uint32_t> triggered_spare_;
    /// Debugger plan: the output slots written since the last
    /// flush_debug_writes, in first-write order, and a flag per slot (sized
    /// on use: a live graft adds slots).
    std::vector<std::uint32_t> debug_writes_;
    std::vector<std::uint32_t> debug_writes_spare_;
    std::vector<std::uint8_t> debug_write_pending_;
    /// Nonzero while debug_writes_ holds a slot (generated code tests it
    /// after each store: StaticKernelNativeFrame::watch_writes).
    std::uint8_t debug_write_flag_ { };
    /// Set once an observer watches a signal (apply_watches): every
    /// blocking write of an output is its own change, as under a debugger
    /// plan (note_debug_write), and the units run on the leader.
    bool watch_writes_ { };
    /// Kernel dynamic objects (storage dynamic, by container) a host
    /// observer follows (watch_dynamic_object): each write reaches the host
    /// copy and the container change hook (publish_dynamic_object).
    std::vector<std::uint8_t> observed_containers_;
    bool dynamic_observed_ { };
    /// Program call sites whose swaps trade a caller's register aliasing a
    /// kernel dynamic object (a protected object's heap) with the callee's
    /// header: generated code does not publish the object at the swap back,
    /// so an object an observer starts to follow sends them to the helper
    /// (watch_dynamic_object). Pointers into program_site_table_'s rows.
    std::vector<StaticKernelProgramSite*> object_swap_sites_;
public:
    /// A host observer follows design container `object` (a VPI memory's
    /// words or a value-change watch): when the kernel holds it as a
    /// dynamic container, its writers' code reports each write (re-JIT).
    void watch_dynamic_object(ContainerObjectId object);
private:
    void publish_dynamic_object(std::uint32_t container);
    /// Whether member `index`'s compiled body writes an observed object.
    [[nodiscard]] bool member_publishes_observed(std::uint32_t index) const;
    /// Sequential SystemVerilog members with one edge-sensitivity set and no
    /// other wake-up (build_dispatch_groups). An edge schedules the group
    /// once, and the group runs its members in index order, as the sorted
    /// triggered list would.
    struct DispatchGroup {
        std::vector<std::uint32_t> members;
        bool triggered { };
        /// Expanded into members in the current run_triggered pass: an edge
        /// then schedules the members, whose flags tell what is pending.
        bool expanded { };
        /// Run by run_triggered's merge: members before `next` have run
        /// (or are running) in this pass.
        bool running { };
        std::uint32_t next { };
        /// FSIM_CYCLE_DRIVER: the members' bodies as one program (marks
        /// give the running member and position), and whether it is
        /// running: members up to the running position have run.
        bool fused { };
        bool fused_running { };
        CompiledBody program;
        NativeUnit native;
    };
    std::vector<DispatchGroup> dispatch_groups_;
    std::vector<std::uint32_t> expanded_groups_;
    /// A merged triggered batch: the group of each member in batch_.
    std::vector<DispatchGroup*> batch_groups_;
    /// One level's dirty queue: the units that can be queued at the level
    /// in ascending order (members by index, then partitions) and a bit per
    /// unit; every set bit is in a word at or after `cursor`.
    struct LevelQueue {
        std::vector<std::uint32_t> entries;
        std::vector<std::uint64_t> bits;
        std::uint32_t count { };
        std::uint32_t cursor { };
    };
    /// Level-bucketed dirty queue; `scan_level_` is the lowest level that may
    /// hold entries.
    std::vector<LevelQueue> buckets_;
    std::uint32_t scan_level_ { };
    std::size_t queued_count_ { };
    /// Domain-private settle (multithread proposal §2.4). A domain is a
    /// connected component of the combinational units over the slots,
    /// containers and host signals they share with a write, and over the
    /// notifications between them; no combinational notification leaves it.
    /// A lane settles a domain level by level with its own queues, scheduling
    /// inside the domain and logging what the leader must deliver (changes
    /// with other targets or general effects, queued writes). The leader then
    /// merges the domains' passes with the serial units' passes by level and
    /// queue position, which is the serial kernel's order, and replays the
    /// logs in it.
    struct DomainRecord {
        std::uint32_t entry { };
        /// A continuation of the record before it (the leader finished a
        /// deoptimized run or ran a unit without native code).
        bool continued { };
    };
    /// Writes [begin, end) of a domain's private queue, queued by one run:
    /// where they go in the serial NBA queue is the queue length when the
    /// run's lane writes were replayed (step_item_base_[item]) plus `before`,
    /// the run's writes queued ahead of them there; they keep queue order.
    struct PrivateSegment {
        std::uint32_t item { };
        std::uint32_t before { };
        std::uint32_t begin { };
        std::uint32_t end { };
    };
    /// A committed write with logged changes: its serial place (queue
    /// position; private writes first at a position, by item and order),
    /// its changes on the domain's lane, and whether it raised the error.
    struct LoggedCommit {
        std::uint32_t position { };
        std::uint32_t queued { };
        std::uint32_t item { };
        std::uint32_t before { };
        /// A private write's index in its domain's queue.
        std::uint32_t order { };
        std::uint32_t begin { };
        std::uint32_t end { };
        bool error { };
    };
    struct alignas(64) Domain {
        /// The line its lane writes and the leader reads after a dispatch:
        /// the lane, how the lane stopped (DomainStop: the leader finishes
        /// the last record's run or runs the next unit, then the domain
        /// continues), the lane's summary of the records (evaluations, and
        /// whether any logged changes or writes), the commit's progress (how
        /// many of its writes in sequence it committed: an element write on
        /// the reference path stops it for the leader) and error, the
        /// settle's time on the lane (FSIM_KERNEL_MT_STATS), and the
        /// committed writes whose changes the leader delivers.
        std::uint32_t lane { };
        std::uint8_t stop { };
        bool effects { };
        std::size_t evaluated { };
        std::uint32_t commit_done { };
        std::uint32_t commit_total { };
        std::exception_ptr commit_error;
        std::uint64_t run_ns { };
        std::vector<LoggedCommit> logged;
        /// commit_domains: the NBA queue entries the lane commits (indices
        /// in writes_), which the leader fills.
        alignas(64) std::vector<std::uint32_t> commit;
        /// Its levels, ascending, and one queue per level: the domain's
        /// units of the level in global queue order. A unit's bit is its
        /// queued flag while the lanes run (the shared flags stay clear).
        alignas(64) std::vector<std::uint32_t> levels;
        std::vector<LevelQueue> buckets;
        std::uint32_t scan { };
        std::uint32_t queued { };
        /// This settle: the passes (level, first record), the records and
        /// their runs, and the running snapshot.
        std::vector<std::pair<std::uint32_t, std::uint32_t>> passes;
        std::vector<DomainRecord> records;
        std::vector<LaneRun> runs;
        std::vector<std::uint32_t> snapshot;
        std::uint32_t next { };
        std::size_t evaluations { };
        /// The leader's merge: the next pass.
        std::uint32_t pass { };
        /// Code size of its units: lanes take the largest domains first.
        std::uint64_t cost { };
        /// Private NBA queue: writes its own sequential members queued to its
        /// slots and containers on its lane (element entries in
        /// nba_elements), in segments keyed by their place in the serial
        /// queue. A member that queues only to its domain swaps the queue
        /// into its lane while it runs.
        std::vector<StaticKernelWrite> nba_storage;
        StaticKernelWriteQueue nba;
        std::vector<NbaEntry> nba_elements;
        std::vector<PrivateSegment> segments;
        /// commit_in_domain: the domain's writes in serial order (private
        /// ones tagged) when writes_ has some (else the segments' order).
        std::vector<std::uint32_t> sequence;
    };
    enum DomainStop : std::uint8_t {
        domain_running,
        /// The last record's native run ended with a status to finish.
        domain_finish,
        /// The next unit has no native code to run on a lane.
        domain_unit,
        /// The evaluation limit: the merge reports the failure.
        domain_limit,
        /// The last record raised an error: the merge rethrows it there.
        domain_error,
    };
    std::vector<Domain> domains_;
    /// Per unit (members by index, then partitions): its domain (no_slot:
    /// the global queue), its bucket in the domain and its bit there.
    std::vector<std::uint32_t> unit_domain_;
    std::vector<std::uint32_t> unit_bucket_;
    std::vector<std::uint32_t> unit_bit_;
    /// A change of the slot has a target or effect outside its writers'
    /// domain: a domain lane logs it for the leader.
    std::vector<std::uint8_t> slot_logged_;
    std::vector<std::uint32_t> active_domains_;
    /// settle_domains: the queued domain units it moves, as (level, entry).
    std::vector<std::pair<std::uint32_t, std::uint32_t>> domain_moves_;
    std::vector<std::uint32_t> domain_seen_;
    std::uint32_t domain_epoch_ { };
    /// The merge's pass: (queue position, domain or no_slot, record or entry).
    struct MergeItem {
        std::uint32_t position { };
        std::uint32_t domain { };
        std::uint32_t item { };
    };
    std::vector<MergeItem> merge_items_;
    std::size_t domain_limit_ { };
    static_kernel_detail::KernelPool::Body domain_body_;
    /// Domain time steps (commit_domains): per slot and container, the
    /// domain whose lane commits its queued writes (no_slot: the leader),
    /// and the domain of its combinational readers (no_slot: none,
    /// domain_many: several or a serial one).
    std::vector<std::uint32_t> slot_commit_domain_;
    std::vector<std::uint32_t> container_commit_domain_;
    std::vector<std::uint32_t> slot_reader_domain_;
    std::vector<std::uint32_t> container_reader_domain_;
    static constexpr std::uint32_t domain_many = static_kernel_detail::no_slot - 1U;
    /// The committing domain of each entry of the NBA queue.
    std::vector<std::uint32_t> commit_owner_;
    /// Domain time steps: each sequential member's domain (no_slot: none),
    /// the NBA queue length when each triggered-batch item of this step was
    /// replayed (items number on across the step's batches), and the
    /// writes waiting in domains' private queues.
    std::vector<std::uint32_t> member_domain_;
    /// Per sequential member: every write it queues goes to its domain.
    std::vector<std::uint8_t> member_private_;
    /// Its queued writes' targets another domain or the leader commits:
    /// slots, and containers tagged private_tag.
    std::vector<std::vector<std::uint32_t>> member_foreign_;
    std::vector<std::uint32_t> step_item_base_;
    std::size_t private_writes_ { };
    /// The domains with private writes (bit per domain below 64), and
    /// whether others have some.
    std::uint64_t private_domains_ { };
    bool private_more_ { };
    /// The lane that ran (or would have run) a batch item.
    [[nodiscard]] std::uint32_t item_lane(std::uint32_t item) const noexcept;
    enum class BatchDispatch : std::uint8_t { dynamic, pinned, inline_items };
    BatchDispatch batch_dispatch_ { };
    /// Moves the private queues' writes into writes_ at their serial places.
    void materialize_private_writes();
    [[nodiscard]] bool nba_pending() const noexcept
    {
        return writes_.count != 0U || private_writes_ != 0U;
    }
    static_kernel_detail::KernelPool::Body commit_body_;
    /// FSIM_KERNEL_MT_AFFINITY (default on): each domain runs on one lane
    /// (balanced by cost), so its slots stay in that core's cache across
    /// settles and commits; otherwise lanes take domains as they come.
    bool mt_affinity_ { };
    bool mt_fused_ { };
    std::vector<std::uint32_t> domain_lane_;
    /// run_domain_items: the pinned body's item count and item body.
    std::uint32_t pinned_items_ { };
    const static_kernel_detail::KernelPool::Body* pinned_target_ { };
    static_kernel_detail::KernelPool::Body pinned_body_;
    /// Runs body(lane, item) for each active domain item, on the pool.
    void run_domain_items(const static_kernel_detail::KernelPool::Body& body,
        std::uint32_t count);
    /// FSIM_KERNEL_MT_COMMIT_MIN: the least domain-owned entries a commit
    /// runs in parallel (FSIM_KERNEL_MT_COMMIT=0: never).
    std::size_t mt_commit_min_ { };
    bool mt_commit_ { };
    /// The leader replays domain logs: combinational targets were scheduled
    /// in the domain already.
    bool replay_external_ { };
    /// The leader merges domain passes: a serial unit cannot reach a domain.
    bool reconstructing_ { };
    [[nodiscard]] std::uint32_t unit_of_entry(std::uint32_t entry) const noexcept
    {
        return (entry & static_kernel_detail::partition_tag) != 0U
            ? static_cast<std::uint32_t>(members_.size())
                + (entry & ~static_kernel_detail::partition_tag)
            : entry;
    }
    [[nodiscard]] std::uint32_t queue_position(std::uint32_t entry) const noexcept;
    void enqueue_domain(Domain& domain, std::uint32_t entry);
    /// A domain lane's schedule of a combinational unit: queued in the
    /// lane's domain (every combinational reader of a domain's writes is in
    /// it).
    void schedule_in_domain(Lane& lane, std::uint32_t entry);
    /// The domain's next record and its run.
    LaneRun& add_domain_record(Domain& domain, std::uint32_t entry, bool continued);
    /// The unit's native code, if any (what a lane can run).
    [[nodiscard]] bool native_ready(std::uint32_t entry) const noexcept;
    /// Settles nothing more: the domains' queued units are dropped (an
    /// error aborts the settle).
    void abandon_domains() noexcept;
    /// The units domain lanes queued in their domains go to the global queue.
    void drain_domain_queues() noexcept;
    /// Replays a domain record and its continuations at their place in the
    /// merge; an error the record raised is rethrown there.
    void replay_domain_record(Domain& domain, std::uint32_t record,
        std::size_t& evaluations, std::size_t limit);
    /// settle() through the domains; false when fewer than two domains have
    /// queued units (nothing has moved).
    [[nodiscard]] bool settle_domains(std::size_t& evaluations, std::size_t limit);
    /// The active domains after the pool: the leader finishes what lanes
    /// could not, merges their passes with the serial units' and counts.
    void finish_domains(std::size_t& evaluations, std::size_t limit,
        std::chrono::steady_clock::time_point run_started);
    /// A triggered batch's item on a lane (run_parallel_batch).
    void run_batch_item(std::uint32_t lane, std::uint32_t item);
    static_kernel_detail::KernelPool::Body batch_pinned_body_;
    bool batch_private_ { };
    std::uint32_t step_item_offset_ { };
    /// One of the domain's writes in sequence: the write and its element.
    /// False: an element write needs the reference path (not on a lane).
    [[nodiscard]] bool commit_write(Domain& domain, std::uint32_t at, bool reference);
    /// Records a committed write's changes (from `begin` on the domain's
    /// lane) for the leader to deliver at its serial place.
    void log_commit(Domain& domain, std::uint32_t at, std::uint32_t begin, bool error);
    /// Domain::sequence from the sorted segments and writes_ entries.
    void build_commit_sequence(Domain& domain);
    /// Appends a write to the domain's private queue.
    void push_private(Domain& domain, std::uint32_t item, std::uint32_t before,
        const StaticKernelWrite& write);
    /// Domain::sequence: a private write's index carries this bit.
    static constexpr std::uint32_t private_tag = std::uint32_t { 1 } << 31U;
    /// commit_pending() and the settle after it through the domains: each
    /// domain's lane commits the queued writes of its slots and settles;
    /// the leader commits the rest in queue order with the domains' logged
    /// changes, then merges the settle. False when declined (nothing done).
    [[nodiscard]] bool commit_domains();
    /// A lane's share: the domain's entries in queue order, up to an element
    /// write on the reference path.
    void commit_in_domain(std::uint32_t domain);
    /// The leader on the domain's lane: the rest of its commit, then its
    /// settle.
    void resume_commit(std::uint32_t domain, std::size_t limit);
    /// A logged change, delivered as the leader would have made it.
    void replay_change(const Lane& lane, const LaneChange& change);
    void run_domain(std::uint32_t domain, std::size_t limit);
    /// Domain::evaluated and Domain::effects from its records.
    void summarize_domain(Domain& domain) noexcept;
    /// FSIM_KERNEL_MT_SHUFFLE: a random order of `count` batch items.
    void shuffle_items(std::uint32_t count);
    void resume_domain(std::uint32_t domain, std::size_t limit);
    bool initialized_ { };
    bool hold_time_zero_ { };
    /// Mixed kernels with a host boundary: a round's VHDL work, or only
    /// its update phase when the round ran in a task of a generic queue,
    /// waits for the delta's SystemVerilog work in its generic Active
    /// queue, or in its generic Inactive queue when the Active one is
    /// executing (defer_vhdl_round); until it runs, no other activation
    /// runs or commits a round. vhdl_round_task_: the activation that runs
    /// it.
    bool vhdl_round_deferred_ { };
    bool vhdl_round_task_ { };
    [[nodiscard]] bool vhdl_round_waits_for_host() const;
    [[nodiscard]] bool vhdl_update_waits_for_host() const;
    void defer_vhdl_round();
    /// A VHDL kernel's first activation is the initialization phase: its
    /// members run until they suspend and their assignments wait for the
    /// first simulation cycle's update phase, after the host's end of
    /// initialization (IEEE 1076-2019 14.7.5.2, 20.5, 21.3.7.5), where a
    /// task of the delta's update phase commits them
    /// (schedule_initial_update, run_initial_update).
    /// initial_update_running_: that commit's activation.
    bool initialization_round_ { };
    bool initial_update_pending_ { };
    bool initial_update_running_ { };
    bool initial_commit_due_ { };
    void schedule_initial_update();
    /// The debug interface hooks a VHDL variable of a kernel member (force
    /// or value-change callback, IEEE 1076-2019 22.5.2, 21.3.2.2): the
    /// executors report its stores (note_variable_store).
    bool variable_hooks_active_ { };
    /// Per member, nonzero once its variables are pinned (pin_member); the
    /// size of its original operations when specialize_member gave it a
    /// specialized body (0 otherwise); the members whose pinning waits for
    /// the end of the activation.
    std::vector<std::uint8_t> member_pinned_;
    std::vector<std::uint32_t> specialized_size_;
    std::vector<std::uint32_t> pending_pins_;
    /// Per member, nonzero while a hook names one of its variables
    /// (StaticKernelNativeFrame::variable_hooks).
    std::vector<std::uint8_t> variable_hook_members_;
    /// A store of variable register `reg` of a member whose variables are
    /// hooked, by any executor: the forced bits of the register are put
    /// back (an assignment does not update them, 22.5.2) and a watcher sees
    /// the new value (21.3.2.2). `registers` is the compiled register file
    /// the executor runs on, null for the member's reference registers.
    /// True when the compiled register now holds unknown bits (two-state
    /// code continues in its full code).
    bool note_variable_store(std::uint32_t member_index, RegisterId reg,
        Word* registers);
    /// The same after operation `pc` of the member ran on its reference
    /// registers (step_operation, behavioral_operation).
    void note_reference_store(std::uint32_t member_index, std::uint32_t pc);
    /// The reference evaluator reports its stores: hooked variables, or the
    /// FSIM_KERNEL_VERIFY replay has compiled-run stores left to take (the
    /// compiled run's callbacks may have dropped the hooks).
    [[nodiscard]] bool reference_stores_reported() const
    {
        return variable_hooks_active_
            || (shadow_ != nullptr && shadow_->reference
                && shadow_->variable_stores_consumed
                    < shadow_->variable_stores.size());
    }
    /// FSIM_KERNEL_VERIFY's replay of a store the compiled run reported
    /// (VerifyShadow::variable_stores): the registers take the values the
    /// compiled run's store and callbacks left.
    void replay_variable_store(std::uint32_t member_index, RegisterId reg,
        Word* registers);
    /// Writes `value` to compiled register `reg` of `registers` (a register
    /// file of `body`) with its 'U' and weak masks.
    void write_exact_register(static_kernel_detail::CompiledBody& body,
        Word* registers, RegisterId reg, const PackedLogic4& value);
    bool nonblocking_committed_ { };
    /// This activation staged an Active update to a host signal: #0
    /// threads (Inactive region) resume only after the host applies it.
    bool host_active_staged_ { };
    /// A member staged an NBA-region event to the host at this time (a
    /// Reactive or region-moved member's `->>` trigger or string update, or
    /// a host entry staged by commit_host_update outside the host's NBA
    /// region): the kernel's NBA commit joins the host's NBA region, after
    /// it, so what both wake runs after every update (IEEE 1800-2023 4.5).
    bool host_nba_staged_ { };
    SimulationTick host_nba_time_ { };
    /// The deferred NBA commit runs after the host's updates: it commits
    /// before the activation settles.
    bool nonblocking_after_host_ { };
    /// The NBA commit waits for the host's same-time Active and Inactive
    /// work (IEEE 1800-2023 4.5): a host NBA-region task performs it.
    bool nonblocking_deferred_ { };
    /// Running in that task: the first NBA commit proceeds.
    bool nonblocking_region_ { };
    bool in_host_nonblocking_region_ { };
    /// Members that start after the procedures (Member::after_procedures).
    std::vector<std::uint32_t> after_procedure_members_;
    /// The once members of time zero that run in stable order with the
    /// kernel's threads and hosted processes (run_merged_active), from
    /// start_once_next_ on.
    std::vector<std::uint32_t> start_once_;
    std::size_t start_once_next_ { };
    [[nodiscard]] bool start_once_pending() const
    {
        return start_once_next_ < start_once_.size();
    }
    bool yield_requested_ { };
    /// A VHDL member stages updates of host signals (a delayed assignment's
    /// target), which the host applies in its update phase, or reads a host
    /// signal's attributes from the host's history: the kernel's rounds are
    /// the host's deltas from the initialization on (Interpreter::start
    /// queues every kernel's first activation) and the kernel never owns
    /// time.
    bool vhdl_host_cycles_ { };
    /// Behavioral threads waiting for the delta after time zero to start
    /// (Member::start_late), in member order.
    std::vector<std::uint32_t> late_members_;
    bool late_start_armed_ { };
    /// The running activation is the late-start task of queue_late_start.
    bool late_start_due_ { };

    // Hosted tier (simir_static_kernel_hosted.cpp). A hosted process keeps
    // its own ProcessState and runs on the reference evaluator
    // (Impl::execute), but the kernel owns its scheduling: the queue_* entry
    // points hand its wakes to these queues, and the activation loop runs
    // them in the Active region (every round, in stable ProcessId order), the
    // Inactive region (a host task of that region re-enters the kernel) and
    // the next delta (the kernel yields).
    struct HostedReady {
        StableOrder order { };
        ProcessId process { };
        /// queue_at wakes: the process's timer_epoch when queued; a disable
        /// that redirects the process advances it and abandons the wake.
        std::uint32_t epoch { };
        bool timer { };
        /// Clear waiting_on_static and the dynamic wait registrations, as the
        /// scheduler tasks of queue_at, queue_active_current, queue_next_delta
        /// and queue_zero_delay_resume do (queue_current does not).
        bool wake { };
        /// The region the wake runs in (the process's execution phase, or the
        /// region a WaitRegion or the current region names).
        SchedulerPhase phase { SchedulerPhase::active };
        /// A member thread resuming in the region (ready_thread_in), not a
        /// hosted process.
        std::uint32_t thread { static_kernel_detail::no_slot };
    };
    struct HostedDelayed {
        SimulationTick time { };
        std::uint64_t delta { };
        HostedReady ready;
    };
    struct HostedTimer {
        SimulationTick time { };
        std::uint64_t sequence { };
        HostedReady ready;
        friend bool operator>(const HostedTimer& left, const HostedTimer& right)
        {
            return left.time != right.time ? left.time > right.time
                : left.ready.order != right.ready.order
                ? left.ready.order > right.ready.order
                : left.sequence > right.sequence;
        }
    };
    bool has_hosted_ { };
    /// Inside activate(): hosted wakes wait for its loop (finish_hosted wakes
    /// the host process for what is left).
    bool in_activation_ { };
    /// This activation runs in a host Inactive-region task (or the NBA one):
    /// hosted Active work waits for the host's Active region.
    bool hosted_inactive_task_ { };
    /// The activation stopped for host Active-region work its hosted
    /// processes queued (yield_to_host_active); it resumes in that region.
    bool host_active_yield_ { };
    /// The rest of an Active round stopped for host tasks of the running
    /// Active batch that come first in stable order; the kernel resumes it
    /// in that batch at host_batch_resume_ (run_merged_active).
    std::vector<HostedReady> batch_hosted_;
    std::vector<std::uint32_t> batch_threads_;
    std::optional<StableOrder> host_batch_resume_;
    bool batch_resume_queued_ { };
    /// The one-shot token that lets the activation run hosted #0 resumptions.
    bool hosted_inactive_region_ { };
    bool hosted_inactive_deferred_ { };
    /// run_hosted_inactive is running: queue_current continues in Inactive.
    bool hosted_running_inactive_ { };
    std::vector<HostedReady> hosted_active_;
    std::vector<HostedReady> hosted_inactive_;
    /// Spare storage for the hosted queues and the merged round's lists
    /// (QueueDrain).
    std::vector<HostedReady> hosted_active_spare_;
    std::vector<HostedReady> hosted_inactive_spare_;
    std::vector<HostedReady> merged_hosted_spare_;
    std::vector<std::uint32_t> merged_threads_spare_;
    /// Ready lists of the regions after NBA (observed, reactive,
    /// re-inactive, postponed), indexed by SchedulerPhase. Each non-empty
    /// list has a doorbell: a host task of that phase that runs it, so the
    /// host scheduler keeps the order of the regions (IEEE 1800-2023 4.4,
    /// 4.5, Figure 4-1) and its own events of the region.
    std::array<std::vector<HostedReady>, 8> hosted_regions_;
    std::array<bool, 8> hosted_region_bell_ { };
    /// The region run_hosted_region is running: queue_current continues there.
    std::optional<SchedulerPhase> hosted_running_region_;
    std::vector<HostedDelayed> hosted_next_delta_;
    std::priority_queue<HostedTimer, std::vector<HostedTimer>, std::greater<>>
        hosted_timers_;
    std::uint64_t hosted_sequence_ { };
    /// The final members' processes and member indices (run_finals).
    std::vector<std::pair<ProcessId, std::uint32_t>> final_members_;
    std::vector<StartupMember> startup_members_;
    /// The resolver members' processes and member indices (run_resolver).
    std::unordered_map<ProcessId, std::uint32_t> resolver_members_;
    /// Per update-commit program (run_resolver), the register that holds its
    /// result: run_resolver reads it after the pass, and no operation of the
    /// program need read it.
    std::unordered_map<ProcessId, RegisterId> resolver_outputs_;
    /// The nettype slots whose drivers changed since the last drain
    /// (queue_nettype_resolution), and whether each slot is queued. Run
    /// state only: the kernel image is taken between rounds, with none
    /// queued.
    std::vector<std::uint32_t> nettype_pending_;
    std::vector<std::uint8_t> nettype_queued_;
    std::mutex nettype_mutex_;
    /// The input register of each resolution program that takes a fixed
    /// number of drivers, and its width: the drivers' values side by side
    /// (Impl::run_vhdl_resolver). Built when the first resolver compiles.
    std::optional<std::unordered_map<ProcessId,
        std::pair<RegisterId, std::uint32_t>>> resolver_inputs_;
    /// A SystemVerilog member makes delayed writes (after, delayed and
    /// inertial updates), which the host matures at the writer's order.
    bool host_delayed_writes_ { };
    std::optional<SimulationTick> armed_hosted_timer_;
    /// Marks the specification's hosted processes in the interpreter.
    void adopt_hosted(const std::vector<StaticKernelMemberSpec>& hosted);
    /// Due timers and next-delta wakes of an earlier delta become Active.
    void collect_hosted();
    /// Runs one round of the hosted Active region; false when none was ready.
    [[nodiscard]] bool run_hosted_active();
    void hold_woken(std::size_t members, std::size_t threads);
    /// Where the VHDL work a host change of a signal wakes runs, for the
    /// scope's wakes (refresh_input_from_host, import_host_write): a change
    /// this delta's update phase made (its event stamped for the next delta)
    /// wakes it in the next delta (IEEE 1076-2019 14.7.5.3); one SystemVerilog
    /// work of this delta made (a VPI put, a hosted process's write) wakes it
    /// in the drain's Active region, before the delta's nonblocking updates,
    /// with the SystemVerilog members it wakes (S16).
    /// Interpreter::Impl::declaration_initialization_active while the
    /// declaration initializers run (IEEE 1800-2023 6.8, 6.21).
    class InitializationWriteScope {
    public:
        explicit InitializationWriteScope(Interpreter::Impl& impl) noexcept;
        ~InitializationWriteScope();
        InitializationWriteScope(const InitializationWriteScope&) = delete;
        InitializationWriteScope& operator=(
            const InitializationWriteScope&) = delete;

    private:
        Interpreter::Impl& impl_;
        bool previous_ { };
    };
    class HostWakeScope {
    public:
        HostWakeScope(StaticKernel& kernel, SignalId signal);
        ~HostWakeScope();
        HostWakeScope(const HostWakeScope&) = delete;
        HostWakeScope& operator=(const HostWakeScope&) = delete;

    private:
        StaticKernel& kernel_;
        bool hold_ { };
        std::size_t members_ { };
        std::size_t threads_ { };
        bool draining_ { };
    };
    /// Mixed kernels: the hosted processes of one scheduling domain.
    [[nodiscard]] bool run_hosted_active_domain(bool systemverilog);
    [[nodiscard]] bool yield_to_host_active();
    /// The running host Active batch has a task to run before the kernel's
    /// process at this stable order.
    [[nodiscard]] bool host_batch_ahead(StableOrder order) const;
    /// The stable order the kernel resumes at in a later host Active batch:
    /// that of its first ready process.
    [[nodiscard]] StableOrder host_resume_order() const;
    void requeue_host_active();
    /// Queues the kernel's resumption into the running host Active batch.
    void queue_batch_resume(StableOrder order);
    [[nodiscard]] bool hosted_systemverilog(ProcessId process) const;
    [[nodiscard]] bool hosted_systemverilog_pending() const;
    /// One Active round with both hosted and native processes ready: they
    /// run interleaved in process order, as the reference round runs them.
    void run_merged_active();
    /// Runs the hosted #0 resumptions; false when none was ready.
    [[nodiscard]] bool run_hosted_inactive();
    void run_hosted(const HostedReady& ready);
    /// First activation: the hosted declaration initializers run before the
    /// members are initialized (IEEE 1800-2023 6.8).
    void run_hosted_initializers();
    void defer_hosted_inactive();
    /// Queues a wake in its region's list (Active: the Active list) and
    /// rings the region's doorbell.
    void route_hosted(const HostedReady& ready);
    void push_hosted_region(const HostedReady& ready);
    void ring_hosted_region(SchedulerPhase phase);
    void run_hosted_region(SchedulerPhase phase);
    /// Forgets queued hosted work and host tasks the scheduler discarded.
    void discard_hosted();
    void arm_hosted_timer();
    void hosted_timer_due(SimulationTick time);
    /// End of an activation: wakes the host for hosted work left behind.
    void finish_hosted();
    bool profile_ { };
    /// FSIM_PROFILE_KERNEL: per member, the rule that made each container
    /// register reference-format (static_kernel_dynamic_container_registers).
    std::vector<std::vector<std::uint8_t>> profile_reference_reasons_;
    /// H4(b): program members with fixed containers (add_subprogram_members).
    std::size_t tuple_members_ { };
    /// FSIM_PROFILE_KERNEL: invocations binding objects that run a base
    /// member, by why their tuple has no member.
    std::map<std::string, std::size_t> tuple_refused_;
    /// FSIM_PROFILE_KERNEL: executed wide instructions (execute_wide) by
    /// op << 40 | sub << 32 | width rounded up to a power of two.
    std::unordered_map<std::uint64_t, std::uint64_t> profile_wide_ops_;
    /// FSIM_PROFILE_KERNEL: wide element reads and writes by container << 32 | member.
    std::unordered_map<std::uint64_t, std::uint64_t> profile_wide_containers_;
    bool trace_ { };
    void sample_unknown_census();
    void report_unknown_census() const;
    /// FSIM_PROFILE_KERNEL_DOMAINS (Phase 7 P1): clock domains, their flops
    /// and combinational cones (simir_static_kernel_domains.cpp).
    void report_domains();
    /// With FSIM_PROFILE_KERNEL, the runs of each admission status the
    /// domain report gave the members.
    void report_domain_runs() const;
    std::vector<std::uint32_t> profile_domain_status_;
    std::vector<std::string> profile_domain_status_names_;
    /// FSIM_PROFILE_KERNEL_BATCHES (diagnostic, multi-threading plan): the
    /// batches a parallel kernel could run at once. A batch is one settle
    /// level visit or one triggered round; per size class (log2 buckets)
    /// it keeps the batches, units and time, and per thread count the time a
    /// batch would take split over min(threads, size) workers plus a barrier
    /// pair.
    struct BatchProfile {
        static constexpr std::size_t classes = 10U;
        static constexpr std::array<std::uint32_t, 4> threads { 2U, 4U, 8U, 16U };
        bool enabled { };
        /// Cost of one fork/join barrier pair (FSIM_PROFILE_KERNEL_BARRIER_NS).
        double barrier_pair_ns { 500.0 };
        std::array<std::uint64_t, classes> batches { };
        std::array<std::uint64_t, classes> units { };
        std::array<std::uint64_t, classes> ns { };
        std::array<double, threads.size()> modeled_ns { };
        std::uint64_t settle_ns { };
        std::uint64_t triggered_ns { };
        /// Settle batches of one member (count, ns), by member name with digits
        /// folded.
        std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> singles;
        void record(std::uint64_t size, std::uint64_t elapsed, bool settle);
    } batch_profile_;
    std::uint64_t profile_activations_ { };
    std::uint64_t profile_activation_ns_ { };
    std::uint64_t profile_native_calls_[6] { };
    /// Program calls from generated code (native_program_call; also
    /// counted as generic helper calls).
    std::uint64_t profile_program_calls_ { };
    /// Program calls the kernel's bytecode made (execute_generic_kind).
    std::uint64_t profile_program_calls_bytecode_ { };
    std::unordered_map<const void*, std::uint64_t> profile_template_runs_;
    std::uint64_t profile_slot_changes_ { };
    /// FSIM_PROFILE_KERNEL_SLOTS: changes per slot.
    std::vector<std::uint64_t> profile_slot_change_counts_;
    std::uint64_t profile_schedules_ { };
    /// Partition schedules: later in the running partition, already
    /// queued, enqueued; member schedules; slot changes with a fast_notify
    /// entry.
    std::array<std::uint64_t, 5> profile_schedule_outcomes_ { };
    std::uint64_t profile_collapsed_runs_ { };
    /// Cone census (FSIM_PROFILE_KERNEL): collapsed members joined through
    /// the slots they drive and read, per member its cone (no_slot: not
    /// collapsed) and per cone its size and the update phase that last ran
    /// a member of it. Totals: update phases with collapsed runs, the runs
    /// a whole-cone pass would make (touched cones' sizes), runs in each
    /// phase's first level, and levels committed.
    std::vector<std::uint32_t> profile_cone_of_;
    std::vector<std::uint32_t> profile_cone_size_;
    std::vector<std::uint64_t> profile_cone_phase_;
    std::array<std::uint64_t, 4> profile_cones_ { };
    /// Guard group activations decided open and closed.
    std::array<std::uint64_t, 2> profile_guards_ { };
    std::map<std::string, std::uint64_t> profile_generic_ops_;
    /// Other named FSIM_PROFILE_KERNEL counts ("fsim-kernel: count N key"):
    /// bytecode runs, invocations on the general path.
    std::map<std::string, std::uint64_t> profile_counts_;
    std::uint64_t profile_runs_[3] { };
    std::uint64_t profile_compiled_runs_ { };
    std::uint64_t profile_partition_runs_ { };
    std::vector<std::uint64_t> profile_partition_counts_;
    std::vector<std::uint64_t> profile_partition_operations_;
    std::uint64_t profile_operations_ { };
    /// FSIM_PROFILE_KERNEL_PCS (with FSIM_PROFILE_KERNEL): bytecode runs by
    /// (member << 32 | SimIR position), reported by source line.
    bool profile_pcs_ { std::getenv("FSIM_PROFILE_KERNEL_PCS") != nullptr };
    std::unordered_map<std::uint64_t, std::uint64_t> profile_pc_counts_;
    std::uint64_t profile_input_changes_ { };
    std::uint64_t profile_publishes_ { };
    /// import_host_write's copy of a slot before the host value lands.
    std::vector<std::uint64_t> import_before_;
    /// Copies the host's value of a kernel-owned signal into its slot: the
    /// slot when that changed it (import_before_ holds the old words), else
    /// no_slot.
    [[nodiscard]] std::uint32_t import_slot(SignalId signal);
    /// Stores `value` into the slot (import_before_ holds the old words):
    /// whether that changed it.
    [[nodiscard]] bool store_slot(
        std::uint32_t slot_index, const PackedLogic4& value);
    std::vector<std::uint64_t> profile_member_runs_;
    /// FSIM_PROFILE_PHASES (REPLAN C2 measurement): each member's register
    /// file hash when the kernel is built, with its body bytes, to count at
    /// teardown the members whose registers never changed (never ran).
    struct BodyTouchProbe {
        std::size_t hash { };
        std::uint64_t bytes { };
        bool subprogram { };
        bool compiled { };
        // The program (subprogram id) and the parts of `bytes`: operations,
        // code, register values, register widths.
        std::uint32_t program { static_kernel_detail::no_slot };
        std::array<std::uint64_t, 4> parts { };
        // Packed registers: in the body, and named by an operation.
        std::uint64_t registers { };
        std::uint64_t referenced { };
        // Body vectors: wide_base bytes and its zero entries' bytes,
        // wide_constants bytes and zero words' bytes, the other uint32
        // tables, the per-register 64-bit tables.
        std::array<std::uint64_t, 6> tables { };
    };
    std::vector<BodyTouchProbe> body_touch_probe_;
    [[nodiscard]] std::size_t member_register_hash(std::uint32_t member) const;
    void report_body_touch() const;
    std::vector<std::string> profile_names_;
    std::size_t compiled_members_ { };
    std::size_t specialized_members_ { };
    double specialize_seconds_ { };
    /// specialize_member's recipes (type-erased; see the specializer).
    std::shared_ptr<void> specialize_cache_;
    /// Specializations from an earlier run, applied instead of specializing
    /// (StaticKernelRuntimeSpec::specializations), and where this run
    /// records its own (record_specializations).
    std::shared_ptr<StaticKernelSpecializations> restored_specializations_;
    std::shared_ptr<StaticKernelSpecializations> recorded_specializations_;
    std::shared_ptr<const std::string_view> restored_bodies_;
    std::shared_ptr<std::string> recorded_bodies_;
    std::shared_ptr<const std::string_view> restored_native_;
    std::shared_ptr<std::string> recorded_native_;
    std::size_t specialize_cache_hits_ { };
    /// compile_or_copy_body: copied bodies, and members of a shared stored
    /// body that compiled their own (a difference copy_compiled_body found).
    std::size_t body_copies_ { };
    std::size_t body_copy_refusals_ { };
    std::map<std::string, std::size_t> body_copy_refusal_reasons_;
    /// Per compiling thread (compile_members, Q-C4-4).
    static thread_local std::string compile_failure_detail_;
    std::size_t wide_members_ { };
    std::size_t wide_member_ops_ { };
    std::size_t wide_member_total_ops_ { };
    /// FSIM_KERNEL_UNKNOWN_CENSUS=STRIDE (diagnostic, Phase 7 P0.1b): every
    /// STRIDE-th time step, at the start of its first activation, which
    /// slots and kernel-held container elements hold an unknown bit (X or
    /// Z, or a Logic9 value other than '0' and '1'). Reported at teardown.
    /// Declared last, so that it moves no hot member.
    struct UnknownCensus {
        std::uint64_t stride { };
        std::uint64_t steps { };
        std::uint64_t samples { };
        std::optional<SimulationTick> last_time;
        /// Samples with no unknown non-container slot, with no unknown
        /// container element, and with neither.
        std::uint64_t zero_scalar { };
        std::uint64_t zero_memory { };
        std::uint64_t zero_all { };
        /// Unknown non-container slots summed over the samples.
        std::uint64_t unknown_scalar_sum { };
        /// Per slot: 1 when it stores container elements.
        std::vector<std::uint8_t> memory_slot;
        /// Per slot and per kernel-held element (after the slots): samples
        /// it was unknown in, and 1 + the last such sample.
        std::vector<std::uint64_t> unknown;
        std::vector<std::uint64_t> last_unknown;
        std::vector<std::uint32_t> element_container;
    } unknown_census_;
    /// FSIM_KERNEL_COLLAPSE_CENSUS: the last prover failure
    /// (reason:operation).
    mutable std::string range_failure_;
    /// The instruction prove_collapse_ranges failed at (census only).
    mutable std::uint32_t range_failure_at_ { };
};

} // namespace fsim::runtime::simir
