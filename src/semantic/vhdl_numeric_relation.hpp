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

/// An operand of a relation: the elements of a vector, leftmost first, or an
/// integer.
using VhdlNumericOperand = std::variant<std::string_view, std::int64_t>;

/// The order of the numbers two operands of `function` stand for, negative
/// when `left` is the lesser and zero when they are equal. `function` is a
/// relation declared by NUMERIC_STD, NUMERIC_BIT or one of their _UNSIGNED
/// packages (IEEE 1076-2008 16.8.5.1, 16.8.6), or by STD_LOGIC_ARITH,
/// STD_LOGIC_SIGNED or STD_LOGIC_UNSIGNED: vectors of different lengths and
/// an integer compare by value. None for any other function, for a null
/// vector or a metavalue, and for an integer the package's body rejects or
/// cuts to the vector's length.
[[nodiscard]] std::optional<int> vhdl_numeric_order(
    const SpecializedHirUnit& unit, const vhdl::Declaration& function,
    const VhdlNumericOperand& left, const VhdlNumericOperand& right);

} // namespace fsim::semantic
