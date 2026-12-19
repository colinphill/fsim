// SPDX-License-Identifier: Apache-2.0
//
// Native ABI of the engine v4 static kernel. The kernel groups program units
// (partitions and compiled singleton members) into canonical templates: the
// instructions of a template refer to per-instance binding indices instead of
// slots, host signals, memories and members. A code generator (implemented
// with LLVM in src/compiler/static_kernel_codegen.cpp) compiles each template
// once; every instance calls the same entry with its own binding table and
// register file.
#pragma once

#include "simir_static_kernel_ir.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsim::runtime::simir {

/// One deferred VHDL signal assignment (ABI). Word writes carry the value,
/// its 'U' mask, its weak mask (a design that can hold 'H', 'L', 'W' or '-',
/// see kernel_word::UWord) and the bit range of their slot; kind 1 refers to a
/// reference-evaluated assignment by index; kind 2 to a memory element write
/// by index; kind 3 writes nine-value codes no register holds ('H', 'L', 'W',
/// '-') to a resolved slot: `a` indexes the writing member's
/// CompiledBody::wide_constants, two words ({p0, p1}, {p2, p3}) per chunk;
/// kind 4 is a word write (as kind 0, 'U' mask included) to a resolved slot.
/// A VHDL assignment to a resolved slot (kinds 3 and 4) has resolved into the
/// slot's next block when the write is queued (Slot::net_processes): the
/// queued write only marks the slot (write marks, transactions) for the
/// update phase, which makes the next block the slot's value.
struct StaticKernelWrite {
    std::uint32_t slot { };
    std::uint32_t offset { };
    std::uint32_t width { };
    std::uint32_t member { };
    std::uint64_t a { };
    std::uint64_t b { };
    std::uint64_t unknown { };
    std::uint32_t kind { };
    std::uint32_t instruction { };
    std::uint64_t weak { };
};
static_assert(sizeof(StaticKernelWrite) == 56U);

/// Shape of a kernel-owned SystemVerilog memory for inline element access
/// (ABI). Generated code sends every access of a memory with `storage` 0, and
/// every write it cannot express as one word write, to the helpers.
struct StaticKernelContainerInfo {
    /// 0: helpers only; 1: one slot per element; 2: one packed slot;
    /// 3: kernel-held elements, two planes of one word each from
    /// packed_offset on; 4: a queue or dynamic array (KOp::dyn), whose
    /// StaticKernelDynamicContainer `elements` points at; 5: a member's
    /// string registers (KOp::str), `elements` pointing at the first
    /// StaticKernelString.
    std::uint32_t storage { };
    /// Storage 2: the packed slot.
    std::uint32_t slot { };
    std::uint64_t count { };
    /// Declared left index and the inclusive index range.
    std::int64_t left { };
    std::int64_t low { };
    std::int64_t high { };
    /// The value of a read with an unknown or out-of-range index.
    std::uint64_t unknown_a { };
    std::uint64_t unknown_b { };
    std::uint32_t element_width { };
    /// Bit 0: two-state elements; bit 1: descending range (left >= right);
    /// bit 2 (storage 1 and 2): blocking writes store in place; bit 3: with
    /// bit 2, no change is announced (silent slots).
    std::uint32_t flags { };
    /// Storage 1: per element, its slot's arena offset and slot index
    /// (storage 4: the StaticKernelDynamicContainer).
    const std::uint32_t* elements { };
    /// Storage 2: the packed slot's arena offset, words per plane and width
    /// (storage 3: the first element's arena offset).
    std::uint32_t packed_offset { };
    std::uint32_t packed_words { };
    std::uint32_t packed_width { };
    std::uint32_t reserved { };
};
static_assert(sizeof(StaticKernelContainerInfo) == 88U);

/// A kernel queue or dynamic array of packed elements of at most 64 bits
/// (ABI; KOp::dyn, StaticKernelContainerInfo storage 4). Element i is the
/// word pair at data[2 * slot], data[2 * slot + 1] (value and unknown
/// planes), slot = (head + i) & (capacity - 1); capacity is 0 or a power of
/// two, and a dynamic array keeps head 0. Generated code reloads `data`
/// after any growth (fsim_sk_dyn_grow), the only runtime call.
struct StaticKernelDynamicContainer {
    std::uint64_t* data { };
    std::uint64_t size { };
    std::uint64_t capacity { };
    std::uint64_t head { };
    /// A bounded queue's largest element count (IEEE 1800-2023 7.10);
    /// otherwise the largest std::uint64_t.
    std::uint64_t maximum { };
    /// The per-container owning-storage budget in elements
    /// (maximum_container_elements of the type): a larger size is the
    /// reference's error.
    std::uint64_t limit { };
    /// The element new[n] adds (initial_packed_element of the type).
    std::uint64_t fill_a { };
    std::uint64_t fill_b { };
    /// The value a pop of an empty queue returns (7.10.2.4, 7.10.2.5).
    std::uint64_t empty_a { };
    std::uint64_t empty_b { };
    std::uint32_t element_width { };
    /// Bit 0: two-state elements; bit 1: a queue; bit 2: an associative
    /// array with integral keys; bit 3: its `default:` is set (fill); bit
    /// 4: its index type is signed.
    std::uint32_t flags { };
    /// An associative array's keys, sorted, paired with the elements
    /// (head 0); each key is its index value as an unsigned 64-bit order
    /// key (a signed index type's value sign extended, its sign bit
    /// flipped).
    std::uint64_t* keys { };
    /// An associative array's index width (IEEE 1800-2023 7.8.4).
    std::uint32_t key_width { };
    /// The wide layout (dynamic_wide_flag): words per plane of an element.
    std::uint32_t element_words { };
    /// A sparse fixed array (bit 5) keeps its stored elements' ordinals in
    /// `keys` and the elements in `data` (head 0) until a write finds at
    /// least `threshold` stored; it then holds the dense bit-plane image
    /// instead (bit 6): `capacity` value words, then as many unknown words,
    /// element i at bit i * element_width (ContainerValue::compact_planes).
    /// `maximum` is its element count.
    std::uint64_t threshold { };
    /// A rank-1 VHDL array with run-time index ranges (bit 11, KOp::shaped;
    /// IEEE 1076-2008 5.3.2.2): its range's left and right bounds, bit 12
    /// set for a descending range. `size` is its element count and `data`
    /// four bit planes of `capacity` words each (value a, value b, 'U' mask,
    /// weak mask; kernel_word::UWord bit by bit), the element at position p
    /// from the left bound at bits (size - 1 - p) * element_width, as the
    /// reference's single payload orders them. Bit 13: the payload is
    /// nine-valued; bit 14: it has a shape (a register's value before its
    /// first creation has none).
    std::int64_t left { };
    std::int64_t right { };
};
static_assert(sizeof(StaticKernelDynamicContainer) == 128U);

