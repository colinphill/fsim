// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "register_code.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>

/// The index range of a VHDL STRING held as text (a runtime string). The
/// text gives the length; its range is known by the left bound, the direction
/// and, for a null range, how far the right bound lies beyond that of the
/// shortest null range (`6 to 3` is 2 beyond `6 to 5`): its gap. The right
/// bound is then 'LEFT + ('LENGTH - 1 - gap), or minus that when descending,
/// for every range (IEEE 1076-2008 5.2.1, 16.2.2). This component is the only
/// code that computes, keeps and copies them.
namespace fsim::elaboration {

/// The range a declaration, a value or a stored object gives, before it is
/// lowered to registers. Of the forms of a bound the first one present
/// decides: static, register, expression.
struct VhdlStringRangeSource {
    std::optional<std::int64_t> left;
    std::optional<std::int64_t> right;
    std::optional<semantic::ExpressionId> left_expression;
    std::optional<semantic::ExpressionId> right_expression;
    bool descending { };
    /// Whether the subtype or value gives a range (else 1, ascending).
    bool constrained { };
    /// Bounds only run time gives: those a call stores for an unconstrained
    /// formal, or an elaboration captured.
    std::optional<runtime::simir::RegisterId> left_register;
    std::optional<runtime::simir::RegisterId> right_register;
    std::optional<runtime::simir::RegisterId> descending_register;
    std::optional<runtime::simir::RegisterId> gap_register;
    /// The LINE whose designated object these bounds are (a LINE name or its
    /// `.all`): reading them dereferences it, so a null or deallocated LINE is
    /// a run-time error (5.4.1, 8.3).
    std::optional<semantic::ExpressionId> line_prefix;
    /// `string(X'range)` (or 'REVERSE_RANGE) of an X whose direction only run
    /// time gives, with no captured direction (an alias's subtype, 6.6.2):
    /// the range, whose direction is read from X when the bounds are lowered.
    std::optional<semantic::vhdl::RangeConstraint> runtime_direction;

    /// A static range (any record of left, right and descending).
    template<typename Range>
    [[nodiscard]] static VhdlStringRangeSource of_range(const Range& range)
    {
        VhdlStringRangeSource result;
        result.constrained = true;
        result.left = range.left;
        result.right = range.right;
        result.descending = range.descending;
        return result;
    }
};

/// A range ready for arithmetic: `left` a signed 32-bit register; the
/// direction in `descending_register` (1 bit, 1 = descending) when only run
/// time gives it, else `descending`; `gap` none where it is 0 or was not
/// asked for.
struct VhdlStringBounds {
    runtime::simir::RegisterId left { };
    std::optional<runtime::simir::RegisterId> descending_register;
    bool descending { };
    std::optional<runtime::simir::RegisterId> gap;
};

/// A discrete range as signed 32-bit registers and its direction, as above:
/// a slice's own bounds (8.5).
struct VhdlSliceBounds {
    runtime::simir::RegisterId left { };
    runtime::simir::RegisterId right { };
    bool descending { };
    std::optional<runtime::simir::RegisterId> descending_register;

    /// The bounds for a reader of positions, which needs no gap.
    [[nodiscard]] VhdlStringBounds start() const
    {
        return { left, descending_register, descending, std::nullopt };
    }
};

/// The objects a process's LINE values designate, keyed by access value
/// (32-bit, two-state): texts, left bounds (signed 32-bit), directions (1 =
/// descending) and gaps (VhdlStringBoundsRegisters).
struct VhdlLineHeap {
    runtime::simir::ContainerRegisterId texts { };
    runtime::simir::ContainerRegisterId lefts { };
    runtime::simir::ContainerRegisterId descendings { };
    runtime::simir::ContainerRegisterId gaps { };

    static constexpr std::size_t table_count { 4U };
    /// Every table, in one order everywhere.
    [[nodiscard]] std::array<runtime::simir::ContainerRegisterId, table_count>
    tables() const
    {
        return { texts, lefts, descendings, gaps };
    }
};

/// A slice of a STRING lowered once: its characters and its own range.
struct VhdlStringSlice {
    runtime::simir::StringRegisterId text { };
    VhdlSliceBounds range;
};

/// Registers that hold a range: an unconstrained formal's for the running
/// activation, a result's, a constant's, a LINE's designated object's. For a
/// LINE `handle` holds its access value: 0 for null, else the key of its
/// object in the process's LINE heap.
struct VhdlStringBoundsRegisters {
    runtime::simir::RegisterId left { };
    runtime::simir::RegisterId descending { };
    runtime::simir::RegisterId gap { };
    std::optional<runtime::simir::RegisterId> handle;

