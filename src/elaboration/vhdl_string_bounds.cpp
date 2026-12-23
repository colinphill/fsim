// SPDX-License-Identifier: Apache-2.0
#include "vhdl_string_bounds.hpp"

#include "../semantic/vhdl_range_rules.hpp"

namespace fsim::elaboration {

using namespace runtime::simir;
using frontend::ValueDomain;

RegisterId VhdlStringBoundsCode::integer(const std::int64_t value) const
{
    return code_.constant(
        elaboration_detail::integer_value(value, 32U), ValueDomain::Integer);
}

RegisterId VhdlStringBoundsCode::binary(const BinaryOperator operation,
    const RegisterId lhs, const RegisterId rhs, const bool condition) const
{
    const auto result = condition
        ? code_.allocate(1U, ValueDomain::Boolean)
        : code_.allocate(32U, ValueDomain::Integer);
    code_.operations.emplace_back(Binary { operation, result, lhs, rhs });
    return result;
}

RegisterId VhdlStringBoundsCode::select(const RegisterId condition,
    const RegisterId yes, const RegisterId no) const
{
    const auto result = code_.allocate(32U, ValueDomain::Integer);
    code_.operations.emplace_back(
        ConditionalSelect { result, condition, yes, no });
    return result;
}

VhdlStringBounds VhdlStringBoundsCode::from_one() const
{
    return { integer(1), std::nullopt, false, std::nullopt };
}

VhdlStringBounds VhdlStringBoundsCode::of(const std::int64_t left,
    const std::int64_t right, const bool descending) const
{
    VhdlStringBounds result { integer(left), std::nullopt, descending,
        std::nullopt };
    if (semantic::vhdl_range::is_null(left, right, descending)) {
        result.gap = integer(static_cast<std::int64_t>(
            support::index_distance(left, right) - 1U));
    }
    return result;
}

VhdlStringBounds VhdlStringBoundsCode::of(const VhdlSliceBounds& range) const
{
    // A null range runs from `beyond` back to `before` (5.2.1). The
    // arithmetic wraps: the distance may take all 32 bits.
    auto beyond = range.descending ? range.right : range.left;
    auto before = range.descending ? range.left : range.right;
    if (range.descending_register) {
        beyond = select(*range.descending_register, range.right, range.left);
        before = select(*range.descending_register, range.left, range.right);
    }
    const auto null = binary(
        BinaryOperator::greater_signed, beyond, before, true);
    const auto gap = binary(BinaryOperator::subtract_signed,
        binary(BinaryOperator::subtract_signed, beyond, before), integer(1));
    auto result = range.start();
    result.gap = select(null, gap, integer(0));
    return result;
}

VhdlStringBounds VhdlStringBoundsCode::of_shaped(
    const ContainerRegisterId container, const bool with_right) const
{
    const auto query = [&](const VhdlShapedAttribute attribute,
                           const std::uint32_t width, const ValueDomain domain) {
        const auto value = code_.allocate(width, domain);
        code_.operations.emplace_back(VhdlShaped { VhdlShapedOperation::query,
            { }, container, value, { }, { }, { }, 0U, attribute, width, { } });
        return value;
    };
    VhdlSliceBounds range;
    range.left = query(VhdlShapedAttribute::left, 32U, ValueDomain::Integer);
    const auto ascending
        = query(VhdlShapedAttribute::ascending, 1U, ValueDomain::Boolean);
    range.descending_register = code_.allocate(1U, ValueDomain::Bit2);
    code_.operations.emplace_back(
        UnaryNot { *range.descending_register, ascending });
    if (!with_right) {
        return range.start();
    }
    range.right = query(VhdlShapedAttribute::right, 32U, ValueDomain::Integer);
    return of(range);
}

RegisterId VhdlStringBoundsCode::descending(const VhdlStringBounds& bounds) const
{
    return bounds.descending_register
        ? *bounds.descending_register
        : code_.constant(elaboration_detail::integer_value(
                             bounds.descending ? 1 : 0, 1U),
              ValueDomain::Bit2);
}

RegisterId VhdlStringBoundsCode::right(
    const VhdlStringBounds& bounds, const RegisterId length) const
{
    auto last = binary(BinaryOperator::subtract_signed, length, integer(1));
    if (bounds.gap) {
        last = binary(BinaryOperator::subtract_signed, last, *bounds.gap);
    }
    const auto at = [&](const bool descending) {
        return binary(descending ? BinaryOperator::subtract_signed
                                 : BinaryOperator::add_signed,
            bounds.left, last);
    };
    return bounds.descending_register
        ? select(*bounds.descending_register, at(true), at(false))
        : at(bounds.descending);
}

RegisterId VhdlStringBoundsCode::position(
    const VhdlStringBounds& bounds, const RegisterId index) const
{
    const auto from = [&](const bool descending) {
        const auto result = code_.allocate(32U, ValueDomain::Integer);
        code_.operations.emplace_back(IntegerBinary {
            IntegerBinaryOperator::subtract, result,
            descending ? bounds.left : index, descending ? index : bounds.left });
        return result;
    };
    return bounds.descending_register
        ? select(*bounds.descending_register, from(true), from(false))
        : from(bounds.descending);
}

VhdlStringBoundsRegisters VhdlStringBoundsCode::allocate() const
{
    return { code_.allocate(32U, ValueDomain::Integer),
        code_.allocate(1U, ValueDomain::Bit2),
        code_.allocate(32U, ValueDomain::Integer), std::nullopt };
}

void VhdlStringBoundsCode::store(const VhdlStringBoundsRegisters& target,
    const VhdlStringBounds& bounds) const
{
    const auto copy = [&](const RegisterId to, const RegisterId from) {
        if (to != from) {
            code_.operations.emplace_back(CopyRegister { to, from });
        }
    };
    copy(target.left, bounds.left);
    copy(target.descending, descending(bounds));
    copy(target.gap, bounds.gap ? *bounds.gap : integer(0));
}

void VhdlStringBoundsCode::store(
    const std::span<const VhdlStringBoundsCopy> copies) const
{
    for (const auto& copy : copies) {
        store(copy.target, copy.source);
        // A LINE formal takes its actual's access value (4.2.2.1).
        if (copy.target.handle && copy.handle) {
            code_.operations.emplace_back(
                CopyRegister { *copy.target.handle, *copy.handle });
        }
    }
}

VhdlStringBoundsRegisters VhdlStringBoundsCode::keep(
    const VhdlStringBounds& bounds) const
{
    const auto kept = allocate();
    store(kept, bounds);
    return kept;
}

VhdlStringBoundsRegisters VhdlStringBoundsCode::keep(
    const VhdlStringBoundsRegisters& bounds) const
{
    auto kept = keep(bounds.bounds());
    if (bounds.handle) {
        kept.handle = code_.allocate(32U, ValueDomain::Bit2);
        code_.operations.emplace_back(
            CopyRegister { *kept.handle, *bounds.handle });
    }
    return kept;
}

VhdlStringBoundsRegisters VhdlStringBoundsCode::by_length(
    const StringRegisterId text, const VhdlStringBounds& null,
    const VhdlStringBounds& full) const
{
    const auto kept = keep(full);
    const auto length = code_.allocate(32U, ValueDomain::Integer);
    code_.operations.emplace_back(StringLength { length, text });
    const auto empty
        = binary(BinaryOperator::equal, length, integer(0), true);
    const auto branch = code_.operations.size();
    code_.operations.emplace_back(Branch { });
    store(kept, null);
    code_.operations[branch] = Branch { empty,
        static_cast<InstructionIndex>(branch + 1U),
        static_cast<InstructionIndex>(code_.operations.size()),
        UnknownBranchPolicy::when_false };
    return kept;
}

void VhdlStringSliceRecords::record(const RegisterCode& code,
    const semantic::ExpressionId slice, const VhdlSliceBounds& range)
{
    const auto copy = [&](const RegisterId from, const std::size_t width,
                          const ValueDomain domain) {
        const auto to = code.allocate(width, domain);
        code.operations.emplace_back(CopyRegister { to, from });
        return to;
    };
    Record made { range, code.operations.size(), ++serial_ };
    made.range.left = copy(range.left, 32U, ValueDomain::Integer);
    made.range.right = copy(range.right, 32U, ValueDomain::Integer);
    if (range.descending_register) {
        made.range.descending_register
            = copy(*range.descending_register, 1U, ValueDomain::Bit2);
    }
    records_.insert_or_assign(slice.value(), made);
}

const VhdlSliceBounds* VhdlStringSliceRecords::find(const RegisterCode& code,
    const semantic::ExpressionId slice, const std::uint64_t serial) const
{
    const auto found = records_.find(slice.value());
    if (found == records_.end() || found->second.serial <= serial
        || found->second.operation >= code.operations.size()) {
        return nullptr;
    }
    // Code lowered on trial and taken back leaves no copy at its place.
    const auto* const copy = operation_get_if<CopyRegister>(
        &code.operations[found->second.operation]);
    return copy != nullptr && copy->destination == found->second.range.left
        ? &found->second.range
        : nullptr;
}

} // namespace fsim::elaboration