// StaticKernelDynamicContainer::flags of a shaped array, which generated
// code reads and writes (KOp::shaped).
/// A rank-1 VHDL array with run-time index ranges (native_shaped_type,
/// KOp::shaped): bit planes, see StaticKernelDynamicContainer::left.
inline constexpr std::uint32_t dynamic_shaped_flag = 2048U;
/// Its range is descending (downto).
inline constexpr std::uint32_t dynamic_shaped_descending_flag = 4096U;
/// Its payload is nine-valued (PackedLogic4::is_logic9), as the reference's
/// operations leave it.
inline constexpr std::uint32_t dynamic_shaped_logic9_flag = 8192U;
/// It has a shape.
inline constexpr std::uint32_t dynamic_shaped_set_flag = 16384U;
/// An associative array with integral keys whose elements are wider than
/// 64 bits or nine-valued (wide_dynamic_type): each element is the image a
/// wide register holds (value Words of element_words chunks, then, with
/// dynamic_wide_masks_flag, their 'U' and weak mask Words), wide_stride
/// words from `data`; fill_a points at the image of the nonexistent-entry
/// (or `default:`) element, owned by the header.
inline constexpr std::uint32_t dynamic_wide_flag = 32768U;
/// The wide layout keeps 'U' and weak masks (nine-valued elements).
inline constexpr std::uint32_t dynamic_wide_masks_flag = 65536U;

/// The round's assignments in program order; generated code appends while
/// count < capacity and calls the effect helper otherwise.
struct StaticKernelWriteQueue {
    StaticKernelWrite* data { };
    std::uint32_t count { };
    std::uint32_t capacity { };
};

inline constexpr std::uint32_t static_kernel_no_fast_notify_value = 0xFFFF'FFFFU;

/// Generated code's view of the concurrent assertion state (task #186;
/// KOp::sva_tick, sva_outcome, sva_sampled_load). Field offsets are part of
/// the ABI (static_asserts in the code generator).
/// The rows KOp::sva_report appends (StaticKernel::sva_report_words_):
/// `count` rows of sva_report_stride words at `words`, room for `capacity`.
struct StaticKernelSvaReports {
    std::int64_t* words { };
    std::uint64_t count { };
    std::uint64_t capacity { };
};

/// The words of one KOp::sva_report row.
inline constexpr std::uint64_t sva_report_member = 0U;
/// The HostRequest's SimIR index, with bit 32 set when a directive block
/// of the member has popped an outcome (the start and fail words are its).
inline constexpr std::uint64_t sva_report_site = 1U;
inline constexpr std::uint64_t sva_report_time = 2U;
inline constexpr std::uint64_t sva_report_delta = 3U;
/// StaticKernel::sva_thread_process_ when the report was made.
inline constexpr std::uint64_t sva_report_thread = 4U;
inline constexpr std::uint64_t sva_report_start = 5U;
inline constexpr std::uint64_t sva_report_fail_line = 6U;
inline constexpr std::uint64_t sva_report_fail_column = 7U;
inline constexpr std::uint64_t sva_report_stride = 8U;
inline constexpr std::uint64_t sva_report_popped = std::uint64_t { 1U } << 32U;

struct StaticKernelSvaTable {
    /// The attempt block base of each bound directive (sva::AttemptStorage
    /// publishes growth here), null until its monitor is bound.
    std::int64_t** blocks { };
    /// Per member, the first entry of its directives in `blocks`.
    const std::uint32_t* member_base { };
    /// Impl::sva_pop_serial: an inline outcome pop increments it and stamps
    /// the block with the result.
    std::int64_t* pop_serial { };
    /// The kernel's arena, which holds its clocked sampled-value histories
    /// (StaticKernel::plan_sampled_state; instructions address ring starts).
    const std::uint64_t* rings { };
    /// The kernel's arena, which holds its Preponed sampled values.
    const std::uint64_t* sampled { };
    /// The current time step, for the $past sample test.
    const std::int64_t* now { };
    /// Per member, the first of its process's assertion control sites
    /// (Impl::assertion_control_base).
    const std::uint32_t* control_base { };
    /// Impl::assertion_controls: the control words (IEEE 1800-2023 20.11)
    /// an assertion control read loads (KOp::sva_sampled_load, aux 8).
    const std::int64_t* controls { };
    /// StaticKernel::history_words_ (KOp::sva_sampled_load, aux 16): word 0
    /// the update cycles begun, then eight words per history (flags, the
    /// time and cycle of the latest event, the time and cycle of the latest
    /// transaction).
    const std::uint64_t* history { };
    /// The delta of `now` (StaticKernel::kernel_delta), for KOp::sva_report.
    const std::uint64_t* delta { };
    /// The running behavioral thread of the member (0 when none, else
    /// (member + 1) << 32 | its process), for KOp::sva_report.
    const std::int64_t* thread_process { };
    /// The rows KOp::sva_report appends.
    StaticKernelSvaReports* reports { };
};

/// The run's code coverage counters as generated code updates them
/// (KOp::coverage; the reference's CodeCoverageCounters): the values, the
/// per-counter enable flags, the counter count (0 while no counter
/// service is configured) and whether every counter is enabled. The kernel
/// refreshes it at each activation (the counters may be reset or switched
/// between activations).
struct StaticKernelCoverageTable {
    std::uint64_t* values { };
    const std::uint8_t* enabled { };
    std::uint64_t count { };
    std::uint64_t all_enabled { };
};

/// A string register as generated code reads and writes it (KOp::str): a
/// layout fsim defines, the same with every standard library. `data` is
/// never null and points at the `size` bytes, followed by a zero byte: in
/// `local` while the string is short (`capacity` then
/// static_kernel_string_local_capacity), else in an allocation of
/// `capacity` + 1 bytes that the owning KernelString frees. Generated code
/// loads data, size and capacity, writes bytes, the size and the
/// terminating zero within the capacity, and grows a string only through
/// `fsim_sk_str_reserve`. No generated code and no kernel admission check
/// depends on the layout of a std::string or std::vector: string variables
/// and plusargs (interpreter storage) are reached through helper calls
/// (`fsim_sk_string_object_load`, `fsim_sk_string_object_store`,
/// `fsim_sk_str_nba`, `fsim_sk_plusarg`). The code generator checks the
/// offsets with static_asserts.
inline constexpr std::uint64_t static_kernel_string_local_bytes = 16U;
inline constexpr std::uint64_t static_kernel_string_local_capacity
    = static_kernel_string_local_bytes - 1U;
struct StaticKernelString {
    char* data;
    std::uint64_t size;
    std::uint64_t capacity;
    char local[static_kernel_string_local_bytes];
};
static_assert(std::is_standard_layout_v<StaticKernelString>);
static_assert(std::is_trivially_copyable_v<StaticKernelString>);
static_assert(sizeof(StaticKernelString) == 40U);

