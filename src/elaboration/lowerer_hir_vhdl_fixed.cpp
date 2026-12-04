// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/vhdl_fixed_bounds.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>

namespace fsim::elaboration {
using namespace runtime::simir;

namespace {

// A subtype of IEEE.FIXED_PKG's UFIXED or SFIXED, by the identity analysis
// stamped on the type mark where it is written (12.3, 12.4): a type that only
// spells like them is another type.
bool fixed_subtype_name(const semantic::vhdl::SubtypeIndication& subtype)
{
    return subtype.provided_type == semantic::vhdl::ProvidedType::ufixed
        || subtype.provided_type == semantic::vhdl::ProvidedType::sfixed;
}

bool signed_fixed_subtype(
    const semantic::vhdl::SubtypeIndication& subtype)
{
    return subtype.signed_value
        || subtype.provided_type == semantic::vhdl::ProvidedType::sfixed;
}

PackedLogic4 fixed_integer_value(
    const std::int64_t integer,
    const std::size_t width,
    const std::size_t scale,
    const bool signed_result)
{
    PackedLogic4 result(width, Logic4::zero);
    const auto magnitude = integer < 0
        ? static_cast<std::uint64_t>(-(integer + 1)) + 1U
        : static_cast<std::uint64_t>(integer);
    const auto sign_index = width - 1U;
    if (!signed_result) {
        const auto value_bits = width > scale ? width - scale : 0U;
        const auto overflow = integer > 0 && value_bits < 64U
            && magnitude >= (std::uint64_t { 1 } << value_bits);
        if (overflow) {
            for (std::size_t bit { }; bit < width; ++bit) {
                result.set(bit, Logic4::one);
            }
            return result.promoted_to_logic9();
        }
        if (integer <= 0) {
            return result.promoted_to_logic9();
        }
    } else if (integer > 0) {
        const auto value_bits = sign_index > scale
            ? sign_index - scale
            : 0U;
        const auto overflow = value_bits < 63U
            && magnitude >= (std::uint64_t { 1 } << value_bits);
        if (overflow) {
            for (std::size_t bit { }; bit < sign_index; ++bit) {
                result.set(bit, Logic4::one);
            }
            return result.promoted_to_logic9();
        }
    } else if (integer < 0) {
        const auto value_bits = sign_index >= scale
            ? sign_index - scale
            : 0U;
        const auto overflow = sign_index < scale
            || (value_bits < 64U
                && magnitude > (std::uint64_t { 1 } << value_bits));
        if (overflow) {
            result.set(sign_index, Logic4::one);
            return result.promoted_to_logic9();
        }
    }

    const auto encoded = static_cast<std::uint64_t>(integer);
    for (std::size_t bit = scale; bit < width; ++bit) {
        const auto source_bit = bit - scale;
        const auto one = source_bit < 64U
            ? ((encoded >> source_bit) & 1U) != 0U
            : integer < 0;
        if (one) {
            result.set(bit, Logic4::one);
        }
    }
    return result.promoted_to_logic9();
}

// The native designator of a fixed_generic_pkg callee (stamped into every
// instance of the package); none for any other callee.
using FixedName = std::optional<semantic::VhdlNativeName>;

FixedName fixed_native_name(const semantic::VhdlNativeIntrinsic* const native)
{
    return native != nullptr ? FixedName { native->name } : std::nullopt;
}

// FROM_STRING and FROM_BSTRING read a binary string whose leftmost
// character is the LEFT_INDEX bit (IEEE 1076-2019 fixed_generic_pkg). The
// aliases FROM_BSTRING and FROM_BINARY_STRING denote FROM_STRING (6.6.3):
// the callee identity is FROM_STRING's.
bool fixed_binary_string_function(const FixedName name)
{
    return name == semantic::VhdlNativeName::from_string;
}

PackedLogic4 one_hot_value(
    const std::size_t bit,
    const std::size_t width)
{
    PackedLogic4 result(width, Logic4::zero);
    result.set(bit, Logic4::one);
    return result.promoted_to_logic9();
}

// A value of `width` bits whose low `count` bits are one.
PackedLogic4 low_ones_value(const std::size_t count, const std::size_t width)
{
    PackedLogic4 result(width, Logic4::zero);
    for (std::size_t bit { }; bit < count && bit < width; ++bit) {
        result.set(bit, Logic4::one);
    }
    return result.promoted_to_logic9();
}

bool fixed_shift_function(const FixedName name)
{
    return name == semantic::VhdlNativeName::shift_left
        || name == semantic::VhdlNativeName::shift_right;
}

// UFIXED_HIGH, SFIXED_LOW and their relatives give the index bounds of an
// operation's result (IEEE 1076-2019 fixed_generic_pkg).
bool fixed_bound_function(const FixedName name)
{
    using Name = semantic::VhdlNativeName;
    return name == Name::ufixed_high || name == Name::ufixed_low
        || name == Name::sfixed_high || name == Name::sfixed_low;
}

// The operators of the fixed types, by the operator symbol of the node
// (IEEE 1076-2019 9.2; gate BD2 E7.1): the callee is already known to be
// the fixed_generic_pkg operator, so the symbol only selects within it.
// "rem" and "mod" (fixed_generic_pkg-body :713-912).
bool fixed_remainder_operator(const support::VhdlOperator op)
{
    return op == support::VhdlOperator::rem;
}

bool fixed_modulo_operator(const support::VhdlOperator op)
{
    return op == support::VhdlOperator::mod;
}

bool fixed_arithmetic_operator(const support::VhdlOperator op)
{
    return op == support::VhdlOperator::plus
        || op == support::VhdlOperator::minus
        || support::is_multiplying(op);
}

bool fixed_relational_operator(const support::VhdlOperator op)
{
    return support::is_relational(op);
}

// The widest intermediate value the division and remainder lowerings build;
// SimIR registers are 32-bit wide and anything near the limit is a mistake.
constexpr std::int64_t fixed_work_limit = std::int64_t { 1 } << 24;

// The REAL conversions of the package body (fixed_generic_pkg-body
// :2579-2694) of a constant: the value is truncated to `guard_bits` bits
// below the right index (a negative REAL is taken as its magnitude and
// negated in two's complement), then round_fixed (ties to even on the guard
// bits, :209-281) when `round`; an overflow saturates or wraps.
struct FixedRealResult {
    PackedLogic4 value;
    bool negative_argument { };
    // The value is beyond the range: the body warns "vector truncated"
    // (:2589-2592, :2638-2641).
    bool truncated { };
};

std::optional<FixedRealResult> fixed_real_constant(const double arg,
    const std::int64_t left, const std::int64_t right,
    const bool signed_result, const std::int64_t guard_bits,
    const bool round, const bool saturate)
{
    if (left < right || guard_bits < 0 || guard_bits > 30
        || std::isnan(arg)) {
        return std::nullopt;
    }
    const auto width = left - right + 1;
    // The truncated value must fit 62 bits: the bits of the result, the
    // guard bits and one sign bit.
    if (width + guard_bits + 1 > 62 || left > 1000 || right < -1000) {
        return std::nullopt;
    }
    const auto result_width = static_cast<std::size_t>(width);
    const auto bits = [&](const std::int64_t value) {
        PackedLogic4 result(result_width, Logic4::zero);
        for (std::size_t bit { }; bit < result_width; ++bit) {
            if (((static_cast<std::uint64_t>(value) >> bit) & 1U) != 0U) {
                result.set(bit, Logic4::one);
            }
        }
        return result.promoted_to_logic9();
    };
    const auto saturated = [&](const bool negative) {
        PackedLogic4 result(result_width, Logic4::one);
        if (signed_result) {
            result.set(result_width - 1U,
                negative ? Logic4::one : Logic4::zero);
            if (negative) {
                for (std::size_t bit { }; bit + 1U < result_width; ++bit) {
                    result.set(bit, Logic4::zero);
                }
            }
        }
        return result.promoted_to_logic9();
    };
    FixedRealResult outcome { PackedLogic4(result_width, Logic4::zero)
                                  .promoted_to_logic9(),
        false };
    double presult { };
    if (!signed_result) {
        if (arg < 0.0) {
            outcome.negative_argument = true;
            return outcome;
        }
        presult = arg;
        const auto limit = std::ldexp(1.0, static_cast<int>(left + 1));
        if (presult >= limit) {
            outcome.truncated = true;
            if (saturate || std::isinf(presult)) {
                outcome.value = saturated(false);
                return outcome;
            }
            presult = std::fmod(presult, limit);
        }
    } else {
        const auto limit = std::ldexp(1.0, static_cast<int>(left));
        if (arg >= limit || arg < -limit) {
            outcome.truncated = true;
            if (saturate || std::isinf(arg)) {
                outcome.value = saturated(arg < 0.0);
                return outcome;
            }
            presult = std::fmod(std::fabs(arg), 2.0 * limit);
        } else {
            presult = std::fabs(arg);
        }
    }
    const auto scaled = std::floor(
        std::ldexp(presult, static_cast<int>(guard_bits - right)));
    if (!(scaled < 0x1p62)) {
        return std::nullopt;
    }
    auto truncated = static_cast<std::int64_t>(scaled);
    if (signed_result && arg < 0.0) {
        truncated = -truncated;
    }
    auto base = truncated >> guard_bits;
    if (guard_bits > 0 && round) {
        const auto remainder
            = truncated & ((std::int64_t { 1 } << guard_bits) - 1);
        const auto top = ((remainder >> (guard_bits - 1)) & 1) != 0;
        const auto lower
            = (remainder & ((std::int64_t { 1 } << (guard_bits - 1)) - 1)) != 0;
        if (top && ((base & 1) != 0 || lower)) {
            ++base;
            // round_fixed: a carry out of the result saturates.
            const auto overflow = signed_result
                ? base > (std::int64_t { 1 } << (width - 1)) - 1
                : base >= (std::int64_t { 1 } << width);
            if (overflow && saturate) {
                outcome.value = saturated(false);
                return outcome;
            }
        }
    }
    outcome.value = bits(base);
    return outcome;
}

} // namespace

// The register-level toolkit of the family: constants, one-bit conditions and
// per-bit classification of std_ulogic values.
struct HirVhdlFixedKit {
    using Domain = frontend::ValueDomain;
    using Logic9 = runtime::Logic9;
    Lowerer& l;

    RegisterId logic(const RegisterId value)
    {
        return l.lower_hir_vhdl_fixed_logic(value);
    }
    RegisterId filled(const std::size_t width, const Logic9 state)
    {
        PackedLogic4 value(width);
        value.fill(state);
        return l.load_constant(std::move(value), Domain::Logic9);
    }
    // One-element state constants are loaded once per kit (one lowering).
    std::array<std::optional<RegisterId>, 9U> states_ { };
    RegisterId state(const Logic9 value)
    {
        auto& cached = states_[static_cast<std::size_t>(value)];
        if (!cached) {
            cached = filled(1U, value);
        }
        return *cached;
    }
    // The matching equality of two one-element std_ulogic values as a
    // std_ulogic: '0' for a known mismatch, 'U', 'X', else '1'; a '-' in
    // either operand matches (IEEE 1076-2008 9.2.3, std_logic_1164-body
    // :509-576 table; BinaryOperator::vhdl_match_equal on Logic9).
    RegisterId match(const RegisterId lhs, const RegisterId rhs,
        const std::size_t width = 1U)
    {
        return bin(BinaryOperator::vhdl_match_equal, lhs, rhs, width,
            Domain::Logic9);
    }
    RegisterId flag() { return l.allocate_register(1U, Domain::Boolean); }
    RegisterId truth(const bool value)
    {
        return l.load_integer(value ? 1 : 0, 1U, Domain::Boolean);
    }
    RegisterId bin(const BinaryOperator operation, const RegisterId lhs,
        const RegisterId rhs, const std::size_t width, const Domain domain)
    {
        const auto destination = l.allocate_register(width, domain);
        l.process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    }
    RegisterId flag_op(const BinaryOperator operation, const RegisterId lhs,
        const RegisterId rhs)
    {
        return bin(operation, lhs, rhs, 1U, Domain::Boolean);
    }
    RegisterId either(const RegisterId lhs, const RegisterId rhs)
    {
        return flag_op(BinaryOperator::bit_or, lhs, rhs);
    }
    RegisterId both(const RegisterId lhs, const RegisterId rhs)
    {
        return flag_op(BinaryOperator::bit_and, lhs, rhs);
    }
    RegisterId negate(const RegisterId value)
    {
        const auto destination = flag();
        l.process_.operations.emplace_back(UnaryNot { destination, value });
        return destination;
    }
    // The one-element value `element` is exactly the state `value`.
    RegisterId is(const RegisterId element, const Logic9 value)
    {
        return flag_op(BinaryOperator::case_equal, element, state(value));
    }
    RegisterId pick(const RegisterId condition, const RegisterId when_true,
        const RegisterId when_false, const std::size_t width,
        const Domain domain)
    {
        const auto destination = l.allocate_register(width, domain);
        l.process_.operations.emplace_back(ConditionalSelect {
            destination, condition, when_true, when_false });
        return destination;
    }
    RegisterId pick_state(const RegisterId condition, const Logic9 when_true,
        const RegisterId when_false)
    {
        return pick(condition, state(when_true), when_false, 1U,
            Domain::Logic9);
    }
    RegisterId bit(const RegisterId value, const std::size_t offset)
    {
        const auto destination = l.allocate_register(1U, Domain::Logic9);
        l.process_.operations.emplace_back(Extract { destination, value,
            static_cast<std::uint32_t>(offset), 1U });
        return destination;
    }
    RegisterId slice(const RegisterId value, const std::size_t offset,
        const std::size_t width)
    {
        return l.lower_hir_vhdl_fixed_bits(value, offset, width);
    }
    RegisterId concat(std::vector<RegisterId> parts, const std::size_t width)
    {
        if (parts.size() == 1U) {
            return parts.front();
        }
        const auto destination = l.allocate_register(width, Domain::Logic9);
        l.process_.operations.emplace_back(Concatenate { destination,
            std::move(parts), static_cast<std::uint32_t>(width) });
        return destination;
    }
    RegisterId repeat(const RegisterId element, const std::size_t count)
    {
        return concat(std::vector<RegisterId>(count, element), count);
    }
    RegisterId invert(const RegisterId value)
    {
        const auto destination = l.allocate_register(
            l.register_width(value), Domain::Logic9);
        l.process_.operations.emplace_back(UnaryNot { destination, value });
        return destination;
    }
    // TO_01 of a known vector: 'L' and 'H' become '0' and '1' (the and with
    // itself keeps every 0 and 1 and maps L and H by the 1164 table).
    RegisterId normalized(const RegisterId value, const std::size_t width)
    {
        return bin(BinaryOperator::bit_and, value, value, width,
            Domain::Logic9);
    }
    // Is_X of a vector (U X Z W -): the value xor itself is all '0' exactly
    // without such an element.
    RegisterId metavalue(const RegisterId value, const std::size_t width)
    {
        const auto cleared = bin(BinaryOperator::bit_xor, value, value, width,
            Domain::Logic9);
        return negate(flag_op(BinaryOperator::case_equal, cleared,
            filled(width, Logic9::zero)));
    }
    RegisterId one_class(const RegisterId element)
    {
        return either(is(element, Logic9::one), is(element, Logic9::h));
    }
    RegisterId zero_class(const RegisterId element)
    {
        return either(is(element, Logic9::zero), is(element, Logic9::l));
    }
    // X, Z or W.
    RegisterId meta_class(const RegisterId element)
    {
        return either(either(is(element, Logic9::x), is(element, Logic9::z)),
            is(element, Logic9::w));
    }
    // The value at `width` bits with its binary point at index `right`.
    RegisterId align(const RegisterId value,
        const Lowerer::HirVhdlFixedRange& range, const std::int64_t right,
        const std::size_t width)
    {
        return l.lower_hir_vhdl_fixed_shift(ShiftOperator::logical_left,
            logic(l.resize_register(value, width, range.signed_value)),
            static_cast<std::size_t>(range.right - right));
    }

    // A one-element std_ulogic reduction of a vector by the 1164 tables
    // (nine-valued Reduction, E2 F7).
    RegisterId reduce(const ReductionOperator operation,
        const RegisterId value)
    {
        const auto destination = l.allocate_register(1U, Domain::Logic9);
        l.process_.operations.emplace_back(
            Reduction { operation, destination, logic(value) });
        return destination;
    }
    // or (to_sulv (v)) = '1': an element is '1' or 'H'.
    RegisterId any_one(const RegisterId value)
    {
        return is(reduce(ReductionOperator::bit_or, value), Logic9::one);
    }
    // and (to_sulv (v)) = '0': an element is '0' or 'L'.
    RegisterId any_zero(const RegisterId value)
    {
        return is(reduce(ReductionOperator::bit_and, value), Logic9::zero);
    }

    // RESIZE (arg, left_index, right_index, overflow_style, round_style)
    // exactly as fixed_generic_pkg-body :3312-3475 computes it: the elements
    // kept are copied as they are (metavalues, 'L' and 'H' included), the
    // saturation tests are the body's reductions, and rounding is
    // round_fixed / round_up (:160-261).
    RegisterId body_resize(RegisterId value,
        const Lowerer::HirVhdlFixedRange& from, std::int64_t left,
        std::int64_t right, const Lowerer::HirVhdlFixedStyle& style);
    // round_fixed (arg, remainder, overflow_style) (:191-261).
    RegisterId round_fixed(RegisterId arg, std::size_t width,
        RegisterId remainder, std::size_t remainder_width, bool signed_value,
        bool saturate, const Lowerer::HirVhdlFixedRange& range);

