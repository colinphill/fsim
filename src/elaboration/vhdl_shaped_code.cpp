// SPDX-License-Identifier: Apache-2.0
#include "vhdl_shaped_code.hpp"

#include <algorithm>
#include <string>

namespace fsim::elaboration {

using namespace runtime::simir;
using frontend::ValueDomain;

namespace {

InstructionIndex position(const RegisterCode& code)
{
    return static_cast<InstructionIndex>(code.operations.size());
}

} // namespace

bool VhdlShapedElement::ordered() const
{
    // INTEGER orders as signed values; BIT, BOOLEAN, CHARACTER (a STRING's
    // elements) and the other two-valued encodings as unsigned positions.
    return width != 0U
        && (domain == ValueDomain::Integer || domain == ValueDomain::Bit2
            || domain == ValueDomain::Boolean || domain == ValueDomain::String
            || (domain == ValueDomain::Logic9 && width == 1U));
}

RegisterId VhdlShapedCode::integer(
    const std::int64_t value, const std::size_t width) const
{
    return code_.constant(
        elaboration_detail::integer_value(value, width), ValueDomain::Integer);
}

RegisterId VhdlShapedCode::binary(const BinaryOperator operation,
    const RegisterId lhs, const RegisterId rhs, const std::size_t width,
    const ValueDomain domain) const
{
    const auto result = code_.allocate(width, domain);
    code_.operations.emplace_back(Binary { operation, result, lhs, rhs });
    return result;
}

RegisterId VhdlShapedCode::query(const ContainerRegisterId value,
    const VhdlShapedAttribute attribute, const std::size_t width) const
{
    const bool boolean = attribute == VhdlShapedAttribute::ascending;
    const auto bits = boolean ? std::size_t { 1U } : width;
    const auto result = code_.allocate(
        bits, boolean ? ValueDomain::Boolean : ValueDomain::Integer);
    VhdlShaped operation;
    operation.operation = VhdlShapedOperation::query;
    operation.source = value;
    operation.value = result;
    operation.attribute = attribute;
    operation.width = static_cast<std::uint32_t>(bits);
    code_.operations.emplace_back(std::move(operation));
    return result;
}

RegisterId VhdlShapedCode::equal(
    const ContainerRegisterId lhs, const ContainerRegisterId rhs) const
{
    const auto result = code_.allocate(1U, ValueDomain::Boolean);
    VhdlShaped operation;
    operation.operation = VhdlShapedOperation::equal;
    operation.target = rhs;
    operation.source = lhs;
    operation.value = result;
    operation.width = 1U;
    code_.operations.emplace_back(std::move(operation));
    return result;
}

RegisterId VhdlShapedCode::equal_packed(
    const ContainerRegisterId lhs, const RegisterId rhs) const
{
    const auto result = code_.allocate(1U, ValueDomain::Boolean);
    VhdlShaped operation;
    operation.operation = VhdlShapedOperation::equal_packed;
    operation.source = lhs;
    operation.value = result;
    operation.operands.push_back(rhs);
    operation.width = 1U;
    code_.operations.emplace_back(std::move(operation));
    return result;
}

RegisterId VhdlShapedCode::less(const ContainerRegisterId lhs,
    const ContainerRegisterId rhs, const VhdlShapedElement element,
    const bool or_equal) const
{
    const bool logic9 = element.domain == ValueDomain::Logic9;
    const auto left_length = query(lhs, VhdlShapedAttribute::length);
    const auto right_length = query(rhs, VhdlShapedAttribute::length);
    const auto left_bound = query(lhs, VhdlShapedAttribute::left);
    const auto right_bound = query(rhs, VhdlShapedAttribute::left);
    const auto left_ascending = query(lhs, VhdlShapedAttribute::ascending);
    const auto right_ascending = query(rhs, VhdlShapedAttribute::ascending);
    // When every common element is equal, the lengths decide.
    const auto shorter = binary(BinaryOperator::less_signed, left_length,
        right_length, 1U, ValueDomain::Bit2);
    const auto result = code_.allocate(1U, ValueDomain::Boolean);
    if (or_equal) {
        const auto longer = binary(BinaryOperator::less_signed, right_length,
            left_length, 1U, ValueDomain::Bit2);
        code_.operations.emplace_back(UnaryNot { result, longer });
    } else {
        code_.operations.emplace_back(CopyRegister { result, shorter });
    }
    const auto count = code_.allocate(64U, ValueDomain::Integer);
    code_.operations.emplace_back(
        ConditionalSelect { count, shorter, left_length, right_length });
    const auto offset = integer(0, 64U);
    const auto one = integer(1, 64U);
    // The element `offset` places right of a value's left bound.
    const auto read = [&](const ContainerRegisterId value,
                          const RegisterId bound, const RegisterId ascending) {
        const auto up = binary(BinaryOperator::add_signed, bound, offset, 64U,
            ValueDomain::Integer);
        const auto down = binary(BinaryOperator::subtract_signed, bound, offset,
            64U, ValueDomain::Integer);
        const auto index = code_.allocate(64U, ValueDomain::Integer);
        code_.operations.emplace_back(
            ConditionalSelect { index, ascending, up, down });
        const auto item = code_.allocate(element.width,
            element.domain == ValueDomain::String ? ValueDomain::Bit2
                                                  : element.domain);
        VhdlShaped operation;
        operation.operation = VhdlShapedOperation::element_read;
        operation.target = value;
        operation.source = value;
        operation.value = item;
        operation.operands.push_back(index);
        operation.width = static_cast<std::uint32_t>(element.width);
        code_.operations.emplace_back(std::move(operation));
        return logic9 ? logic9_positions(item) : item;
    };
    const auto head = position(code_);
    const auto more = binary(BinaryOperator::less_signed, offset, count, 1U,
        ValueDomain::Boolean);
    const auto loop_branch = position(code_);
    code_.operations.emplace_back(
        Branch { more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = position(code_);
    const auto left_item = read(lhs, left_bound, left_ascending);
    const auto right_item = read(rhs, right_bound, right_ascending);
    const auto smaller = binary(element.domain == ValueDomain::Integer
            ? BinaryOperator::less_signed
            : BinaryOperator::less_unsigned,
        left_item, right_item, 1U, ValueDomain::Bit2);
    const auto same = binary(BinaryOperator::equal, left_item, right_item, 1U,
        ValueDomain::Boolean);
    const auto same_branch = position(code_);
    code_.operations.emplace_back(
        Branch { same, 0U, 0U, UnknownBranchPolicy::when_false });
    // The first unequal element decides.
    const auto differ = position(code_);
    code_.operations.emplace_back(CopyRegister { result, smaller });
    const auto leave = position(code_);
    code_.operations.emplace_back(Jump { });
    const auto next = position(code_);
    code_.operations.emplace_back(
        Binary { BinaryOperator::add_signed, offset, offset, one });
    code_.operations.emplace_back(Jump { head });
    const auto end = position(code_);
    code_.operations[loop_branch]
        = Branch { more, body, end, UnknownBranchPolicy::when_false };
    code_.operations[same_branch]
        = Branch { same, next, differ, UnknownBranchPolicy::when_false };
    code_.operations[leave] = Jump { end };
    return result;
}

ContainerRegisterId VhdlShapedCode::select(const RegisterId condition,
    const ContainerRegisterId yes, const ContainerRegisterId no,
    const ContainerType& type) const
{
    const auto result = next_container_++;
    container_types_.push_back(type);
    const auto branch = position(code_);
    code_.operations.emplace_back(
        Branch { condition, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto chosen = position(code_);
    code_.operations.emplace_back(CopyContainerRegister { result, yes });
    const auto leave = position(code_);
    code_.operations.emplace_back(Jump { });
    const auto other = position(code_);
    code_.operations.emplace_back(CopyContainerRegister { result, no });
    code_.operations[branch] = Branch { condition, chosen, other,
        UnknownBranchPolicy::when_false };
    code_.operations[leave] = Jump { position(code_) };
    return result;
}

RegisterId VhdlShapedCode::logic9_positions(const RegisterId value) const
{
    const auto elements = code_.widths.at(value);
    const auto width = std::max<std::size_t>(8U, 4U * elements);
    auto positions = integer(0, width);
    for (std::size_t index { }; index < elements; ++index) {
        auto element = value;
        if (elements != 1U) {
            element = code_.allocate(1U, ValueDomain::Logic9);
            code_.operations.emplace_back(Extract { element, value,
                static_cast<std::uint32_t>(elements - 1U - index), 1U });
        }
        auto found = integer(0, width);
        for (std::int64_t literal_position = 1;
             literal_position <= static_cast<std::int64_t>(runtime::Logic9::dont_care);
             ++literal_position) {
            const auto literal = code_.constant(
                runtime::PackedLogic4::from_logic9_msb_string(std::string(1U,
                    runtime::to_char(static_cast<runtime::Logic9>(literal_position)))),
                ValueDomain::Logic9);
            const auto same = binary(BinaryOperator::case_equal, element,
                literal, 1U, ValueDomain::Bit2);
            const auto chosen = code_.allocate(width, ValueDomain::Integer);
            code_.operations.emplace_back(ConditionalSelect {
                chosen, same, integer(literal_position, width), found });
            found = chosen;
        }
        if (elements == 1U) {
            return found;
        }
        const auto shifted = binary(BinaryOperator::multiply_unsigned,
            positions, integer(16, width), width, ValueDomain::Integer);
        positions = binary(BinaryOperator::add_unsigned, shifted, found, width,
            ValueDomain::Integer);
    }
    return positions;
}

} // namespace fsim::elaboration
