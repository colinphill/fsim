// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

/// The relations of the numeric packages for static operands.
namespace fsim::semantic {

/// Whether a vector of `type` is a SIGNED (true) or an UNSIGNED (false) of
/// NUMERIC_STD, NUMERIC_BIT or STD_LOGIC_ARITH, their unresolved forms too;
/// none for any other type.
[[nodiscard]] std::optional<bool> vhdl_signed_vector(
    const SpecializedHirUnit& unit, TypeId type);

/// An operand of a relation: the elements of a vector, leftmost first, or an
/// integer.
using VhdlNumericOperand = std::variant<std::string_view, std::int64_t>;

/// The value of a predefined relation of two scalars (IEEE 1076-2019 9.2.3),
/// 1 for TRUE; none for any other operation.
template <typename Value>
[[nodiscard]] std::optional<std::int64_t> evaluate_vhdl_relation(
    const vhdl::PredefinedOperation operation, const Value left,
    const Value right)
{
    using P = vhdl::PredefinedOperation;
    switch (operation) {
    case P::eq:
        return left == right ? 1 : 0;
    case P::ne:
        return left != right ? 1 : 0;
    case P::lt:
        return left < right ? 1 : 0;
    case P::le:
        return left <= right ? 1 : 0;
    case P::gt:
        return left > right ? 1 : 0;
    case P::ge:
        return left >= right ? 1 : 0;
    default:
        return std::nullopt;
    }
}

/// The value of a relation of two numbers, 1 for TRUE. `relation` calls one
/// declared by NUMERIC_STD, NUMERIC_BIT or one of their _UNSIGNED packages
/// (IEEE 1076-2008 16.8.5.1, 16.8.6), or by STD_LOGIC_ARITH, STD_LOGIC_SIGNED
/// or STD_LOGIC_UNSIGNED, and `operation` the predefined one of its symbol:
/// vectors of different lengths and an integer compare by value. With a null
/// vector or a metavalue every relation of an IEEE package is FALSE but "/=",
/// which is TRUE; to "=" and "/=" of the other packages vectors with a
/// metavalue are equal to each other and to no number. None for any other
/// function, for any other relation of the other packages with such an operand
/// or with a null vector, and for an integer the package's body rejects or
/// cuts to the vector's length.
[[nodiscard]] std::optional<std::int64_t> vhdl_numeric_relation(
    const SpecializedHirUnit& unit, const vhdl::Expression& relation,
    vhdl::PredefinedOperation operation, const VhdlNumericOperand& left,
    const VhdlNumericOperand& right);

} // namespace fsim::semantic