    // TO_STRING, TO_HSTRING (group 4) and TO_OSTRING (group 3) of a fixed
    // value (body :5869-6083).
    std::optional<StringRegisterId> text(
        const semantic::ExpressionId operand, const std::int64_t group);
    // TO_STRING (and its aliases TO_BSTRING, TO_BINARY_STRING) of a FLOAT
    // value (float_generic_pkg-body :5584-5602): the sign, ':', the exponent,
    // ':', the fraction.
    std::optional<StringRegisterId> float_text(
        semantic::ExpressionId operand);
};

RegisterId HirVhdlFixedKit::round_fixed(const RegisterId arg,
    const std::size_t width, const RegisterId remainder,
    const std::size_t remainder_width, const bool signed_value,
    const bool saturate, const Lowerer::HirVhdlFixedRange& range)
{
    // rounds: remainder'high = '1' and (arg'low = '1' or a '1'/'H' below
    // it); a one-element remainder: arg'low = '1' and remainder = '1'. The
    // tests are std_ulogic equalities: 'H' is not '1'.
    const auto lowest = bit(arg, 0U);
    const auto top = bit(remainder, remainder_width - 1U);
    const auto rounds = remainder_width > 1U
        ? both(is(top, Logic9::one),
              either(is(lowest, Logic9::one),
                  any_one(slice(remainder, 0U, remainder_width - 1U))))
        : both(is(lowest, Logic9::one), is(top, Logic9::one));
    // round_up: arg (sign-extended for sfixed) + 1 through NUMERIC_STD "+",
    // whose TO_01 (XMAP 'X') turns any metavalue into an all-'X' sum; 'L'
    // and 'H' add as '0' and '1'.
    const auto meta = metavalue(arg, width);
    const auto clean = normalized(arg, width);
    const auto arg_top = bit(arg, width - 1U);
    const auto extended = concat(
        { signed_value ? bit(clean, width - 1U) : state(Logic9::zero),
            clean },
        width + 1U);
    PackedLogic4 one_bits(width + 1U, Logic4::zero);
    one_bits.set(0U, Logic4::one);
    const auto sum = bin(BinaryOperator::add_unsigned, extended,
        l.load_constant(one_bits.promoted_to_logic9(), Domain::Logic9),
        width + 1U, Domain::Logic9);
    const auto rounded = pick(meta, filled(width, Logic9::x),
        slice(sum, 0U, width), width, Domain::Logic9);
    const auto result = pick(rounds, rounded, arg, width, Domain::Logic9);
    if (!saturate) {
        return result;
    }
    // ufixed: overflowx = resuns(high) = '1' (never for an all-'X' sum).
    // sfixed: overflowx = arg(high) /= ress(high-1) and or (ress) /= '0';
    // for an all-'X' ress that is arg(high) /= 'X'.
    RegisterId overflow;
    if (!signed_value) {
        overflow = both(negate(meta), is(bit(sum, width), Logic9::one));
    } else {
        const auto changed = negate(flag_op(BinaryOperator::case_equal,
            arg_top, bit(sum, width - 1U)));
        const auto nonzero = negate(flag_op(BinaryOperator::case_equal, sum,
            filled(width + 1U, Logic9::zero)));
        overflow = pick(meta, negate(is(arg_top, Logic9::x)),
            both(changed, nonzero), 1U, Domain::Boolean);
    }
    const auto saturated = signed_value
        ? pick(is(arg_top, Logic9::zero),
              l.lower_hir_vhdl_fixed_saturated(range, false),
              l.lower_hir_vhdl_fixed_saturated(range, true), width,
              Domain::Logic9)
        : l.lower_hir_vhdl_fixed_saturated(range, false);
    return pick(both(rounds, overflow), saturated, result, width,
        Domain::Logic9);
}

RegisterId HirVhdlFixedKit::body_resize(const RegisterId raw,
    const Lowerer::HirVhdlFixedRange& from, const std::int64_t left,
    const std::int64_t right, const Lowerer::HirVhdlFixedStyle& style)
{
    const auto value = logic(raw);
    const bool signed_value = from.signed_value;
    const auto high = from.left;
    const auto low = from.right;
    const auto width = static_cast<std::size_t>(left - right + 1);
    const Lowerer::HirVhdlFixedRange range { left, right, signed_value };
    // invec (top downto bottom).
    const auto part = [&](const std::int64_t top, const std::int64_t bottom) {
        return slice(value, static_cast<std::size_t>(bottom - low),
            static_cast<std::size_t>(top - bottom + 1));
    };
    const auto sign = bit(value, static_cast<std::size_t>(high - low));
    // result (top downto bottom) := invec (top downto bottom); the elements
    // above it are the sign extension of an sfixed (else '0'), those below
    // it '0'.
    const auto place = [&](const std::int64_t top, const std::int64_t bottom) {
        std::vector<RegisterId> parts;
        if (left > top) {
            const auto count = static_cast<std::size_t>(left - top);
            parts.push_back(signed_value ? repeat(sign, count)
                                         : filled(count, Logic9::zero));
        }
        parts.push_back(part(top, bottom));
        if (bottom > right) {
            parts.push_back(filled(
                static_cast<std::size_t>(bottom - right), Logic9::zero));
        }
        return concat(std::move(parts), width);
    };
    const auto saturate_positive = [&] {
        return l.lower_hir_vhdl_fixed_saturated(range, false);
    };
    const auto saturate_negative = [&] {
        return l.lower_hir_vhdl_fixed_saturated(range, true);
    };
    RegisterId copied { };
    bool needs_rounding { };
    std::optional<RegisterId> overflow;
    RegisterId saturated { };
    if (right > high) {
        // Every element lies below the result: zeros (sfixed: the sign),
        // rounded when the result's lowest index is arghigh + 1.
        copied = signed_value ? repeat(sign, width)
                              : filled(width, Logic9::zero);
        needs_rounding = style.round && right == high + 1;
    } else if (left < low) {
        // Every element lies above the result: 0, or with fixed_saturate
        // and a '1'/'H' element the saturated value (sfixed: negative
        // unless invec(arghigh) = '0').
        const auto zero = filled(width, Logic9::zero);
        if (!style.saturate) {
            return zero;
        }
        const auto bound = signed_value
            ? pick(is(sign, Logic9::zero), saturate_positive(),
                  saturate_negative(), width, Domain::Logic9)
            : saturate_positive();
        return pick(any_one(value), bound, zero, width, Domain::Logic9);
    } else if (high > left) {
        copied = place(left, std::max(low, right));
        needs_rounding = style.round && right > low;
        if (style.saturate) {
            if (!signed_value) {
                overflow = any_one(part(high, left + 1));
                saturated = saturate_positive();
            } else {
                // invec(arghigh) = '0': a '1'/'H' in (arghigh-1 downto
                // left_index) saturates positive; otherwise a '0'/'L' there
                // saturates negative.
                const auto positive = is(sign, Logic9::zero);
                const auto rest = part(high - 1, left);
                overflow = pick(positive, any_one(rest), any_zero(rest), 1U,
                    Domain::Boolean);
                saturated = pick(positive, saturate_positive(),
                    saturate_negative(), width, Domain::Logic9);
            }
        }
    } else {
        copied = place(high, std::max(low, right));
        needs_rounding = style.round && right > low;
    }
    auto result = copied;
    if (needs_rounding) {
        result = round_fixed(copied, width, part(right - 1, low),
            static_cast<std::size_t>(right - low), signed_value,
            style.saturate, range);
    }
    if (overflow) {
        result = pick(*overflow, saturated, result, width, Domain::Logic9);
    }
    return result;
}

std::optional<Lowerer::HirVhdlFixedRange> Lowerer::hir_vhdl_fixed_range(
    const semantic::ExpressionId expression_id,
    const std::size_t depth) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // E2 F1b: the vector-valued shift, logical, mapping and FROM_STRING
    // operations of the package.
    if (const auto misc = hir_vhdl_fixed_misc_range(expression_id, depth)) {
        return misc;
    }
    if (source.kind == semantic::vhdl::ExpressionKind::binary) {
        if (!fixed_arithmetic_operator(source.operator_symbol)
            || !is_hir_vhdl_fixed_operator(expression_id)) {
            return std::nullopt;
        }
        const auto lhs = support::with_stack([&] { return hir_vhdl_fixed_operand_range_for(
            source.operands[0], source.operands[1], false, depth + 1U); });
        const auto rhs = support::with_stack([&] { return hir_vhdl_fixed_operand_range_for(
            source.operands[1], source.operands[0], false, depth + 1U); });
        if (!lhs || !rhs) {
            return std::nullopt;
        }
        // The result ranges of the fixed_generic_pkg operators.
        const auto signed_value = lhs->signed_value;
        if (fixed_remainder_operator(source.operator_symbol)
            || fixed_modulo_operator(source.operator_symbol)) {
            // "rem": (min(a,c) downto min(b,d)); "mod" of ufixed the same,
            // of sfixed (c downto min(b,d)) (fixed_generic_pkg-body
            // :713-912).
            const auto right = std::min(lhs->right, rhs->right);
            return HirVhdlFixedRange {
                fixed_modulo_operator(source.operator_symbol) && signed_value
                    ? rhs->left
                    : std::min(lhs->left, rhs->left),
                right, signed_value };
        }
        if (source.operator_symbol == support::VhdlOperator::times) {
            return HirVhdlFixedRange { lhs->left + rhs->left + 1,
                lhs->right + rhs->right, signed_value };
        }
        if (source.operator_symbol == support::VhdlOperator::divide) {
            return signed_value
                ? HirVhdlFixedRange { lhs->left - rhs->right + 1,
                      lhs->right - rhs->left, true }
                : HirVhdlFixedRange { lhs->left - rhs->right,
                      lhs->right - rhs->left - 1, false };
        }
        return HirVhdlFixedRange { std::max(lhs->left, rhs->left) + 1,
            std::min(lhs->right, rhs->right), signed_value };
    }
    if (is_hir_vhdl_fixed_unary(expression_id)) {
        // "-" and "abs" of sfixed grow the vector by one bit
        // (fixed_generic_pkg-body :399-435).
        const auto operand = support::with_stack([&] { return hir_vhdl_fixed_range(
            source.operands.front(), depth + 1U); });
        if (!operand) {
            return std::nullopt;
        }
        return HirVhdlFixedRange { operand->left + 1, operand->right, true };
    }
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && is_hir_vhdl_fixed_function(expression_id)) {
        return support::with_stack([&] { return hir_vhdl_fixed_call_range(expression_id, depth + 1U); });
    }
    auto subtype = hir_vhdl_expression_subtype(expression_id);
    if (!subtype) {
        return std::nullopt;
    }
    subtype = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
    // UFIXED / SFIXED by the native declaration on the mark's subtype chain
    // (6.3: a subtype of SFIXED, a generic type bound to it), else the type
    // identity stamped where the mark is written.
    if (subtype->type_mark.target.valid()) {
        if (const auto* const entry = semantic::vhdl_native_type_of(
                *specialized_hir_unit_, subtype->type_mark.target)) {
            if (const auto provided = semantic::vhdl_native_provided_type(
                    *entry);
                provided == semantic::vhdl::ProvidedType::ufixed
                || provided == semantic::vhdl::ProvidedType::sfixed) {
                subtype->provided_type = provided;
            }
        }
    }
    if (!fixed_subtype_name(*subtype)) {
        if (elaboration_detail::trace_lowering_failures()) {
            std::cerr << "[fsim-hir-lower] vhdl-fixed-range-rejected mark="
                      << subtype->type_mark.spelling << " target="
                      << subtype->type_mark.target.value() << " provided="
                      << static_cast<unsigned>(subtype->provided_type)
                      << " constraints=" << subtype->constraints.size()
                      << '\n';
        }
        return std::nullopt;
    }
    const auto constraint = std::ranges::find_if(subtype->constraints,
        [](const semantic::vhdl::RangeConstraint& candidate) {
            return candidate.kind == semantic::vhdl::RangeKind::array_index
                || candidate.kind == semantic::vhdl::RangeKind::discrete;
        });
    if (constraint == subtype->constraints.end()
        && source.kind == semantic::vhdl::ExpressionKind::call) {
        // A user function with an unconstrained fixed result has the range
        // its body proves for this call.
        const auto shape = hir_vhdl_function_result_shape(
            expression_id, hir_process_scope_);
        if (shape && !shape->record && !shape->null_range
            && shape->range.descending
            && shape->range.left >= shape->range.right) {
            return HirVhdlFixedRange { shape->range.left,
                shape->range.right, signed_fixed_subtype(*subtype) };
        }
        return std::nullopt;
    }
    if (constraint == subtype->constraints.end()) {
        // An object of an unconstrained fixed subtype, such as an element of
        // a record formal, has the range of the value it holds.
        const auto shape = source.kind != semantic::vhdl::ExpressionKind::call
            ? hir_vhdl_shape(expression_id)
            : std::nullopt;
        if (shape && shape->ranges.size() == 1U && shape->ranges.front()
            && shape->ranges.front()->descending
            && shape->ranges.front()->left >= shape->ranges.front()->right) {
            return HirVhdlFixedRange { shape->ranges.front()->left,
                shape->ranges.front()->right, signed_fixed_subtype(*subtype) };
        }
        return std::nullopt;
    }
    if (!constraint->descending) {
        return std::nullopt;
    }
    const auto left = hir_range_left(*constraint);
    const auto right = hir_range_right(*constraint);
    if (!left || !right || *left < *right) {
        return std::nullopt;
    }
    return HirVhdlFixedRange { *left, *right,
        signed_fixed_subtype(*subtype) };
}

bool Lowerer::hir_vhdl_fixed_subtype(
    const semantic::vhdl::SubtypeIndication& subtype)
{
    return fixed_subtype_name(subtype);
}

std::optional<Lowerer::HirVhdlFixedRange>
Lowerer::hir_vhdl_fixed_call_range(
    const semantic::ExpressionId expression_id,
    const std::size_t depth) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (const auto misc = hir_vhdl_fixed_misc_range(expression_id, depth)) {
        return misc;
    }
    const auto name = fixed_native_name(hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg));
    if (fixed_shift_function(name)) {
        return support::with_stack([&] { return hir_vhdl_fixed_range(source.operands.front(), depth + 1U); });
    }
    using Name = semantic::VhdlNativeName;
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    const auto operand_range = [&](const std::size_t index) {
        return index < source.operands.size()
            ? support::with_stack([&] { return hir_vhdl_fixed_range(
                  source.operands[index], depth + 1U); })
            : std::optional<HirVhdlFixedRange> { };
    };
    if (native != nullptr) {
        // The result ranges the package body gives DIVIDE, RECIPROCAL,
        // REMAINDER, MODULO, SCALB and SATURATE (fixed_generic_pkg-body
        // :592-912, :978-1016, :2910-2954).
        switch (native->name) {
        case Name::divide: {
            const auto lhs = operand_range(0U);
            const auto rhs = operand_range(1U);
            if (!lhs || !rhs) {
                return std::nullopt;
            }
            return lhs->signed_value
                ? HirVhdlFixedRange { lhs->left - rhs->right + 1,
                      lhs->right - rhs->left, true }
                : HirVhdlFixedRange { lhs->left - rhs->right,
                      lhs->right - rhs->left - 1, false };
        }
        case Name::reciprocal: {
            const auto arg = operand_range(0U);
            if (!arg) {
                return std::nullopt;
            }
            return arg->signed_value
                ? HirVhdlFixedRange { 1 - arg->right, -arg->left, true }
                : HirVhdlFixedRange { -arg->right, -arg->left - 1, false };
        }
        case Name::remainder:
        case Name::modulo: {
            const auto lhs = operand_range(0U);
            const auto rhs = operand_range(1U);
            if (!lhs || !rhs) {
                return std::nullopt;
            }
            return HirVhdlFixedRange {
                native->name == Name::modulo && lhs->signed_value
                    ? rhs->left
                    : std::min(lhs->left, rhs->left),
                std::min(lhs->right, rhs->right), lhs->signed_value };
        }
        case Name::scalb: {
            const auto arg = operand_range(0U);
            const auto shift = source.operands.size() == 2U
                ? hir_constant_integer(source.operands[1])
                : std::nullopt;
            if (!arg || !shift) {
                return std::nullopt;
            }
            return HirVhdlFixedRange { arg->left + *shift,
                arg->right + *shift, arg->signed_value };
        }
        case Name::saturate: {
            // The sign of the result is the one of the type the call
            // denotes (the overloads differ in their result only).
            auto subtype = hir_vhdl_expression_subtype(expression_id);
            if (subtype) {
                subtype = hir_effective_vhdl_subtype(*subtype).value_or(
                    *subtype);
            }
            if (source.operands.size() == 1U) {
                return operand_range(0U);
            }
            if (source.operands.size() != 2U || !subtype
                || !fixed_subtype_name(*subtype)) {
                return std::nullopt;
            }
            const auto left = hir_constant_integer(source.operands[0]);
            const auto right = hir_constant_integer(source.operands[1]);
            if (!left || !right || *left < *right) {
                return std::nullopt;
            }
            return HirVhdlFixedRange { *left, *right,
                signed_fixed_subtype(*subtype) };
        }
        default:
            break;
        }
    }
    const bool is_resize = native != nullptr && native->name == Name::resize;
    const bool is_to_sfixed = native != nullptr
        && native->name == Name::to_sfixed;
    const bool is_conversion = is_to_sfixed
        || (native != nullptr && native->name == Name::to_ufixed);
    if (!is_conversion && !is_resize && !fixed_binary_string_function(name)) {
        return std::nullopt;
    }
    auto signed_value = is_to_sfixed;
    if (is_resize) {
        // The overload, and so the result's signedness, follows the
        // operand's type; its bounds come from the size arguments alone.
        if (const auto operand = operand_range(0U)) {
            signed_value = operand->signed_value;
        } else {
            auto subtype = hir_vhdl_expression_subtype(
                source.operands.front());
            if (subtype) {
                subtype = hir_effective_vhdl_subtype(*subtype).value_or(
                    *subtype);
            }
            if (!subtype || !fixed_subtype_name(*subtype)) {
                return std::nullopt;
            }
            signed_value = signed_fixed_subtype(*subtype);
        }
    }
    if (source.operands.size() == 1U && !fixed_binary_string_function(name)
        && !is_resize) {
        // TO_SFIXED (ufixed) grows one bit (:2770-2789); TO_UFIXED (sfixed)
        // is local to the package body, no call can reach it. TO_UFIXED
        // (UNSIGNED) and TO_SFIXED (SIGNED) index (length-1 downto 0)
        // (:2720-2769).
        if (const auto operand = operand_range(0U)) {
            if (!is_to_sfixed || operand->signed_value) {
                return std::nullopt;
            }
            return HirVhdlFixedRange { operand->left + 1, operand->right,
                true };
        }
        const auto width = hir_expression_width(
            source.operands.front(), hir_process_scope_);
        if (!width || *width == 0U) {
            return std::nullopt;
        }
        return HirVhdlFixedRange { static_cast<std::int64_t>(*width) - 1, 0,
            signed_value };
    }
    if (source.operands.size() == 3U && !is_resize
        && !fixed_binary_string_function(name) && operand_range(0U)) {
        // No overload of TO_UFIXED or TO_SFIXED takes a fixed value and two
        // bounds.
        return std::nullopt;
    }
    if (source.operands.size() >= 3U) {
        // (arg, left, right [, overflow_style, round_style [, guard_bits]])
        // or (arg, size_res [, overflow_style, round_style [, guard_bits]]).
        if (const auto size = operand_range(1U)) {
            return HirVhdlFixedRange { size->left, size->right,
                signed_value };
        }
        const auto left = hir_constant_integer(source.operands[1]);
        const auto right = hir_constant_integer(source.operands[2]);
        if (!left || !right || *left < *right) {
            return std::nullopt;
        }
        return HirVhdlFixedRange { *left, *right, signed_value };
    }
    if (source.operands.size() != 2U || fixed_binary_string_function(name)) {
        return std::nullopt;
    }
    // A size_res argument gives its own range; an integer one is the left
    // index of a result whose right index defaults to zero.
    if (const auto size = operand_range(1U)) {
        return HirVhdlFixedRange { size->left, size->right, signed_value };
    }
    if (!is_resize) {
        if (const auto left = hir_constant_integer(source.operands[1]);
            left && *left >= 0) {
            return HirVhdlFixedRange { *left, 0, signed_value };
        }
    }
    return std::nullopt;
}

std::optional<Lowerer::HirVhdlFixedRange>
Lowerer::hir_vhdl_fixed_operand_range(
    const semantic::ExpressionId operand,
    const semantic::ExpressionId other,
    const std::size_t depth) const
{
    return hir_vhdl_fixed_operand_range_for(operand, other, false, depth);
}

std::optional<Lowerer::HirVhdlFixedRange>
Lowerer::hir_vhdl_fixed_operand_range_for(
    const semantic::ExpressionId operand,
    const semantic::ExpressionId other,
    const bool comparison,
    const std::size_t depth) const
{
    if (auto range = hir_vhdl_fixed_range(operand, depth)) {
        return range;
    }
    const auto partner = hir_vhdl_fixed_range(other, depth);
    if (!partner) {
        return std::nullopt;
    }
    // "+" (L : SFIXED; R : REAL) is L + TO_SFIXED (R, L'HIGH, L'LOW), and
    // with an INTEGER, L + TO_SFIXED (R, L'HIGH, 0).
    if (hir_vhdl_expression_is_real(operand)) {
        return partner;
    }
    if (hir_expression_domain(operand, hir_process_scope_)
        == std::optional { frontend::ValueDomain::Integer }) {
        if (comparison) {
            // The relational and matching operators with an INTEGER:
            // l OP to_ufixed (r, l'high, l'low) (:4100-5002).
            return partner;
        }
        return HirVhdlFixedRange { std::max<std::int64_t>(partner->left, 0),
            0, partner->signed_value };
    }
    return std::nullopt;
}

std::optional<Lowerer::HirVhdlFixedRange>
Lowerer::hir_vhdl_fixed_match_operand_range(
    const semantic::ExpressionId operand,
    const semantic::ExpressionId other) const
{
    if (auto range = hir_vhdl_fixed_operand_range_for(operand, other, true)) {
        return range;
    }
    return hir_vhdl_fixed_null_range(operand);
}

std::optional<Lowerer::HirVhdlFixedRange> Lowerer::hir_vhdl_fixed_null_range(
    const semantic::ExpressionId operand) const
{
    auto subtype = hir_vhdl_expression_subtype(operand);
    if (!subtype) {
        return std::nullopt;
    }
    subtype = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
    if (subtype->type_mark.target.valid()) {
        if (const auto* const entry = semantic::vhdl_native_type_of(
                *specialized_hir_unit_, subtype->type_mark.target)) {
            if (const auto provided = semantic::vhdl_native_provided_type(
                    *entry);
                provided == semantic::vhdl::ProvidedType::ufixed
                || provided == semantic::vhdl::ProvidedType::sfixed) {
                subtype->provided_type = provided;
            }
        }
    }
    if (!fixed_subtype_name(*subtype)) {
        return std::nullopt;
    }
    const auto constraint = std::ranges::find_if(subtype->constraints,
        [](const semantic::vhdl::RangeConstraint& candidate) {
            return candidate.kind == semantic::vhdl::RangeKind::array_index
                || candidate.kind == semantic::vhdl::RangeKind::discrete;
        });
    if (constraint == subtype->constraints.end() || !constraint->descending) {
        return std::nullopt;
    }
    const auto left = hir_range_left(*constraint);
    const auto right = hir_range_right(*constraint);
    if (!left || !right || *left >= *right) {
        return std::nullopt;
    }
    // A null array (5.3.2.2): `ufixed(-1 downto 0)`.
    return HirVhdlFixedRange { *left, *right,
        signed_fixed_subtype(*subtype) };
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_fixed_operand(
    const semantic::ExpressionId operand,
    const HirVhdlFixedRange& range)
{
    const auto width = static_cast<std::size_t>(range.left - range.right + 1);
    if (hir_vhdl_fixed_range(operand)) {
        return lower_hir_expression(operand, width);
    }
    const auto real = lower_hir_vhdl_float_as_real(operand);
    return real ? lower_hir_vhdl_real_to_fixed(*real, range) : std::nullopt;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_resize(
    const RegisterId value,
    const HirVhdlFixedRange& from,
    const std::int64_t left,
    const std::int64_t right,
    const HirVhdlFixedStyle style)
{
    const bool signed_value = from.signed_value;
    const auto result_width = static_cast<std::size_t>(left - right + 1);
    const auto logic = frontend::ValueDomain::Logic9;
    const auto as_logic = [&](const RegisterId candidate) {
        if (register_domain(candidate) == logic) {
            return candidate;
        }
        const auto promoted = allocate_register(
            register_width(candidate), logic);
        process_.operations.emplace_back(CopyRegister { promoted, candidate });
        return promoted;
    };
    // Every bit of the value lies below the result's least significant
    // index: the result is the value's sign.
    if (right > from.left + 1) {
        if (!signed_value) {
            return load_constant(
                PackedLogic4(result_width, Logic4::zero).promoted_to_logic9(),
                logic);
        }
        const auto sign = allocate_register(1U, logic);
        process_.operations.emplace_back(Extract { sign, value,
            static_cast<std::uint32_t>(from.left - from.right), 1U });
        return as_logic(resize_register(sign, result_width, true));
    }
    // The value at its exact binary point, with room for the rounding
    // carry and the saturation bounds.
    const auto low = std::min(from.right, right);
    const auto work_width = static_cast<std::size_t>(
        std::max(from.left, left) - low + 3);
    const auto constant = [&](PackedLogic4 bits) {
        return load_constant(std::move(bits), logic);
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs,
                            const std::size_t width) {
        const auto destination = allocate_register(width, logic);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto shift = [&](const ShiftOperator operation,
                           const RegisterId operand,
                           const std::size_t amount) {
        const auto count = load_constant(
            unsigned_value(amount, 32U), frontend::ValueDomain::Bit2);
        const auto shifted = allocate_register(register_width(operand), logic);
        process_.operations.emplace_back(
            Shift { operation, shifted, operand, count, false });
        return shifted;
    };
    auto work = as_logic(resize_register(value, work_width, signed_value));
    if (from.right > low) {
        work = shift(ShiftOperator::logical_left, work,
            static_cast<std::size_t>(from.right - low));
    }
    if (right > low && !style.round) {
        // fixed_truncate: the bits below the result's least significant
        // index drop (a shift toward minus infinity).
        work = shift(signed_value ? ShiftOperator::arithmetic_right
                                  : ShiftOperator::logical_right,
            work, static_cast<std::size_t>(right - low));
    } else if (right > low) {
        // fixed_round: to nearest, a tie to the even result.
        const auto amount = static_cast<std::size_t>(right - low);
        const auto quotient = shift(signed_value
                ? ShiftOperator::arithmetic_right
                : ShiftOperator::logical_right,
            work, amount);
        const auto remainder = binary(BinaryOperator::bit_and, work,
            constant(low_ones_value(amount, work_width)), work_width);
        const auto half = constant(one_hot_value(amount - 1U, work_width));
        const auto above = binary(BinaryOperator::greater_unsigned,
            remainder, half, 1U);
        const auto tie = binary(BinaryOperator::equal, remainder, half, 1U);
        const auto odd = allocate_register(1U, logic);
        process_.operations.emplace_back(
            Extract { odd, quotient, 0U, 1U });
        const auto rounds = binary(BinaryOperator::bit_or, above,
            binary(BinaryOperator::bit_and, tie, odd, 1U), 1U);
        work = binary(BinaryOperator::add_unsigned, quotient,
            as_logic(resize_register(rounds, work_width, false)),
            work_width);
    }
    if (!style.saturate) {
        // fixed_wrap: the low result_width bits of the value.
        return as_logic(resize_register(work, result_width, signed_value));
    }
    // fixed_saturate: a value beyond the result's range takes its bound.
    const auto magnitude_bits = signed_value ? result_width - 1U
                                             : result_width;
    const auto maximum = constant(low_ones_value(magnitude_bits, work_width));
    const auto above = binary(signed_value
            ? BinaryOperator::greater_signed
            : BinaryOperator::greater_unsigned,
        work, maximum, 1U);
    const auto saturated_high = allocate_register(work_width, logic);
    process_.operations.emplace_back(
        ConditionalSelect { saturated_high, above, maximum, work });
    work = saturated_high;
    if (signed_value) {
        auto minimum_bits = PackedLogic4(work_width, Logic4::zero);
        for (auto bit = magnitude_bits; bit < work_width; ++bit) {
            minimum_bits.set(bit, Logic4::one);
        }
        const auto minimum = constant(minimum_bits.promoted_to_logic9());
        const auto below = binary(BinaryOperator::less_signed, work,
            minimum, 1U);
        const auto saturated_low = allocate_register(work_width, logic);
        process_.operations.emplace_back(
            ConditionalSelect { saturated_low, below, minimum, work });
        work = saturated_low;
    }
    return as_logic(resize_register(work, result_width, signed_value));
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_real_to_fixed(
    const RegisterId real,
    const HirVhdlFixedRange& range)
{
    using ScalarKind = frontend::SystemVerilogScalarKind;
    const auto result_width = static_cast<std::size_t>(
        range.left - range.right + 1);
    if (range.right > 0 || -range.right >= 62) {
        return std::nullopt;
    }
    const auto scale = load_constant(
        unsigned_value(std::bit_cast<std::uint64_t>(
                           std::ldexp(1.0, static_cast<int>(-range.right))),
            64U),
        frontend::ValueDomain::Bit2);
    const auto scaled = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogScalarBinary {
        runtime::SystemVerilogScalarBinaryOperator::Multiply, scaled, real,
        scale, ScalarKind::Real, ScalarKind::Real, ScalarKind::Real });
    const auto value_bits = range.signed_value ? result_width - 1U
                                               : result_width;
    const auto limit = value_bits >= 62U
        ? (std::int64_t { 1 } << 62)
        : (std::int64_t { 1 } << value_bits);
    const auto bound = [&](const std::int64_t value) {
        return load_constant(
            unsigned_value(
                std::bit_cast<std::uint64_t>(static_cast<double>(value)), 64U),
            frontend::ValueDomain::Bit2);
    };
    const auto clamp = [&](const RegisterId value,
                           const runtime::SystemVerilogScalarBinaryOperator
                               relation,
                           const RegisterId limit_value) {
        const auto outside = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            relation, outside, value, limit_value, ScalarKind::Real,
            ScalarKind::Real, ScalarKind::None });
        const auto selected = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            selected, outside, limit_value, value });
        return selected;
    };
    auto clamped = clamp(scaled,
        runtime::SystemVerilogScalarBinaryOperator::Greater,
        bound(limit - 1));
    clamped = clamp(clamped,
        runtime::SystemVerilogScalarBinaryOperator::Less,
        bound(range.signed_value ? -limit : 0));
    const auto rounded = lower_hir_vhdl_real_to_integer(
        clamped, 64U, std::nullopt);
    auto value = resize_register(rounded, result_width, true);
    if (register_domain(value) != frontend::ValueDomain::Logic9) {
        const auto promoted = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(CopyRegister { promoted, value });
        value = promoted;
    }
    return value;
}