/// The owner of one StaticKernelString (a member's string register): its
/// only member is the header, so an array of them is an array of headers
/// generated code indexes with the header's stride. Copies copy the bytes;
/// a move takes the allocation (a short string's bytes are copied) and
/// leaves the source empty. C++ code reads it as a std::string_view
/// (view()) and assigns it by copy (assign, operator=).
class KernelString {
public:
    KernelString() noexcept { reset(); }
    explicit KernelString(const std::string_view text) : KernelString() { assign(text); }
    KernelString(const KernelString& other) : KernelString() { assign(other.view()); }
    KernelString(KernelString&& other) noexcept : KernelString() { take(other); }
    ~KernelString() { release(); }
    KernelString& operator=(const KernelString& other)
    {
        if (this != &other) {
            assign(other.view());
        }
        return *this;
    }
    KernelString& operator=(KernelString&& other) noexcept
    {
        if (this != &other) {
            release();
            reset();
            take(other);
        }
        return *this;
    }
    KernelString& operator=(const std::string_view text)
    {
        assign(text);
        return *this;
    }

    [[nodiscard]] std::string_view view() const noexcept
    {
        return { header_.data, static_cast<std::size_t>(header_.size) };
    }
    [[nodiscard]] std::string str() const { return std::string { view() }; }
    [[nodiscard]] const char* data() const noexcept { return header_.data; }
    [[nodiscard]] char* data() noexcept { return header_.data; }
    [[nodiscard]] std::size_t size() const noexcept
    {
        return static_cast<std::size_t>(header_.size);
    }
    [[nodiscard]] bool empty() const noexcept { return header_.size == 0U; }
    [[nodiscard]] std::size_t capacity() const noexcept
    {
        return static_cast<std::size_t>(header_.capacity);
    }

    /// The bytes of `text`, which may be this string's own.
    void assign(const std::string_view text)
    {
        const auto count = static_cast<std::uint64_t>(text.size());
        if (count > header_.capacity) {
            // Longer than this string, so not within its bytes.
            auto grown = allocate(count);
            std::memcpy(grown.data, text.data(), text.size());
            release();
            header_.data = grown.data;
            header_.capacity = grown.capacity;
        } else if (count != 0U) {
            std::memmove(header_.data, text.data(), text.size());
        }
        set_size(count);
    }
    /// Appends the bytes of `text`, which may be this string's own.
    void append(const std::string_view text)
    {
        const auto count = static_cast<std::uint64_t>(text.size());
        if (count == 0U) {
            return;
        }
        const auto size = header_.size;
        if (count > max_size() - size) {
            throw std::length_error { "kernel string exceeds its maximum size" };
        }
        if (size + count > header_.capacity) {
            auto grown = allocate(size + count);
            std::memcpy(grown.data, header_.data, static_cast<std::size_t>(size));
            std::memcpy(grown.data + size, text.data(), text.size());
            release();
            header_.data = grown.data;
            header_.capacity = grown.capacity;
        } else {
            std::memmove(header_.data + size, text.data(), text.size());
        }
        set_size(size + count);
    }
    /// Room for `needed` bytes, the bytes kept (fsim_sk_str_reserve).
    void reserve(const std::uint64_t needed)
    {
        if (needed <= header_.capacity) {
            return;
        }
        auto grown = allocate(needed);
        std::memcpy(grown.data, header_.data, static_cast<std::size_t>(header_.size) + 1U);
        release();
        header_.data = grown.data;
        header_.capacity = grown.capacity;
    }
    void clear() noexcept { set_size(0U); }

    /// The header generated code reads and writes.
    [[nodiscard]] StaticKernelString* header() noexcept { return &header_; }
    [[nodiscard]] const StaticKernelString* header() const noexcept { return &header_; }
    /// The owner of a header generated code handed to a helper.
    [[nodiscard]] static KernelString& of(StaticKernelString* header) noexcept
    {
        return *reinterpret_cast<KernelString*>(header);
    }
    [[nodiscard]] static const KernelString& of(const StaticKernelString* header) noexcept
    {
        return *reinterpret_cast<const KernelString*>(header);
    }

    friend bool operator==(const KernelString& left, const KernelString& right) noexcept
    {
        return left.view() == right.view();
    }
    friend bool operator==(const KernelString& left, const std::string_view right) noexcept
    {
        return left.view() == right;
    }

private:
    struct Allocation {
        char* data;
        std::uint64_t capacity;
    };
    [[nodiscard]] static constexpr std::uint64_t max_size() noexcept
    {
        return std::uint64_t { 1 } << 62U;
    }
    /// An allocation for at least `needed` bytes, at least twice the
    /// current capacity (repeated appends take amortized constant time).
    [[nodiscard]] Allocation allocate(const std::uint64_t needed) const
    {
        if (needed > max_size()) {
            throw std::length_error { "kernel string exceeds its maximum size" };
        }
        auto capacity = header_.capacity <= max_size() / 2U ? 2U * header_.capacity : max_size();
        if (capacity < needed) {
            capacity = needed;
        }
        return { new char[static_cast<std::size_t>(capacity) + 1U], capacity };
    }
    void set_size(const std::uint64_t size) noexcept
    {
        header_.size = size;
        header_.data[size] = '\0';
    }
    void reset() noexcept
    {
        header_.data = header_.local;
        header_.size = 0U;
        header_.capacity = static_kernel_string_local_capacity;
        header_.local[0] = '\0';
    }
    void release() noexcept
    {
        if (header_.data != header_.local) {
            delete[] header_.data;
        }
    }
    /// From an empty, short string: `other`'s bytes, `other` left empty.
    void take(KernelString& other) noexcept
    {
        if (other.header_.data == other.header_.local) {
            std::memcpy(header_.local, other.header_.local,
                static_cast<std::size_t>(other.header_.size) + 1U);
            header_.size = other.header_.size;
            other.reset();
            return;
        }
        header_ = other.header_;
        header_.local[0] = '\0';
        other.reset();
    }

    StaticKernelString header_ { };
};
static_assert(std::is_standard_layout_v<KernelString>);
static_assert(sizeof(KernelString) == sizeof(StaticKernelString));

