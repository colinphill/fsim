// SPDX-License-Identifier: Apache-2.0
#include "vhdl_numeric_relation.hpp"

#include "vhdl_index_subtype.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

namespace fsim::semantic {
namespace {

// Whether the vectors of the formal `id` of a function of `package` are
// signed numbers; none for vectors that are no numbers there.
std::optional<bool> signed_formal(const SpecializedHirUnit& unit,
    const VhdlNativePackage package, const DeclarationId id)
{
    switch (package) {
    case VhdlNativePackage::ieee_std_logic_signed:
        return true;
    case VhdlNativePackage::ieee_std_logic_unsigned:
    case VhdlNativePackage::ieee_numeric_std_unsigned:
    case VhdlNativePackage::ieee_numeric_bit_unsigned:
        return false;
    default:
        break;
    }
    const auto formal = unit.find_declaration(id);
    const auto subtype = formal && formal->vhdl != nullptr && formal->vhdl->subtype
        ? CompiledDesignResolver { unit }.effective_vhdl_subtype(
              *formal->vhdl->subtype, formal->vhdl->scope)
        : std::nullopt;
    const auto* const type = subtype && subtype->type_mark.target.valid()
        ? vhdl_native_type_of(unit, subtype->type_mark.target)
        : nullptr;
    switch (type != nullptr ? vhdl_native_provided_type(*type)
                            : vhdl::ProvidedType { }) {
    case vhdl::ProvidedType::numeric_std_signed:
    case vhdl::ProvidedType::numeric_bit_signed:
    case vhdl::ProvidedType::std_logic_arith_signed:
        return true;
    case vhdl::ProvidedType::numeric_std_unsigned:
    case vhdl::ProvidedType::numeric_bit_unsigned:
    case vhdl::ProvidedType::std_logic_arith_unsigned:
        return false;
    default:
        return std::nullopt;
    }
}

constexpr std::size_t integer_width { 64U };

// The digits of `value` in two's complement, leftmost first.
std::string integer_digits(const std::int64_t value)
{
    std::string digits(integer_width, '0');
    for (std::size_t bit { }; bit < integer_width; ++bit) {
        if (((static_cast<std::uint64_t>(value) >> bit) & 1U) != 0U) {
            digits[integer_width - 1U - bit] = '1';
        }
    }
    return digits;
}

} // namespace

std::optional<int> vhdl_numeric_order(
    const SpecializedHirUnit& unit, const vhdl::Declaration& function,
    const VhdlNumericOperand& left, const VhdlNumericOperand& right)
{
    const auto* const callee = vhdl_native_of(function);
    if (callee == nullptr || !function.callable
        || function.callable->formals.size() != 2U) {
        return std::nullopt;
    }
    // Two's complement digits, an unsigned vector's with a leading '0'.
    const auto number = [&](const VhdlNumericOperand& operand,
                            const std::size_t formal)
        -> std::optional<std::string> {
        const auto* const bits = std::get_if<std::string_view>(&operand);
        if (bits == nullptr) {
            return integer_digits(std::get<std::int64_t>(operand));
        }
        const auto is_signed = signed_formal(
            unit, callee->package_id, function.callable->formals[formal]);
        if (!is_signed || bits->empty()
            || bits->find_first_not_of("01") != std::string_view::npos) {
            return std::nullopt;
        }
        return (*is_signed ? "" : "0") + std::string { *bits };
    };
    auto first = number(left, 0U);
    auto second = number(right, 1U);
    if (!first || !second) {
        return std::nullopt;
    }
    // An integer is converted to the other operand's type and length in the
    // Synopsys packages; the IEEE packages compare its value, a NATURAL with
    // an UNSIGNED.
    const bool cuts_integers
        = callee->package_id == VhdlNativePackage::ieee_std_logic_arith
        || callee->package_id == VhdlNativePackage::ieee_std_logic_signed
        || callee->package_id == VhdlNativePackage::ieee_std_logic_unsigned;
    const auto accepts = [&](const VhdlNumericOperand& operand,
                             const std::size_t formal, const std::string& other) {
        const auto* const integer = std::get_if<std::int64_t>(&operand);
        if (integer == nullptr) {
            return true;
        }
        if (cuts_integers) {
            return other.size() >= integer_width
                || (*integer >> (other.size() - 1U)) == (*integer < 0 ? -1 : 0);
        }
        return *integer >= 0
            || signed_formal(unit, callee->package_id,
                   function.callable->formals[1U - formal])
                   .value_or(false);
    };
    if (!accepts(left, 0U, *second) || !accepts(right, 1U, *first)) {
        return std::nullopt;
    }
    // Of one length and with the sign inverted, the digits order as text.
    const auto width = std::max(first->size(), second->size());
    for (auto* const digits : { &*first, &*second }) {
        digits->insert(0U, width - digits->size(), digits->front());
        digits->front() = digits->front() == '1' ? '0' : '1';
    }
    return first->compare(*second);
}

} // namespace fsim::semantic