bool Lowerer::is_hir_vhdl_fixed_operator(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::binary
        || expression->vhdl->operands.size() != 2U
        || (!fixed_arithmetic_operator(expression->vhdl->operator_symbol)
            && !fixed_relational_operator(expression->vhdl->operator_symbol))) {
        return false;
    }
    const auto& source = *expression->vhdl;
    // The operator is the one fixed_generic_pkg declares (a stamped native of
    // any instance of it); a user overload keeps its own meaning. A generic
    // formal operator denotes its actual: the fixed package's operator when
    // bound to it (IEEE 1076-2008 6.5.6.2).
    const auto native_fixed = [&](const semantic::DeclarationId id) {
        const auto declaration = specialized_hir_unit_->find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr) {
            return false;
        }
        const auto* const entry
            = semantic::vhdl_native_of(*declaration->vhdl);
        return entry != nullptr && entry->package_id == semantic::VhdlNativePackage::ieee_fixed_generic_pkg;
    };
    if (hir_vhdl_template_native(expression_id, semantic::VhdlNativePackage::ieee_fixed_generic_pkg) == nullptr) {
        const auto formal = source.referenced_name
            ? source.referenced_name->selected
            : std::nullopt;
        const auto declaration = formal
            ? specialized_hir_unit_->find_declaration(*formal)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || declaration->vhdl->form
                != semantic::vhdl::DeclarationForm::generic_function) {
            return false;
        }
        std::optional<semantic::DeclarationId> actual;
        if (const auto* const identity
            = specialized_hir_unit_->specialization().actual_identities.find(
                *formal)) {
            actual = identity->actual_declaration;
        }
        // A formal left to its visible default (`is <>`) has no actual
        // identity; its operands being fixed values decides, as before.
        if (actual && !native_fixed(*actual)) {
            return false;
        }
    }
    const auto comparison = fixed_relational_operator(source.operator_symbol);
    const auto lhs = hir_vhdl_fixed_operand_range_for(
        source.operands[0], source.operands[1], comparison);
    const auto rhs = lhs
        ? hir_vhdl_fixed_operand_range_for(
              source.operands[1], source.operands[0], comparison)
        : std::nullopt;
    return lhs && rhs && lhs->signed_value == rhs->signed_value;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_fixed_operator(
    const semantic::ExpressionId expression_id)
{
    const ValueRestoreGuard report_prefix { hir_vhdl_native_report_prefix_ };
    hir_vhdl_native_report_prefix_
        = hir_vhdl_template_instance_path(expression_id);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto comparison = fixed_relational_operator(source.operator_symbol);
    const auto lhs_range = hir_vhdl_fixed_operand_range_for(
        source.operands[0], source.operands[1], comparison);
    const auto rhs_range = hir_vhdl_fixed_operand_range_for(
        source.operands[1], source.operands[0], comparison);
    if (!lhs_range || !rhs_range) {
        return std::nullopt;
    }
    const auto signed_value = lhs_range->signed_value;
    const auto width_of = [](const HirVhdlFixedRange& range) {
        return static_cast<std::size_t>(range.left - range.right + 1);
    };
    // SimIR register widths are 32-bit.
    constexpr std::size_t maximum_width
        = std::numeric_limits<std::uint32_t>::max();
    if (width_of(*lhs_range) > maximum_width
        || width_of(*rhs_range) > maximum_width) {
        report("FSIM-ELAB-VHFIX-002",
            "fixed-point operand width is not representable by SimIR",
            hir_source_span(source.source));
        return std::nullopt;
    }
    const auto lhs = lower_hir_vhdl_fixed_operand_in(
        expression_id, source.operands[0], *lhs_range);
    const auto rhs = lhs
        ? lower_hir_vhdl_fixed_operand_in(
              expression_id, source.operands[1], *rhs_range)
        : std::nullopt;
    if (!lhs || !rhs) {
        return std::nullopt;
    }
    const auto shift_left = [&](const RegisterId value,
                                const std::size_t amount) {
        if (amount == 0U) {
            return value;
        }
        const auto count = load_constant(
            unsigned_value(amount, 32U), frontend::ValueDomain::Bit2);
        const auto shifted = allocate_register(
            register_width(value), frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Shift {
            ShiftOperator::logical_left, shifted, value, count, false });
        return shifted;
    };
    // The operand at `width` bits with its binary point at index `right`.
    const auto aligned = [&](const RegisterId value,
                             const HirVhdlFixedRange& range,
                             const std::int64_t right,
                             const std::size_t width) {
        return shift_left(resize_register(value, width, signed_value),
            static_cast<std::size_t>(range.right - right));
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId left_value,
                            const RegisterId right_value,
                            const std::size_t width,
                            const frontend::ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(
            Binary { operation, destination, left_value, right_value });
        return destination;
    };
    if (fixed_relational_operator(source.operator_symbol)) {
        // Both values exactly, at a common binary point (the body resizes
        // both to (max(l'high, r'high) downto min(l'low, r'low)) and compares
        // the numeric_std values, :2068-2414).
        const auto right = std::min(lhs_range->right, rhs_range->right);
        const auto left = std::max(lhs_range->left, rhs_range->left) + 1;
        const auto width = static_cast<std::size_t>(left - right + 1);
        const auto a = lower_hir_vhdl_fixed_logic(
            aligned(*lhs, *lhs_range, right, width));
        const auto b = lower_hir_vhdl_fixed_logic(
            aligned(*rhs, *rhs_range, right, width));
        using Op = support::VhdlOperator;
        const auto op = source.operator_symbol;
        const auto operation = op == Op::eq ? BinaryOperator::equal
            : op == Op::ne ? BinaryOperator::not_equal
            : op == Op::lt
            ? (signed_value ? BinaryOperator::less_signed
                            : BinaryOperator::less_unsigned)
            : op == Op::le
            ? (signed_value ? BinaryOperator::less_equal_signed
                            : BinaryOperator::less_equal_unsigned)
            : op == Op::gt
            ? (signed_value ? BinaryOperator::greater_signed
                            : BinaryOperator::greater_unsigned)
            : (signed_value ? BinaryOperator::greater_equal_signed
                            : BinaryOperator::greater_equal_unsigned);
        // A metavalue operand (Is_X: U X Z W -) gives FALSE, TRUE for "/="
        // (:2080-2086, :2140-2146); L and H compare as 0 and 1 (TO_01).
        // The value xor itself is all '0' exactly without a metavalue.
        const auto zeros = load_constant(
            PackedLogic4(width, Logic4::zero).promoted_to_logic9(),
            frontend::ValueDomain::Logic9);
        const auto known = [&](const RegisterId value) {
            const auto cleared = binary(BinaryOperator::bit_xor, value,
                value, width, frontend::ValueDomain::Logic9);
            const auto flag = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, flag, cleared, zeros });
            return flag;
        };
        const auto both_known = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_and, both_known, known(a), known(b) });
        const auto normalized = [&](const RegisterId value) {
            return binary(BinaryOperator::bit_and, value, value, width,
                frontend::ValueDomain::Logic9);
        };
        const auto compared = binary(operation, normalized(a), normalized(b),
            1U, frontend::ValueDomain::Logic9);
        const auto compared_flag = allocate_register(1U,
            frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(
            CopyRegister { compared_flag, compared });
        const auto fallback = load_integer(
            source.operator_symbol == support::VhdlOperator::ne ? 1 : 0, 1U,
            frontend::ValueDomain::Boolean);
        const auto result = allocate_register(1U,
            frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(ConditionalSelect {
            result, both_known, compared_flag, fallback });
        const auto no_warning_generic = hir_vhdl_template_generic(
            expression_id, HirVhdlTemplateGeneric::fixed_no_warning);
        if (!no_warning_generic) {
            report("FSIM-ELAB-VHFIX-001",
                "the fixed_generic_pkg instance's no_warning must be a "
                "locally static constant",
                hir_source_span(source.source));
            return std::nullopt;
        }
        if (*no_warning_generic != 1) {
            const auto span = hir_source_span(source.source);
            emit_hir_vhdl_fixed_report(both_known,
                "\"" + std::string { source.text } + "\": metavalue "
                    "detected, returning "
                    + (source.operator_symbol == support::VhdlOperator::ne
                            ? "TRUE" : "FALSE"),
                AssertionSeverity::warning, span);
        }
        return result;
    }
    const auto result_range = hir_vhdl_fixed_range(expression_id);
    if (!result_range) {
        return std::nullopt;
    }
    const auto width = width_of(*result_range);
    if (source.operator_symbol == support::VhdlOperator::plus
        || source.operator_symbol == support::VhdlOperator::minus) {
        const auto a = aligned(*lhs, *lhs_range, result_range->right, width);
        const auto b = aligned(*rhs, *rhs_range, result_range->right, width);
        return binary(source.operator_symbol == support::VhdlOperator::plus
                ? BinaryOperator::add_unsigned
                : BinaryOperator::subtract_unsigned,
            a, b, width, frontend::ValueDomain::Logic9);
    }
    if (source.operator_symbol == support::VhdlOperator::times) {
        return binary(BinaryOperator::multiply_unsigned,
            resize_register(*lhs, width, signed_value),
            resize_register(*rhs, width, signed_value), width,
            frontend::ValueDomain::Logic9);
    }
    // "/", "rem" and "mod": the algorithms of the package body (DIVIDE,
    // REMAINDER, MODULO; fixed_generic_pkg-body :576-912) with the round
    // style and guard bits of the instance.
    const auto span = hir_source_span(source.source);
    const auto instance = hir_vhdl_fixed_instance(expression_id, span);
    if (!instance) {
        return std::nullopt;
    }
    const HirVhdlFixedValue left_value { *lhs, *lhs_range };
    const HirVhdlFixedValue right_value { *rhs, *rhs_range };
    std::optional<HirVhdlFixedValue> value;
    if (source.operator_symbol == support::VhdlOperator::divide) {
        value = lower_hir_vhdl_fixed_divide(left_value, right_value,
            instance->style.round, instance->guard_bits, span);
    } else if (fixed_remainder_operator(source.operator_symbol)) {
        value = lower_hir_vhdl_fixed_remainder(left_value, right_value,
            instance->style.round, instance->guard_bits, span);
    } else {
        value = lower_hir_vhdl_fixed_modulo(left_value, right_value,
            instance->style, instance->guard_bits, span);
    }
    if (!value) {
        return std::nullopt;
    }
    return resize_register(value->value, width, signed_value);
}

bool Lowerer::is_hir_vhdl_fixed_unary(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.size() != 1U
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && !(expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && expression->vhdl->operator_symbol_call))) {
        return false;
    }
    // The unary "-" and "abs" of IEEE.FIXED_GENERIC_PKG (any instance of
    // it): the stamped native identity decides, never the spelling; a
    // user overload keeps its own meaning.
    using Name = semantic::VhdlNativeName;
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    if (native == nullptr) {
        // An operator the analysis resolved to no declaration at all can
        // only be the package's: no other visible one takes an SFIXED.
        if (hir_referenced_declaration(expression_id)) {
            return false;
        }
    } else if (native->name != Name::op_minus
        && native->name != Name::op_abs) {
        return false;
    }
    const auto operand = hir_vhdl_fixed_range(
        expression->vhdl->operands.front());
    if (!operand || !operand->signed_value) {
        return false;
    }
    if (native == nullptr) {
        // Without an identity, only these two spellings can be the
        // operator.
        return expression->vhdl->operator_symbol == support::VhdlOperator::minus
            || expression->vhdl->operator_symbol
                == support::VhdlOperator::abs;
    }
    return true;
}

bool Lowerer::is_hir_vhdl_fixed_function(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    if (is_hir_vhdl_fixed_operator(expression_id)
        || is_hir_vhdl_fixed_unary(expression_id)
        || hir_vhdl_fixed_misc_kind(expression_id) != HirVhdlFixedMisc::none) {
        return true;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::call
        || !expression->vhdl->referenced_name) {
        return false;
    }
    const auto& source = *expression->vhdl;
    // The callee is a native declaration of fixed_generic_pkg (any
    // instance of it); other packages overload these names.
    const auto name = fixed_native_name(hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg));
    {
        // The operations the package body defines on fixed values: the
        // first operand is one (a SATURATE of two bounds has none).
        using Name = semantic::VhdlNativeName;
        const auto* const native = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
        if (native != nullptr
            && (native->name == Name::divide
                || native->name == Name::reciprocal
                || native->name == Name::remainder
                || native->name == Name::modulo
                || native->name == Name::scalb
                || native->name == Name::to_unsigned
                || native->name == Name::to_signed
                || native->name == Name::saturate)) {
            if (native->name == Name::saturate
                && source.operands.size() == 2U) {
                return true;
            }
            return !source.operands.empty()
                && hir_vhdl_fixed_range(source.operands.front());
        }
    }
    const bool to_integer_call = (hir_vhdl_template_native(expression_id,
                semantic::VhdlNativePackage::ieee_fixed_generic_pkg)
            != nullptr
        && hir_vhdl_template_native(expression_id,
               semantic::VhdlNativePackage::ieee_fixed_generic_pkg)->name
            == semantic::VhdlNativeName::to_integer);
    using Name = semantic::VhdlNativeName;
    const bool fixed_operand = name == Name::to_real || to_integer_call
        || fixed_shift_function(name)
        || (name == Name::resize && source.operands.size() != 3U);
    if (name != Name::to_ufixed && name != Name::to_sfixed
        && name != Name::resize
        && !fixed_binary_string_function(name) && !fixed_operand
        && !fixed_bound_function(name)) {
        return false;
    }
    // TO_REAL, TO_INTEGER, the shifts and a size_res RESIZE take a fixed
    // value; other packages overload these names.
    if (fixed_operand
        && (source.operands.empty()
            || !hir_vhdl_fixed_range(source.operands.front()))) {
        return false;
    }
    return true;
}

std::optional<Lowerer::HirVhdlIntrinsicProfile>
Lowerer::hir_vhdl_fixed_function_profile(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_fixed_function(expression_id)) {
        return std::nullopt;
    }
    if (const auto scalar = hir_vhdl_fixed_misc_profile(expression_id)) {
        return scalar;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::binary) {
        if (fixed_relational_operator(source.operator_symbol)) {
            return HirVhdlIntrinsicProfile {
                1U, frontend::ValueDomain::Boolean, false };
        }
        const auto range = hir_vhdl_fixed_range(expression_id);
        if (!range) {
            return std::nullopt;
        }
        return HirVhdlIntrinsicProfile {
            static_cast<std::size_t>(range->left - range->right + 1),
            frontend::ValueDomain::Logic9, range->signed_value };
    }
    if (is_hir_vhdl_fixed_unary(expression_id)) {
        const auto range = hir_vhdl_fixed_range(expression_id);
        if (!range) {
            return std::nullopt;
        }
        return HirVhdlIntrinsicProfile {
            static_cast<std::size_t>(range->left - range->right + 1),
            frontend::ValueDomain::Logic9, true };
    }
    {
        // TO_UNSIGNED and TO_SIGNED of a fixed value: SIZE bits, from the
        // size argument or the length of the size_res one
        // (fixed_generic_pkg-body :3061-3113).
        using Name = semantic::VhdlNativeName;
        const auto* const native = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
        if (native != nullptr
            && (native->name == Name::to_unsigned
                || native->name == Name::to_signed)) {
            if (source.operands.size() < 2U) {
                return std::nullopt;
            }
            const auto size = hir_vhdl_fixed_size_argument(
                source.operands[1]);
            if (!size || *size < 1
                || *size >= std::numeric_limits<std::uint32_t>::max()) {
                return std::nullopt;
            }
            return HirVhdlIntrinsicProfile {
                static_cast<std::size_t>(*size),
                frontend::ValueDomain::Logic9,
                native->name == Name::to_signed };
        }
    }
    const auto name = fixed_native_name(hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg));
    const bool to_integer_call = name == semantic::VhdlNativeName::to_integer;
    if (fixed_bound_function(name) || to_integer_call) {
        return HirVhdlIntrinsicProfile {
            static_cast<std::size_t>(
                frontend::vhdl_predefined_integer_storage_width(
                    vhdl_integer_standard())),
            frontend::ValueDomain::Integer,
            true,
        };
    }
    if (name == semantic::VhdlNativeName::to_real) {
        return HirVhdlIntrinsicProfile {
            64U, frontend::ValueDomain::Bit2, false };
    }
    const auto range = hir_vhdl_fixed_call_range(expression_id, 0U);
    if (!range) {
        return std::nullopt;
    }
    const auto distance = index_distance(range->left, range->right);
    if (distance >= std::numeric_limits<std::uint32_t>::max()
        || distance >= std::numeric_limits<std::size_t>::max()) {
        return std::nullopt;
    }
    return HirVhdlIntrinsicProfile {
        static_cast<std::size_t>(distance + 1U),
        frontend::ValueDomain::Logic9,
        range->signed_value,
    };
}