/// Generated code's view of one unit activation. Field offsets are part of
/// the ABI and are checked by static_asserts in the code generator.
/// A shared program's invocation that generated code makes by calling the
/// program member's own compiled code (REPLAN C1 B1, owner OQ-C1-3 "B"):
/// it copies the actuals into the callee's registers, marks the callee
/// active, names the invoking process, and calls the callee's entry on a
/// frame of the callee's own (the caller's environment fields); after a
/// return at `return_at` it copies the results back. Any other end calls
/// `fsim_sk_program_finish`. `state` 0: not planned (the helper plans it),
/// 1: generated code calls the callee, 2: the helper runs every call.
struct StaticKernelProgramSite {
    std::uint32_t state { };
    std::uint32_t member { };
    std::uint32_t return_at { };
    std::uint32_t caller_process { };
    /// The callee unit's entry (read at each call: null until compiled).
    const void* const* entry { };
    kernel_word::Word* registers { };
    const std::uint32_t* bindings { };
    const void* program { };
    void* instance { };
    void* call_stack { };
    void* frame_stack { };
    /// The callee member's subprogram_active and generic_mode flags and its
    /// process (bool and ProcessId fields).
    std::uint8_t* active { };
    const std::uint8_t* generic_mode { };
    std::uint32_t* process { };
    /// `in` (caller, callee) register pairs, then `out` (callee, caller).
    const std::uint32_t* copies { };
    std::uint32_t in { };
    std::uint32_t out { };
    /// The entry the site was planned with: another one in `entry` (the
    /// unit was rebound or compiled again) sends the call to the helper,
    /// which plans the site again.
    const void* planned { };
    /// The table's generation the site was planned in: native units
    /// rebound since send the call to the helper.
    std::uint64_t generation { };
    /// The caller's body the copies' registers are in (a partition's or
    /// fused group's code, another body, takes the helper).
    const void* caller_instance { };
    /// Nonzero: `fsim_sk_program_prepare` sets up the activation's
    /// containers and strings before the actuals are copied.
    std::uint32_t prepare { };
    /// 1: the site passed every check but its callee has no code yet
    /// (planned at its first call; generated code ignores it).
    std::uint32_t reserved { };
    /// Calls generated code made directly (the kernel profile's
    /// `program_calls_direct`).
    std::uint64_t direct_calls { };
    /// A callee whose code is two-state (a program copy specialized on
    /// constant arguments, R7 S7): `live` (register, shadow register or 0)
    /// pairs that must hold known values once the actuals are copied (its
    /// live_at_entry), then `unread` pairs whose marks are cleared before
    /// it runs (ProgramSpecialization::unread), as run_behavioral_code.
    const std::uint32_t* checks { };
    std::uint32_t live { };
    std::uint32_t unread { };
    /// The callee member's registers_known and two_state_off flags (bool
    /// fields); null `registers_known`: the callee's code is not two-state.
    std::uint8_t* registers_known { };
    const std::uint8_t* two_state_off { };
    /// The callee's two-state run count (FastRun::two_state_runs) and the
    /// kernel's two_state_running flag (RunScratch), set while the callee's
    /// two-state code runs.
    std::uint32_t* two_state_runs { };
    std::uint8_t* two_state_running { };
    /// After `checks`' live and unread pairs, the shadow words the copies
    /// cannot carry (as invoke_lean's read_word and write_word), each pair
    /// (shadow register, words: 1 the unknown word, 2 the weak word):
    /// `in_check` caller words that must hold no marks (else the helper
    /// runs the call), `in_zero` callee words cleared with the actuals,
    /// `out_check` callee words that must hold no marks for the results to
    /// copy here (else `fsim_sk_program_finish` takes them), `out_zero`
    /// caller words cleared with the results.
    std::uint32_t in_check { };
    std::uint32_t in_zero { };
    std::uint32_t out_check { };
    std::uint32_t out_zero { };
    /// The callee body's call-stack depth register (CompiledBody::
    /// call_stack_base, 0: none), which a call empties (as
    /// run_program_direct), and the callee member's resident thread
    /// (Member::resident_thread): generated code empties the stack itself
    /// unless a thread's stack is resident in the body, which
    /// `fsim_sk_program_prepare` spills first.
    std::uint32_t call_stack_base { };
    std::uint32_t reserved_call_stack { };
    const std::uint32_t* resident_thread { };
    /// Container actuals passed in and taken back (invoke_lean's
    /// containers_back): `swap_count` (caller container, callee container)
    /// pairs of kernel container ids, both kernel-held dynamic containers of
    /// one type. Generated code swaps their headers before the call and back
    /// after a return; any other end leaves them swapped, and
    /// `fsim_sk_program_finish` copies the formal out as invoke_lean does.
    const std::uint32_t* swaps { };
    std::uint32_t swap_count { };
    std::uint32_t reserved_swaps { };
    /// String actuals and results (invoke_lean's strings_in and
    /// strings_out): `strings_in` (caller string, callee string) header
    /// pairs, then `strings_out` (callee string, caller string) pairs, each a
    /// StaticKernelString address. Generated code empties the callee's
    /// `clear_count` strings from `clear` and copies the actuals in where
    /// the helper's preparation ran, and copies the results back after a
    /// return (growing a target only through `fsim_sk_str_reserve`).
    const std::uint64_t* strings { };
    std::uint32_t strings_in { };
    std::uint32_t strings_out { };
    StaticKernelString* clear { };
    std::uint32_t clear_count { };
    std::uint32_t reserved_strings { };
    /// Wide registers copied whole: `runs_in` runs before the call (caller
    /// to callee), then `runs_out` after it (callee to caller), five words
    /// each: the first register-file pair of each side, the pairs, the
    /// kind, an alias slot. Kind 0 copies one block, 1 clears the target's
    /// pairs (mask chunks the source does not keep), 2 (in) sets the
    /// callee's alias slot (CompiledBody::alias_slots) to the caller pairs'
    /// address instead of copying, 3 (out) copies the formal back only when
    /// its slot was cleared (the callee left native code), then clears it.
    const std::uint32_t* runs { };
    std::uint32_t runs_in { };
    std::uint32_t runs_out { };
};

/// Per member (fewer than `members`), its program-call sites by the call's
/// ordinal KInst::z, or null. The kernel owns it at a fixed address.
struct StaticKernelProgramSiteTable {
    StaticKernelProgramSite* const* rows { };
    std::uint32_t members { };
    std::uint64_t generation { };
};

