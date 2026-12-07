// SPDX-License-Identifier: Apache-2.0
#pragma once

// The integer identities of SimIR registers, objects, signals, processes and
// instructions, for headers that name them without needing the IR itself.

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <type_traits>
#include <vector>

namespace fsim::runtime::simir {

using RegisterId = std::uint32_t;
using StringRegisterId = std::uint32_t;
using StringObjectId = std::uint32_t;
using ContainerRegisterId = std::uint32_t;
using ContainerObjectId = std::uint32_t;
using FileHandle = std::uint32_t;
using SignalId = std::uint32_t;
using ProcessId = std::uint32_t;
using InstructionIndex = std::uint32_t;
using SubprogramId = std::uint32_t;

/// A body-local signal slot of a contextual body (REPLAN R3): the signal an
/// activation binds to it is the slot's entry in that activation's binding.
struct SignalSlot {
    std::uint32_t index { };

    friend constexpr bool operator==(SignalSlot, SignalSlot) = default;
    friend constexpr auto operator<=>(SignalSlot, SignalSlot) = default;
};

/// An operation's slot that reached a consumer without a binding: a
/// consumer that is not binding-aware read a contextual body (fatal).
[[noreturn]] void signal_slot_unresolved(SignalSlot slot);

/// The signal operand of an operation: a design signal, or a slot of a
/// contextual body (REPLAN R3). A design signal converts to a direct operand
/// (that direction cannot misread a slot); nothing converts an operand back:
/// a consumer takes the design signal by `id()` (fatal on a slot) or resolves
/// a slot through the activation's binding, so a consumer that is not
/// binding-aware fails to build or stops, never reads slot N as signal N.
//
/// One 32-bit word, the size of a SignalId (operation records do not grow):
/// the top bit tags a slot. A design signal number is below 2^31 (a design
/// that large cannot be held); an all-ones table sentinel that reached an
/// operand reads as a slot, which `id()` stops on.
class SignalRef {
public:
    enum class Kind : std::uint8_t { direct, slot };

    constexpr SignalRef() noexcept = default;

    /// A design signal as a direct operand. The only way to make one from a
    /// SignalId (no implicit conversion, owner 12-06): every producer states
    /// that it names a design signal, never a slot.
    [[nodiscard]] static constexpr SignalRef direct(const SignalId signal) noexcept
    {
        SignalRef ref;
        ref.value_ = signal;
        return ref;
    }

    [[nodiscard]] static constexpr SignalRef slot(const SignalSlot slot) noexcept
    {
        SignalRef ref;
        ref.value_ = slot.index | slot_bit;
        return ref;
    }

    [[nodiscard]] constexpr Kind kind() const noexcept
    {
        return is_slot() ? Kind::slot : Kind::direct;
    }
    [[nodiscard]] constexpr bool is_slot() const noexcept
    {
        return (value_ & slot_bit) != 0U;
    }

    /// The design signal of a direct operand.
    [[nodiscard]] constexpr SignalId id() const
    {
        if (is_slot()) [[unlikely]] {
            signal_slot_unresolved(slot_index());
        }
        return value_;
    }

    /// The tagged word (keys, hashes): equal words denote equal operands.
    [[nodiscard]] constexpr std::uint32_t word() const noexcept
    {
        return value_;
    }
    /// The operand a word() denotes (a key's value read back).
    [[nodiscard]] static constexpr SignalRef from_word(
        const std::uint32_t word) noexcept
    {
        SignalRef ref;
        ref.value_ = word;
        return ref;
    }

    /// The slot of a contextual body's operand.
    [[nodiscard]] constexpr SignalSlot slot_index() const noexcept
    {
        return SignalSlot { value_ & ~slot_bit };
    }

    friend constexpr bool operator==(SignalRef, SignalRef) = default;
    friend constexpr auto operator<=>(SignalRef, SignalRef) = default;
    // An operand compared with a design signal says how (`id()`, or the
    // activation's binding): a converted comparison would silently find a
    // slot unequal to every signal.
    template <typename Signal>
        requires std::same_as<Signal, SignalId>
    friend bool operator==(SignalRef, Signal) = delete;
    template <typename Signal>
        requires std::same_as<Signal, SignalId>
    friend auto operator<=>(SignalRef, Signal) = delete;

    // The codecs store the tagged word: a design signal has the wire form of
    // a SignalId, a slot (a contextual program's operand) its tag bit.
    friend auto archive_fields(const SignalRef& ref)
    {
        return std::tie(ref.value_);
    }
    friend auto archive_fields(SignalRef& ref)
    {
        return std::tie(ref.value_);
    }

private:
    static constexpr std::uint32_t slot_bit = 0x8000'0000U;