bool Lowerer::validate_hir_vhdl_fixed_context(
    const semantic::ExpressionId expression_id,
    const semantic::vhdl::SubtypeIndication& context)
{
    if (!is_hir_vhdl_fixed_function(expression_id)) {
        return true;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    if (source.operands.size() != 3U) {
        return true;
    }
    const auto left = hir_constant_integer(source.operands[1]);
    const auto right = hir_constant_integer(source.operands[2]);
    if (!left || !right || *left < *right) {
        return true;
    }
    const auto distance = index_distance(*left, *right);
    if (distance >= std::numeric_limits<std::uint32_t>::max()
        || distance >= std::numeric_limits<std::size_t>::max()) {
        // Let the intrinsic lowering path issue the resource diagnostic.
        // A contextual mismatch is secondary and must not suppress the
        // required unrepresentable-width error.
        return true;
    }
    const auto effective = hir_effective_vhdl_subtype(context)
        .value_or(context);
    if (!fixed_subtype_name(effective)) {
        return true;
    }
    const auto constraint = std::ranges::find_if(
        effective.constraints,
        [](const semantic::vhdl::RangeConstraint& candidate) {
            return candidate.kind
                    == semantic::vhdl::RangeKind::array_index
                || candidate.kind
                    == semantic::vhdl::RangeKind::discrete;
        });
    if (constraint == effective.constraints.end()) {
        return true;
    }
    const auto context_left = hir_range_left(*constraint);
    const auto context_right = hir_range_right(*constraint);
    if (context_left && context_right
        && *context_left == *left && *context_right == *right
        && constraint->descending) {
        return true;
    }
    report(
        "FSIM-ELAB-VHFIX-004",
        hir_vhdl_template_name(expression_id, semantic::VhdlNativePackage::ieee_fixed_generic_pkg)
            + " bounds do not match the contextual fixed-point range",
        hir_source_span(source.source));
    return false;
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_fixed_function(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (!is_hir_vhdl_fixed_function(expression_id)) {
        return { };
    }
    const ValueRestoreGuard report_prefix { hir_vhdl_native_report_prefix_ };
    hir_vhdl_native_report_prefix_
        = hir_vhdl_template_instance_path(expression_id);
    if (hir_vhdl_fixed_misc_kind(expression_id) != HirVhdlFixedMisc::none) {
        return lower_hir_vhdl_fixed_misc(expression_id, expected_width);
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    if (is_hir_vhdl_fixed_unary(expression_id)) {
        // "-" and "abs" of SFIXED: the result grows one bit (fixed_generic_pkg
        // -body :399-435).
        const auto operand_range = hir_vhdl_fixed_range(
            source.operands.front());
        if (!operand_range) {
            return { true, std::nullopt };
        }
        const auto operand = lower_hir_expression(source.operands.front(),
            static_cast<std::size_t>(
                operand_range->left - operand_range->right + 1));
        if (!operand) {
            return { true, std::nullopt };
        }
        const auto* const native = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
        const auto absolute = native != nullptr
            ? native->name == semantic::VhdlNativeName::op_abs
            : source.operator_symbol == support::VhdlOperator::abs;
        const auto value = lower_hir_vhdl_fixed_negate(
            HirVhdlFixedValue { *operand, *operand_range }, absolute);
        if (expected_width != 0U && expected_width != register_width(value.value)) {
            report("FSIM-ELAB-VHFIX-004",
                "fixed-point result bounds do not match the contextual "
                "fixed-point range",
                hir_source_span(source.source));
            return { true, std::nullopt };
        }
        return { true, value.value };
    }
    if (source.kind == semantic::vhdl::ExpressionKind::binary) {
        const auto profile = hir_vhdl_fixed_function_profile(expression_id);
        auto value = lower_hir_vhdl_fixed_operator(expression_id);
        if (value && profile && expected_width != 0U
            && profile->domain != frontend::ValueDomain::Boolean
            && register_width(*value) != expected_width) {
            // An operator result of another length than its target is a
            // length error (IEEE 1076-2019 10.5.2.1), not a truncation.
            report("FSIM-ELAB-VHFIX-004",
                "fixed-point operator result bounds do not match the "
                "contextual fixed-point range",
                hir_source_span(source.source));
            return { true, std::nullopt };
        }
        return { true, value };
    }
    const auto span = hir_source_span(source.source);
    const auto operand_span = [&](const semantic::ExpressionId operand) {
        const auto record = specialized_hir_unit_->find_expression(operand);
        return record && record->vhdl != nullptr
            ? hir_source_span(record->vhdl->source)
            : span;
    };
    using Name = semantic::VhdlNativeName;
    const auto native_name = fixed_native_name(hir_vhdl_template_native(
        expression_id, semantic::VhdlNativePackage::ieee_fixed_generic_pkg));
    // The callee's designator, for diagnostics only.
    const auto name = hir_vhdl_template_name(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    const auto conversion = native_name == Name::to_ufixed
        || native_name == Name::to_sfixed;
    const auto integer_width = static_cast<std::size_t>(
        frontend::vhdl_predefined_integer_storage_width(vhdl_integer_standard()));
    if (fixed_bound_function(native_name)) {
        // (LEFT, RIGHT [, OPERATION [, LEFT2, RIGHT2]]) or
        // (SIZE_RES [, OPERATION [, SIZE_RES2]]).
        const auto& operands = source.operands;
        const auto first = operands.empty()
            ? std::optional<HirVhdlFixedRange> { }
            : hir_vhdl_fixed_range(operands.front());
        const auto bounds_at = [&](const std::size_t index)
            -> std::optional<std::pair<std::int64_t, std::int64_t>> {
            if (first) {
                if (index >= operands.size()) {
                    return std::pair<std::int64_t, std::int64_t> { 0, 0 };
                }
                const auto range = hir_vhdl_fixed_range(operands[index]);
                return range ? std::optional { std::pair {
                                   range->left, range->right } }
                             : std::nullopt;
            }
            if (index + 1U >= operands.size()) {
                return index >= operands.size()
                    ? std::optional { std::pair<std::int64_t, std::int64_t> {
                          0, 0 } }
                    : std::nullopt;
            }
            const auto left = hir_constant_integer(operands[index]);
            const auto right = hir_constant_integer(operands[index + 1U]);
            return left && right
                ? std::optional { std::pair { *left, *right } }
                : std::nullopt;
        };
        const auto operation_index = first ? 1U : 2U;
        auto operation = 'X';
        if (operation_index < operands.size()) {
            const auto literal = specialized_hir_unit_->find_expression(
                operands[operation_index]);
            if (!literal || literal->vhdl == nullptr
                || literal->vhdl->text.size() != 3U
                || literal->vhdl->text.front() != '\'') {
                report("FSIM-ELAB-VHFIX-001",
                    name + " requires a character literal operation", span);
                return { true, std::nullopt };
            }
            operation = literal->vhdl->text[1];
        }
        const auto primary = bounds_at(0U);
        const auto secondary = bounds_at(operation_index + 1U);
        if (!primary || !secondary) {
            report("FSIM-ELAB-VHFIX-001",
                name + " requires locally static index bounds", span);
            return { true, std::nullopt };
        }
        const auto value = support::vhdl_fixed_bound(
            native_name == Name::ufixed_high
                || native_name == Name::sfixed_high,
            native_name == Name::sfixed_high
                || native_name == Name::sfixed_low,
            primary->first, primary->second,
            operation, secondary->first, secondary->second);
        return { true, load_integer(value, integer_width,
                           frontend::ValueDomain::Integer) };
    }
    if (const auto attempt = lower_hir_vhdl_fixed_call_extra(
            expression_id, expected_width);
        attempt.handled) {
        return attempt;
    }
    const bool to_integer_call = native_name == Name::to_integer;
    if (native_name == Name::to_real || to_integer_call
        || fixed_shift_function(native_name)) {
        const auto range = hir_vhdl_fixed_range(source.operands.front());
        const auto width = static_cast<std::size_t>(
            range->left - range->right + 1);
        if (!fixed_shift_function(native_name)
            && source.operands.size() != (to_integer_call ? 3U : 1U)
            && source.operands.size() != 1U) {
            report("FSIM-ELAB-VHFIX-001",
                name + " requires a value and optionally both styles", span);
            return { true, std::nullopt };
        }
        if (fixed_shift_function(native_name)) {
            if (source.operands.size() != 2U) {
                report("FSIM-ELAB-VHFIX-001",
                    name + " requires a value and a shift count", span);
                return { true, std::nullopt };
            }
            const auto value = lower_hir_expression(
                source.operands.front(), width);
            const auto count = value
                ? lower_hir_expression(source.operands[1], 32U)
                : std::nullopt;
            if (!value || !count) {
                return { true, std::nullopt };
            }
            const auto shifted = allocate_register(
                width, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Shift {
                native_name == Name::shift_left ? ShiftOperator::logical_left
                    : range->signed_value ? ShiftOperator::arithmetic_right
                                          : ShiftOperator::logical_right,
                shifted, *value, *count, false });
            return { true, shifted };
        }
        // Is_X (arg) (fixed_generic_pkg-body :3188, :3225, :3129, :3160):
        // a metavalue in the argument returns 0 (0.0) with a warning, before
        // any resize.
        auto value = lower_hir_expression(source.operands.front(), width);
        if (!value) {
            return { true, std::nullopt };
        }
        const auto parity = allocate_register(
            1U, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(Reduction {
            ReductionOperator::bit_xor, parity, *value });
        const auto metavalue = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, metavalue, parity,
            load_constant(PackedLogic4(1U, Logic4::x),
                frontend::ValueDomain::Logic4) });
        const auto value_width = register_width(*value);
        const auto known = allocate_register(
            value_width, register_domain(*value));
        process_.operations.emplace_back(ConditionalSelect { known,
            metavalue,
            load_constant(PackedLogic4(value_width, Logic4::zero),
                register_domain(*value)),
            *value });
        const auto no_warning_generic = hir_vhdl_template_generic(
            expression_id, HirVhdlTemplateGeneric::fixed_no_warning);
        if (!no_warning_generic) {
            report("FSIM-ELAB-VHFIX-001",
                "the fixed_generic_pkg instance's no_warning must be a "
                "locally static constant",
                span);
            return { true, std::nullopt };
        }
        if (*no_warning_generic != 1) {
            const auto no_metavalue = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(
                UnaryNot { no_metavalue, metavalue });
            emit_hir_vhdl_fixed_report(no_metavalue,
                // The package body's message (fixed_generic_pkg-body).
                std::string { to_integer_call ? "TO_INTEGER (" : "TO_REAL (" }
                    + (range->signed_value ? "sfixed)" : "ufixed)")
                    + ": metavalue detected, returning "
                    + (to_integer_call ? "0" : "0.0"),
                AssertionSeverity::warning, span);
        }
        if (to_integer_call) {
            // TO_INTEGER (ufixed, sfixed) :3175-3250, any width: 0 when
            // LEFT < -1 (:3199, :3236); else RESIZE to (LEFT+1 downto 0)
            // with the call's (or the instance's) styles (:3203-3208,
            // :3240-3245), then numeric_std TO_INTEGER.
            const auto left = range->left + 1;
            if (left < 0) {
                return { true, load_integer(0, integer_width,
                                   frontend::ValueDomain::Integer) };
            }
            const auto style = source.operands.size() == 3U
                ? hir_vhdl_fixed_call_style(expression_id, 1U, 2U, span)
                : hir_vhdl_fixed_instance_style(expression_id, false, span);
            if (!style) {
                return { true, std::nullopt };
            }
            const auto resized = lower_hir_vhdl_fixed_logic(
                lower_hir_vhdl_fixed_resize(known, *range, left, 0, *style));
            // numeric_std-body :3059-3065 (unsigned) and :3085-3089
            // (signed): RESULT+RESULT overflows INTEGER, a run-time error,
            // when the value does not fit the integer width.
            const auto resized_width = register_width(resized);
            const auto limit = integer_width - 1U;
            if (resized_width > limit) {
                const auto high = lower_hir_vhdl_fixed_bits(
                    resized, limit, resized_width - limit);
                const auto high_width = resized_width - limit;
                const auto pattern = [&](const Logic4 bit) {
                    return load_constant(PackedLogic4(high_width, bit)
                                             .promoted_to_logic9(),
                        frontend::ValueDomain::Logic9);
                };
                auto fits = lower_hir_vhdl_fixed_binary(
                    BinaryOperator::case_equal, high, pattern(Logic4::zero),
                    1U);
                if (range->signed_value) {
                    fits = lower_hir_vhdl_fixed_binary(BinaryOperator::bit_or,
                        fits,
                        lower_hir_vhdl_fixed_binary(
                            BinaryOperator::case_equal, high,
                            pattern(Logic4::one), 1U),
                        1U);
                }
                const auto overflow = lower_hir_vhdl_fixed_binary(
                    BinaryOperator::bit_xor, fits,
                    load_constant(PackedLogic4(1U, Logic4::one)
                                      .promoted_to_logic9(),
                        frontend::ValueDomain::Logic9),
                    1U);
                const auto raised = allocate_register(
                    64U, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(CopyRegister { raised,
                    resize_register(overflow, 64U, false) });
                process_.operations.emplace_back(
                    IntegerCheck { raised, 0, 0 });
            }
            const auto widened = resize_register(
                resized, integer_width, range->signed_value);
            const auto integer = allocate_register(
                integer_width, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(
                CopyRegister { integer, widened });
            return { true, integer };
        }
        if (width > 53U) {
            // TO_REAL (ufixed) (fixed_generic_pkg-body :3115-3142): RESULT
            // starts at 0.0 and gains 2.0**i for every '1' bit, from the
            // left index down, rounding at each addition. TO_REAL (sfixed)
            // (:3144-3173): that sum over the magnitude (TO_UFIXED of the
            // sfixed, :283-298 = abs), negated when the sign bit is '1'.
            // Reproduced bit by bit in REAL registers (no integer source
            // wider than 64 bits reaches the kernel's scalar ops).
            using ScalarKind = frontend::SystemVerilogScalarKind;
            using ScalarOperator =
                runtime::SystemVerilogScalarBinaryOperator;
            const auto real_constant = [&](const double number) {
                return load_constant(
                    unsigned_value(std::bit_cast<std::uint64_t>(number), 64U),
                    frontend::ValueDomain::Bit2);
            };
            const auto real_binary = [&](const ScalarOperator operation,
                                         const RegisterId lhs,
                                         const RegisterId rhs) {
                const auto destination = allocate_register(
                    64U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(SystemVerilogScalarBinary {
                    operation, destination, lhs, rhs, ScalarKind::Real,
                    ScalarKind::Real, ScalarKind::Real });
                return destination;
            };
            const auto bits = lower_hir_vhdl_fixed_logic(known);
            auto magnitude = bits;
            std::optional<RegisterId> negative;
            if (range->signed_value) {
                negative = lower_hir_vhdl_fixed_is(
                    lower_hir_vhdl_fixed_bits(bits, width - 1U, 1U), 1U);
                magnitude = lower_hir_vhdl_fixed_pick(*negative,
                    lower_hir_vhdl_fixed_binary(
                        BinaryOperator::subtract_unsigned,
                        load_constant(PackedLogic4(width, Logic4::zero)
                                          .promoted_to_logic9(),
                            frontend::ValueDomain::Logic9),
                        bits, width),
                    bits);
            }
            const auto zero = real_constant(0.0);
            auto sum = zero;
            for (auto index = width; index-- > 0U;) {
                const auto set = lower_hir_vhdl_fixed_is(
                    lower_hir_vhdl_fixed_bits(magnitude, index, 1U), 1U);
                const auto addend = allocate_register(
                    64U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(ConditionalSelect { addend,
                    set,
                    real_constant(std::ldexp(1.0,
                        static_cast<int>(
                            range->right + static_cast<std::int64_t>(index)))),
                    zero });
                sum = real_binary(ScalarOperator::Add, sum, addend);
            }
            if (negative) {
                const auto negated = real_binary(
                    ScalarOperator::Multiply, sum, real_constant(-1.0));
                const auto selected = allocate_register(
                    64U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(ConditionalSelect {
                    selected, *negative, negated, sum });
                sum = selected;
            }
            return { true, sum };
        }
        const auto payload = allocate_register(
            width, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CopyRegister { payload, known });
        const auto integer = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            .function = runtime::SystemVerilogMathFunction::Itor,
            .destination = integer,
            .first = payload,
            .first_width = static_cast<std::uint32_t>(width),
            .first_signed = range->signed_value,
        });
        const auto scale = load_constant(
            unsigned_value(std::bit_cast<std::uint64_t>(std::ldexp(
                               1.0, static_cast<int>(range->right))),
                64U),
            frontend::ValueDomain::Bit2);
        const auto real = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            runtime::SystemVerilogScalarBinaryOperator::Multiply, real,
            integer, scale, frontend::SystemVerilogScalarKind::Real,
            frontend::SystemVerilogScalarKind::Real,
            frontend::SystemVerilogScalarKind::Real });
        return { true, real };
    }
    const auto target = hir_vhdl_fixed_call_range(expression_id, 0U);
    if (!target) {
        report(
            "FSIM-ELAB-VHFIX-001",
            name
                + " requires a value and locally static left and right "
                  "bounds or a constrained size_res",
            span);
        return { true, std::nullopt };
    }
    const auto left = std::optional { target->left };
    const auto right = std::optional { target->right };
    const auto distance = index_distance(*left, *right);
    if (distance >= std::numeric_limits<std::uint32_t>::max()
        || distance >= std::numeric_limits<std::size_t>::max()) {
        report(
            "FSIM-ELAB-VHFIX-002",
            "fixed-point result width is not representable by SimIR",
            span);
        return { true, std::nullopt };
    }
    const auto result_width = static_cast<std::size_t>(distance + 1U);
    if (expected_width != 0U && expected_width != result_width) {
        report(
            "FSIM-ELAB-VHFIX-004",
            name
                + " bounds do not match the contextual fixed-point range",
            span);
        return { true, std::nullopt };
    }

    if (fixed_binary_string_function(native_name)) {
        const auto text = specialized_hir_unit_->evaluate_string_expression(
            source.operands.front());
        if (!text || text->size() != result_width
            || !std::ranges::all_of(*text, [](const char character) {
                   return character == '0' || character == '1';
               })) {
            report(
                "FSIM-ELAB-VHFIX-001",
                name
                    + " requires a locally static binary string of the "
                      "fixed-point width in this bounded profile",
                operand_span(source.operands.front()));
            return { true, std::nullopt };
        }
        PackedLogic4 value(result_width, Logic4::zero);
        for (std::size_t index { }; index < result_width; ++index) {
            if ((*text)[index] == '1') {
                value.set(result_width - 1U - index, Logic4::one);
            }
        }
        const auto result = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            LoadConstant { result, value.promoted_to_logic9() });
        return { true, result };
    }
    if (conversion) {
        // TO_UFIXED and TO_SFIXED of an INTEGER or REAL (fixed_generic_pkg
        // -body :2473-2694): the overflow and round styles are the call's
        // arguments or the instance's.
        const auto signed_result = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_fixed_generic_pkg)->name
            == semantic::VhdlNativeName::to_sfixed;
        const bool size_res_form = source.operands.size() >= 2U
            && hir_vhdl_fixed_range(source.operands[1]).has_value();
        const std::size_t style_base = size_res_form ? 2U : 3U;
        const auto instance = hir_vhdl_fixed_instance(expression_id, span);
        const auto style = instance
            ? hir_vhdl_fixed_call_style(
                  expression_id, style_base, style_base + 1U, span)
            : std::nullopt;
        if (!instance || !style) {
            return { true, std::nullopt };
        }
        auto guard_bits = instance->guard_bits;
        if (style_base + 2U < source.operands.size()) {
            const auto written = hir_constant_integer(
                source.operands[style_base + 2U]);
            if (!written || *written < 0) {
                report("FSIM-ELAB-VHFIX-001",
                    name + " requires locally static guard bits", span);
                return { true, std::nullopt };
            }
            guard_bits = *written;
        }
        const auto integer = hir_constant_integer(source.operands.front());
        if (integer && (*right > 0 || !style->defaults())) {
            // The value's low LEFT+1 bits (an overflow saturates or wraps),
            // then RESIZE to (LEFT downto RIGHT): a positive RIGHT index
            // rounds the dropped bits (:2473-2577).
            const auto value = *integer;
            const auto bits = *left + 1;
            const auto overflow = *left < 0
                ? value != 0
                : !signed_result
                    ? (bits < 63 && value >= (std::int64_t { 1 } << bits))
                    : (bits < 64
                        && (value >= (std::int64_t { 1 } << (bits - 1))
                            || value < -(std::int64_t { 1 } << (bits - 1))));
            if (value == 0) {
                return { true, load_constant(
                                   PackedLogic4(result_width, Logic4::zero)
                                       .promoted_to_logic9(),
                                   frontend::ValueDomain::Logic9) };
            }
            // An integer beyond the range warns (:2482-2486, :2536-2540).
            if (overflow && instance->warn) {
                emit_hir_vhdl_fixed_report(
                    load_integer(0, 1U, frontend::ValueDomain::Boolean),
                    signed_result ? "TO_SFIXED(INTEGER): vector truncated"
                                  : "TO_UFIXED(NATURAL): vector truncated",
                    AssertionSeverity::warning, span);
            }
            if (overflow && style->saturate) {
                return { true, lower_hir_vhdl_fixed_saturated(
                                   HirVhdlFixedRange { *left, *right,
                                       signed_result },
                                   signed_result && value < 0) };
            }
            if (*left < 0) {
                report("FSIM-ELAB-VHFIX-001",
                    name + " of a value to a negative left index with "
                           "fixed_wrap is not implemented",
                    span);
                return { true, std::nullopt };
            }
            PackedLogic4 raw(static_cast<std::size_t>(bits), Logic4::zero);
            for (std::int64_t bit { }; bit < bits; ++bit) {
                const auto one = bit < 64
                    ? ((static_cast<std::uint64_t>(value) >> bit) & 1U) != 0U
                    : value < 0;
                if (one) {
                    raw.set(static_cast<std::size_t>(bit), Logic4::one);
                }
            }
            const auto constant = load_constant(
                raw.promoted_to_logic9(), frontend::ValueDomain::Logic9);
            return { true, lower_hir_vhdl_fixed_resize(constant,
                               HirVhdlFixedRange { *left, 0, signed_result },
                               *left, *right, *style) };
        }
        if (!integer) {
            // A REAL constant: truncated to the guard bits, then
            // round_fixed (:2579-2694).
            if (const auto real = hir_vhdl_constant_real(
                    source.operands.front())) {
                if (const auto converted = fixed_real_constant(*real, *left,
                        *right, signed_result, guard_bits, style->round,
                        style->saturate)) {
                    if (converted->negative_argument) {
                        emit_hir_vhdl_fixed_assertion(
                            load_constant(PackedLogic4(1U, Logic4::zero)
                                              .promoted_to_logic9(),
                                frontend::ValueDomain::Logic9),
                            "TO_UFIXED: Negative argument passed", span);
                    }
                    if (converted->truncated && instance->warn) {
                        emit_hir_vhdl_fixed_report(
                            load_integer(0, 1U,
                                frontend::ValueDomain::Boolean),
                            signed_result
                                ? "TO_SFIXED(REAL): vector truncated"
                                : "TO_UFIXED(REAL): vector truncated",
                            AssertionSeverity::warning, span);
                    }
                    const auto result = allocate_register(
                        result_width, frontend::ValueDomain::Logic9);
                    process_.operations.emplace_back(
                        LoadConstant { result, converted->value });
                    return { true, result };
                }
            }
        }
        // A run-time REAL, INTEGER or binary32 FLOAT: the same algorithm on
        // the value (fixed_round, fixed_saturate).
        const auto operand = source.operands.front();
        if (!integer && *right <= 0 && -*right < 62
            && (hir_vhdl_float_valued(operand)
                || hir_vhdl_expression_is_real(operand)
                || hir_expression_domain(operand, hir_process_scope_)
                    == std::optional { frontend::ValueDomain::Integer })) {
            const bool integer_operand = !hir_vhdl_float_valued(operand)
                && !hir_vhdl_expression_is_real(operand);
            // An INTEGER wrapped to a negative left index keeps no integer
            // part (TO_UFIXED (NATURAL), :2463-2499): a null array.
            if (!style->saturate && integer_operand && *left < 0) {
                report("FSIM-ELAB-VHFIX-001",
                    name + " of a value to a negative left index with "
                           "fixed_wrap is not implemented",
                    span);
                return { true, std::nullopt };
            }
            const auto real = lower_hir_vhdl_float_as_real(operand);
            if (!real) {
                return { true, std::nullopt };
            }
            const std::string_view truncation = !instance->warn
                ? std::string_view { }
                : integer_operand
                ? (signed_result ? "TO_SFIXED(INTEGER): vector truncated"
                                 : "TO_UFIXED(NATURAL): vector truncated")
                : (signed_result ? "TO_SFIXED(REAL): vector truncated"
                                 : "TO_UFIXED(REAL): vector truncated");
            return { true, lower_hir_vhdl_real_to_fixed_guarded(*real,
                               HirVhdlFixedRange { *left, *right,
                                   signed_result },
                               guard_bits, style->round, span, true,
                               truncation, style->saturate) };
        }
        if (!integer) {
            report(
                "FSIM-ELAB-VHFIX-001",
                name + " requires an integer value in this bounded profile",
                operand_span(source.operands.front()));
            return { true, std::nullopt };
        }
        const auto scale_value = index_distance(0, *right);
        if (scale_value > std::numeric_limits<std::size_t>::max()) {
            report(
                "FSIM-ELAB-VHFIX-003",
                "fixed-point binary-point distance exceeds host address space",
                span);
            return { true, std::nullopt };
        }
        auto value = fixed_integer_value(
            *integer,
            result_width,
            static_cast<std::size_t>(scale_value),
            signed_result);
        const auto result = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            LoadConstant { result, std::move(value) });
        return { true, result };
    }

    const auto source_range = hir_vhdl_fixed_range(source.operands.front());
    if (!source_range) {
        report(
            "FSIM-ELAB-VHFIX-001",
            "fixed-point resize requires a constrained ufixed or sfixed operand",
            operand_span(source.operands.front()));
        return { true, std::nullopt };
    }
    const auto source_distance = index_distance(
        source_range->left, source_range->right);
    if (source_distance >= std::numeric_limits<std::uint32_t>::max()
        || source_distance >= std::numeric_limits<std::size_t>::max()
        || std::max(source_range->left, *left)
                - std::min(source_range->right, *right)
            >= static_cast<std::int64_t>(
                std::numeric_limits<std::uint32_t>::max())) {
        report(
            "FSIM-ELAB-VHFIX-002",
            "fixed-point resize source width is not representable by SimIR",
            span);
        return { true, std::nullopt };
    }
    const auto lowered_source = lower_hir_expression(source.operands.front(),
        static_cast<std::size_t>(source_distance + 1U));
    if (!lowered_source) {
        return { true, std::nullopt };
    }
    // RESIZE (arg, left, right, overflow_style, round_style) or (arg,
    // size_res, overflow_style, round_style): the call's styles, else the
    // instance's (fixed_generic_pkg-body :3330-3494, :3668-3711).
    const bool size_res_form = source.operands.size() >= 2U
        && hir_vhdl_fixed_range(source.operands[1]).has_value();
    const std::size_t style_base = size_res_form ? 2U : 3U;
    const auto style = hir_vhdl_fixed_call_style(
        expression_id, style_base, style_base + 1U, span);
    if (!style) {
        return { true, std::nullopt };
    }
    // RESIZE copies the elements it keeps as they are (body :3312-3475).
    HirVhdlFixedKit kit { *this };
    return { true,
        kit.body_resize(*lowered_source, *source_range, *left, *right,
            *style) };
}


std::optional<std::int64_t> Lowerer::hir_vhdl_fixed_size_argument(
    const semantic::ExpressionId operand) const
{
    auto subtype = hir_vhdl_expression_subtype(operand);
    if (subtype) {
        const auto effective
            = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
        const auto vector = [](const semantic::vhdl::SubtypeIndication& candidate) {
            return candidate.provided_type
                    == semantic::vhdl::ProvidedType::numeric_std_unsigned
                || candidate.provided_type
                    == semantic::vhdl::ProvidedType::numeric_std_signed;
        };
        if (vector(*subtype) || vector(effective)) {
            // A size_res argument gives its length only.
            const auto width = hir_expression_width(
                operand, hir_process_scope_);
            return width
                ? std::optional<std::int64_t> {
                      static_cast<std::int64_t>(*width) }
                : std::nullopt;
        }
    }
    return hir_constant_integer(operand);
}

std::optional<Lowerer::HirVhdlFixedInstance> Lowerer::hir_vhdl_fixed_instance(
    const semantic::ExpressionId expression_id,
    const frontend::SourceSpan& span)
{
    // fixed_round_style_type (fixed_round, fixed_truncate),
    // fixed_overflow_style_type (fixed_saturate, fixed_wrap) and
    // fixed_guard_bits of the instance behind the call (G.4).
    const auto round = hir_vhdl_template_generic(
        expression_id, HirVhdlTemplateGeneric::fixed_round_style);
    const auto overflow = hir_vhdl_template_generic(
        expression_id, HirVhdlTemplateGeneric::fixed_overflow_style);
    const auto guard = hir_vhdl_template_generic(
        expression_id, HirVhdlTemplateGeneric::fixed_guard_bits);
    if (!round || !overflow || !guard || *guard < 0) {
        report("FSIM-ELAB-VHFIX-001",
            "the fixed_generic_pkg instance's fixed_round_style, "
            "fixed_overflow_style and fixed_guard_bits must be locally "
            "static constants",
            span);
        return std::nullopt;
    }
    const auto no_warning = hir_vhdl_template_generic(
        expression_id, HirVhdlTemplateGeneric::fixed_no_warning);
    if (!no_warning) {
        report("FSIM-ELAB-VHFIX-001",
            "the fixed_generic_pkg instance's no_warning must be a locally "
            "static constant",
            span);
        return std::nullopt;
    }
    HirVhdlFixedInstance instance;
    instance.style.round = *round == 0;
    instance.style.saturate = *overflow == 0;
    instance.guard_bits = *guard;
    instance.warn = *no_warning != 1;
    return instance;
}

std::optional<Lowerer::HirVhdlFixedStyle> Lowerer::hir_vhdl_fixed_call_style(
    const semantic::ExpressionId expression_id,
    const std::size_t overflow_index, const std::size_t round_index,
    const frontend::SourceSpan& span)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& operands = expression->vhdl->operands;
    HirVhdlFixedStyle style;
    if (overflow_index >= operands.size() || round_index >= operands.size()) {
        const auto instance = hir_vhdl_fixed_instance(expression_id, span);
        if (!instance) {
            return std::nullopt;
        }
        style = instance->style;
    }
    const auto written = [&](const std::size_t index)
        -> std::optional<std::int64_t> {
        const auto value = hir_constant_integer(operands[index]);
        if (!value || (*value != 0 && *value != 1)) {
            report("FSIM-ELAB-VHFIX-001",
                "an overflow_style or round_style argument of a "
                "fixed_generic_pkg subprogram must be a locally static "
                "value",
                span);
            return std::nullopt;
        }
        return value;
    };
    if (overflow_index < operands.size()) {
        const auto value = written(overflow_index);
        if (!value) {
            return std::nullopt;
        }
        // fixed_overflow_style_type is (fixed_saturate, fixed_wrap).
        style.saturate = *value == 0;
    }
    if (round_index < operands.size()) {
        const auto value = written(round_index);
        if (!value) {
            return std::nullopt;
        }
        // fixed_round_style_type is (fixed_round, fixed_truncate).
        style.round = *value == 0;
    }
    return style;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_logic(const RegisterId value)
{
    if (register_domain(value) == frontend::ValueDomain::Logic9) {
        return value;
    }
    const auto promoted = allocate_register(
        register_width(value), frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(CopyRegister { promoted, value });
    return promoted;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_binary(
    const BinaryOperator operation, const RegisterId lhs, const RegisterId rhs,
    const std::size_t width)
{
    const auto destination = allocate_register(
        width, frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(
        Binary { operation, destination, lhs, rhs });
    return destination;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_shift(
    const ShiftOperator operation, const RegisterId value,
    const std::size_t amount)
{
    if (amount == 0U) {
        return value;
    }
    const auto count = load_constant(
        unsigned_value(amount, 32U), frontend::ValueDomain::Bit2);
    const auto shifted = allocate_register(
        register_width(value), frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(
        Shift { operation, shifted, value, count, false });
    return shifted;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_pick(const RegisterId condition,
    const RegisterId when_true, const RegisterId when_false)
{
    const auto selected_true = lower_hir_vhdl_fixed_logic(when_true);
    const auto selected_false = lower_hir_vhdl_fixed_logic(when_false);
    const auto destination = allocate_register(
        register_width(selected_true), frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(ConditionalSelect {
        destination, condition, selected_true, selected_false });
    return destination;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_bits(const RegisterId value,
    const std::size_t offset, const std::size_t width)
{
    const auto logic = lower_hir_vhdl_fixed_logic(value);
    if (offset == 0U && width == register_width(logic)) {
        return logic;
    }
    const auto destination = allocate_register(
        width, frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(Extract { destination, logic,
        static_cast<std::uint32_t>(offset),
        static_cast<std::uint32_t>(width) });
    return destination;
}

RegisterId Lowerer::lower_hir_vhdl_fixed_is(
    const RegisterId value, const std::uint64_t bits)
{
    const auto width = register_width(value);
    PackedLogic4 pattern(width, Logic4::zero);
    for (std::size_t bit { }; bit < width && bit < 64U; ++bit) {
        if (((bits >> bit) & 1U) != 0U) {
            pattern.set(bit, Logic4::one);
        }
    }
    return lower_hir_vhdl_fixed_binary(BinaryOperator::case_equal,
        lower_hir_vhdl_fixed_logic(value),
        load_constant(pattern.promoted_to_logic9(),
            frontend::ValueDomain::Logic9),
        1U);
}

RegisterId Lowerer::lower_hir_vhdl_fixed_saturated(
    const HirVhdlFixedRange& range, const bool negative)
{
    const auto width = static_cast<std::size_t>(range.left - range.right + 1);
    PackedLogic4 value(width, Logic4::one);
    if (range.signed_value) {
        // saturate (:2922-2933): the sign bit '0'; "not saturate" is the
        // most negative value.
        if (negative) {
            value = PackedLogic4(width, Logic4::zero);
            value.set(width - 1U, Logic4::one);
        } else {
            value.set(width - 1U, Logic4::zero);
        }
    }
    return load_constant(
        value.promoted_to_logic9(), frontend::ValueDomain::Logic9);
}

void Lowerer::emit_hir_vhdl_fixed_assertion(const RegisterId condition,
    const std::string_view message, const frontend::SourceSpan& span)
{
    const auto flag = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(CopyRegister { flag, condition });
    process_.operations.emplace_back(Assert { flag,
        InternedString { hir_vhdl_native_report_prefix_
            + std::string { message } },
        AssertionSeverity::error, runtime_source_location(span) });
}

Lowerer::HirVhdlFixedValue Lowerer::lower_hir_vhdl_fixed_negate(
    const HirVhdlFixedValue& value, const bool absolute)
{
    // "-" and "abs" (fixed_generic_pkg-body :399-435): the argument sign
    // extended by one bit, then negated or its magnitude; the result is
    // (LEFT+1 downto RIGHT).
    const auto width = static_cast<std::size_t>(
        value.range.left - value.range.right + 1);
    const auto extended = lower_hir_vhdl_fixed_logic(
        resize_register(value.value, width + 1U, true));
    const auto zero = load_constant(
        PackedLogic4(width + 1U, Logic4::zero).promoted_to_logic9(),
        frontend::ValueDomain::Logic9);
    const auto negated = lower_hir_vhdl_fixed_binary(
        BinaryOperator::subtract_unsigned, zero, extended, width + 1U);
    auto result = negated;
    if (absolute) {
        const auto sign = lower_hir_vhdl_fixed_bits(extended, width, 1U);
        result = lower_hir_vhdl_fixed_pick(sign, negated, extended);
    }
    return HirVhdlFixedValue { result,
        HirVhdlFixedRange { value.range.left + 1, value.range.right, true } };
}

Lowerer::HirVhdlFixedValue Lowerer::lower_hir_vhdl_fixed_sum(
    const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
    const bool subtract)
{
    // "+" and "-" (:437-532): both operands at (max(a,c)+1 downto min(b,d)).
    const auto left = std::max(lhs.range.left, rhs.range.left) + 1;
    const auto right = std::min(lhs.range.right, rhs.range.right);
    const auto width = static_cast<std::size_t>(left - right + 1);
    const auto signed_value = lhs.range.signed_value;
    const auto aligned = [&](const HirVhdlFixedValue& operand) {
        return lower_hir_vhdl_fixed_shift(ShiftOperator::logical_left,
            lower_hir_vhdl_fixed_logic(
                resize_register(operand.value, width, signed_value)),
            static_cast<std::size_t>(operand.range.right - right));
    };
    return HirVhdlFixedValue { lower_hir_vhdl_fixed_binary(
                                   subtract ? BinaryOperator::subtract_unsigned
                                            : BinaryOperator::add_unsigned,
                                   aligned(lhs), aligned(rhs), width),
        HirVhdlFixedRange { left, right, signed_value } };
}

Lowerer::HirVhdlFixedValue Lowerer::lower_hir_vhdl_fixed_abs_to_ufixed(
    const HirVhdlFixedValue& value)
{
    // TO_UFIXED (sfixed) (:283-299): abs of the argument, the same range.
    const auto width = static_cast<std::size_t>(
        value.range.left - value.range.right + 1);
    const auto magnitude = lower_hir_vhdl_fixed_negate(value, true);
    return HirVhdlFixedValue {
        lower_hir_vhdl_fixed_bits(magnitude.value, 0U, width),
        HirVhdlFixedRange { value.range.left, value.range.right, false } };
}

std::optional<Lowerer::HirVhdlFixedValue> Lowerer::lower_hir_vhdl_fixed_divide(
    const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
    const bool round, const std::int64_t guard_bits,
    const frontend::SourceSpan& span)
{
    // DIVIDE (fixed_generic_pkg-body :592-674): the numerator resized to
    // DRESULT'LENGTH bits (wrap, truncate), the integer quotient, then
    // RESIZE (wrap, round_style) of the guard-bit quotient to the result.
    const bool signed_value = lhs.range.signed_value;
    const auto result_high = signed_value
        ? lhs.range.left - rhs.range.right + 1
        : lhs.range.left - rhs.range.right;
    const auto result_low = signed_value
        ? lhs.range.right - rhs.range.left
        : lhs.range.right - rhs.range.left - 1;
    const auto work_low = result_low - guard_bits;
    const auto work_width = result_high - work_low + 1;
    if (work_width < 1 || work_width > fixed_work_limit) {
        report("FSIM-ELAB-VHFIX-002",
            "fixed-point division width is not representable by SimIR", span);
        return std::nullopt;
    }
    const auto numerator_high = signed_value ? lhs.range.left + 1
                                             : lhs.range.left;
    const auto numerator = lower_hir_vhdl_fixed_resize(lhs.value, lhs.range,
        numerator_high, numerator_high - work_width + 1,
        HirVhdlFixedStyle { false, false });
    const auto work = static_cast<std::size_t>(work_width);
    const auto denominator = lower_hir_vhdl_fixed_logic(
        resize_register(rhs.value, work, signed_value));
    const auto quotient = lower_hir_vhdl_fixed_binary(signed_value
            ? BinaryOperator::divide_signed
            : BinaryOperator::divide_unsigned,
        lower_hir_vhdl_fixed_logic(numerator), denominator, work);
    const HirVhdlFixedRange result_range { result_high, result_low,
        signed_value };
    const auto rounded = lower_hir_vhdl_fixed_resize(quotient,
        HirVhdlFixedRange { result_high, work_low, signed_value },
        result_high, result_low, HirVhdlFixedStyle { round, false });
    // rslv = 0: report, and the result is saturate (result'high,
    // result'low) (:617-621, :659-663).
    const auto zero = lower_hir_vhdl_fixed_is(rhs.value, 0U);
    emit_hir_vhdl_fixed_assertion(lower_hir_vhdl_fixed_is(zero, 0U),
        signed_value ? "DIVIDE(sfixed) Division by zero"
                     : "DIVIDE(ufixed) Division by zero",
        span);
    return HirVhdlFixedValue {
        lower_hir_vhdl_fixed_pick(zero,
            lower_hir_vhdl_fixed_saturated(result_range, false), rounded),
        result_range };
}

std::optional<Lowerer::HirVhdlFixedValue>
Lowerer::lower_hir_vhdl_fixed_remainder(const HirVhdlFixedValue& lhs,
    const HirVhdlFixedValue& rhs, const bool round,
    const std::int64_t guard_bits, const frontend::SourceSpan& span)
{
    if (lhs.range.signed_value) {
        // REMAINDER (sfixed) (:789-820): the remainder of the magnitudes,
        // negated when L is negative.
        const auto l_abs = lower_hir_vhdl_fixed_abs_to_ufixed(lhs);
        const auto r_abs = lower_hir_vhdl_fixed_abs_to_ufixed(rhs);
        const auto magnitude = lower_hir_vhdl_fixed_remainder(
            l_abs, r_abs, round, guard_bits, span);
        if (!magnitude) {
            return std::nullopt;
        }
        const HirVhdlFixedValue result { magnitude->value,
            HirVhdlFixedRange { magnitude->range.left, magnitude->range.right,
                true } };
        const auto width = static_cast<std::size_t>(
            result.range.left - result.range.right + 1);
        const auto negated = lower_hir_vhdl_fixed_negate(result, false);
        const auto sign = lower_hir_vhdl_fixed_bits(lhs.value,
            static_cast<std::size_t>(
                lhs.range.left - lhs.range.right), 1U);
        return HirVhdlFixedValue {
            lower_hir_vhdl_fixed_pick(lower_hir_vhdl_fixed_is(sign, 1U),
                lower_hir_vhdl_fixed_bits(negated.value, 0U, width),
                result.value),
            result.range };
    }
    // REMAINDER (ufixed) (:732-788).
    const auto left_high = lhs.range.left;
    const auto left_low = lhs.range.right;
    const auto right_high = rhs.range.left;
    const auto right_low = rhs.range.right;
    const auto result_high = std::min(left_high, right_high);
    const auto result_low = std::min(left_low, right_low);
    const auto lresize_high = std::max(left_high, right_low);
    const auto lresize_low = right_low - guard_bits;
    const auto rresize_low = right_low - guard_bits;
    const auto lresize_width = lresize_high - lresize_low + 1;
    const auto rresize_width = right_high - rresize_low + 1;
    if (lresize_width < 1 || rresize_width < 1
        || lresize_width > fixed_work_limit
        || rresize_width > fixed_work_limit) {
        report("FSIM-ELAB-VHFIX-002",
            "fixed-point remainder width is not representable by SimIR", span);
        return std::nullopt;
    }
    const HirVhdlFixedRange result_range { result_high, result_low, false };
    const auto result_width = static_cast<std::size_t>(
        result_high - result_low + 1);
    const HirVhdlFixedStyle exact { false, false };
    const auto lresize = lower_hir_vhdl_fixed_resize(lhs.value, lhs.range,
        lresize_high, lresize_low, exact);
    const auto rresize = lower_hir_vhdl_fixed_resize(rhs.value, rhs.range,
        right_high, rresize_low, exact);
    RegisterId computed { };
    if (right_low <= left_high) {
        // lslv rem rslv, RESIZE (wrap, round_style) to the result.
        const auto common = static_cast<std::size_t>(
            std::max(lresize_width, rresize_width));
        const auto remainder = lower_hir_vhdl_fixed_binary(
            BinaryOperator::modulo_unsigned,
            lower_hir_vhdl_fixed_logic(
                resize_register(lresize, common, false)),
            lower_hir_vhdl_fixed_logic(
                resize_register(rresize, common, false)),
            common);
        computed = lower_hir_vhdl_fixed_resize(
            lower_hir_vhdl_fixed_bits(remainder, 0U,
                static_cast<std::size_t>(rresize_width)),
            HirVhdlFixedRange { right_high, rresize_low, false },
            result_high, result_low, HirVhdlFixedStyle { round, false });
    } else {
        // Every bit of L lies below R'LOW: the result is L itself (the
        // assignment below).
        computed = lower_hir_vhdl_fixed_logic(lhs.value);
    }
    if (left_low < right_low && right_low <= left_high) {
        // result (mins (r'low-1, l'high) downto l'low) := l (same slice).
        const auto taken = static_cast<std::size_t>(
            std::min(right_low - 1, left_high) - left_low + 1);
        const auto joined = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Concatenate { joined,
            { lower_hir_vhdl_fixed_bits(
                  computed, taken, result_width - taken),
                lower_hir_vhdl_fixed_bits(lhs.value, 0U, taken) },
            static_cast<std::uint32_t>(result_width) });
        computed = joined;
    }
    // rslv = 0: report, the result is saturate (result'high, result'low).
    const auto zero = lower_hir_vhdl_fixed_is(rresize, 0U);
    emit_hir_vhdl_fixed_assertion(lower_hir_vhdl_fixed_is(zero, 0U),
        "remainder(ufixed) Division by zero", span);
    return HirVhdlFixedValue {
        lower_hir_vhdl_fixed_pick(zero,
            lower_hir_vhdl_fixed_saturated(result_range, false), computed),
        result_range };
}

std::optional<Lowerer::HirVhdlFixedValue> Lowerer::lower_hir_vhdl_fixed_modulo(
    const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
    const HirVhdlFixedStyle style, const std::int64_t guard_bits,
    const frontend::SourceSpan& span)
{
    if (!lhs.range.signed_value) {
        // MODULO (ufixed) is REMAINDER (:841-852).
        return lower_hir_vhdl_fixed_remainder(
            lhs, rhs, style.round, guard_bits, span);
    }
    // MODULO (sfixed) (:855-912).
    const auto l_abs = lower_hir_vhdl_fixed_abs_to_ufixed(lhs);
    const auto r_abs = lower_hir_vhdl_fixed_abs_to_ufixed(rhs);
    const auto magnitude = lower_hir_vhdl_fixed_remainder(
        l_abs, r_abs, style.round, guard_bits, span);
    if (!magnitude) {
        return std::nullopt;
    }
    const auto result_high = rhs.range.left;
    const auto result_low = std::min(rhs.range.right, lhs.range.right);
    const auto magnitude_width = static_cast<std::size_t>(
        magnitude->range.left - magnitude->range.right + 1);
    // dresult := "0" & sfixed (remainder (...)).
    const auto dresult_value = allocate_register(
        magnitude_width + 1U, frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(Concatenate { dresult_value,
        { load_constant(
              PackedLogic4(1U, Logic4::zero).promoted_to_logic9(),
              frontend::ValueDomain::Logic9),
            lower_hir_vhdl_fixed_logic(magnitude->value) },
        static_cast<std::uint32_t>(magnitude_width + 1U) });
    const HirVhdlFixedValue dresult { dresult_value,
        HirVhdlFixedRange { magnitude->range.left + 1,
            magnitude->range.right, true } };
    const auto not_zero = lower_hir_vhdl_fixed_is(
        lower_hir_vhdl_fixed_is(dresult_value, 0U), 0U);
    const auto l_sign = lower_hir_vhdl_fixed_bits(lhs.value,
        static_cast<std::size_t>(lhs.range.left - lhs.range.right), 1U);
    const auto r_sign = lower_hir_vhdl_fixed_bits(rhs.value,
        static_cast<std::size_t>(rhs.range.left - rhs.range.right), 1U);
    const auto l_negative = lower_hir_vhdl_fixed_is(l_sign, 1U);
    const auto l_positive = lower_hir_vhdl_fixed_is(l_sign, 0U);
    const auto r_negative = lower_hir_vhdl_fixed_is(r_sign, 1U);
    const auto r_positive = lower_hir_vhdl_fixed_is(r_sign, 0U);
    const auto both = [&](const RegisterId first, const RegisterId second) {
        return lower_hir_vhdl_fixed_binary(
            BinaryOperator::bit_and, first, second, 1U);
    };
    const auto fit = [&](const HirVhdlFixedValue& value) {
        return lower_hir_vhdl_fixed_resize(value.value, value.range,
            result_high, result_low, style);
    };
    const auto r_minus = fit(lower_hir_vhdl_fixed_sum(rhs, dresult, true));
    const auto negated = fit(lower_hir_vhdl_fixed_negate(dresult, false));
    const auto r_plus = fit(lower_hir_vhdl_fixed_sum(dresult, rhs, false));
    const auto plain = fit(dresult);
    auto result = lower_hir_vhdl_fixed_pick(
        both(both(l_positive, r_negative), not_zero), r_plus, plain);
    result = lower_hir_vhdl_fixed_pick(
        both(l_negative, r_negative), negated, result);
    result = lower_hir_vhdl_fixed_pick(
        both(both(l_negative, r_positive), not_zero), r_minus, result);
    return HirVhdlFixedValue { result,
        HirVhdlFixedRange { result_high, result_low, true } };
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_real_to_fixed_guarded(
    const RegisterId real, const HirVhdlFixedRange& range,
    const std::int64_t guard_bits, const bool round,
    const frontend::SourceSpan& span, const bool negative_report,
    const std::string_view truncation_report, const bool saturate)
{
    // TO_UFIXED / TO_SFIXED (REAL) (fixed_generic_pkg-body :2579-2694): the
    // magnitude truncated to `guard_bits` bits below the right index, a
    // negative value negated in two's complement, then round_fixed (ties
    // to even on the guard bits) and saturation; with fixed_wrap the
    // magnitude is taken modulo 2**(left+1) instead (:2593-2594,
    // :2645-2646) and a carry of the rounding is dropped (round_fixed).
    using ScalarKind = frontend::SystemVerilogScalarKind;
    using ScalarOperator = runtime::SystemVerilogScalarBinaryOperator;
    if (range.left < range.right) {
        return std::nullopt;
    }
    const auto value_width = range.left - range.right + 1;
    const auto signed_value = range.signed_value;
    const auto scale_exponent = guard_bits - range.right;
    if (guard_bits < 0 || guard_bits > 24 || value_width + guard_bits + 2 > 62
        || scale_exponent > 1000 || scale_exponent < -1000) {
        return std::nullopt;
    }
    const auto result_width = static_cast<std::size_t>(value_width);
    const auto real_constant = [&](const double number) {
        return load_constant(
            unsigned_value(std::bit_cast<std::uint64_t>(number), 64U),
            frontend::ValueDomain::Bit2);
    };
    const auto real_binary = [&](const ScalarOperator operation,
                                 const RegisterId lhs, const RegisterId rhs,
                                 const bool relation) {
        const auto destination = allocate_register(
            relation ? 1U : 64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            operation, destination, lhs, rhs, ScalarKind::Real,
            ScalarKind::Real,
            relation ? ScalarKind::None : ScalarKind::Real });
        return destination;
    };
    const auto real_select = [&](const RegisterId condition,
                                 const RegisterId when_true,
                                 const RegisterId when_false) {
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ConditionalSelect {
            destination, condition, when_true, when_false });
        return destination;
    };
    const auto zero = real_constant(0.0);
    const auto negative = real_binary(
        ScalarOperator::Less, real, zero, true);
    RegisterId magnitude { };
    if (signed_value) {
        magnitude = real_select(negative,
            real_binary(ScalarOperator::Multiply, real, real_constant(-1.0),
                false),
            real);
    } else {
        // A negative argument: report, the result is zero (:2606-2612).
        // TO_UFIXED (FLOAT) returns zero without a report (float_generic_pkg
        // -body to_ufixed: neg_normal / neg_denormal / neg_inf).
        if (negative_report) {
            emit_hir_vhdl_fixed_assertion(
                lower_hir_vhdl_fixed_is(negative, 0U),
                "TO_UFIXED: Negative argument passed", span);
        }
        magnitude = real_select(negative, zero, real);
    }
    // A value beyond the range saturates (:2613-2620, :2650-2661).
    const auto limit = std::ldexp(1.0,
        static_cast<int>(signed_value ? range.left : range.left + 1));
    const auto over_high = real_binary(ScalarOperator::GreaterEqual, real,
        real_constant(limit), true);
    auto over = over_high;
    std::optional<RegisterId> over_low;
    if (signed_value) {
        over_low = real_binary(ScalarOperator::Less, real,
            real_constant(-limit), true);
        over = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            Binary { BinaryOperator::bit_or, over, over_high, *over_low });
    }
    if (!truncation_report.empty()) {
        emit_hir_vhdl_fixed_report(lower_hir_vhdl_fixed_is(over, 0U),
            truncation_report, AssertionSeverity::warning, span);
    }
    // fixed_wrap: presult mod 2**(left+1) (the body's REAL "mod", exact
    // for a power of two); a magnitude within the range keeps its value.
    const auto modulus = std::ldexp(1.0, static_cast<int>(range.left + 1));
    const auto wrapped = [&] {
        const auto quotient = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            .function = runtime::SystemVerilogMathFunction::Floor,
            .destination = quotient,
            .first = real_binary(ScalarOperator::Multiply, magnitude,
                real_constant(std::ldexp(1.0, static_cast<int>(-(range.left + 1)))),
                false),
            .first_width = 64U,
            .first_kind = ScalarKind::Real,
        });
        return real_binary(ScalarOperator::Subtract, magnitude,
            real_binary(ScalarOperator::Multiply, quotient,
                real_constant(modulus), false),
            false);
    };
    const auto scaled = real_binary(ScalarOperator::Multiply,
        saturate ? real_select(over, zero, magnitude) : wrapped(),
        real_constant(std::ldexp(1.0, static_cast<int>(scale_exponent))),
        false);
    const auto floored = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogMath {
        .function = runtime::SystemVerilogMathFunction::Floor,
        .destination = floored,
        .first = scaled,
        .first_width = 64U,
        .first_kind = ScalarKind::Real,
    });
    auto work = lower_hir_vhdl_fixed_logic(
        lower_hir_vhdl_real_to_integer(floored, 64U, std::nullopt));
    const auto guard = static_cast<std::size_t>(guard_bits);
    if (signed_value) {
        work = lower_hir_vhdl_fixed_pick(negative,
            lower_hir_vhdl_fixed_binary(BinaryOperator::subtract_unsigned,
                load_constant(PackedLogic4(64U, Logic4::zero)
                                  .promoted_to_logic9(),
                    frontend::ValueDomain::Logic9),
                work, 64U),
            work);
    }
    auto arg = guard > 0U
        ? lower_hir_vhdl_fixed_shift(signed_value
                ? ShiftOperator::arithmetic_right
                : ShiftOperator::logical_right,
              work, guard)
        : work;
    if (round && guard > 0U) {
        // round_fixed (:209-281): up when the top guard bit is set and the
        // result's low bit or another guard bit is.
        const auto remainder = lower_hir_vhdl_fixed_binary(
            BinaryOperator::bit_and, work,
            load_constant(low_ones_value(guard, 64U),
                frontend::ValueDomain::Logic9),
            64U);
        const auto top = lower_hir_vhdl_fixed_bits(remainder, guard - 1U, 1U);
        const auto lowest = lower_hir_vhdl_fixed_bits(arg, 0U, 1U);
        auto keep = lowest;
        if (guard > 1U) {
            const auto others = lower_hir_vhdl_fixed_is(
                lower_hir_vhdl_fixed_is(lower_hir_vhdl_fixed_bits(
                                            remainder, 0U, guard - 1U),
                    0U),
                0U);
            keep = lower_hir_vhdl_fixed_binary(
                BinaryOperator::bit_or, lowest, others, 1U);
        }
        const auto rounds = lower_hir_vhdl_fixed_binary(
            BinaryOperator::bit_and, top, keep, 1U);
        arg = lower_hir_vhdl_fixed_binary(BinaryOperator::add_unsigned, arg,
            lower_hir_vhdl_fixed_logic(resize_register(rounds, 64U, false)),
            64U);
    }
    // fixed_wrap: the low bits of the rounded value (round_up drops the
    // carry; the body keeps Xresult (left downto right) of a negated
    // magnitude, :2672-2684).
    if (!saturate) {
        return lower_hir_vhdl_fixed_logic(
            resize_register(arg, result_width, signed_value));
    }
    // A carry out of the result saturates (round_fixed).
    const auto value_bits = signed_value ? result_width - 1U : result_width;
    const auto maximum = load_constant(
        low_ones_value(value_bits, 64U), frontend::ValueDomain::Logic9);
    const auto above = lower_hir_vhdl_fixed_binary(signed_value
            ? BinaryOperator::greater_signed
            : BinaryOperator::greater_unsigned,
        arg, maximum, 1U);
    auto result = lower_hir_vhdl_fixed_logic(resize_register(
        lower_hir_vhdl_fixed_pick(above, maximum, arg), result_width,
        signed_value));
    result = lower_hir_vhdl_fixed_pick(over_high,
        lower_hir_vhdl_fixed_saturated(range, false), result);
    if (over_low) {
        result = lower_hir_vhdl_fixed_pick(*over_low,
            lower_hir_vhdl_fixed_saturated(range, true), result);
    }
    return result;
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_fixed_conversion(
    const semantic::ExpressionId expression_id, const std::size_t expected_width)
{
    using Name = semantic::VhdlNativeName;
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (native == nullptr || !expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()
        || (native->name != Name::to_ufixed
            && native->name != Name::to_sfixed)) {
        return { };
    }
    const auto& source = *expression->vhdl;
    const auto& operands = source.operands;
    const auto span = hir_source_span(source.source);
    const auto signed_result = native->name == Name::to_sfixed;
    const std::string label { semantic::vhdl_native_designator(*native) };
    // The argument's type: the fixed ones, UNSIGNED, SIGNED and
    // STD_ULOGIC_VECTOR convert here; an INTEGER or REAL keeps its path.
    enum class Source { other, unsigned_vector, signed_vector, logic_vector,
        ufixed, sfixed };
    const auto kind = [&] {
        if (const auto range = hir_vhdl_fixed_range(operands.front())) {
            return range->signed_value ? Source::sfixed : Source::ufixed;
        }
        const auto subtype = hir_vhdl_expression_subtype(operands.front());
        if (!subtype) {
            return Source::other;
        }
        const auto classify = [](const semantic::vhdl::SubtypeIndication&
                                     candidate) {
            using Provided = semantic::vhdl::ProvidedType;
            switch (candidate.provided_type) {
            case Provided::numeric_std_unsigned:
                return Source::unsigned_vector;
            case Provided::numeric_std_signed:
                return Source::signed_vector;
            case Provided::std_logic_vector:
            case Provided::std_ulogic_vector:
                return Source::logic_vector;
            default:
                return Source::other;
            }
        };
        const auto direct = classify(*subtype);
        return direct != Source::other
            ? direct
            : classify(
                  hir_effective_vhdl_subtype(*subtype).value_or(*subtype));
    }();
    if (kind == Source::other
        || ((kind == Source::ufixed || kind == Source::sfixed)
            && (kind != Source::ufixed || !signed_result))) {
        // Only TO_SFIXED (ufixed) is declared among the fixed arguments;
        // TO_UFIXED (sfixed) is a function local to the package body (no
        // call reaches it).
        return { };
    }
    const auto target = hir_vhdl_fixed_call_range(expression_id, 0U);
    if (!target) {
        report("FSIM-ELAB-VHFIX-001",
            label
                + " requires locally static left and right bounds or a "
                  "constrained size_res",
            span);
        return { true, std::nullopt };
    }
    const auto distance = index_distance(target->left, target->right);
    if (distance >= std::numeric_limits<std::uint32_t>::max()
        || distance >= std::numeric_limits<std::size_t>::max()) {
        report("FSIM-ELAB-VHFIX-002",
            "fixed-point result width is not representable by SimIR", span);
        return { true, std::nullopt };
    }
    const auto result_width = static_cast<std::size_t>(distance + 1U);
    if (expected_width != 0U && expected_width != result_width) {
        report("FSIM-ELAB-VHFIX-004",
            label + " bounds do not match the contextual fixed-point range",
            span);
        return { true, std::nullopt };
    }
    if (kind == Source::ufixed || kind == Source::sfixed) {
        const auto range = hir_vhdl_fixed_range(operands.front());
        if (operands.size() != 1U) {
            report("FSIM-ELAB-VHFIX-001",
                label + " of a fixed-point value takes no further arguments",
                span);
            return { true, std::nullopt };
        }
        const auto value = lower_hir_expression(operands.front(),
            static_cast<std::size_t>(range->left - range->right + 1));
        if (!value) {
            return { true, std::nullopt };
        }
        // TO_SFIXED (ufixed) (:2770-2789): a '0' sign bit above.
        const auto joined = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Concatenate { joined,
            { load_constant(PackedLogic4(1U, Logic4::zero)
                                .promoted_to_logic9(),
                  frontend::ValueDomain::Logic9),
                lower_hir_vhdl_fixed_logic(*value) },
            static_cast<std::uint32_t>(result_width) });
        return { true, joined };
    }
    const auto width = hir_expression_width(
        operands.front(), hir_process_scope_);
    if (!width || *width == 0U) {
        report("FSIM-ELAB-VHFIX-001",
            label + " requires an argument of a static length", span);
        return { true, std::nullopt };
    }
    const auto value = lower_hir_expression(operands.front(), *width);
    if (!value) {
        return { true, std::nullopt };
    }
    if (kind == Source::logic_vector) {
        // (STD_ULOGIC_VECTOR, left, right) and (STD_ULOGIC_VECTOR,
        // size_res) (:345-395, :3496-3531): the bits in place, a length
        // mismatch is an error.
        if (*width != result_width) {
            // The body reports "TO_UFIXED(SLV) Vector lengths do not match.
            // Input length is N and output will be M wide." (severity
            // error) and returns the null array NAUF/NASF (:345-395); every
            // use of that null array against an (L downto R) target of
            // length >= 1 is a static length error, which is the diagnostic
            // here.
            report("FSIM-ELAB-VHFIX-004",
                label + "(SLV) Vector lengths do not match.  Input length is "
                    + std::to_string(*width) + " and output will be "
                    + std::to_string(result_width)
                    + " wide; the body returns a null array",
                span);
            return { true, std::nullopt };
        }
        return { true, lower_hir_vhdl_fixed_logic(*value) };
    }
    if (operands.size() == 1U) {
        // TO_UFIXED (UNSIGNED), TO_SFIXED (SIGNED): index (length-1 downto
        // 0), unscaled (:2720-2769).
        return { true, lower_hir_vhdl_fixed_logic(*value) };
    }
    // RESIZE of the argument taken as (length-1 downto 0) to the target with
    // the call's or the instance's styles (:2696-2769, :3576-3666).
    const bool size_res_form = hir_vhdl_fixed_range(operands[1]).has_value();
    const std::size_t style_base = size_res_form ? 2U : 3U;
    const auto style = hir_vhdl_fixed_call_style(
        expression_id, style_base, style_base + 1U, span);
    if (!style) {
        return { true, std::nullopt };
    }
    HirVhdlFixedKit kit { *this };
    return { true, kit.body_resize(*value,
                       HirVhdlFixedRange { static_cast<std::int64_t>(*width) - 1,
                           0, signed_result },
                       target->left, target->right, *style) };
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_fixed_call_extra(
    const semantic::ExpressionId expression_id, const std::size_t expected_width)
{
    using Name = semantic::VhdlNativeName;
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    if (native == nullptr) {
        return { };
    }
    const auto name = native->name;
    if (name == Name::to_ufixed || name == Name::to_sfixed) {
        return lower_hir_vhdl_fixed_conversion(expression_id, expected_width);
    }
    if (name != Name::divide && name != Name::reciprocal
        && name != Name::remainder && name != Name::modulo
        && name != Name::scalb && name != Name::saturate
        && name != Name::to_unsigned && name != Name::to_signed) {
        return { };
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return { };
    }
    const auto& source = *expression->vhdl;
    const auto& operands = source.operands;
    const auto span = hir_source_span(source.source);
    const auto finish = [&](const std::optional<HirVhdlFixedValue>& value)
        -> HirVhdlIntrinsicAttempt {
        if (!value) {
            return { true, std::nullopt };
        }
        if (expected_width != 0U
            && expected_width != register_width(value->value)) {
            report("FSIM-ELAB-VHFIX-004",
                "fixed-point result bounds do not match the contextual "
                "fixed-point range",
                span);
            return { true, std::nullopt };
        }
        return { true, value->value };
    };
    const auto operand_value = [&](const std::size_t index)
        -> std::optional<HirVhdlFixedValue> {
        if (index >= operands.size()) {
            return std::nullopt;
        }
        const auto range = hir_vhdl_fixed_range(operands[index]);
        if (!range) {
            return std::nullopt;
        }
        const auto value = lower_hir_expression(operands[index],
            static_cast<std::size_t>(range->left - range->right + 1));
        return value ? std::optional<HirVhdlFixedValue> {
                           HirVhdlFixedValue { *value, *range } }
                     : std::nullopt;
    };
    const auto argument = [&](const std::size_t index)
        -> std::optional<std::int64_t> {
        const auto value = hir_constant_integer(operands[index]);
        if (!value) {
            report("FSIM-ELAB-VHFIX-001",
                "a round_style, overflow_style or guard_bits argument of a "
                "fixed_generic_pkg subprogram must be a locally static value",
                span);
        }
        return value;
    };
    switch (name) {
    case Name::divide:
    case Name::remainder:
    case Name::modulo: {
        if (operands.size() < 2U) {
            return { };
        }
        const auto lhs = operand_value(0U);
        const auto rhs = operand_value(1U);
        const auto instance = lhs && rhs
            ? hir_vhdl_fixed_instance(expression_id, span)
            : std::nullopt;
        if (!instance) {
            return { true, std::nullopt };
        }
        auto style = instance->style;
        auto guard = instance->guard_bits;
        // (l, r [, round_style [, guard_bits]]); MODULO of sfixed takes
        // (l, r [, overflow_style [, round_style [, guard_bits]]]).
        const bool overflow_first = name == Name::modulo
            && lhs->range.signed_value;
        std::size_t index = 2U;
        if (overflow_first && index < operands.size()) {
            const auto value = argument(index++);
            if (!value) {
                return { true, std::nullopt };
            }
            style.saturate = *value == 0;
        }
        if (index < operands.size()) {
            const auto value = argument(index++);
            if (!value) {
                return { true, std::nullopt };
            }
            style.round = *value == 0;
        }
        if (index < operands.size()) {
            const auto value = argument(index++);
            if (!value || *value < 0) {
                return { true, std::nullopt };
            }
            guard = *value;
        }
        std::optional<HirVhdlFixedValue> value;
        if (name == Name::divide) {
            value = lower_hir_vhdl_fixed_divide(
                *lhs, *rhs, style.round, guard, span);
        } else if (name == Name::remainder) {
            value = lower_hir_vhdl_fixed_remainder(
                *lhs, *rhs, style.round, guard, span);
        } else {
            value = lower_hir_vhdl_fixed_modulo(
                *lhs, *rhs, style, guard, span);
        }
        return finish(value);
    }
    case Name::reciprocal: {
        const auto arg = operand_value(0U);
        const auto instance = arg
            ? hir_vhdl_fixed_instance(expression_id, span)
            : std::nullopt;
        if (!instance) {
            return { true, std::nullopt };
        }
        auto round = instance->style.round;
        auto guard = instance->guard_bits;
        if (operands.size() > 1U) {
            const auto value = argument(1U);
            if (!value) {
                return { true, std::nullopt };
            }
            round = *value == 0;
        }
        if (operands.size() > 2U) {
            const auto value = argument(2U);
            if (!value || *value < 0) {
                return { true, std::nullopt };
            }
            guard = *value;
        }
        // RECIPROCAL is DIVIDE (1, arg): the constant "1" (0 downto 0) of
        // ufixed, "01" (1 downto 0) of sfixed, whose extra top bit is
        // removed from the quotient (:676-711).
        const auto signed_value = arg->range.signed_value;
        auto one_bits = PackedLogic4(signed_value ? 2U : 1U, Logic4::zero);
        one_bits.set(0U, Logic4::one);
        const HirVhdlFixedValue one { load_constant(
                                          one_bits.promoted_to_logic9(),
                                          frontend::ValueDomain::Logic9),
            HirVhdlFixedRange { signed_value ? 1 : 0, 0, signed_value } };
        auto quotient = lower_hir_vhdl_fixed_divide(
            one, *arg, round, guard, span);
        if (quotient && signed_value) {
            const auto width = static_cast<std::size_t>(
                quotient->range.left - quotient->range.right + 1);
            quotient = HirVhdlFixedValue {
                lower_hir_vhdl_fixed_bits(quotient->value, 0U, width - 1U),
                HirVhdlFixedRange { quotient->range.left - 1,
                    quotient->range.right, true } };
        }
        return finish(quotient);
    }
    case Name::scalb: {
        // SCALB (y, N): the range moves by N, the bits stay (:978-1016).
        const auto arg = operand_value(0U);
        if (!arg) {
            return { true, std::nullopt };
        }
        const auto shift = operands.size() == 2U
            ? hir_constant_integer(operands[1])
            : std::nullopt;
        if (!shift) {
            report("FSIM-ELAB-VHFIX-001",
                "scalb requires a locally static scale N (a run-time N and "
                "the SIGNED form are not implemented)",
                span);
            return { true, std::nullopt };
        }
        return finish(HirVhdlFixedValue { arg->value,
            HirVhdlFixedRange { arg->range.left + *shift,
                arg->range.right + *shift, arg->range.signed_value } });
    }
    case Name::saturate: {
        const auto range = hir_vhdl_fixed_call_range(expression_id, 0U);
        if (!range) {
            report("FSIM-ELAB-VHFIX-001",
                "saturate requires locally static bounds or a constrained "
                "size_res",
                span);
            return { true, std::nullopt };
        }
        if (range->left - range->right + 1 > fixed_work_limit) {
            report("FSIM-ELAB-VHFIX-002",
                "fixed-point result width is not representable by SimIR",
                span);
            return { true, std::nullopt };
        }
        return finish(HirVhdlFixedValue {
            lower_hir_vhdl_fixed_saturated(*range, false), *range });
    }
    default:
        break;
    }
    // TO_UNSIGNED and TO_SIGNED of a fixed value (:3061-3113):
    // to_uns (resize (arg, size-1, 0, overflow_style, round_style)).
    const auto arg = operand_value(0U);
    if (!arg) {
        return { true, std::nullopt };
    }
    const auto size = operands.size() >= 2U
        ? hir_vhdl_fixed_size_argument(operands[1])
        : std::nullopt;
    if (!size || *size < 1 || *size > fixed_work_limit) {
        report("FSIM-ELAB-VHFIX-001",
            "to_unsigned and to_signed of a fixed value require a locally "
            "static size",
            span);
        return { true, std::nullopt };
    }
    const auto style = hir_vhdl_fixed_call_style(expression_id, 2U, 3U, span);
    if (!style) {
        return { true, std::nullopt };
    }
    return { true, lower_hir_vhdl_fixed_resize(
                       arg->value, arg->range, *size - 1, 0, *style) };
}

// ---------------------------------------------------------------------------
// E2 F1b: shift, logical, matching and mapping operations, the FROM_STRING and
// TO_*STRING families, find_leftmost/rightmost, Is_Negative, STD_MATCH, Is_X
// of ufixed and sfixed, and the conversion of INTEGER and REAL operands of the
// relational and matching operators (fixed_generic_pkg-body :1018-1069,
// :1071-1262, :1267-1786, :1788-2414, :3225-3328, :4100-5002, :5100-6376).
// ---------------------------------------------------------------------------

namespace {

[[nodiscard]] std::optional<runtime::Logic9> fixed_character_state(
    const char value)
{
    using runtime::Logic9;
    switch (value) {
    case 'U': return Logic9::u;
    case 'X': return Logic9::x;
    case '0': return Logic9::zero;
    case '1': return Logic9::one;
    case 'Z': return Logic9::z;
    case 'W': return Logic9::w;
    case 'L': return Logic9::l;
    case 'H': return Logic9::h;
    case '-': return Logic9::dont_care;
    default: return std::nullopt;
    }
}

struct FixedReadOutcome {
    PackedLogic4 value;
    bool good { };
};

[[nodiscard]] bool fixed_whitespace(const char value)
{
    return value == ' ' || value == '\t'
        || static_cast<unsigned char>(value) == 0xA0U;
}

// READ (L, VALUE : out ufixed/sfixed; GOOD) (body :5153-5207, :5282-5350):
// the characters U X 0 1 Z W L H - fill VALUE'high downto VALUE'low, "_" is
// skipped (not first, not twice), "." only directly after index 0; any
// failure leaves VALUE all 'U'.
[[nodiscard]] FixedReadOutcome fixed_read_binary(const std::string_view text,
    const std::int64_t left, const std::int64_t right)
{
    using runtime::Logic9;
    const auto width = static_cast<std::size_t>(left - right + 1);
    FixedReadOutcome outcome { PackedLogic4(width), false };
    outcome.value.fill(Logic9::u);
    PackedLogic4 read(width);
    read.fill(Logic9::u);
    std::size_t position { };
    while (position < text.size() && fixed_whitespace(text[position])) {
        ++position;
    }
    auto index = left;
    bool last_underscore { };
    bool found_dot { };
    while (index >= right) {
        if (position >= text.size()) {
            return outcome;
        }
        const auto character = text[position++];
        if (character == '_') {
            if (index == left || last_underscore) {
                return outcome;
            }
            last_underscore = true;
        } else if (character == '.') {
            if (found_dot || index != -1) {
                return outcome;
            }
            found_dot = true;
            last_underscore = false;
        } else {
            const auto state = fixed_character_state(character);
            if (!state) {
                return outcome;
            }
            read.set_logic9(static_cast<std::size_t>(index - right), *state);
            --index;
            last_underscore = false;
        }
    }
    outcome.value = std::move(read);
    outcome.good = true;
    return outcome;
}

// HREAD and OREAD (GOOD form; body :5400-5560, :5640-5860): `group` bits per
// digit (4 or 3); the digits fill a vector whose bounds are the nearest
// multiples of `group` around VALUE's.
[[nodiscard]] FixedReadOutcome fixed_read_radix(const std::string_view text,
    const std::int64_t left, const std::int64_t right,
    const bool signed_value, const std::int64_t group)
{
    using runtime::Logic9;
    const auto width = static_cast<std::size_t>(left - right + 1);
    FixedReadOutcome outcome { PackedLogic4(width), false };
    outcome.value.fill(Logic9::u);
    const auto minimum_high = group == 4 ? std::int64_t { 4 }
                                         : std::int64_t { 3 };
    const auto high_bound
        = ((std::max<std::int64_t>(minimum_high, left + 1) + group - 1)
              / group) * group - 1;
    const auto low_bound = ((std::min<std::int64_t>(0, right) - (group - 1))
                               / group) * group;
    const auto length = high_bound - low_bound + 1;
    std::vector<Logic9> slv(static_cast<std::size_t>(length), Logic9::u);
    std::size_t position { };
    while (position < text.size() && fixed_whitespace(text[position])) {
        ++position;
    }
    auto index = length - 1;
    bool last_underscore { };
    bool found_dot { };
    bool read_ok = position < text.size();
    char character = read_ok ? text[position++] : '\0';
    while (index > 0) {
        if (!read_ok) {
            break;
        }
        if (character == '_') {
            if (index == length || last_underscore) {
                read_ok = false;
                break;
            }
            last_underscore = true;
        } else if (character == '.') {
            if (index + 1 != -low_bound || index == length || found_dot) {
                read_ok = false;
                break;
            }
            found_dot = true;
            last_underscore = false;
        } else {
            // Char2QuadBits / Char2TriBits: digits, 'Z' and 'X' (:5402-5420,
            // :5565-5600).
            int digit = -1;
            if (character >= '0' && character <= '9') {
                digit = character - '0';
            } else if (group == 4 && character >= 'A' && character <= 'F') {
                digit = character - 'A' + 10;
            } else if (group == 4 && character >= 'a' && character <= 'f') {
                digit = character - 'a' + 10;
            }
            if (group == 3 && digit > 7) {
                digit = -1;
            }
            const bool meta = character == 'Z' || character == 'X';
            if (digit < 0 && !meta) {
                read_ok = false;
                break;
            }
            for (std::int64_t bit { }; bit < group; ++bit) {
                const auto state = meta
                    ? (character == 'Z' ? Logic9::z : Logic9::x)
                    : (((digit >> bit) & 1) != 0 ? Logic9::one
                                                 : Logic9::zero);
                slv[static_cast<std::size_t>(index - group + 1 + bit)] = state;
            }
            index -= group;
            last_underscore = false;
        }
        if (index > 0) {
            read_ok = position < text.size();
            if (read_ok) {
                character = text[position++];
            }
        }
    }
    if (!read_ok || index != -1) {
        return outcome;
    }
    // The bits above VALUE'high must be zero (ufixed) or the sign (sfixed).
    const auto first_high = left + 1 - low_bound;
    const auto all = [&](const Logic9 state) {
        for (auto bit = first_high; bit < length; ++bit) {
            if (slv[static_cast<std::size_t>(bit)] != state) {
                return false;
            }
        }
        return true;
    };
    bool fits;
    if (!signed_value) {
        fits = all(Logic9::zero);
    } else {
        const auto sign = slv[static_cast<std::size_t>(left - low_bound)];
        fits = (sign == Logic9::zero && all(Logic9::zero))
            || (sign == Logic9::one && all(Logic9::one));
    }
    if (!fits) {
        return outcome;
    }
    for (std::size_t bit { }; bit < width; ++bit) {
        outcome.value.set_logic9(bit,
            slv[static_cast<std::size_t>(right - low_bound) + bit]);
    }
    outcome.good = true;
    return outcome;
}

struct FixedStringBounds {
    std::int64_t left { };
    std::int64_t right { };
    std::vector<std::string> errors;
};

// calculate_string_boundry (body :6262-6310).
[[nodiscard]] FixedStringBounds fixed_string_bounds(
    const std::string_view text)
{
    FixedStringBounds bounds;
    if (text.empty()) {
        return bounds;
    }
    const auto length = static_cast<std::int64_t>(text.size());
    auto left = length - 1;
    std::int64_t right { };
    bool found_dot { };
    for (std::int64_t position { }; position < length; ++position) {
        const auto index = length - position;
        const auto character = text[static_cast<std::size_t>(position)];
        if (character == '_') {
            if (right == 0) {
                --left;
            } else {
                ++right;
            }
        } else if (fixed_whitespace(character)) {
            bounds.errors.push_back("Found a space in the input STRING "
                + std::string { text });
        } else if (character == '.') {
            if (found_dot) {
                bounds.errors.push_back(
                    "Found two binary points in input string "
                    + std::string { text });
            } else {
                left -= index;
                right = -index + 1;
                found_dot = true;
            }
        }
    }
    bounds.left = left;
    bounds.right = right;
    return bounds;
}

} // namespace


std::optional<StringRegisterId> HirVhdlFixedKit::text(
    const semantic::ExpressionId operand, const std::int64_t group)
{
    const auto range = l.hir_vhdl_fixed_range(operand);
    if (!range) {
        return std::nullopt;
    }
    auto width = static_cast<std::size_t>(range->left - range->right + 1);
    if (width > 4096U) {
        return std::nullopt;
    }
    const auto raw = l.lower_hir_expression(operand, width);
    if (!raw) {
        return std::nullopt;
    }
    const auto record = l.specialized_hir_unit_->find_expression(operand);
    const auto span = record && record->vhdl != nullptr
        ? l.hir_source_span(record->vhdl->source)
        : frontend::SourceSpan { };
    auto value = logic(*raw);
    auto high = range->left;
    auto low = range->right;
    const auto target_high = group == 0 ? std::int64_t { 0 } : group - 1;
    const auto target_low = group == 0 ? std::int64_t { -1 } : -group;
    if (high < 0) {
        // resize (value, target_high, low): the sign (ufixed: zeros, unless
        // the leading element is 'Z', then sfixed (value) sign-extends it).
        auto pad = bit(value, width - 1U);
        if (!range->signed_value) {
            pad = pick_state(is(pad, Logic9::z), Logic9::z,
                state(Logic9::zero));
        }
        const auto count = static_cast<std::size_t>(target_high - high);
        value = concat({ repeat(pad, count), value }, width + count);
        width += count;
        high = target_high;
    } else if (low >= 0) {
        // resize (value, high, target_low), the new elements the low element
        // when it is a metavalue (:5909-5918, :5979-5990).
        const auto lowest = bit(value, 0U);
        const auto pad = pick(metavalue(lowest, 1U), lowest,
            state(Logic9::zero), 1U, Domain::Logic9);
        const auto count = static_cast<std::size_t>(low - target_low);
        value = concat({ value, repeat(pad, count) }, width + count);
        width += count;
        low = target_low;
    }
    auto integer_part = slice(value, static_cast<std::size_t>(-low),
        static_cast<std::size_t>(high + 1));
    auto fraction_part = slice(value, 0U, static_cast<std::size_t>(-low));
    auto integer_width = static_cast<std::size_t>(high + 1);
    auto fraction_width = static_cast<std::size_t>(-low);
    if (group != 0) {
        if (range->signed_value) {
            const auto groups = (static_cast<std::int64_t>(integer_width)
                                    + group - 1) / group;
            const auto pad = static_cast<std::size_t>(
                groups * group - static_cast<std::int64_t>(integer_width));
            if (pad > 0U) {
                integer_part = concat(
                    { repeat(bit(value, width - 1U), pad), integer_part },
                    integer_width + pad);
                integer_width += pad;
            }
        }
        const auto fraction_groups = (-low + group - 1) / group;
        const auto lpad = static_cast<std::size_t>(
            fraction_groups * group + low);
        if (lpad > 0U) {
            const auto lowest = bit(value, 0U);
            const auto pad_bit = pick(metavalue(lowest, 1U), lowest,
                state(Logic9::zero), 1U, Domain::Logic9);
            fraction_part = concat({ fraction_part, repeat(pad_bit, lpad) },
                fraction_width + lpad);
            fraction_width += lpad;
        }
    }
    const auto image = [&](const RegisterId vector, const std::size_t bits)
        -> std::optional<StringRegisterId> {
        const auto binary = l.lower_hir_vhdl_scalar_image(vector, bits,
            nullptr, true, support::StandardDeclaration::none, false,
            OutputFormat::binary, false, span);
        if (!binary || group == 0) {
            return binary;
        }
        StringMethod conversion;
        conversion.operation = group == 4
            ? StringMethodOperator::vhdl_logic9_hstring
            : StringMethodOperator::vhdl_logic9_ostring;
        conversion.source = *binary;
        conversion.string_destination = l.allocate_string_register();
        l.process_.operations.emplace_back(conversion);
        return conversion.string_destination;
    };
    const auto integer_text = image(integer_part, integer_width);
    const auto fraction_text = integer_text
        ? image(fraction_part, fraction_width)
        : std::nullopt;
    if (!integer_text || !fraction_text) {
        return std::nullopt;
    }
    const auto point = l.allocate_string_register();
    l.process_.operations.emplace_back(LoadStringConstant { point, "." });
    const auto result = l.allocate_string_register();
    l.process_.operations.emplace_back(ConcatenateStrings {
        result, { *integer_text, point, *fraction_text } });
    return result;
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_fixed_to_radix_string(
    const semantic::ExpressionId operand, const std::size_t group)
{
    HirVhdlFixedKit kit { *this };
    return kit.text(operand, static_cast<std::int64_t>(group));
}

void Lowerer::emit_hir_vhdl_fixed_report(const RegisterId condition,
    const std::string_view message, const AssertionSeverity severity,
    const frontend::SourceSpan& span, const bool instance_message)
{
    const auto flag = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(CopyRegister { flag, condition });
    process_.operations.emplace_back(Assert { flag,
        InternedString { (instance_message ? hir_vhdl_native_report_prefix_
                                           : std::string { })
            + std::string { message } },
        severity, runtime_source_location(span) });
}

RegisterId Lowerer::lower_hir_vhdl_numeric_match_order(const RegisterId lhs,
    const RegisterId rhs, const std::size_t width, const bool is_signed,
    const bool less, const bool strict, const frontend::SourceSpan& span)
{
    using runtime::Logic9;
    HirVhdlFixedKit kit { *this };
    const auto logic = [&](const RegisterId value) {
        if (register_domain(value) == frontend::ValueDomain::Logic9) {
            return value;
        }
        const auto converted = allocate_register(
            register_width(value), frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(CopyRegister { converted, value });
        return converted;
    };
    const auto a = logic(lhs);
    const auto b = logic(rhs);
    // A '-' in either operand: the body reports it and returns 'X'
    // (C.55: "'-' found in compare string", severity error).
    std::optional<RegisterId> any_dash;
    for (std::size_t index { }; index < width; ++index) {
        const auto dash = kit.either(
            kit.is(kit.bit(a, index), Logic9::dont_care),
            kit.is(kit.bit(b, index), Logic9::dont_care));
        any_dash = any_dash ? kit.either(*any_dash, dash) : dash;
    }
    const char* const spelling = less ? (strict ? "?<" : "?<=")
                                      : (strict ? "?>" : "?>=");
    if (any_dash) {
        emit_hir_vhdl_fixed_report(kit.negate(*any_dash),
            std::string { "NUMERIC_STD.\"" } + spelling
                + "\": '-' found in compare string",
            AssertionSeverity::error, span, false);
    }
    auto unknown = kit.either(kit.metavalue(a, width), kit.metavalue(b, width));
    if (any_dash) {
        unknown = kit.either(*any_dash, unknown);
    }
    const auto operation = less
        ? (strict ? (is_signed ? BinaryOperator::less_signed
                               : BinaryOperator::less_unsigned)
                  : (is_signed ? BinaryOperator::less_equal_signed
                               : BinaryOperator::less_equal_unsigned))
        : (strict ? (is_signed ? BinaryOperator::greater_signed
                               : BinaryOperator::greater_unsigned)
                  : (is_signed ? BinaryOperator::greater_equal_signed
                               : BinaryOperator::greater_equal_unsigned));
    const auto compared = kit.bin(operation, kit.normalized(a, width),
        kit.normalized(b, width), 1U, frontend::ValueDomain::Logic9);
    const auto compared_flag = kit.flag();
    process_.operations.emplace_back(CopyRegister { compared_flag, compared });
    auto result = kit.pick(compared_flag, kit.state(Logic9::one),
        kit.state(Logic9::zero), 1U, frontend::ValueDomain::Logic9);
    return kit.pick_state(unknown, Logic9::x, result);
}

Lowerer::HirVhdlFixedMisc Lowerer::hir_vhdl_fixed_misc_kind(
    const semantic::ExpressionId expression_id) const
{
    using Name = semantic::VhdlNativeName;
    using Kind = HirVhdlFixedMisc;
    if (specialized_hir_unit_ == nullptr) {
        return Kind::none;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::binary
            && expression->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::call)) {
        return Kind::none;
    }
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    if (native == nullptr) {
        return Kind::none;
    }
    const auto& operands = expression->vhdl->operands;
    const auto fixed = [&](const std::size_t index) {
        return index < operands.size()
            && hir_vhdl_fixed_range(operands[index]).has_value();
    };
    // An operation whose body defines the result of a null argument
    // (reductions, FIND_*, IS_NEGATIVE, IS_X, STD_MATCH): the lowering
    // implements it (fixed_operand's null_ok; F-K-V125).
    const auto fixed_or_null = [&](const std::size_t index) {
        return fixed(index)
            || (index < operands.size()
                && hir_vhdl_fixed_null_range(operands[index]).has_value());
    };
    switch (native->name) {
    case Name::op_sll:
    case Name::op_srl:
    case Name::op_rol:
    case Name::op_ror:
    case Name::op_sla:
    case Name::op_sra:
        return operands.size() == 2U && fixed(0) ? Kind::shift : Kind::none;
    case Name::op_and:
    case Name::op_or:
    case Name::op_nand:
    case Name::op_nor:
    case Name::op_xor:
    case Name::op_xnor:
        if (operands.size() == 2U) {
            return fixed(0) || fixed(1) ? Kind::logical : Kind::none;
        }
        return operands.size() == 1U && fixed_or_null(0) ? Kind::reduction
                                                         : Kind::none;
    case Name::op_not:
        return operands.size() == 1U && fixed(0) ? Kind::logical_not
                                                 : Kind::none;
    case Name::op_match_eq:
    case Name::op_match_ne:
    case Name::op_match_lt:
    case Name::op_match_le:
    case Name::op_match_gt:
    case Name::op_match_ge: {
        if (operands.size() != 2U) {
            return Kind::none;
        }
        const auto lhs = hir_vhdl_fixed_match_operand_range(
            operands[0], operands[1]);
        const auto rhs = hir_vhdl_fixed_match_operand_range(
            operands[1], operands[0]);
        return lhs && rhs && lhs->signed_value == rhs->signed_value
            ? Kind::match
            : Kind::none;
    }
    case Name::find_leftmost:
    case Name::find_rightmost:
        return operands.size() == 2U && fixed_or_null(0) ? Kind::find
                                                         : Kind::none;
    case Name::is_negative:
        return operands.size() == 1U && fixed_or_null(0) ? Kind::negative
                                                         : Kind::none;
    case Name::std_match:
        return operands.size() == 2U && fixed_or_null(0) && fixed_or_null(1)
            ? Kind::std_match
            : Kind::none;
    case Name::is_x:
        return operands.size() == 1U && fixed_or_null(0) ? Kind::is_x
                                                         : Kind::none;
    case Name::to_01:
    case Name::to_x01:
    case Name::to_x01z:
    case Name::to_ux01:
        // Of a null argument the body returns a null array
        // (`to_ufixed (To_X01 (to_sulv (arg)), arg'high, arg'low)`,
        // :3288-3328; TO_01's NAUF/NASF).
        return fixed_or_null(0) ? Kind::map : Kind::none;
    case Name::from_string:
    case Name::from_hstring:
    case Name::from_ostring:
        return operands.size() <= 3U ? Kind::from_string : Kind::none;
    case Name::to_slv:
    case Name::to_sulv:
    case Name::to_stdlogicvector:
    case Name::to_stdulogicvector:
        // TO_SLV and TO_SULV of a fixed value and their aliases
        // (fixed_generic_pkg-body :3125-3190).
        return operands.size() == 1U && fixed(0) ? Kind::to_vector
                                                 : Kind::none;
    default:
        return Kind::none;
    }
}

std::optional<Lowerer::HirVhdlFixedRange> Lowerer::hir_vhdl_fixed_misc_range(
    const semantic::ExpressionId expression_id, const std::size_t depth) const
{
    using Kind = HirVhdlFixedMisc;
    const auto kind = hir_vhdl_fixed_misc_kind(expression_id);
    if (kind == Kind::none) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto operand = [&](const std::size_t index) {
        return support::with_stack([&] { return hir_vhdl_fixed_range(
            source.operands[index], depth + 1U); });
    };
    switch (kind) {
    case Kind::shift:
    case Kind::logical_not:
    case Kind::map:
        return operand(0U);
    case Kind::logical: {
        // The vector operand's range; of two vectors, the left one's
        // (:1267-1640).
        if (const auto first = operand(0U)) {
            return first;
        }
        return operand(1U);
    }
    case Kind::from_string: {
        using Name = semantic::VhdlNativeName;
        const auto* const native = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
        auto subtype = hir_vhdl_expression_subtype(expression_id);
        if (subtype) {
            subtype = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
        }
        if (!subtype || !fixed_subtype_name(*subtype)) {
            return std::nullopt;
        }
        // The result is the type the call denotes (ufixed or sfixed), never
        // the operand's spelling.
        const auto signed_result = signed_fixed_subtype(*subtype);
        const std::int64_t group = native->name == Name::from_string ? 1
            : native->name == Name::from_hstring ? 4
                                                 : 3;
        if (source.operands.size() == 3U) {
            const auto left = hir_constant_integer(source.operands[1]);
            const auto right = hir_constant_integer(source.operands[2]);
            if (!left || !right || *left < *right) {
                return std::nullopt;
            }
            return HirVhdlFixedRange { *left, *right, signed_result };
        }
        if (source.operands.size() == 2U) {
            const auto size = operand(1U);
            if (!size) {
                return std::nullopt;
            }
            return HirVhdlFixedRange { size->left, size->right,
                signed_result };
        }
        const auto text = specialized_hir_unit_->evaluate_string_expression(
            source.operands.front());
        if (!text) {
            return std::nullopt;
        }
        const auto bounds = fixed_string_bounds(*text);
        if (group == 1) {
            return HirVhdlFixedRange { bounds.left, bounds.right,
                signed_result };
        }
        return HirVhdlFixedRange { (bounds.left + 1) * group - 1,
            bounds.right * group, signed_result };
    }
    default:
        return std::nullopt;
    }
}

std::optional<Lowerer::HirVhdlIntrinsicProfile>
Lowerer::hir_vhdl_fixed_misc_profile(
    const semantic::ExpressionId expression_id) const
{
    using Kind = HirVhdlFixedMisc;
    switch (hir_vhdl_fixed_misc_kind(expression_id)) {
    case Kind::reduction:
    case Kind::match:
        return HirVhdlIntrinsicProfile {
            1U, frontend::ValueDomain::Logic9, false };
    case Kind::negative:
    case Kind::std_match:
    case Kind::is_x:
        return HirVhdlIntrinsicProfile {
            1U, frontend::ValueDomain::Boolean, false };
    case Kind::find:
        return HirVhdlIntrinsicProfile {
            static_cast<std::size_t>(
                frontend::vhdl_predefined_integer_storage_width(
                    vhdl_integer_standard())),
            frontend::ValueDomain::Integer, true };
    case Kind::map: {
        // A null argument maps to a null array (no bits); any other has
        // the argument's range (hir_vhdl_fixed_misc_range).
        const auto expression = specialized_hir_unit_->find_expression(
            expression_id);
        const auto operand = expression->vhdl->operands.front();
        if (!hir_vhdl_fixed_range(operand)) {
            if (const auto null_range = hir_vhdl_fixed_null_range(operand)) {
                return HirVhdlIntrinsicProfile { 0U,
                    frontend::ValueDomain::Logic9,
                    null_range->signed_value };
            }
        }
        return std::nullopt;
    }
    case Kind::to_vector: {
        // A STD_ULOGIC_VECTOR (ARG'LENGTH-1 downto 0) of the argument's
        // elements (fixed_generic_pkg-body :3125-3190).
        const auto expression = specialized_hir_unit_->find_expression(
            expression_id);
        const auto range = hir_vhdl_fixed_range(
            expression->vhdl->operands.front());
        if (!range || range->left < range->right) {
            return std::nullopt;
        }
        return HirVhdlIntrinsicProfile {
            static_cast<std::size_t>(range->left - range->right + 1),
            frontend::ValueDomain::Logic9, false };
    }
    default:
        return std::nullopt;
    }
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_fixed_operand_in(
    const semantic::ExpressionId operator_expression,
    const semantic::ExpressionId operand, const HirVhdlFixedRange& range)
{
    const auto width = static_cast<std::size_t>(range.left - range.right + 1);
    if (hir_vhdl_fixed_range(operand)) {
        return lower_hir_expression(operand, width);
    }
    // An INTEGER or REAL operand: to_ufixed/to_sfixed (r, left, right) with
    // the instance's round style, overflow style and guard bits (body
    // :2473-2694); ties go to the even result (round_fixed, :209-281).
    const auto expression = specialized_hir_unit_->find_expression(
        operator_expression);
    const auto span = expression && expression->vhdl != nullptr
        ? hir_source_span(expression->vhdl->source)
        : frontend::SourceSpan { };
    const auto instance = hir_vhdl_fixed_instance(operator_expression, span);
    if (!instance) {
        return std::nullopt;
    }
    const auto integer_operand
        = !hir_vhdl_expression_is_real(operand)
        && hir_expression_domain(operand, hir_process_scope_)
            == std::optional { frontend::ValueDomain::Integer };
    // An integer operand drops no more than `right` bits: its guard bits are
    // the exact ones.
    const auto guard_bits = integer_operand
        ? std::max<std::int64_t>(range.right, 0)
        : instance->guard_bits;
    const std::string_view truncation = integer_operand
        ? (range.signed_value ? "TO_SFIXED(INTEGER): vector truncated"
                              : "TO_UFIXED(NATURAL): vector truncated")
        : (range.signed_value ? "TO_SFIXED(REAL): vector truncated"
                              : "TO_UFIXED(REAL): vector truncated");
    std::optional<double> constant;
    if (const auto integer = hir_constant_integer(operand)) {
        if (*integer > -(std::int64_t { 1 } << 53)
            && *integer < (std::int64_t { 1 } << 53)) {
            constant = static_cast<double>(*integer);
        }
    } else if (const auto real = hir_vhdl_constant_real(operand)) {
        constant = *real;
    }
    if (constant) {
        if (const auto converted = fixed_real_constant(*constant, range.left,
                range.right, range.signed_value, guard_bits,
                instance->style.round, instance->style.saturate)) {
            if (converted->negative_argument) {
                emit_hir_vhdl_fixed_assertion(
                    load_integer(0, 1U, frontend::ValueDomain::Boolean),
                    "TO_UFIXED: Negative argument passed", span);
            }
            // The operator converts the operand with TO_UFIXED or TO_SFIXED
            // (:4100-5002), which warns of a value beyond the range.
            if (converted->truncated && instance->warn) {
                emit_hir_vhdl_fixed_report(
                    load_integer(0, 1U, frontend::ValueDomain::Boolean),
                    truncation, AssertionSeverity::warning, span);
            }
            return load_constant(
                converted->value, frontend::ValueDomain::Logic9);
        }
    }
    if (!instance->style.saturate && integer_operand && range.left < 0) {
        report("FSIM-ELAB-VHFIX-001",
            "a run-time INTEGER operand of a fixed-point operator to a "
            "negative left index with fixed_wrap is not implemented",
            span);
        return std::nullopt;
    }
    const auto real = lower_hir_vhdl_float_as_real(operand);
    if (!real) {
        return std::nullopt;
    }
    return lower_hir_vhdl_real_to_fixed_guarded(*real, range, guard_bits,
        instance->style.round, span, true,
        instance->warn ? truncation : std::string_view { },
        instance->style.saturate);
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_fixed_misc(
    const semantic::ExpressionId expression_id, const std::size_t expected_width)
{
    using Kind = HirVhdlFixedMisc;
    using Name = semantic::VhdlNativeName;
    using Logic9 = runtime::Logic9;
    const auto kind = hir_vhdl_fixed_misc_kind(expression_id);
    if (kind == Kind::none) {
        return { };
    }
    const ValueRestoreGuard report_prefix { hir_vhdl_native_report_prefix_ };
    hir_vhdl_native_report_prefix_
        = hir_vhdl_template_instance_path(expression_id);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto& operands = source.operands;
    const auto span = hir_source_span(source.source);
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_fixed_generic_pkg);
    const auto name = native->name;
    HirVhdlFixedKit kit { *this };
    const auto no_warning_generic = hir_vhdl_template_generic(
        expression_id, HirVhdlTemplateGeneric::fixed_no_warning);
    if (!no_warning_generic) {
        report("FSIM-ELAB-VHFIX-001",
            "the fixed_generic_pkg instance's no_warning must be a locally "
            "static constant",
            span);
        return { true, std::nullopt };
    }
    const bool warn = *no_warning_generic != 1;
    const auto integer_width = static_cast<std::size_t>(
        frontend::vhdl_predefined_integer_storage_width(
            vhdl_integer_standard()));
    struct Operand {
        RegisterId value;
        HirVhdlFixedRange range;
        std::size_t width;
    };
    // `null_ok`: the caller implements the body's null-array result itself
    // (a width-0 Operand with a placeholder value); otherwise the body's
    // result is a null array, which no SimIR register can hold.
    const auto fixed_operand = [&](const std::size_t index,
                                   const bool null_ok = false)
        -> std::optional<Operand> {
        auto range = hir_vhdl_fixed_range(operands[index]);
        if (!range && null_ok) {
            range = hir_vhdl_fixed_null_range(operands[index]);
        }
        if (!range) {
            return std::nullopt;
        }
        if (range->left < range->right) {
            // A null operand is still evaluated: its function calls run
            // (IEEE 1076-2008 9.3.4, F-K-V125).
            if (null_ok) {
                if (!lower_hir_vhdl_discarded_value(operands[index])) {
                    return std::nullopt;
                }
                return Operand { load_constant(
                                     PackedLogic4(1U, Logic4::zero)
                                         .promoted_to_logic9(),
                                     frontend::ValueDomain::Logic9),
                    *range, 0U };
            }
            report("FSIM-ELAB-VHFIX-004",
                "the fixed_generic_pkg body returns a null array (NAUF/NASF) "
                "for a null-range operand; a null array has no SimIR value",
                span);
            return std::nullopt;
        }
        const auto width = static_cast<std::size_t>(
            range->left - range->right + 1);
        const auto value = lower_hir_expression(operands[index], width);
        if (!value) {
            return std::nullopt;
        }
        return Operand { kit.logic(*value), *range, width };
    };
    const auto fail = [&]() -> HirVhdlIntrinsicAttempt {
        return { true, std::nullopt };
    };
    const auto finish = [&](const RegisterId value) -> HirVhdlIntrinsicAttempt {
        if (expected_width != 0U && register_width(value) != expected_width
            && register_domain(value) != frontend::ValueDomain::Boolean
            && kind != Kind::find) {
            report("FSIM-ELAB-VHFIX-004",
                "fixed-point result bounds do not match the contextual "
                "fixed-point range",
                span);
            return { true, std::nullopt };
        }
        return { true, value };
    };
    const auto designator = std::string { semantic::vhdl_native_designator(*native) };

    switch (kind) {
    case Kind::shift: {
        // ufixed: sll sla = numeric_std sll, srl sra = srl; sfixed: sll, srl,
        // rol, ror as numeric_std, sla = sll when COUNT > 0 else sra -COUNT,
        // sra = sra when COUNT > 0 else sll -COUNT; a negative COUNT shifts
        // the other way (body :1071-1225, numeric_std-body :2862-2960).
        const auto lhs = fixed_operand(0U);
        if (!lhs) {
            return fail();
        }
        const auto width = lhs->width;
        const bool is_signed = lhs->range.signed_value;
        enum class Direction { left, right, arithmetic, rotate_left,
            rotate_right };
        const auto operation_of = [](const Direction direction) {
            switch (direction) {
            case Direction::left: return ShiftOperator::logical_left;
            case Direction::right: return ShiftOperator::logical_right;
            case Direction::arithmetic: return ShiftOperator::arithmetic_right;
            case Direction::rotate_left: return ShiftOperator::rotate_left;
            default: return ShiftOperator::rotate_right;
            }
        };
        // The direction and the (non-negative) amount of a COUNT.
        const auto resolve = [&](const std::int64_t count)
            -> std::pair<Direction, std::int64_t> {
            const auto negated = count == std::numeric_limits<std::int64_t>::min()
                ? std::numeric_limits<std::int64_t>::max()
                : -count;
            switch (name) {
            case Name::op_sll:
                return count >= 0 ? std::pair { Direction::left, count }
                                  : std::pair { Direction::right, negated };
            case Name::op_srl:
                return count >= 0 ? std::pair { Direction::right, count }
                                  : std::pair { Direction::left, negated };
            case Name::op_rol:
                return count >= 0
                    ? std::pair { Direction::rotate_left, count }
                    : std::pair { Direction::rotate_right, negated };
            case Name::op_ror:
                return count >= 0
                    ? std::pair { Direction::rotate_right, count }
                    : std::pair { Direction::rotate_left, negated };
            case Name::op_sla:
                if (!is_signed) {
                    return count >= 0 ? std::pair { Direction::left, count }
                                      : std::pair { Direction::right, negated };
                }
                return count > 0 ? std::pair { Direction::left, count }
                                 : std::pair { Direction::arithmetic, negated };
            default:
                if (!is_signed) {
                    return count >= 0 ? std::pair { Direction::right, count }
                                      : std::pair { Direction::left, negated };
                }
                return count > 0 ? std::pair { Direction::arithmetic, count }
                                 : std::pair { Direction::left, negated };
            }
        };
        if (const auto count = hir_constant_integer(operands[1])) {
            auto [direction, amount] = resolve(*count);
            const auto rotate = direction == Direction::rotate_left
                || direction == Direction::rotate_right;
            if (rotate) {
                amount %= static_cast<std::int64_t>(width);
            } else {
                amount = std::min<std::int64_t>(
                    amount, static_cast<std::int64_t>(width));
            }
            return finish(lower_hir_vhdl_fixed_shift(operation_of(direction),
                lhs->value, static_cast<std::size_t>(amount)));
        }
        // A run-time COUNT: both directions on its magnitude, selected by
        // its sign.
        const auto count = lower_hir_expression(operands[1], integer_width);
        if (!count) {
            return fail();
        }
        const auto zero = load_integer(0, integer_width, frontend::ValueDomain::Integer);
        const auto negative = kit.flag_op(
            BinaryOperator::less_signed, *count, zero);
        const auto magnitude = kit.pick(negative,
            kit.bin(BinaryOperator::subtract_signed, zero, *count, integer_width,
                frontend::ValueDomain::Integer),
            *count, integer_width, frontend::ValueDomain::Integer);
        const auto positive = kit.flag_op(
            BinaryOperator::greater_signed, *count, zero);
        const auto shifted = [&](const Direction direction) {
            const auto destination = allocate_register(
                width, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Shift { operation_of(direction),
                destination, lhs->value, magnitude, false });
            return destination;
        };
        const auto select = [&](const RegisterId condition,
                                const Direction when_true,
                                const Direction when_false) {
            return kit.pick(condition, shifted(when_true),
                shifted(when_false), width, frontend::ValueDomain::Logic9);
        };
        switch (name) {
        case Name::op_sll:
            return finish(select(negative, Direction::right, Direction::left));
        case Name::op_srl:
            return finish(select(negative, Direction::left, Direction::right));
        case Name::op_rol:
            return finish(select(negative, Direction::rotate_right,
                Direction::rotate_left));
        case Name::op_ror:
            return finish(select(negative, Direction::rotate_left,
                Direction::rotate_right));
        case Name::op_sla:
            return finish(is_signed
                    ? select(positive, Direction::left, Direction::arithmetic)
                    : select(negative, Direction::right, Direction::left));
        default:
            return finish(is_signed
                    ? select(positive, Direction::arithmetic, Direction::left)
                    : select(negative, Direction::left, Direction::right));
        }
    }
    case Kind::logical:
    case Kind::logical_not:
    case Kind::reduction: {
        const auto bitwise = [&](const RegisterId lhs, const RegisterId rhs,
                                 const std::size_t width) {
            const auto domain = frontend::ValueDomain::Logic9;
            switch (name) {
            case Name::op_and:
                return kit.bin(BinaryOperator::bit_and, lhs, rhs, width, domain);
            case Name::op_or:
                return kit.bin(BinaryOperator::bit_or, lhs, rhs, width, domain);
            case Name::op_xor:
                return kit.bin(BinaryOperator::bit_xor, lhs, rhs, width, domain);
            case Name::op_nand:
                return kit.invert(kit.bin(
                    BinaryOperator::bit_and, lhs, rhs, width, domain));
            case Name::op_nor:
                return kit.invert(kit.bin(
                    BinaryOperator::bit_or, lhs, rhs, width, domain));
            default:
                return kit.invert(kit.bin(
                    BinaryOperator::bit_xor, lhs, rhs, width, domain));
            }
        };
        if (kind == Kind::logical_not) {
            const auto operand = fixed_operand(0U);
            if (!operand) {
                return fail();
            }
            return finish(kit.invert(operand->value));
        }
        if (kind == Kind::reduction) {
            // and/nand/or/nor/xor/xnor of to_sulv (l): the fold of the
            // std_logic_1164 table from its neutral element; a null
            // vector folds to that element ('1' and, '0' or/xor).
            const auto operand = fixed_operand(0U, true);
            if (!operand) {
                return fail();
            }
            const bool conjunction = name == Name::op_and
                || name == Name::op_nand;
            const bool exclusive = name == Name::op_xor
                || name == Name::op_xnor;
            // The 1164 tables are associative and commutative: one
            // nine-valued Reduction (Logic9 source and destination, E2 F7).
            auto folded = kit.state(conjunction ? Logic9::one : Logic9::zero);
            if (operand->width != 0U) {
                auto vector = operand->value;
                if (register_domain(vector) != frontend::ValueDomain::Logic9) {
                    vector = allocate_register(
                        operand->width, frontend::ValueDomain::Logic9);
                    process_.operations.emplace_back(
                        CopyRegister { vector, operand->value });
                }
                folded = allocate_register(1U, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(Reduction {
                    conjunction    ? ReductionOperator::bit_and
                        : exclusive ? ReductionOperator::bit_xor
                                    : ReductionOperator::bit_or,
                    folded, vector });
            }
            if (name == Name::op_nand || name == Name::op_nor
                || name == Name::op_xnor) {
                folded = kit.invert(folded);
            }
            return finish(folded);
        }
        const auto lhs_range = hir_vhdl_fixed_range(operands[0]);
        const auto rhs_range = hir_vhdl_fixed_range(operands[1]);
        if (lhs_range && rhs_range) {
            const auto lhs = fixed_operand(0U);
            const auto rhs = lhs ? fixed_operand(1U) : std::nullopt;
            if (!lhs || !rhs) {
                return fail();
            }
            if (lhs->range.left == rhs->range.left
                && lhs->range.right == rhs->range.right) {
                return finish(bitwise(lhs->value, rhs->value, lhs->width));
            }
            // L'RANGE /= R'RANGE: a warning and all 'X' (:1274-1384).
            if (warn) {
                emit_hir_vhdl_fixed_report(kit.truth(false),
                    "\"" + designator.substr(0U) + "\": Range error "
                        "L'RANGE /= R'RANGE",
                    AssertionSeverity::warning, span);
            }
            return finish(kit.filled(lhs->width, Logic9::x));
        }
        // A std_ulogic against a vector: the scalar with each element.
        const std::size_t vector_index = lhs_range ? 0U : 1U;
        const auto vector = fixed_operand(vector_index);
        const auto scalar_value = lower_hir_expression(
            operands[1U - vector_index], 1U);
        if (!vector || !scalar_value) {
            return fail();
        }
        const auto scalar = kit.repeat(kit.logic(*scalar_value), vector->width);
        return finish(vector_index == 0U
                ? bitwise(vector->value, scalar, vector->width)
                : bitwise(scalar, vector->value, vector->width));
    }
    case Kind::match: {
        const auto lhs_range = hir_vhdl_fixed_match_operand_range(
            operands[0], operands[1]);
        const auto rhs_range = hir_vhdl_fixed_match_operand_range(
            operands[1], operands[0]);
        if (!lhs_range || !rhs_range) {
            return fail();
        }
        if (lhs_range->left < lhs_range->right
            || rhs_range->left < rhs_range->right) {
            // "?=", "?/=", "?<", "?<=", "?>", "?>=" of a null operand
            // (:1794-1799 and the other ten overloads): a warning
            // "<op>: null detected, returning X" and 'X'.
            if (warn) {
                const char* const text = name == Name::op_match_eq ? "?="
                    : name == Name::op_match_ne                    ? "?/="
                    : name == Name::op_match_lt                    ? "?<"
                    : name == Name::op_match_le                    ? "?<="
                    : name == Name::op_match_gt                    ? "?>"
                                                                   : "?>=";
                emit_hir_vhdl_fixed_report(kit.truth(false),
                    std::string { "\"" } + text
                        + "\": null detected, returning X",
                    AssertionSeverity::warning, span);
            }
            return finish(kit.state(Logic9::x));
        }
        const auto lhs = lower_hir_vhdl_fixed_operand_in(
            expression_id, operands[0], *lhs_range);
        const auto rhs = lhs
            ? lower_hir_vhdl_fixed_operand_in(
                  expression_id, operands[1], *rhs_range)
            : std::nullopt;
        if (!lhs || !rhs) {
            return fail();
        }
        const bool is_signed = lhs_range->signed_value;
        // Both operands resized to (max(highs) downto min(lows)) (:1788-2038).
        const auto right = std::min(lhs_range->right, rhs_range->right);
        const auto left = std::max(lhs_range->left, rhs_range->left);
        const auto width = static_cast<std::size_t>(left - right + 1);
        const auto a = kit.align(*lhs, *lhs_range, right, width);
        const auto b = kit.align(*rhs, *rhs_range, right, width);
        if (name == Name::op_match_eq || name == Name::op_match_ne) {
            // numeric_std "?=" / "?/=" (:2592-2624): the element results
            // x ?= y (9.2.3: 'U', 'X', '0' mismatch, '1'), folded with 'U'
            // returning at once, 'X' sticking over a '0', else the and. The
            // elements are concatenated (one Binary matching equality each)
            // and folded by two nine-valued Reductions: xor is 'U' when an
            // element is 'U', else 'X' when one is 'X' (std_logic_1164-body
            // :509-576), and the and is '0' when an element is '0'. Per
            // element 3 operations (two extracts, one match), per site 2
            // reductions, 3 tests and 3 selects (was ~25 operations per
            // element).
            std::vector<RegisterId> elements;
            elements.reserve(width);
            for (std::size_t index = width; index-- > 0U;) {
                elements.push_back(kit.match(
                    kit.bit(a, index), kit.bit(b, index)));
            }
            const auto folded = kit.concat(std::move(elements), width);
            const auto fold = [&](const ReductionOperator operation) {
                if (width == 1U) {
                    return folded;
                }
                const auto destination = allocate_register(
                    1U, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(
                    Reduction { operation, destination, folded });
                return destination;
            };
            const auto exclusive = fold(ReductionOperator::bit_xor);
            const auto any_u = kit.is(exclusive, Logic9::u);
            const auto any_x = kit.is(exclusive, Logic9::x);
            const auto any_mismatch = kit.is(
                fold(ReductionOperator::bit_and), Logic9::zero);
            const bool equality = name == Name::op_match_eq;
            auto result = kit.pick(any_mismatch,
                kit.state(equality ? Logic9::zero : Logic9::one),
                kit.state(equality ? Logic9::one : Logic9::zero), 1U,
                frontend::ValueDomain::Logic9);
            result = kit.pick_state(any_x, Logic9::x, result);
            result = kit.pick_state(any_u, Logic9::u, result);
            return finish(result);
        }
        // "?<", "?<=", "?>", "?>=" of numeric_std: a '-' is an error and 'X',
        // a metavalue gives 'X', else the numeric comparison (:2224-2290).
        // A '-' in either operand: the '-' state constant is loaded once and
        // each element costs two extracts, two tests and two joins (was two
        // constant loads more per test).
        std::optional<RegisterId> any_dash;
        for (std::size_t index { }; index < width; ++index) {
            const auto dash = kit.either(
                kit.is(kit.bit(a, index), Logic9::dont_care),
                kit.is(kit.bit(b, index), Logic9::dont_care));
            any_dash = any_dash ? kit.either(*any_dash, dash) : dash;
        }
        const char* const spelling = name == Name::op_match_lt ? "?<"
            : name == Name::op_match_le                         ? "?<="
            : name == Name::op_match_gt                         ? "?>"
                                                                : "?>=";
        emit_hir_vhdl_fixed_report(kit.negate(*any_dash),
            std::string { "NUMERIC_STD.\"" } + spelling
                + "\": '-' found in compare string",
            AssertionSeverity::error, span, false);
        const auto unknown = kit.either(*any_dash,
            kit.either(kit.metavalue(a, width), kit.metavalue(b, width)));
        const auto operation = name == Name::op_match_lt
            ? (is_signed ? BinaryOperator::less_signed
                         : BinaryOperator::less_unsigned)
            : name == Name::op_match_le
            ? (is_signed ? BinaryOperator::less_equal_signed
                         : BinaryOperator::less_equal_unsigned)
            : name == Name::op_match_gt
            ? (is_signed ? BinaryOperator::greater_signed
                         : BinaryOperator::greater_unsigned)
            : (is_signed ? BinaryOperator::greater_equal_signed
                         : BinaryOperator::greater_equal_unsigned);
        const auto compared = kit.bin(operation, kit.normalized(a, width),
            kit.normalized(b, width), 1U, frontend::ValueDomain::Logic9);
        const auto compared_flag = kit.flag();
        process_.operations.emplace_back(
            CopyRegister { compared_flag, compared });
        auto result = kit.pick(compared_flag, kit.state(Logic9::one),
            kit.state(Logic9::zero), 1U, frontend::ValueDomain::Logic9);
        result = kit.pick_state(unknown, Logic9::x, result);
        return finish(result);
    }
    case Kind::find: {
        // The first element (from the left: find_leftmost, from the right:
        // find_rightmost) with arg(i) ?= y, else arg'low-1 / arg'high+1
        // (:1018-1069).
        const auto arg = fixed_operand(0U, true);
        const auto y_value = lower_hir_expression(operands[1], 1U);
        if (!arg || !y_value) {
            return fail();
        }
        const auto y = kit.logic(*y_value);
        if (arg->width > 65536U) {
            report("FSIM-ELAB-VHFIX-002",
                "fixed-point operand width is not representable by SimIR",
                span);
            return fail();
        }
        const bool leftmost = name == Name::find_leftmost;
        const auto high = arg->range.left;
        const auto low = arg->range.right;
        auto result = load_integer(leftmost ? low - 1 : high + 1,
            integer_width, frontend::ValueDomain::Integer);
        for (std::int64_t step { }; step < static_cast<std::int64_t>(arg->width);
             ++step) {
            // find_leftmost: the lowest index is overridden by every higher
            // one; find_rightmost the reverse.
            const auto index = leftmost ? low + step : high - step;
            const auto x = kit.bit(arg->value,
                static_cast<std::size_t>(index - low));
            // arg(i) ?= y is '1' (:1018-1069): the matching equality of the
            // two elements, one Binary and one test (was ~20 operations).
            const auto match = kit.is(kit.match(x, y), Logic9::one);
            result = kit.pick(match,
                load_integer(index, integer_width,
                    frontend::ValueDomain::Integer),
                result, integer_width, frontend::ValueDomain::Integer);
        }
        return { true, result };
    }
    case Kind::negative: {
        const auto arg = fixed_operand(0U, true);
        if (!arg) {
            return fail();
        }
        if (arg->width == 0U) {
            // arg(arg'high) of a null array (:1018-1025): an index outside
            // the array, a run-time range error; the value after it is FALSE.
            const auto raised = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(CopyRegister { raised,
                load_integer(1, 64U, frontend::ValueDomain::Integer) });
            process_.operations.emplace_back(IntegerCheck { raised, 0, 0 });
            return { true, kit.truth(false) };
        }
        return { true, kit.one_class(kit.bit(arg->value, arg->width - 1U)) };
    }
    case Kind::is_x: {
        const auto arg = fixed_operand(0U, true);
        if (!arg) {
            return fail();
        }
        if (arg->width == 0U) {
            // Is_X of a null vector (:3268-3286, std_logic_1164 Is_X: the
            // loop has no element): FALSE.
            return { true, kit.truth(false) };
        }
        return { true, kit.metavalue(arg->value, arg->width) };
    }
    case Kind::std_match: {
        const auto lhs = fixed_operand(0U, true);
        const auto rhs = lhs ? fixed_operand(1U, true) : std::nullopt;
        if (!lhs || !rhs) {
            return fail();
        }
        if (lhs->range.left != rhs->range.left
            || lhs->range.right != rhs->range.right) {
            if (warn) {
                emit_hir_vhdl_fixed_report(kit.truth(false),
                    "STD_MATCH: L'RANGE /= R'RANGE, returning FALSE",
                    AssertionSeverity::warning, span);
            }
            return { true, kit.truth(false) };
        }
        if (lhs->width == 0U) {
            // Equal null ranges: numeric_std STD_MATCH (numeric_std-body
            // :3744-3749) warns "NUMERIC_STD.STD_MATCH: null detected,
            // returning FALSE" and returns FALSE.
            if (warn) {
                emit_hir_vhdl_fixed_report(kit.truth(false),
                    "NUMERIC_STD.STD_MATCH: null detected, returning FALSE",
                    AssertionSeverity::warning, span, false);
            }
            return { true, kit.truth(false) };
        }
        // std_match of the vectors (numeric_std :1788-2038 loop over the
        // element std_match table of 9.2.3): TRUE exactly when no element
        // pair is a known mismatch, an active 'U' or another metavalue ('-'
        // matches everything): that is the matching equality of the whole
        // vectors being '1', one Binary (was ~14 operations per element).
        const auto all = kit.is(kit.match(lhs->value, rhs->value),
            Logic9::one);
        return { true, all };
    }
    case Kind::map: {
        // TO_01 (s, XMAP): a metavalue anywhere gives XMAP everywhere, else
        // L and H become 0 and 1; TO_X01, TO_X01Z, TO_UX01 map each element
        // (:3236-3328, std_logic_1164-body).
        const auto arg = fixed_operand(0U, true);
        if (!arg) {
            return fail();
        }
        // A null argument: the result is a null array; the XMAP actual is
        // still evaluated (IEEE 1076-2008 4.2.2.2, 9.3.4).
        if (arg->width == 0U) {
            if (operands.size() > 1U
                && !lower_hir_vhdl_discarded_value(operands[1])) {
                return fail();
            }
            return { true,
                allocate_register(0U, frontend::ValueDomain::Logic9) };
        }
        if (name == Name::to_01) {
            RegisterId xmap = kit.state(Logic9::zero);
            if (operands.size() > 1U) {
                const auto written = lower_hir_expression(operands[1], 1U);
                if (!written) {
                    return fail();
                }
                xmap = kit.logic(*written);
            }
            return finish(kit.pick(kit.metavalue(arg->value, arg->width),
                kit.repeat(xmap, arg->width),
                kit.normalized(arg->value, arg->width), arg->width,
                frontend::ValueDomain::Logic9));
        }
        // TO_UX01 is the nine-valued and with itself (0/L -> 0, 1/H -> 1,
        // 'U' stays, every other value 'X'), one Binary. TO_X01 and TO_X01Z
        // then turn each 'U' into 'X' (and keep 'Z' for TO_X01Z): per
        // element an extract, a test and a select (was ~8-20 per element).
        const auto unified = kit.normalized(arg->value, arg->width);
        if (name == Name::to_ux01) {
            return finish(unified);
        }
        std::vector<RegisterId> mapped;
        mapped.reserve(arg->width);
        for (std::size_t index = arg->width; index-- > 0U;) {
            const auto x = kit.bit(unified, index);
            auto element = kit.pick_state(
                kit.is(x, Logic9::u), Logic9::x, x);
            if (name == Name::to_x01z) {
                element = kit.pick_state(
                    kit.is(kit.bit(arg->value, index), Logic9::z),
                    Logic9::z, element);
            }
            mapped.push_back(element);
        }
        return finish(kit.concat(std::move(mapped), arg->width));
    }
    case Kind::to_vector: {
        // TO_SLV (ARG): the elements of ARG, unchanged, as a
        // STD_ULOGIC_VECTOR (ARG'LENGTH-1 downto 0) (:3125-3190).
        const auto arg = fixed_operand(0U);
        if (!arg) {
            return fail();
        }
        return finish(arg->value);
    }
    case Kind::from_string: {
        // from_string/from_hstring/from_ostring: READ, HREAD, OREAD into the
        // result; a bad string reports and leaves every element 'U'
        // (:6092-6376).
        const auto range = hir_vhdl_fixed_misc_range(expression_id, 0U);
        const auto text = specialized_hir_unit_->evaluate_string_expression(
            operands.front());
        if (!range || !text) {
            report("FSIM-ELAB-VHFIX-001",
                designator
                    + " requires a locally static string and locally "
                      "static bounds or a constrained size_res",
                span);
            return fail();
        }
        const auto width = static_cast<std::size_t>(
            range->left - range->right + 1);
        if (width > 65536U) {
            report("FSIM-ELAB-VHFIX-002",
                "fixed-point result width is not representable by SimIR",
                span);
            return fail();
        }
        const std::int64_t group = name == Name::from_string ? 1
            : name == Name::from_hstring ? 4
                                         : 3;
        if (operands.size() == 1U) {
            for (const auto& message : fixed_string_bounds(*text).errors) {
                emit_hir_vhdl_fixed_report(kit.truth(false), message,
                    AssertionSeverity::error, span);
            }
        }
        const auto outcome = group == 1
            ? fixed_read_binary(*text, range->left, range->right)
            : fixed_read_radix(*text, range->left, range->right,
                  range->signed_value, group);
        if (!outcome.good) {
            emit_hir_vhdl_fixed_report(kit.truth(false),
                designator + ": Bad string " + *text,
                AssertionSeverity::error, span);
        }
        return finish(load_constant(
            outcome.value, frontend::ValueDomain::Logic9));
    }
    default:
        return { };
    }
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_fixed_to_string(
    const semantic::ExpressionId operand)
{
    HirVhdlFixedKit kit { *this };
    // TO_STRING of a FLOAT is float_generic_pkg's (it hides the implicit
    // TO_STRING of the array type, IEEE 1076-2019 12.3).
    if (hir_vhdl_float_valued(operand)) {
        return kit.float_text(operand);
    }
    return kit.text(operand, 0);
}

std::optional<StringRegisterId> HirVhdlFixedKit::float_text(
    const semantic::ExpressionId operand)
{
    const auto range = l.hir_vhdl_float_to_fixed_bounds(operand);
    if (!range || range->left < 0 || range->right > 0) {
        return std::nullopt;
    }
    const auto exponent_width = static_cast<std::size_t>(range->left);
    const auto fraction_width = static_cast<std::size_t>(-range->right);
    const auto width = exponent_width + fraction_width + 1U;
    const auto raw = l.lower_hir_expression(operand, width);
    if (!raw) {
        return std::nullopt;
    }
    const auto record = l.specialized_hir_unit_->find_expression(operand);
    const auto span = record && record->vhdl != nullptr
        ? l.hir_source_span(record->vhdl->source)
        : frontend::SourceSpan { };
    const auto value = logic(*raw);
    // MVL9_to_char of each element (:5584-5602); a part with no element is
    // the empty string.
    const auto image = [&](const std::size_t offset, const std::size_t bits)
        -> std::optional<StringRegisterId> {
        if (bits == 0U) {
            const auto empty = l.allocate_string_register();
            l.process_.operations.emplace_back(LoadStringConstant { empty, "" });
            return empty;
        }
        return l.lower_hir_vhdl_scalar_image(slice(value, offset, bits), bits,
            nullptr, true, support::StandardDeclaration::none, false,
            OutputFormat::binary, false, span);
    };
    const auto sign_text = image(width - 1U, 1U);
    const auto exponent_text = image(fraction_width, exponent_width);
    const auto fraction_text = image(0U, fraction_width);
    if (!sign_text || !exponent_text || !fraction_text) {
        return std::nullopt;
    }
    const auto colon = l.allocate_string_register();
    l.process_.operations.emplace_back(LoadStringConstant { colon, ":" });
    const auto result = l.allocate_string_register();
    l.process_.operations.emplace_back(ConcatenateStrings { result,
        { *sign_text, colon, *exponent_text, colon, *fraction_text } });
    return result;
}

} // namespace fsim::elaboration