struct StaticKernelNativeFrame {
    /// Kernel word arena (aval words at a slot's offset, bval after them).
    std::uint64_t* arena { };
    /// Two words per binding: for slots (arena offset, slot index with bit
    /// 31 set when the slot is silent); otherwise (value, 0).
    const std::uint32_t* bindings { };
    void* kernel { };
    /// The unit's canonical template body.
    const void* program { };
    /// Updated by mark instructions.
    std::uint32_t member { };
    std::uint32_t position { };
    /// Nonzero after a helper captured an error; generated code returns it.
    std::uint32_t status { };
    std::uint32_t reserved { };
    /// The unit's instance body (wide registers for generic instructions).
    void* instance { };
    /// VHDL delta mode: the round's assignment queue.
    StaticKernelWriteQueue* writes { };
    /// Indexed by memory binding values.
    const StaticKernelContainerInfo* containers { };
    /// A behavioral thread's suspension: the boundary helper of the
    /// operation it stopped at (`fsim_sk_boundary_<ordinal>`), stored by
    /// native code and called by the thread runner.
    void* boundary { };
    /// Two words per slot: its one whole-slot target partition (or
    /// static_kernel_no_fast_notify) and that target's earliest reader
    /// position. A changed store skips the notify helper where the helper
    /// would do nothing (StaticKernel::schedule_target): the target is the
    /// running partition and its readers come at or after `position`, or
    /// it is already queued. Null where the helper must run (worker lanes,
    /// profiling, committing rounds).
    const std::uint32_t* fast_notify { };
    /// Per partition, nonzero while it is queued.
    const std::uint8_t* partition_queued { };
    /// The partition running this frame's code, or static_kernel_no_fast_notify.
    std::uint32_t running_partition { static_kernel_no_fast_notify_value };
    /// VHDL delta mode: the update round `write_marks` entries compare with.
    std::uint32_t write_round { };
    /// VHDL delta mode, per slot: the last round a write to it was queued.
    /// A queued write that leaves a slot unqueued this round as it is would
    /// be skipped by the commit (StaticKernel::commit_writes), so generated
    /// code does not queue it. Null where writes go elsewhere (worker
    /// lanes, multi-threaded kernels).
    std::uint32_t* write_marks { };
    /// Nonzero once a library has bound the attempt-start reports of the
    /// concurrent assertion evaluators (Impl::assertion_starts_bound, IEEE
    /// 1800-2023 39.4.2): a KOp::generic instruction with aux 2 (a
    /// Display::inert) calls its helper only then. Set from the kernel at each
    /// activation, so binding takes effect at any time in the run.
    std::uint32_t assertion_starts { };
    /// Nonzero while a library or $assertoff holds an attempt filter
    /// (Impl::fork_spawn_filter): the generated tick asks the host whether a
    /// new attempt may start (fsim_sk_sva_filter; IEEE 1800-2023 20.12).
    std::uint32_t assertion_filter { };
    /// The concurrent assertion tables (null in a kernel without any).
    const StaticKernelSvaTable* sva { };
    /// The running body's growable call stack (NativeCallStack of the
    /// instance body); null for a body that makes no runtime-stack calls.
    void* call_stack { };
    /// The same body's growable frame stack (CompiledBody::frame_entries).
    void* frame_stack { };
    /// Per member, nonzero while the debug interface forces or watches one
    /// of its VHDL variables: a variable store (CompiledBody::variable_stores)
    /// then calls `fsim_sk_variable_store`. Null while it watches none.
    const std::uint8_t* variable_hooks { };
    /// While an observer watches a signal (StaticKernel::watch_writes_):
    /// the kernel's flag, nonzero while a completed write of an output has
    /// not reached the host. Generated code tests it where a statement
    /// begins (CompiledBody::statement_starts) and then calls
    /// `fsim_sk_flush_writes`, so each statement's write is its own value
    /// change. Null while nothing is watched.
    const std::uint8_t* watch_writes { };
    /// Per member, the random stream KOp::random draws from
    /// (StaticKernel::random_state_table): its process's, or the running
    /// fork child's own (IEEE 1800-2023 18.14).
    std::uint64_t* const* random_states { };
    /// The system seed $random draws from (Impl::system_random_seed).
    std::int32_t* system_random_seed { };
    /// $reset_count and $reset_value (Impl::reset_count_result,
    /// reset_value_result).
    const std::int32_t* reset_count { };
    const std::int32_t* reset_value { };
    /// The code coverage counters (StaticKernel::coverage_table_).
    const StaticKernelCoverageTable* coverage { };
    /// The kernel's program-call sites (REPLAN C1 B1), or null where every
    /// invocation takes `fsim_sk_program_call` (worker lanes,
    /// verification, debug and trace).
    const StaticKernelProgramSiteTable* program_sites { };
};
inline constexpr std::uint32_t static_kernel_no_fast_notify = static_kernel_no_fast_notify_value;

/// A helper for one kind of template instruction: it executes instruction
/// `at` on the given operand words (the registers named by its x, y and z
/// fields) and writes the result word pair to `out`.
using StaticKernelInstructionHelper = void (*)(StaticKernelNativeFrame*,
    std::uint32_t at, std::uint64_t xa, std::uint64_t xb, std::uint64_t ya,
    std::uint64_t yb, std::uint64_t za, std::uint64_t zb, std::uint64_t* out);