    SignalId value_ { };
};
static_assert(sizeof(SignalRef) == sizeof(SignalId));

/// A body-local container-object slot of a contextual body (REPLAN R4): the
/// design container object an activation binds to it is the slot's entry in
/// that activation's binding (the private variables of the protected object
/// a method program runs on, IEEE 1076-2008 5.6.2).
struct ContainerSlot {
    std::uint32_t index { };

    friend constexpr bool operator==(ContainerSlot, ContainerSlot) = default;
    friend constexpr auto operator<=>(ContainerSlot, ContainerSlot) = default;
};

/// An operation's container slot that reached a consumer without a binding
/// (fatal), as signal_slot_unresolved.
[[noreturn]] void container_slot_unresolved(ContainerSlot slot);

/// The container-object operand of an operation: a design container object,
/// or a slot of a contextual body (REPLAN R4), in one 32-bit word with the
/// top bit tagging a slot, as SignalRef. A design object converts to a
/// direct operand only through direct(); a consumer takes it by `id()`
/// (fatal on a slot) or resolves a slot through the activation's binding.
class ContainerRef {
public:
    constexpr ContainerRef() noexcept = default;

    [[nodiscard]] static constexpr ContainerRef direct(
        const ContainerObjectId object) noexcept
    {
        ContainerRef ref;
        ref.value_ = object;
        return ref;
    }
    [[nodiscard]] static constexpr ContainerRef slot(
        const ContainerSlot slot) noexcept
    {
        ContainerRef ref;
        ref.value_ = slot.index | slot_bit;
        return ref;
    }
    [[nodiscard]] constexpr bool is_slot() const noexcept
    {
        return (value_ & slot_bit) != 0U;
    }
    [[nodiscard]] constexpr ContainerObjectId id() const
    {
        if (is_slot()) [[unlikely]] {
            container_slot_unresolved(slot_index());
        }
        return value_;
    }
    [[nodiscard]] constexpr std::uint32_t word() const noexcept
    {
        return value_;
    }
    [[nodiscard]] static constexpr ContainerRef from_word(
        const std::uint32_t word) noexcept
    {
        ContainerRef ref;
        ref.value_ = word;
        return ref;
    }
    [[nodiscard]] constexpr ContainerSlot slot_index() const noexcept
    {
        return ContainerSlot { value_ & ~slot_bit };
    }

    friend constexpr bool operator==(ContainerRef, ContainerRef) = default;
    friend constexpr auto operator<=>(ContainerRef, ContainerRef) = default;
    template <std::integral Object>
    friend bool operator==(ContainerRef, Object) = delete;
    template <std::integral Object>
    friend auto operator<=>(ContainerRef, Object) = delete;

    friend auto archive_fields(const ContainerRef& ref)
    {
        return std::tie(ref.value_);
    }
    friend auto archive_fields(ContainerRef& ref)
    {
        return std::tie(ref.value_);
    }

private:
    static constexpr std::uint32_t slot_bit = 0x8000'0000U;
    std::uint32_t value_ { };
};
static_assert(sizeof(ContainerRef) == sizeof(ContainerObjectId));

/// The design object a container operand names directly; none for a slot (a
/// contextual body's operand, bound per activation). The overload for a plain
/// object lets a visitor over every object-writing operation use one form.
[[nodiscard]] constexpr std::optional<ContainerObjectId> direct_object(
    const ContainerRef ref) noexcept
{
    if (ref.is_slot()) {
        return std::nullopt;
    }
    return ref.word();
}
[[nodiscard]] constexpr std::optional<ContainerObjectId> direct_object(
    const ContainerObjectId object) noexcept
{
    return object;
}

/// The design object of a direct container operand (fatal on a slot: a
/// consumer that admits no contextual body), with the plain-object overload
/// as direct_object.
[[nodiscard]] constexpr ContainerObjectId design_object(const ContainerRef ref)
{
    return ref.id();
}
[[nodiscard]] constexpr ContainerObjectId design_object(
    const ContainerObjectId object) noexcept
{
    return object;
}

/// The design object of a container operand for a plan made before any
/// binding: a slot (REPLAN R4) names no one object, so it is an id past every
/// design object, which a plan treats as an object the kernel does not hold.
[[nodiscard]] constexpr ContainerObjectId planned_object(
    const ContainerRef ref) noexcept
{
    return ref.is_slot() ? std::numeric_limits<ContainerObjectId>::max()
                         : ref.word();
}
[[nodiscard]] constexpr ContainerObjectId planned_object(
    const ContainerObjectId object) noexcept
{
    return object;
}

/// An in-place rewrite of a direct container operand's design object, as
/// rewrite_signal: a slot (a contextual body's operand) is left as it is.
template <typename Rewrite>
void rewrite_container(ContainerRef& ref, Rewrite&& rewrite)
{
    if (ref.is_slot()) {
        return;
    }
    ContainerObjectId object = ref.id();
    rewrite(object);
    ref = ContainerRef::direct(object);
}

/// The program a debug frame runs and the activation holding its registers
/// (gate BF P1): a process runs its own program at activation depth 0; a
/// shared subprogram program it invoked runs one depth above the invoking
/// activation (InvokeSubprogram), under the process's identity. The debug
/// tables of a frame are its program's (the process's, or the design's
/// subprogram program), its registers those of that activation.
struct DebugFrameProgram {
    std::optional<SubprogramId> subprogram;
    std::uint32_t activation_depth { };