    [[nodiscard]] VhdlStringBounds bounds() const
    {
        return { left, descending, false, gap };
    }
    [[nodiscard]] VhdlStringRangeSource source() const
    {
        VhdlStringRangeSource result;
        result.constrained = true;
        result.left_register = left;
        result.descending_register = descending;
        result.gap_register = gap;
        return result;
    }
    /// Calls `visit` with each register, in one order everywhere.
    template<typename Visit>
    void each(Visit&& visit) const
    {
        visit(left);
        visit(descending);
        visit(gap);
        if (handle) {
            visit(*handle);
        }
    }
    /// The same range in the registers `map` gives for these.
    template<typename Map>
    [[nodiscard]] VhdlStringBoundsRegisters mapped(Map&& map) const
    {
        VhdlStringBoundsRegisters result;
        result.left = map(left);
        result.descending = map(descending);
        result.gap = map(gap);
        if (handle) {
            result.handle = map(*handle);
        }
        return result;
    }
};

/// The bounds a call gives a formal's registers, evaluated before the frame
/// is pushed and stored after.
struct VhdlStringBoundsCopy {
    VhdlStringBoundsRegisters target;
    VhdlStringBounds source;
    std::optional<runtime::simir::RegisterId> handle;
};

/// The code that computes and copies these ranges.
class VhdlStringBoundsCode {
public:
    explicit VhdlStringBoundsCode(const RegisterCode code)
        : code_ { code }
    {
    }

    /// 1, ascending: a value whose range the standard leaves open, a
    /// concatenation's, a TEXTIO line's.
    [[nodiscard]] VhdlStringBounds from_one() const;
    [[nodiscard]] VhdlStringBounds of(
        std::int64_t left, std::int64_t right, bool descending) const;
    [[nodiscard]] VhdlStringBounds of(const VhdlSliceBounds& range) const;
    /// The range of a one-dimensional shaped value, read from its container;
    /// `with_right` false leaves the gap out.
    [[nodiscard]] VhdlStringBounds of_shaped(
        runtime::simir::ContainerRegisterId container, bool with_right) const;

    /// The direction as a register, 1 when descending.
    [[nodiscard]] runtime::simir::RegisterId descending(
        const VhdlStringBounds& bounds) const;
    /// The right bound of the range of a text of `length` characters (a
    /// 32-bit register).
    [[nodiscard]] runtime::simir::RegisterId right(
        const VhdlStringBounds& bounds, runtime::simir::RegisterId length) const;
    /// The zero-based position of `index` (a signed 32-bit register) from
    /// the left bound.
    [[nodiscard]] runtime::simir::RegisterId position(
        const VhdlStringBounds& bounds, runtime::simir::RegisterId index) const;

    [[nodiscard]] VhdlStringBoundsRegisters allocate() const;
    void store(const VhdlStringBoundsRegisters& target,
        const VhdlStringBounds& bounds) const;
    void store(std::span<const VhdlStringBoundsCopy> copies) const;
    /// New registers holding what `bounds` (a LINE's handle with it) holds
    /// now.
    [[nodiscard]] VhdlStringBoundsRegisters keep(
        const VhdlStringBounds& bounds) const;
    [[nodiscard]] VhdlStringBoundsRegisters keep(
        const VhdlStringBoundsRegisters& bounds) const;

    /// `null` where `text` has no characters, else `full`.
    [[nodiscard]] VhdlStringBoundsRegisters by_length(
        runtime::simir::StringRegisterId text, const VhdlStringBounds& null,
        const VhdlStringBounds& full) const;

private:
    [[nodiscard]] runtime::simir::RegisterId integer(std::int64_t value) const;
    [[nodiscard]] runtime::simir::RegisterId binary(
        runtime::simir::BinaryOperator operation, runtime::simir::RegisterId lhs,
        runtime::simir::RegisterId rhs, bool condition = false) const;
    [[nodiscard]] runtime::simir::RegisterId select(
        runtime::simir::RegisterId condition, runtime::simir::RegisterId yes,
        runtime::simir::RegisterId no) const;

    RegisterCode code_;
};

/// The bounds of each STRING slice as its evaluation computed them: a second
/// reader of the slice's range takes them instead of evaluating the bounds
/// again (a function called in a bound runs once).
class VhdlStringSliceRecords {
public:
    /// Copies `range`, just evaluated for the slice name `slice`.
    void record(const RegisterCode& code, semantic::ExpressionId slice,
        const VhdlSliceBounds& range);
    /// The range recorded for `slice` after the first `serial` records, if
    /// the code that computed it is still part of the process.
    [[nodiscard]] const VhdlSliceBounds* find(const RegisterCode& code,
        semantic::ExpressionId slice, std::uint64_t serial = 0U) const;
    [[nodiscard]] std::uint64_t serial() const { return serial_; }
    void clear() { records_.clear(); }

private:
    struct Record {
        VhdlSliceBounds range;
        std::size_t operation { };
        std::uint64_t serial { };
    };
    std::unordered_map<std::uint32_t, Record> records_;
    std::uint64_t serial_ { };
};

} // namespace fsim::elaboration