/// Runtime helpers called by generated code. `evaluate_ops[op]` evaluates an
/// instruction of kind `op` that generated code does not inline;
/// `effect_ops[op]` executes a store, memory or host access instruction of
/// kind `op` the same way (generated code calls `fsim_sk_evaluate_<op>` and
/// `fsim_sk_effect_<op>`: no helper dispatches over instruction kinds).
/// `notify` reports that an inline store changed a non-silent slot. `fail`
/// records the reference error for instruction `at` with the given reason
/// code.
struct StaticKernelNativeHelpers {
    std::array<StaticKernelInstructionHelper,
        static_kernel_detail::kernel_op_count> evaluate_ops { };
    std::array<StaticKernelInstructionHelper,
        static_kernel_detail::kernel_op_count> effect_ops { };
    void (*notify)(StaticKernelNativeFrame*, std::uint32_t slot,
        std::uint64_t changed) { };
    /// `notify` for a field of a wide slot: `changed` is relative to bit
    /// `field_offset`.
    void (*notify_field)(StaticKernelNativeFrame*, std::uint32_t slot,
        std::uint64_t changed, std::uint32_t field_offset) { };
    void (*fail)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint32_t reason) { };
    /// A gated mark of a dissolved partition (`fsim_sk_member_due`):
    /// nonzero when the member at this position runs in the pass.
    std::uint32_t (*member_due)(StaticKernelNativeFrame*, std::uint32_t position) { };
    /// A store of VHDL variable `reg` of the frame's member while the debug
    /// interface hooks its variables (`fsim_sk_variable_store`): restores
    /// the forced bits in the caller's registers and reports the change;
    /// nonzero when the register now holds unknown bits.
    std::uint32_t (*variable_store)(StaticKernelNativeFrame*,
        kernel_word::Word* registers, std::uint32_t reg) { };
    /// Hands the completed writes of watched outputs to the host
    /// (`fsim_sk_flush_writes`; StaticKernelNativeFrame::watch_writes).
    void (*flush_writes)(StaticKernelNativeFrame*) { };
    /// After a write of kernel dynamic object `container`
    /// (`fsim_sk_container_publish`; CompiledBody::container_publishes): an
    /// observed object's value reaches the host and its observers.
    void (*container_publish)(StaticKernelNativeFrame*, std::uint32_t container) { };
    /// Executes a generic instruction against the caller's registers, one
    /// helper per operation kind (the instruction's `sub`; generated code
    /// calls `fsim_sk_generic_<sub>`).
    std::array<void (*)(StaticKernelNativeFrame*, kernel_word::Word* registers,
                   std::uint32_t at),
        256> generic_ops { };
    /// `fsim_sk_program_call`: a shared program's invocation (KOp::generic
    /// aux generic_program_call, REPLAN R7 S5) of instruction `at`: runs the
    /// program's compiled code with the caller's actuals.
    void (*program_call)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// `fsim_sk_program_finish`: the invocation at `at` whose callee code
    /// (StaticKernelProgramSite) ended other than at its return, with
    /// `status` and the callee's frame: finishes it as the helper's
    /// activation would (a deoptimization, an error, a halt).
    /// `fsim_sk_program_prepare`: the activation set-up of the planned site
    /// of instruction `at` (its containers and strings); nonzero when it
    /// failed (the frame's status says how).
    std::uint32_t (*program_prepare)(StaticKernelNativeFrame*, std::uint32_t at) { };
    void (*program_finish)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at, StaticKernelNativeFrame* callee, std::uint32_t status) { };
    /// An interconnect delay write (`fsim_sk_net_delay`, KOp::net_delay):
    /// instruction `at` against the caller's registers.
    void (*net_delay)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// E2 K1: the dedicated instructions' helpers (`fsim_sk_vital_delay`,
    /// `fsim_sk_vital_check`, `fsim_sk_vital_memory`,
    /// `fsim_sk_host_attribute`; KOp::vital_delay, vital_check, vital_memory,
    /// host_attribute): instruction `at` against the caller's registers.
    void (*vital_delay)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    void (*vital_check)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    void (*vital_memory)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    void (*host_attribute)(StaticKernelNativeFrame*,
        kernel_word::Word* registers, std::uint32_t at) { };
    /// `fsim_sk_shaped`: KOp::shaped (a VHDL array with run-time index
    /// ranges held as bit planes, REPLAN R7 S1) of instruction `at` against
    /// the caller's registers (StaticKernel::execute_shaped).
    void (*shaped)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// `fsim_sk_shaped_create`: an inline KOp::shaped create of instruction
    /// `at` (its registers read by generated code): `array` takes the range
    /// `left` to/downto `right` (mode bit 0: descending), every element the
    /// filler's planes (a, b, 'U' mask, weak mask; mode bit 1: nine-valued).
    /// Nonzero when the frame's status now holds a deoptimization (the
    /// reference runs the operation).
    std::uint32_t (*shaped_create)(StaticKernelNativeFrame*, std::uint32_t at,
        StaticKernelDynamicContainer* array, std::int64_t left, std::int64_t right,
        std::uint64_t mode, std::uint64_t a, std::uint64_t b, std::uint64_t unknown,
        std::uint64_t weak) { };
    /// `fsim_sk_shaped_copy`: an inline KOp::shaped copy of `source` into
    /// `target`; nonzero as shaped_create.
    std::uint32_t (*shaped_copy)(StaticKernelNativeFrame*, std::uint32_t at,
        StaticKernelDynamicContainer* target, const StaticKernelDynamicContainer* source) { };
    /// `fsim_sk_vhdl_assert`: KOp::vhdl_assert (a STD.ENV assertion control
    /// or query) of instruction `at` against the caller's registers.
    void (*vhdl_assert)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// A concurrent assertion's clock tick (`fsim_sk_sva_tick`,
    /// KOp::sva_tick): instruction `at` against the caller's registers.
    void (*sva_tick)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// Binds the directive of instruction `at` to its table entry and
    /// returns its block base (`fsim_sk_sva_bind`, KOp::sva_outcome on a
    /// null entry); null when no monitor exists yet.
    std::int64_t* (*sva_bind)(StaticKernelNativeFrame*, std::uint32_t at) { };
    /// The generated attempt automaton's host calls (KOp::sva_tick with a
    /// plan): `fsim_sk_sva_ensure` creates and binds the monitor and returns
    /// its block base, `fsim_sk_sva_grow` grows block region `region` to hold
    /// `needed` rows or words, `fsim_sk_sva_post` runs the attempt-start and
    /// step reports of a tick, `fsim_sk_sva_filter` asks the attempt filter
    /// whether a new attempt may start, `fsim_sk_sva_check` is the
    /// differential check (FSIM_KERNEL_SVA_CHECK).
    std::int64_t* (*sva_ensure)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    void (*sva_grow)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint32_t region, std::uint64_t needed) { };
    void (*sva_post)(StaticKernelNativeFrame*, std::uint32_t at) { };
    std::uint32_t (*sva_filter)(StaticKernelNativeFrame*, std::uint32_t at) { };
    void (*sva_check)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at, std::uint32_t phase) { };
    /// `fsim_sk_sva_verify`: FSIM_KERNEL_VERIFY records the tick just made.
    void (*sva_verify)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// `fsim_sk_sva_verify_outcome`: FSIM_KERNEL_VERIFY records an outcome pop
    /// (the code).
    void (*sva_verify_outcome)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t value) { };
    /// `fsim_sk_sva_report_grow`: room for one more KOp::sva_report row
    /// (StaticKernelSvaReports, which generated code reloads after it).
    void (*sva_report_grow)(StaticKernelNativeFrame*) { };
    /// `fsim_sk_dyn_grow`: capacity for `needed` elements in the queue or
    /// dynamic array (KOp::dyn), which generated code reloads after it;
    /// nonzero when the frame's status now holds the reference's error.
    std::uint32_t (*dyn_grow)(StaticKernelNativeFrame*, std::uint32_t at,
        StaticKernelDynamicContainer* container, std::uint64_t needed) { };
    /// `fsim_sk_dyn_warn`: the warning of a completed KOp::dyn, `reason`
    /// dyn_fail_first plus a DynFailure that dyn_warning holds.
    void (*dyn_warn)(StaticKernelNativeFrame*, std::uint32_t at, std::uint32_t reason) { };
    /// `fsim_sk_dyn_reshape`: the sparse array `target` takes the layout
    /// and capacity of `source` (a whole copy's storage; the elements are
    /// copied by generated code). Nonzero when the memory is not available
    /// (the failure is reported).
    std::uint32_t (*dyn_reshape)(StaticKernelNativeFrame*, std::uint32_t at,
        StaticKernelDynamicContainer* target,
        const StaticKernelDynamicContainer* source) { };
    /// `fsim_sk_str_reserve`: capacity for `needed` bytes in the string
    /// register `target`, its bytes kept; nonzero when the memory is not
    /// available (the failure is reported).
    std::uint32_t (*str_reserve)(StaticKernelNativeFrame*, std::uint32_t at,
        StaticKernelString* target, std::uint64_t needed) { };
    /// `fsim_sk_str_nba`: a nonblocking write of string variable `object`
    /// with the string register `source`, queued among the member's
    /// nonblocking updates.
    void (*str_nba)(StaticKernelNativeFrame*, std::uint32_t at, std::uint64_t object,
        const StaticKernelString* source) { };
    /// `fsim_sk_string_object_load`: the string register `target` = string
    /// variable `object` (IEEE 1800-2023 6.16; the variable, or an element
    /// of a fixed string array, is interpreter storage); nonzero when the
    /// frame's status now holds the failure.
    std::uint32_t (*string_object_load)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t object, StaticKernelString* target) { };
    /// `fsim_sk_string_object_store`: a blocking write of string variable
    /// `object` with the string register `source` (a string variable has no
    /// events: the value is stored, as the reference's WriteStringObject
    /// does); nonzero when the frame's status now holds the failure.
    std::uint32_t (*string_object_store)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t object, const StaticKernelString* source) { };
    /// `fsim_sk_plusarg`: $test$plusargs of the string register `query` over
    /// the run's plusargs (IEEE 1800-2023 21.6; the reference's
    /// select_plusarg); with `selected` not null, the matched plusarg
    /// without its leading `+` (empty when none matched) goes to that string
    /// register.
    /// Returns 1 when a plusarg matched, 0 when none did, and 2 when the
    /// frame's status now holds a failure.
    std::uint64_t (*plusarg)(StaticKernelNativeFrame*, std::uint32_t at,
        const StaticKernelString* query, StaticKernelString* selected) { };
    /// `fsim_sk_dyn_text_reserve`: room for `needed` bytes in the text slot
    /// at `slot` (a string element of a kernel container), its bytes kept;
    /// nonzero when the memory is not available (the failure is reported).
    std::uint32_t (*dyn_text_reserve)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t* slot, std::uint64_t needed) { };
    /// `fsim_sk_dyn_scratch`: the running thread's scratch block of at
    /// least `words` words for one whole-array operation (a sort's merge
    /// buffers, a locator's copy of its source); null when the memory is
    /// not available (the failure is reported).
    std::uint64_t* (*dyn_scratch)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t words) { };
    /// `fsim_sk_dyn_stream_wide`: reports a bit stream of `bits` bits that
    /// does not fit its `width`-bit target (the reference's message names
    /// both); the run fails.
    void (*dyn_stream_wide)(StaticKernelNativeFrame*, std::uint32_t at, std::uint64_t bits,
        std::uint64_t width) { };
    /// `fsim_sk_scalar_fail`: reports a KOp::scalar failure, the reference's
    /// error code (low 32 bits; the instruction's sub above them) of the
    /// instruction with imm_a `fields`; the run fails.
    void (*scalar_fail)(StaticKernelNativeFrame*, std::uint32_t at, std::uint64_t error,
        std::uint64_t fields) { };
    /// `fsim_sk_coverage_record`: one update of `counter` by the reference
    /// (CodeCoverageCounters::record) where generated code does not make it
    /// (a saturated counter, which reports its first overflow, or a counter
    /// service that is missing or does not hold the counter, which fails
    /// the run at operation `position`).
    void (*coverage_record)(StaticKernelNativeFrame*, std::uint32_t position,
        std::uint64_t counter) { };
    /// `fsim_sk_str_method`: KOp::str method at instruction `at` by the
    /// reference's execute_string_method (a pure fsim routine): the
    /// operator word `operation` (imm_a) and `flags`, the strings `source`
    /// and `argument` (null when unused), the integer words (first_a,
    /// first_b) and (second_a, second_b), a string result to `destination`
    /// (null when none). Returns the 64-bit result. An error fails the run.
    std::uint64_t (*str_method)(StaticKernelNativeFrame*, std::uint32_t at,
        std::uint64_t operation, std::uint32_t flags, StaticKernelString* source,
        const StaticKernelString* argument, std::uint64_t first_a, std::uint64_t first_b,
        std::uint64_t second_a, std::uint64_t second_b, StaticKernelString* destination) { };
    /// `fsim_sk_str_radix`: KOp::str radix, the string `destination` =
    /// TO_HSTRING or TO_OSTRING of the string `source` (flags: imm_a), by
    /// the reference's vhdl_logic9_radix_string (a pure fsim routine). An
    /// error (an allocation failure) fails the run.
    void (*str_radix)(StaticKernelNativeFrame*, StaticKernelString* destination,
        const StaticKernelString* source, std::uint32_t flags) { };
    /// `fsim_sk_str_format`: KOp::str format at instruction `at` by the
    /// reference formatter (execute_string_format, a pure fsim routine):
    /// appends to the string `destination` the format record at `record`
    /// applied to the value of `bits` bits (`value`: the word, its 'U' mask
    /// and its weak mask; or, when `registers` is not null, the chunked
    /// storage `entry` of that register file; none when bits is 0) or to the
    /// string `argument`, with the field width `field` (word, 'U' mask, weak
    /// mask) of `field_bits` bits. An error fails the run.
    void (*str_format)(StaticKernelNativeFrame*, std::uint32_t at, const std::uint64_t* record,
        StaticKernelString* destination, const std::uint64_t* value, const void* registers,
        std::uint32_t entry, std::uint32_t bits, const StaticKernelString* argument,
        const std::uint64_t* field, std::uint32_t field_bits) { };
    /// Wide-register instructions by kind (`fsim_sk_wide_<op>`): instruction
    /// `at` with the caller's register file, where wide values live, and the
    /// narrow operand words x, y and z; `out` receives a narrow result and
    /// its 'U' mask, as for `evaluate_ops`.
    std::array<void (*)(StaticKernelNativeFrame*, kernel_word::Word* registers,
                   std::uint32_t at, std::uint64_t xa, std::uint64_t xb,
                   std::uint64_t ya, std::uint64_t yb, std::uint64_t za,
                   std::uint64_t zb, std::uint64_t* out),
        static_kernel_detail::kernel_op_count> wide_ops { };
    /// Operation tier: runs operation `pc` of the frame's member and returns
    /// the next position, one helper per operation kind
    /// (`fsim_sk_step_<ordinal>`; threads `fsim_sk_thread_step_<ordinal>`;
    /// processes `fsim_sk_hosted_step_<ordinal>`).
    std::array<std::uint32_t (*)(StaticKernelNativeFrame*, std::uint32_t pc), 256>
        step_ops { };
    std::array<std::uint32_t (*)(StaticKernelNativeFrame*, std::uint32_t pc), 256>
        thread_step_ops { };
    /// Hosted tier (`fsim_sk_hosted_step_<ordinal>`): the frame's instance is
    /// the process the step runs.
    std::array<std::uint32_t (*)(StaticKernelNativeFrame*, std::uint32_t pc), 256>
        hosted_step_ops { };
    /// A thread suspension's boundary by operation kind
    /// (`fsim_sk_boundary_<ordinal>`; StaticKernelNativeFrame::boundary):
    /// (kernel, thread, pc) -> StaticKernel::Boundary.
    std::array<std::uint32_t (*)(void* kernel, std::uint32_t thread, std::uint32_t pc),
        256>
        boundary_ops { };
    // E2 K2
    /// KOp::file by FileOp (`fsim_sk_file_<name>`, file_op_names): the
    /// file operation of instruction `at` on the caller's register file,
    /// one helper per operation (StaticKernel::native_file). A failure sets
    /// the frame's status (1 an error, 2 a deoptimization, 4 two-state code
    /// continues in its full code after the instruction).
    std::array<void (*)(StaticKernelNativeFrame*, kernel_word::Word* registers,
                   std::uint32_t at),
        static_kernel_detail::file_op_count>
        file_ops { };
    /// `fsim_sk_string_report`: KOp::string_report of instruction `at`
    /// (StaticKernel::native_string_report), statuses as for file_ops.
    void (*string_report)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// `fsim_sk_report`: KOp::string_report sub string_report_constant (a
    /// report statement, Report) of instruction `at`
    /// (StaticKernel::native_report), statuses as for file_ops.
    void (*report)(StaticKernelNativeFrame*, kernel_word::Word* registers,
        std::uint32_t at) { };
    /// `fsim_sk_dyn_erase`: a wide associative array's delete of key slot
    /// `at` whose front gap has no room left (a new allocation or one move
    /// back to its start: once per `capacity` deletes); generated code
    /// reloads the header after it.
    void (*dyn_erase)(StaticKernelNativeFrame*, StaticKernelDynamicContainer* container,
        std::uint64_t at) { };
};
// `evaluate` writes three words: the result pair and, for 'U'-aware
// instructions, the result's 'U' mask.

