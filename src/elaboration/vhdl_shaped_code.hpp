// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "register_code.hpp"

/// Code over VHDL array values whose index range only run time gives (shaped
/// containers): their attributes, the predefined relations of two of them
/// (IEEE 1076-2008 9.2.3) and the choice of one of them (5.3.2.4).
namespace fsim::elaboration {

/// How the elements of an array of scalars are held.
struct VhdlShapedElement {
    std::size_t width { };
    frontend::ValueDomain domain { frontend::ValueDomain::Unknown };

    /// Whether the elements order by their encodings, or by the positions of
    /// STD_ULOGIC literals: an array of them has the predefined ordering.
    [[nodiscard]] bool ordered() const;
};

class VhdlShapedCode {
public:
    VhdlShapedCode(RegisterCode code,
        runtime::simir::ContainerRegisterId& next_container,
        std::vector<runtime::simir::ContainerType>& container_types)
        : code_ { code }
        , next_container_ { next_container }
        , container_types_ { container_types }
    {
    }

    /// The attribute of the value's index range (16.2.3): 'ASCENDING a
    /// BOOLEAN, the others integers of `width` bits.
    [[nodiscard]] runtime::simir::RegisterId query(
        runtime::simir::ContainerRegisterId value,
        runtime::simir::VhdlShapedAttribute attribute,
        std::size_t width = 64U) const;

    /// Equal lengths and elements (9.2.3).
    [[nodiscard]] runtime::simir::RegisterId equal(
        runtime::simir::ContainerRegisterId lhs,
        runtime::simir::ContainerRegisterId rhs) const;
    /// The same with a value of static length, held packed.
    [[nodiscard]] runtime::simir::RegisterId equal_packed(
        runtime::simir::ContainerRegisterId lhs,
        runtime::simir::RegisterId rhs) const;

    /// lhs < rhs, or lhs <= rhs: from the left element on, the first unequal
    /// pair decides, else the lengths (9.2.3).
    [[nodiscard]] runtime::simir::RegisterId less(
        runtime::simir::ContainerRegisterId lhs,
        runtime::simir::ContainerRegisterId rhs, VhdlShapedElement element,
        bool or_equal) const;

    /// `yes` where the condition holds, else `no`, with its index range.
    [[nodiscard]] runtime::simir::ContainerRegisterId select(
        runtime::simir::RegisterId condition,
        runtime::simir::ContainerRegisterId yes,
        runtime::simir::ContainerRegisterId no,
        const runtime::simir::ContainerType& type) const;

    /// The positions of a STD_ULOGIC value's elements in its type (U X 0 1 Z
    /// W L H -, 16.7), from the left, 4 bits each in an unsigned integer whose
    /// order is the predefined order of the value (9.2.3): the encodings do
    /// not order the metavalues (audit r39 O1: `'X' < '1'` FALSE, `x <= x`
    /// FALSE).
    [[nodiscard]] runtime::simir::RegisterId logic9_positions(
        runtime::simir::RegisterId value) const;

private:
    [[nodiscard]] runtime::simir::RegisterId integer(
        std::int64_t value, std::size_t width) const;
    [[nodiscard]] runtime::simir::RegisterId binary(
        runtime::simir::BinaryOperator operation,
        runtime::simir::RegisterId lhs, runtime::simir::RegisterId rhs,
        std::size_t width, frontend::ValueDomain domain) const;

    RegisterCode code_;
    runtime::simir::ContainerRegisterId& next_container_;
    std::vector<runtime::simir::ContainerType>& container_types_;
};

} // namespace fsim::elaboration