    friend bool operator==(
        const DebugFrameProgram&, const DebugFrameProgram&) = default;
};

/// Direct operands of a list of design signals (a producer that lowers a
/// direct body).
[[nodiscard]] inline std::vector<SignalRef> direct_signal_refs(
    const std::span<const SignalId> signals)
{
    std::vector<SignalRef> refs;
    refs.reserve(signals.size());
    for (const auto signal : signals) {
        refs.push_back(SignalRef::direct(signal));
    }
    return refs;
}

/// The design signals of a direct body's operand list (`id()` of each).
template <typename Refs>
[[nodiscard]] auto signal_ids(const Refs& refs)
{
    return std::views::transform(refs, [](const SignalRef ref) { return ref.id(); });
}

/// An in-place rewrite of a direct operand's design signal: `rewrite` takes
/// the signal by reference and the operand takes the result. Fatal on a slot:
/// a contextual body is rebound (its binding), never rewritten.
template <typename Rewrite>
auto rewrite_signal(SignalRef& ref, Rewrite&& rewrite)
{
    if constexpr (std::is_void_v<std::invoke_result_t<Rewrite&, SignalId&>>) {
        if (ref.is_slot()) {
            return;
        }
        SignalId signal = ref.id();
        rewrite(signal);
        ref = SignalRef::direct(signal);
    } else {
        if (ref.is_slot()) {
            return std::invoke_result_t<Rewrite&, SignalId&> { true };
        }
        SignalId signal = ref.id();
        auto result = rewrite(signal);
        ref = SignalRef::direct(signal);
        return result;
    }
}

/// A rewrite of design-signal fields (`R(SignalId&)`) that also takes operand
/// fields (through rewrite_signal).
template <typename Rewrite>
[[nodiscard]] auto signal_field_rewrite(Rewrite rewrite)
{
    return [rewrite]<typename Field>(Field& field) {
        if constexpr (std::same_as<std::remove_const_t<Field>, SignalRef>) {
            return rewrite_signal(field, rewrite);
        } else {
            return rewrite(field);
        }
    };
}

/// Whether a field names a design signal of a direct body: a SignalId record
/// field or a SignalRef operand. Generic field visitors test this, never
/// `SignalId` alone (an operand is not one: such a test is silently false).
template <typename Field>
inline constexpr bool is_signal_field_v
    = std::same_as<Field, SignalId> || std::same_as<Field, SignalRef>;

/// The design signal of a field is_signal_field_v accepts (`id()` of an
/// operand: fatal on a slot).
[[nodiscard]] constexpr SignalId signal_field_id(const SignalRef ref)
{
    return ref.id();
}

/// The design signal of an optional direct operand (`id()`).
[[nodiscard]] constexpr std::optional<SignalId> optional_signal_id(
    const std::optional<SignalRef>& ref)
{
    return ref ? std::optional<SignalId> { ref->id() } : std::nullopt;
}

// What one actual of a call stands for. An actual that is not an argument
// of the called subprogram is a hidden one the call adds: the string a
// function's string result comes back in, or the list of classes whose
// constructor chains the calling process runs after a lowered registry
// create. A call that has no hidden actual keeps an empty list of roles,
// which means every actual is an argument.
enum class CallActualRole : std::uint8_t {
    argument,
    string_result,
    lowered_constructors,
    last = lowered_constructors,
};

// The role of actual `index` in a call's list of roles.
[[nodiscard]] constexpr CallActualRole call_actual_role(
    const std::span<const CallActualRole> roles,
    const std::size_t index) noexcept
{
    return index < roles.size() ? roles[index] : CallActualRole::argument;
}

// Whether the last of `count` actuals has `role`.
[[nodiscard]] constexpr bool last_call_actual_is(
    const std::span<const CallActualRole> roles, const std::size_t count,
    const CallActualRole role) noexcept
{
    return count != 0U && call_actual_role(roles, count - 1U) == role;
}

} // namespace fsim::runtime::simir