/// `reserved` at the entry of a VHDL process's first run: its code starts at
/// operation 0 (the process prologue) instead of the activation entry.
inline constexpr std::uint32_t static_kernel_prologue_entry = 0xfffffffeU;

enum class StaticKernelNativeFailure : std::uint32_t {
    unknown_branch = 1U,
    /// A tracked operand holds 'U': the reference evaluator takes over.
    deoptimize = 2U,
};

using StaticKernelNativeEntry = std::uint32_t (*)(
    StaticKernelNativeFrame*, kernel_word::Word* registers);

struct StaticKernelTemplate {
    const static_kernel_detail::CompiledBody* body { };
    /// 0 cold (fast instruction selection), 1 warm (IR clean-up and full
    /// instruction selection, unoptimized backend), 2 hot (the optimizing
    /// backend): heavy templates get more, and partitions, whose code runs
    /// on every input change, the most.
    std::uint8_t tier { };
    /// Some instance is a VHDL member: deoptimization resumes on the
    /// reference evaluator from the register file, so every register write
    /// must reach it.
    bool vhdl { };
    /// VHDL template compiled for known values only: every register's X
    /// plane and 'U' mask must be zero when it starts (the kernel runs it
    /// only then). An instruction whose result has X or 'U' bits stores
    /// them and returns 1 with frame status 4 and the next instruction in
    /// `reserved`; the full code continues there.
    bool two_state { };
    /// Two-state code appends the instructions it may continue at; the full
    /// code of the same template accepts them as entries (in `reserved`).
    std::vector<std::uint32_t>* resume_points { };
    /// The registers code outside a run may read after it ends, sorted: the
    /// results an invocation of a program member copies back (its out
    /// copies and windows, IEEE 1076-2008 4.2.2.2), and a process member's
    /// variables, which persist between its activations (IEEE 1076-2008
    /// 10.5.2, 14.7.4; a VHPI program reads them, IEEE 1076-2019 22.5.2).
    /// Two-state code keeps the other registers it writes before reading
    /// them in each run on its own stack (run-local registers, closure item
    /// 2); null: not known, every register stays in the register file.
    const std::vector<std::uint32_t>* post_run_reads { };
    /// Code for an observed member: the write flushes before each statement
    /// (CompiledBody::statement_starts, `fsim_sk_flush_writes`) and the VHDL
    /// variable-store reports (CompiledBody::variable_stores,
    /// `fsim_sk_variable_store`). A kernel compiles its templates without
    /// them and recompiles a unit with them when an observer first watches
    /// a slot it writes or hooks a variable of its member
    /// (StaticKernel::observe_units).
    bool observer_hooks { };
};

/// How a code generator used the code built ahead of time (elaborate --aot):
/// the counts a simulation reports as its native cache statistics. A run whose
/// kernel finds the index of an ahead-of-time build looks every template and
/// attempt automaton up in it: a hit loads its code, a miss compiles it. A
/// run without such an index compiles its kernel in memory and looks nothing
/// up.
struct StaticKernelCodegenCacheStatistics {
    std::uint64_t hits { };
    std::uint64_t misses { };
    /// Templates and automata an ahead-of-time build stored.
    std::uint64_t stores { };
    /// Indexes that did not parse (the build's code is not used).
    std::uint64_t rejected_entries { };
    std::uint64_t load_failures { };
    std::uint64_t store_failures { };
    /// Corrupt entries a load erased (FSIM-CACHE-0002); a subset of
    /// load_failures, which also counts objects or symbols that do not link.
    std::uint64_t discarded_entries { };
};

/// Every symbol generated static-kernel code may import, with its address in
/// this process: the runtime helpers `helpers` holds (by their `fsim_sk_`
/// names), the math library, memcpy and fegetround (and ___chkstk_ms under
/// MinGW). The code generator defines them for its linker; cached objects
/// linked without the generator resolve the same names.
void enumerate_static_kernel_imports(const StaticKernelNativeHelpers& helpers,
    void (*add)(void* context, const char* name, const void* address),
    void* context);

class StaticKernelCodegen {
public:
    virtual ~StaticKernelCodegen() = default;
    [[nodiscard]] virtual StaticKernelCodegenCacheStatistics
    cache_statistics() const noexcept
    {
        return { };
    }
    /// One entry per template; null entries stay on the interpreter tier.
    [[nodiscard]] virtual std::vector<StaticKernelNativeEntry> compile(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers) = 0;
    /// compile on `jobs` threads (0: one per hardware thread) instead of
    /// the codegen's own count; the code does not depend on the split.
    [[nodiscard]] virtual std::vector<StaticKernelNativeEntry> compile_on(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, std::uint32_t jobs)
    {
        (void)jobs;
        return compile(templates, helpers);
    }
    /// Entries of templates whose code is already built (ahead of time),
    /// without compiling any; null for the others. A two-state template's
    /// resume points are restored with its code.
    [[nodiscard]] virtual std::vector<StaticKernelNativeEntry> available(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers&)
    {
        return std::vector<StaticKernelNativeEntry>(templates.size(), nullptr);
    }
    /// Ahead-of-time build (elaborate --aot): every template, including
    /// lazy and full-code templates, is compiled now and kept for later
    /// runs (available).
    /// The templates of an `available` answered without this generator
    /// from `manifest` (the warm manifest it stored): later compilations
    /// keep the manifest current for them.
    virtual void adopt_warm_manifest(
        std::span<const StaticKernelTemplate> /*templates*/,
        std::string_view /*manifest*/)
    {
    }
    [[nodiscard]] virtual bool ahead_of_time() const noexcept
    {
        return false;
    }
    /// Starts loading the generator module on a thread when the caller
    /// expects a compile (a first run, Q-C4-4 step 2); join_preload waits
    /// for it (before an exit without teardown). Both do nothing by default.
    virtual void preload() { }
    virtual void join_preload() noexcept { }
    /// compile, appending the generator's profile lines (FSIM_PROFILE_PHASES)
    /// to `report` instead of writing them: the background compiler hands
    /// them to the kernel's thread, which writes them whole between its own
    /// lines (a line written from two threads at once splits).
    [[nodiscard]] virtual std::vector<StaticKernelNativeEntry> compile_reporting(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, std::string& report)
    {
        (void)report;
        return compile(templates, helpers);
    }
};

} // namespace fsim::runtime::simir
