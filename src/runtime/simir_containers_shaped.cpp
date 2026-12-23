// SPDX-License-Identifier: Apache-2.0
// VHDL arrays whose index ranges are known only at run time (IEEE 1076-2008
// 5.3.2.2): a container register holding one packed payload in the VHDL
// packed layout plus one index range per dimension.
#include "simir_internal.hpp"
#include "simir_container_helpers.hpp"
#include "fsim/runtime/simir_interpreter.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fsim::runtime::simir {
namespace {

[[nodiscard]] std::uint64_t shape_length(const VhdlShapeRange& range) noexcept
{
    if (range.descending ? range.left < range.right
                         : range.left > range.right) {
        return 0U;
    }
    const auto distance = range.descending
        ? static_cast<std::uint64_t>(range.left)
            - static_cast<std::uint64_t>(range.right)
        : static_cast<std::uint64_t>(range.right)
            - static_cast<std::uint64_t>(range.left);
    return distance + 1U;
}

[[nodiscard]] PackedLogic4 signed_register_value(
    const std::int64_t value, const std::size_t width)
{
    const auto bits = static_cast<std::uint64_t>(value);
    if (width >= 64U) {
        PackedLogic4 result(width, Logic4::zero);
        result.insert_bits(PackedLogic4::from_aval_bval(64U, bits, 0U), 0U);
        if (value < 0) {
            for (std::size_t bit = 64U; bit < width; ++bit) {
                result.set(bit, Logic4::one);
            }
        }
        return result;
    }
    const auto mask = width == 0U ? 0U : (std::uint64_t { 1 } << width) - 1U;
    return PackedLogic4::from_aval_bval(width, bits & mask, 0U);
}

[[nodiscard]] std::int64_t known_index(
    const ProcessId process,
    const InstructionIndex instruction,
    const PackedLogic4& value)
{
    const auto known = value.known_signed_value();
    if (!known) {
        container_error(process, instruction,
            "a VHDL array index or bound is not a known integer");
    }
    return *known;
}

// The element ordinal of `indices` in row-major order, leftmost element
// first (IEEE 1076-2008 5.3.2.2).
[[nodiscard]] std::uint64_t shaped_ordinal(
    const ProcessId process,
    const InstructionIndex instruction,
    const ContainerValue& value,
    const std::vector<std::int64_t>& indices)
{
    if (indices.size() != value.shape.size()) {
        container_error(process, instruction,
            "a VHDL array index has the wrong number of dimensions");
    }
    std::uint64_t ordinal { };
    for (std::size_t dimension { }; dimension < indices.size(); ++dimension) {
        const auto& range = value.shape[dimension];
        const auto index = indices[dimension];
        const auto low = range.descending ? range.right : range.left;
        const auto high = range.descending ? range.left : range.right;
        if (index < low || index > high) {
            check_error(process, instruction, RunTimeCheck::index_range,
                "VHDL array index " + std::to_string(index)
                    + " is outside the index range " + std::to_string(range.left)
                    + (range.descending ? " downto " : " to ")
                    + std::to_string(range.right));
        }
        const auto position = range.descending
            ? static_cast<std::uint64_t>(range.left - index)
            : static_cast<std::uint64_t>(index - range.left);
        ordinal = ordinal * shape_length(range) + position;
    }
    return ordinal;
}

[[nodiscard]] std::size_t element_offset(
    const ContainerValue& value, const std::uint64_t ordinal)
{
    const auto width = value.type.element_width;
    const auto total = value.elements.front().width();
    return total - static_cast<std::size_t>(ordinal + 1U) * width;
}

// The bit offset and width addressed by an element access: the element
// selected by the leading indices and, with `inner`, a leaf inside it.
struct ShapedPlace {
    std::size_t offset { };
    std::size_t width { };
};

[[nodiscard]] ShapedPlace shaped_place(
    const ProcessId process,
    const InstructionIndex instruction,
    const ContainerValue& value,
    const std::vector<std::int64_t>& indices,
    const std::vector<VhdlShapeRange>& inner,
    const std::uint32_t leaf_width)
{
    const auto outer_count = value.shape.size();
    // Leading indices of an array of arrays select a subarray: the element
    // they name of the array they index (IEEE 1076-2008 8.4).
    if (inner.empty() && !indices.empty() && indices.size() < outer_count) {
        ContainerValue leading;
        leading.shape.assign(value.shape.begin(),
            value.shape.begin() + static_cast<std::ptrdiff_t>(indices.size()));
        const auto ordinal = shaped_ordinal(
            process, instruction, leading, indices);
        std::uint64_t count { 1U };
        for (auto dimension = indices.size(); dimension < outer_count;
             ++dimension) {
            count *= shape_length(value.shape[dimension]);
        }
        const auto width
            = static_cast<std::size_t>(count) * value.type.element_width;
        const auto total = value.elements.front().width();
        return { total - static_cast<std::size_t>(ordinal + 1U) * width,
            width };
    }
    if (indices.size() != outer_count + inner.size()) {
        container_error(process, instruction,
            "a VHDL array index has the wrong number of dimensions");
    }
    const std::vector<std::int64_t> outer(
        indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(outer_count));
    const auto ordinal = shaped_ordinal(process, instruction, value, outer);
    ShapedPlace place { element_offset(value, ordinal),
        value.type.element_width };
    if (inner.empty()) {
        return place;
    }
    ContainerValue element_shape;
    element_shape.shape = inner;
    const std::vector<std::int64_t> nested(
        indices.begin() + static_cast<std::ptrdiff_t>(outer_count),
        indices.end());
    const auto leaf = shaped_ordinal(process, instruction, element_shape, nested);
    if (leaf_width == 0U
        || (leaf + 1U) * leaf_width > value.type.element_width) {
        container_error(process, instruction,
            "a VHDL element access exceeds its element");
    }
    place.offset += value.type.element_width
        - static_cast<std::size_t>(leaf + 1U) * leaf_width;
    place.width = leaf_width;
    return place;
}

// The payload bits of a slice of a one-dimensional value (IEEE 1076-2008
// 8.5): a null slice is empty; otherwise its direction must be the
// prefix's and both bounds must lie in the index range.
[[nodiscard]] ShapedPlace slice_place(
    const ProcessId process,
    const InstructionIndex instruction,
    const ContainerValue& value,
    const std::int64_t first,
    const std::int64_t last,
    const bool descending)
{
    if (value.shape.empty()) {
        container_error(process, instruction,
            "a VHDL slice requires an array");
    }
    const VhdlShapeRange slice { first, last, descending };
    const auto length = shape_length(slice);
    const auto& range = value.shape.front();
    // The direction is checked for a null slice too (8.5; owner Q-R31-1).
    if (descending != range.descending) {
        check_error(process, instruction, RunTimeCheck::index_range,
            "VHDL slice direction differs from the direction of the index "
            "range of its prefix");
    }
    if (length == 0U) {
        return { 0U, 0U };
    }
    // A slice of an array of arrays (IEEE 1076-2008 8.5, 5.3.2.2) selects
    // whole elements of its first dimension: each one row of the remaining
    // dimensions' elements, laid out in order.
    std::size_t row { value.type.element_width };
    for (std::size_t dimension = 1U; dimension < value.shape.size();
         ++dimension) {
        row *= static_cast<std::size_t>(shape_length(value.shape[dimension]));
    }
    const auto ordinal = [&](const std::int64_t index) -> std::uint64_t {
        const bool inside = range.descending
            ? index <= range.left && index >= range.right
            : index >= range.left && index <= range.right;
        if (!inside) {
            check_error(process, instruction, RunTimeCheck::index_range,
                "VHDL slice bound " + std::to_string(index)
                    + " is outside its prefix's index range "
                    + std::to_string(range.left)
                    + (range.descending ? " downto " : " to ")
                    + std::to_string(range.right));
        }
        return static_cast<std::uint64_t>(range.descending
                ? range.left - index
                : index - range.left);
    };
    std::uint64_t start { };
    if (value.shape.size() == 1U) {
        const std::vector<std::int64_t> left_index { first };
        const std::vector<std::int64_t> right_index { last };
        start = shaped_ordinal(process, instruction, value, left_index);
        static_cast<void>(
            shaped_ordinal(process, instruction, value, right_index));
    } else {
        start = ordinal(first);
        static_cast<void>(ordinal(last));
    }
    const auto total = value.elements.front().width();
    return { total - static_cast<std::size_t>(start + length) * row,
        static_cast<std::size_t>(length) * row };
}

void require_shaped(
    const ProcessId process,
    const InstructionIndex instruction,
    const ContainerValue& value)
{
    if (!value.type.vhdl_shaped || value.elements.size() != 1U
        || value.shape.size() != value.type.vhdl_rank) {
        container_error(process, instruction,
            "a VHDL shaped operation requires a shaped array value");
    }
}

// A record value with run-time shaped elements (IEEE 1076-2008 5.3.3): each
// element is a shaped array, another such record, or a one-element packed
// value. Its packed form is its elements' in order, the first most
// significant.
[[nodiscard]] std::size_t shaped_record_width(
    const ProcessId process,
    const InstructionIndex instruction,
    const ContainerValue& value)
{
    if (aggregate_box(value.type)) {
        std::size_t width { };
        for (const auto& member : value.nested_elements) {
            width += shaped_record_width(process, instruction, member);
        }
        return width;
    }
    if (value.type.vhdl_shaped) {
        require_shaped(process, instruction, value);
    } else if (value.type.element_kind != ContainerElementKind::Packed
        || value.elements.size() != 1U) {
        container_error(process, instruction,
            "a VHDL record element is not a packed or shaped value");
    }
    return value.elements.front().width();
}

void read_shaped_record(
    const ContainerValue& value, PackedLogic4& packed, std::size_t& end)
{
    if (aggregate_box(value.type)) {
        for (const auto& member : value.nested_elements) {
            read_shaped_record(member, packed, end);
        }
        return;
    }
    const auto& bits = value.elements.front();
    end -= bits.width();
    if (bits.width() != 0U) {
        packed.insert_bits(bits, end);
    }
}

void write_shaped_record(
    ContainerValue& value, const PackedLogic4& packed, std::size_t& end)
{
    if (aggregate_box(value.type)) {
        for (auto& member : value.nested_elements) {
            write_shaped_record(member, packed, end);
        }
        return;
    }
    auto& bits = value.elements.front();
    end -= bits.width();
    if (bits.width() != 0U) {
        // A nine-valued leaf keeps the Logic9 encoding
        // (ContainerType::logic9_elements).
        std::optional<PackedLogic4> promoted;
        bits = stored_container_element(value.type,
            packed.extract_bits(end, bits.width()), promoted);
    }
}

// IEEE.NUMERIC_STD and IEEE.NUMERIC_BIT on run-time sized operands (IEEE
// 1076-2008 16.8.5; the package bodies, G.2, are normative): the functions
// computed as their bodies compute them. A vector operand is read as the
// body's `XL(L'length-1 downto 0)` alias: element 0 is the rightmost.
using NumericBits = std::vector<std::uint8_t>;

// TO_01 (S, 'X'): the elements as 0 and 1 ('L' and 'H' as '0' and '1'), or
// nothing when one is a metavalue.
[[nodiscard]] std::optional<NumericBits> numeric_to01(const PackedLogic4& value)
{
    NumericBits bits(value.width());
    for (std::size_t index { }; index < value.width(); ++index) {
        if (value.is_logic9()) {
            switch (value.get_logic9(index)) {
            case Logic9::zero:
            case Logic9::l:
                bits[index] = 0U;
                break;
            case Logic9::one:
            case Logic9::h:
                bits[index] = 1U;
                break;
            default:
                return std::nullopt;
            }
        } else {
            const auto element = value.get(index);
            if (element != Logic4::zero && element != Logic4::one) {
                return std::nullopt;
            }
            bits[index] = element == Logic4::one ? 1U : 0U;
        }
    }
    return bits;
}

[[nodiscard]] bool numeric_element_one(const PackedLogic4& value,
    const std::size_t index)
{
    return value.is_logic9() ? value.get_logic9(index) == Logic9::one
                             : value.get(index) == Logic4::one;
}

[[nodiscard]] PackedLogic4 numeric_payload(const NumericBits& bits,
    const bool logic9)
{
    if (logic9) {
        std::string text(bits.size(), '0');
        for (std::size_t index { }; index < bits.size(); ++index) {
            text[bits.size() - 1U - index] = bits[index] != 0U ? '1' : '0';
        }
        return PackedLogic4::from_logic9_msb_string(text);
    }
    PackedLogic4 result(bits.size(), Logic4::zero);
    for (std::size_t index { }; index < bits.size(); ++index) {
        if (bits[index] != 0U) {
            result.set(index, Logic4::one);
        }
    }
    return result;
}

[[nodiscard]] PackedLogic4 numeric_unknown(const std::size_t width,
    const bool logic9)
{
    return logic9 ? PackedLogic4::from_logic9_msb_string(std::string(width, 'X'))
                  : PackedLogic4(width, Logic4::x);
}

// RESIZE of a 0/1 vector: UNSIGNED zero-fills or drops the left elements;
// SIGNED fills with the sign and keeps the sign and the right elements.
[[nodiscard]] NumericBits numeric_resize(const NumericBits& value,
    const std::size_t size, const bool signed_vector)
{
    NumericBits result(size, 0U);
    if (value.empty() || size == 0U) {
        return result;
    }
    if (!signed_vector) {
        for (std::size_t index { }; index < size && index < value.size();
             ++index) {
            result[index] = value[index];
        }
        return result;
    }
    const auto sign = value.back();
    std::fill(result.begin(), result.end(), sign);
    const auto kept = std::min(value.size(), size) - 1U;
    for (std::size_t index { }; index < kept; ++index) {
        result[index] = value[index];
    }
    return result;
}

[[nodiscard]] NumericBits numeric_add(const NumericBits& left,
    const NumericBits& right, std::uint8_t carry)
{
    NumericBits result(left.size());
    for (std::size_t index { }; index < left.size(); ++index) {
        const auto sum = static_cast<unsigned>(left[index])
            + static_cast<unsigned>(right[index]) + carry;
        result[index] = static_cast<std::uint8_t>(sum & 1U);
        carry = static_cast<std::uint8_t>(sum >> 1U);
    }
    return result;
}

[[nodiscard]] NumericBits numeric_not(NumericBits value)
{
    for (auto& bit : value) {
        bit = static_cast<std::uint8_t>(bit ^ 1U);
    }
    return value;
}

// "-" (ARG : SIGNED), and "0" - X of an UNSIGNED X: two's complement.
[[nodiscard]] NumericBits numeric_negate(const NumericBits& value)
{
    return numeric_add(numeric_not(value), NumericBits(value.size(), 0U), 1U);
}

[[nodiscard]] bool numeric_zero(const NumericBits& value)
{
    return std::ranges::all_of(value,
        [](const std::uint8_t bit) { return bit == 0U; });
}

// L <=> R of two 0/1 vectors of any lengths (UNSIGNED_LESS / SIGNED_LESS
// after RESIZE to the longer length).
[[nodiscard]] int numeric_compare(const NumericBits& left,
    const NumericBits& right, const bool signed_vector)
{
    const auto size = std::max(left.size(), right.size());
    const auto l = numeric_resize(left, size, signed_vector);
    const auto r = numeric_resize(right, size, signed_vector);
    for (std::size_t index = size; index-- > 0U;) {
        auto lb = l[index];
        auto rb = r[index];
        if (signed_vector && index + 1U == size) {
            lb = static_cast<std::uint8_t>(lb ^ 1U);
            rb = static_cast<std::uint8_t>(rb ^ 1U);
        }
        if (lb != rb) {
            return lb < rb ? -1 : 1;
        }
    }
    return 0;
}

// L * R of 0/1 vectors: L'length + R'length elements, exact (the bodies'
// shift-and-add; SIGNED subtracts the left operand's sign weight).
[[nodiscard]] NumericBits numeric_multiply(const NumericBits& left,
    const NumericBits& right, const bool signed_vector)
{
    const auto size = left.size() + right.size();
    const auto l = numeric_resize(left, size, signed_vector);
    auto addend = numeric_resize(right, size, signed_vector);
    NumericBits result(size, 0U);
    for (std::size_t index { }; index < size; ++index) {
        if (l[index] != 0U) {
            result = numeric_add(result, addend, 0U);
        }
        for (std::size_t bit = size; bit-- > 1U;) {
            addend[bit] = addend[bit - 1U];
        }
        addend[0] = 0U;
    }
    return result;
}

[[nodiscard]] NumericBits numeric_from_integer(const std::int64_t value,
    const std::size_t size)
{
    NumericBits result(size);
    for (std::size_t index { }; index < size; ++index) {
        result[index] = index < 64U
            ? static_cast<std::uint8_t>(
                  (static_cast<std::uint64_t>(value) >> index) & 1U)
            : static_cast<std::uint8_t>(value < 0 ? 1U : 0U);
    }
    return result;
}

[[nodiscard]] std::size_t numeric_unsigned_bits(std::int64_t value)
{
    std::size_t bits { 1U };
    while (value > 1) {
        ++bits;
        value /= 2;
    }
    return bits;
}

[[nodiscard]] std::size_t numeric_signed_bits(const std::int64_t value)
{
    auto magnitude = value >= 0 ? value : -(value + 1);
    std::size_t bits { 1U };
    while (magnitude > 0) {
        ++bits;
        magnitude /= 2;
    }
    return bits;
}

// TO_UNSIGNED (ARG, SIZE) / TO_SIGNED (ARG, SIZE) as 0/1 vectors; `truncated`
// is set when the body warns that ARG does not fit.
[[nodiscard]] NumericBits numeric_to_vector(const std::int64_t value,
    const std::size_t size, const bool signed_vector, bool& truncated)
{
    auto result = numeric_from_integer(value, size);
    if (size == 0U) {
        return result;
    }
    const auto restored = [&] {
        if (size >= 64U) {
            return value;
        }
        auto bits = static_cast<std::uint64_t>(value)
            & ((std::uint64_t { 1 } << size) - 1U);
        if (signed_vector && ((bits >> (size - 1U)) & 1U) != 0U) {
            bits |= ~((std::uint64_t { 1 } << size) - 1U);
        }
        return static_cast<std::int64_t>(bits);
    }();
    if (restored != value) {
        truncated = true;
    }
    return result;
}

// DIVMOD (NUM, XDENOM, XQUOT, XREMAIN) of the bodies. A zero divisor no
// longer than the dividend hits the loop's index failure on QUOT
// (`index_failure`, the index and QUOT's left bound); a longer one leaves
// QUOT's elements 0 to NUM'length '1', the remainder NUM, and one "internal
// error" report per '1' element of NUM.
struct NumericDivision {
    NumericBits quotient;
    NumericBits remainder;
    bool zero { };
    std::uint64_t internal_errors { };
    bool index_failure { };
    std::int64_t failed_index { };
    std::int64_t quotient_left { };
};

[[nodiscard]] NumericDivision numeric_divmod(const NumericBits& numerator,
    const NumericBits& denominator, const std::size_t quotient_length,
    const std::size_t remainder_length)
{
    NumericDivision division;
    const auto quotient_size = std::max(numerator.size(), denominator.size());
    if (numeric_zero(denominator)) {
        division.zero = true;
        if (denominator.size() <= numerator.size()) {
            division.index_failure = true;
            division.failed_index = static_cast<std::int64_t>(numerator.size());
            division.quotient_left = static_cast<std::int64_t>(quotient_size) - 1;
            return division;
        }
        NumericBits quotient(quotient_size, 0U);
        for (std::size_t index { }; index <= numerator.size(); ++index) {
            quotient[index] = 1U;
        }
        for (const auto bit : numerator) {
            division.internal_errors += bit;
        }
        division.quotient = numeric_resize(quotient, quotient_length, false);
        division.remainder = numeric_resize(numerator, remainder_length, false);
        return division;
    }
    // Restoring division: the remainder takes each numerator element from
    // the left; quotient and remainder fit their lengths.
    NumericBits quotient(numerator.size(), 0U);
    NumericBits remainder(denominator.size() + 1U, 0U);
    const auto denominator_wide = numeric_resize(denominator,
        denominator.size() + 1U, false);
    for (std::size_t index = numerator.size(); index-- > 0U;) {
        for (std::size_t bit = remainder.size(); bit-- > 1U;) {
            remainder[bit] = remainder[bit - 1U];
        }
        remainder[0] = numerator[index];
        if (numeric_compare(remainder, denominator_wide, false) >= 0) {
            remainder = numeric_add(remainder, numeric_not(denominator_wide), 1U);
            quotient[index] = 1U;
        }
    }
    division.quotient = numeric_resize(quotient, quotient_length, false);
    division.remainder = numeric_resize(remainder, remainder_length, false);
    return division;
}

struct NumericOperand {
    PackedLogic4 vector;
    bool is_vector { };
    std::int64_t integer { };
};

struct NumericOutcome {
    PackedLogic4 payload;
    std::uint64_t status { };
    bool divmod_zero { };
};

[[noreturn]] void numeric_index_failure(const ProcessId process,
    const InstructionIndex instruction, const std::int64_t index,
    const std::int64_t left)
{
    check_error(process, instruction, RunTimeCheck::index_range,
        "VHDL array index " + std::to_string(index)
            + " is outside the index range " + std::to_string(left)
            + " downto 0");
}

[[nodiscard]] std::int64_t numeric_integer(const ProcessId process,
    const InstructionIndex instruction, const PackedLogic4& value)
{
    const auto known = value.known_signed_value();
    if (!known) {
        container_error(process, instruction,
            "a NUMERIC_STD integer operand is not a known integer");
    }
    return *known;
}

// The vector-by-vector "/", "rem" and "mod" of the bodies (A.21, A.22,
// A.27, A.28, A.33, A.34) of operands already checked for null; `which`
// selects the result.
[[nodiscard]] NumericOutcome numeric_division(const ProcessId process,
    const InstructionIndex instruction, const VhdlShapedNumeric which,
    const PackedLogic4& left, const PackedLogic4& right,
    const bool signed_vector, const bool logic9, const bool probe)
{
    NumericOutcome outcome;
    const auto result_length = which == VhdlShapedNumeric::divide
        ? left.width() : right.width();
    const auto xl = numeric_to01(left);
    const auto xr = numeric_to01(right);
    if (!xl || !xr) {
        outcome.payload = numeric_unknown(result_length, logic9);
        return outcome;
    }
    const bool left_negative = signed_vector && xl->back() != 0U;
    const bool right_negative = signed_vector && xr->back() != 0U;
    const auto numerator = left_negative ? numeric_negate(*xl) : *xl;
    const auto denominator = right_negative ? numeric_negate(*xr) : *xr;
    auto division = numeric_divmod(numerator, denominator, left.width(),
        right.width());
    outcome.divmod_zero = division.zero;
    if (probe) {
        return outcome;
    }
    if (division.index_failure) {
        numeric_index_failure(process, instruction, division.failed_index,
            division.quotient_left);
    }
    outcome.status = division.internal_errors << vhdl_numeric_status_count_shift;
    NumericBits result;
    if (which == VhdlShapedNumeric::divide) {
        result = division.quotient;
        if (left_negative != right_negative) {
            result = numeric_negate(result);
        }
    } else if (which == VhdlShapedNumeric::rem) {
        result = division.remainder;
        if (left_negative) {
            result = numeric_negate(result);
        }
    } else {
        result = division.remainder;
        // The body tests the left operand's own leftmost element for '1'.
        const bool left_one = signed_vector
            && numeric_element_one(left, left.width() - 1U);
        const bool nonzero = !numeric_zero(result);
        if (right_negative && left_one) {
            result = numeric_negate(result);
        } else if (right_negative && nonzero) {
            result = numeric_add(result, numeric_not(denominator), 1U);
        } else if (left_one && nonzero) {
            result = numeric_add(denominator, numeric_not(result), 1U);
        }
    }
    outcome.payload = numeric_payload(result, logic9);
    return outcome;
}

// Whether `bits` from element `from` up are all `fill` (the "Truncated"
// checks of the integer forms of "/", "rem" and "mod").
[[nodiscard]] bool numeric_extension(const PackedLogic4& value,
    const std::size_t from, const bool signed_vector)
{
    const auto bits = numeric_to01(value);
    if (!bits) {
        return true;
    }
    const auto fill = signed_vector ? (*bits)[from - 1U] : std::uint8_t { 0U };
    for (auto index = from; index < bits->size(); ++index) {
        if ((*bits)[index] != fill) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] PackedLogic4 numeric_resize_payload(const PackedLogic4& value,
    const std::size_t size, const bool signed_vector, const bool logic9)
{
    // RESIZE copies elements as they are, metavalues included.
    PackedLogic4 result = logic9
        ? PackedLogic4::from_logic9_msb_string(std::string(size, '0'))
        : PackedLogic4(size, Logic4::zero);
    if (size == 0U || value.width() == 0U) {
        return result;
    }
    if (!signed_vector) {
        const auto kept = std::min(size, value.width());
        result.insert_bits(value.extract_bits(0U, kept), 0U);
        return result;
    }
    const auto sign = value.extract_bits(value.width() - 1U, 1U);
    for (std::size_t index { }; index < size; ++index) {
        result.insert_bits(sign, index);
    }
    const auto kept = std::min(size, value.width()) - 1U;
    if (kept != 0U) {
        result.insert_bits(value.extract_bits(0U, kept), 0U);
    }
    return result;
}

// XSLL / XSRL / XSRA / XROL / XROR of the bodies: elements moved as they
// are.
[[nodiscard]] PackedLogic4 numeric_shift(const PackedLogic4& value,
    const VhdlShapedNumeric which, const std::uint64_t count,
    const bool logic9)
{
    const auto width = value.width();
    PackedLogic4 result = logic9
        ? PackedLogic4::from_logic9_msb_string(std::string(width, '0'))
        : PackedLogic4(width, Logic4::zero);
    if (width == 0U) {
        return result;
    }
    switch (which) {
    case VhdlShapedNumeric::shift_left:
        if (count < width) {
            result.insert_bits(value.extract_bits(0U,
                                   width - static_cast<std::size_t>(count)),
                static_cast<std::size_t>(count));
        }
        return result;
    case VhdlShapedNumeric::shift_right:
        if (count < width) {
            result.insert_bits(value.extract_bits(
                                   static_cast<std::size_t>(count),
                                   width - static_cast<std::size_t>(count)),
                0U);
        }
        return result;
    case VhdlShapedNumeric::sra: {
        // XSRA: the sign element fills the vacated left elements.
        if (width <= 1U || count == 0U) {
            return value;
        }
        const auto shift = static_cast<std::size_t>(
            std::min<std::uint64_t>(count, width - 1U));
        const auto sign = value.extract_bits(width - 1U, 1U);
        for (std::size_t index { }; index < width; ++index) {
            result.insert_bits(sign, index);
        }
        result.insert_bits(value.extract_bits(shift, width - shift), 0U);
        return result;
    }
    case VhdlShapedNumeric::rotate_left:
    case VhdlShapedNumeric::rotate_right: {
        auto shift = static_cast<std::size_t>(count % width);
        if (shift == 0U) {
            return value;
        }
        if (which == VhdlShapedNumeric::rotate_right) {
            shift = width - shift;
        }
        result.insert_bits(value.extract_bits(0U, width - shift), shift);
        result.insert_bits(value.extract_bits(width - shift, shift), 0U);
        return result;
    }
    default:
        return value;
    }
}

[[nodiscard]] NumericOutcome evaluate_numeric(const VhdlShaped& operation,
    ContainerRegisterAccess& access, const ProcessId id,
    const InstructionIndex pc, const bool probe)
{
    using Operands = VhdlShapedNumericOperands;
    using Function = VhdlShapedNumeric;
    const auto form = operation.numeric_operands;
    const bool signed_vector = operation.signed_vector;
    const auto vector_of = [&](const ContainerRegisterId container) {
        const auto& value = access.read_container(container);
        require_shaped(id, pc, value);
        if (value.shape.size() != 1U) {
            container_error(id, pc,
                "a NUMERIC_STD operand must be a one-dimensional array");
        }
        return value.elements.front();
    };
    NumericOperand left;
    NumericOperand right;
    bool logic9 { };
    switch (form) {
    case Operands::vectors:
        left = { vector_of(operation.source), true, 0 };
        right = { vector_of(operation.right), true, 0 };
        logic9 = left.vector.is_logic9() || right.vector.is_logic9();
        break;
    case Operands::vector_integer:
    case Operands::vector_element:
    case Operands::vector:
        left = { vector_of(operation.source), true, 0 };
        logic9 = left.vector.is_logic9();
        break;
    case Operands::integer_vector:
    case Operands::element_vector:
        right = { vector_of(operation.right), true, 0 };
        logic9 = right.vector.is_logic9();
        break;
    case Operands::integer:
        if (operation.operands.size() != 3U) {
            container_error(id, pc, "malformed NUMERIC_STD conversion");
        }
        logic9 = access.read(operation.operands[2]).is_logic9();
        break;
    }
    const auto operand_register = [&](const std::size_t index) {
        if (index >= operation.operands.size()) {
            container_error(id, pc, "malformed NUMERIC_STD operation");
        }
        return operation.operands[index];
    };
    // A NATURAL formal takes no negative actual (5.2.1, 14.7.3.4 subtype
    // check of a parameter association).
    const auto natural = [&](const std::int64_t value) {
        if (value < 0) {
            check_error(id, pc, RunTimeCheck::value_range,
                "value " + std::to_string(value)
                    + " is outside the NATURAL subtype of a NUMERIC_STD "
                      "parameter");
        }
        return value;
    };
    if (form == Operands::vector_integer) {
        right.integer = numeric_integer(id, pc, access.read(operand_register(0U)));
    } else if (form == Operands::integer_vector) {
        left.integer = numeric_integer(id, pc, access.read(operand_register(0U)));
    } else if (form == Operands::vector_element
        || form == Operands::element_vector) {
        // "+" / "-" with a STD_ULOGIC: the element is element 0 of a vector
        // of the other operand's length, the rest '0' (XR(0) := R).
        const auto& element = access.read(operand_register(0U));
        auto& vector = form == Operands::vector_element ? left : right;
        auto& extended = form == Operands::vector_element ? right : left;
        const auto width = vector.vector.width();
        if (width == 0U) {
            numeric_index_failure(id, pc, 0, -1);
        }
        extended.vector = logic9
            ? PackedLogic4::from_logic9_msb_string(std::string(width, '0'))
            : PackedLogic4(width, Logic4::zero);
        extended.vector.insert_bits(element, 0U);
        extended.is_vector = true;
    }
    const bool integer_operand = form == Operands::vector_integer
        || form == Operands::integer_vector;
    if (integer_operand && !signed_vector) {
        natural(form == Operands::vector_integer ? right.integer : left.integer);
    }
    NumericOutcome outcome;
    const auto result = [&](const NumericBits& bits) {
        outcome.payload = numeric_payload(bits, logic9);
        return outcome;
    };
    const auto null_result = [&] {
        outcome.payload = numeric_unknown(0U, logic9);
        return outcome;
    };
    // The vector an integer operand converts to for "+", "-" and "*"
    // (TO_UNSIGNED / TO_SIGNED (R, L'length)), with its truncation warning.
    const auto converted = [&](const std::int64_t value, const std::size_t size) {
        if (size == 0U) {
            return PackedLogic4(0U, Logic4::zero);
        }
        bool truncated { };
        const auto bits = numeric_to_vector(value, size, signed_vector, truncated);
        if (truncated) {
            outcome.status |= vhdl_numeric_status_truncated;
        }
        return numeric_payload(bits, logic9);
    };
    const auto function = operation.numeric;
    switch (function) {
    case Function::add:
    case Function::subtract:
    case Function::multiply: {
        if (integer_operand) {
            if (form == Operands::vector_integer) {
                right = { converted(right.integer, left.vector.width()), true, 0 };
            } else {
                left = { converted(left.integer, right.vector.width()), true, 0 };
            }
        }
        const auto lw = left.vector.width();
        const auto rw = right.vector.width();
        if (lw == 0U || rw == 0U) {
            return null_result();
        }
        if (function == Function::multiply) {
            const auto xl = numeric_to01(left.vector);
            const auto xr = numeric_to01(right.vector);
            if (!xl || !xr) {
                outcome.payload = numeric_unknown(lw + rw, logic9);
                return outcome;
            }
            return result(numeric_multiply(*xl, *xr, signed_vector));
        }
        const auto size = std::max(lw, rw);
        const auto xl = numeric_to01(left.vector);
        const auto xr = numeric_to01(right.vector);
        if (!xl || !xr) {
            outcome.payload = numeric_unknown(size, logic9);
            return outcome;
        }
        const auto l = numeric_resize(*xl, size, signed_vector);
        const auto r = numeric_resize(*xr, size, signed_vector);
        return result(function == Function::add
                ? numeric_add(l, r, 0U)
                : numeric_add(l, numeric_not(r), 1U));
    }
    case Function::divide:
    case Function::rem:
    case Function::mod: {
        if (form == Operands::vectors) {
            if (left.vector.width() == 0U || right.vector.width() == 0U) {
                return null_result();
            }
            return numeric_division(id, pc, function, left.vector,
                right.vector, signed_vector, logic9, probe);
        }
        const auto bits_of = [&](const std::int64_t value) {
            return signed_vector ? numeric_signed_bits(value)
                                 : numeric_unsigned_bits(value);
        };
        const bool vector_left = form == Operands::vector_integer;
        const auto vector_width = vector_left ? left.vector.width()
                                              : right.vector.width();
        const auto integer = vector_left ? right.integer : left.integer;
        const auto length = std::max(vector_width, bits_of(integer));
        // NUMERIC_STD's "rem" (L : NATURAL; R : UNSIGNED) (STD_ULOGIC
        // elements; NUMERIC_BIT's resizes) assigns the remainder, of
        // R'LENGTH, to a variable of L_LENGTH elements without RESIZE and
        // has no null check: a null R, or an L longer than R, is a length
        // error (10.6.2.1).
        const bool unresized_remainder = !vector_left
            && function == Function::rem && !signed_vector && logic9;
        if (vector_width == 0U) {
            if (unresized_remainder) {
                check_error(id, pc, RunTimeCheck::length,
                    "VHDL array length does not match its target's length");
            }
            return null_result();
        }
        // "/" (L : vector; R : integer) of an integer longer than the
        // vector: zero.
        if (vector_left && function == Function::divide
            && length > vector_width) {
            return result(NumericBits(vector_width, 0U));
        }
        bool unused { };
        const auto integer_vector = numeric_payload(
            numeric_to_vector(integer, length, signed_vector, unused), logic9);
        auto inner = vector_left
            ? numeric_division(id, pc, function, left.vector, integer_vector,
                  signed_vector, logic9, probe)
            : numeric_division(id, pc, function, integer_vector, right.vector,
                  signed_vector, logic9, probe);
        if (probe) {
            return inner;
        }
        if (unresized_remainder && length > vector_width) {
            check_error(id, pc, RunTimeCheck::length,
                "VHDL array length does not match its target's length");
        }
        // RESIZE to the integer's length (the "/" quotient of a longer
        // dividend has the dividend's length already).
        auto wide = numeric_resize_payload(inner.payload, length,
            signed_vector, logic9);
        if (length > vector_width && wide.width() != 0U
            && !(logic9 ? (wide.get_logic9(0U) == Logic9::x)
                        : (wide.get(0U) == Logic4::x))
            && !numeric_extension(wide, vector_width, signed_vector)) {
            inner.status |= vhdl_numeric_status_truncated;
        }
        inner.payload = numeric_resize_payload(wide, vector_width,
            signed_vector, logic9);
        return inner;
    }
    case Function::abs:
    case Function::negate: {
        const auto width = left.vector.width();
        if (width == 0U) {
            return null_result();
        }
        const auto bits = numeric_to01(left.vector);
        if (!bits) {
            outcome.payload = numeric_unknown(width, logic9);
            return outcome;
        }
        if (function == Function::abs && bits->back() == 0U) {
            return result(*bits);
        }
        return result(numeric_negate(*bits));
    }
    case Function::eq:
    case Function::ne:
    case Function::lt:
    case Function::le:
    case Function::gt:
    case Function::ge: {
        const bool negative_default = function == Function::ne;
        const auto failed = [&](const std::uint64_t status) {
            outcome.status = status
                | (negative_default ? vhdl_numeric_status_true : 0U);
            return outcome;
        };
        if ((left.is_vector && left.vector.width() == 0U)
            || (right.is_vector && right.vector.width() == 0U)) {
            return failed(vhdl_numeric_status_null);
        }
        std::optional<NumericBits> l;
        std::optional<NumericBits> r;
        if (left.is_vector) {
            l = numeric_to01(left.vector);
        }
        if (right.is_vector) {
            r = numeric_to01(right.vector);
        }
        if ((left.is_vector && !l) || (right.is_vector && !r)) {
            return failed(vhdl_numeric_status_metavalue);
        }
        // The integer forms compare values (the NUM_BITS branches of the
        // bodies give the exact relation).
        if (!left.is_vector) {
            l = numeric_from_integer(left.integer, 65U);
        }
        if (!right.is_vector) {
            r = numeric_from_integer(right.integer, 65U);
        }
        // An UNSIGNED compares with a NATURAL as unsigned values; both are
        // nonnegative, so a 65-element signed image compares alike.
        const auto order = signed_vector
            ? numeric_compare(*l, *r, true)
            : numeric_compare(left.is_vector ? numeric_resize(*l, l->size() + 1U, false) : *l,
                  right.is_vector ? numeric_resize(*r, r->size() + 1U, false) : *r,
                  true);
        bool value { };
        switch (function) {
        case Function::eq: value = order == 0; break;
        case Function::ne: value = order != 0; break;
        case Function::lt: value = order < 0; break;
        case Function::le: value = order <= 0; break;
        case Function::gt: value = order > 0; break;
        default: value = order >= 0; break;
        }
        outcome.status = value ? vhdl_numeric_status_true : 0U;
        return outcome;
    }
    case Function::std_match: {
        const auto& l = left.vector;
        const auto& r = right.vector;
        if (l.width() == 0U || r.width() == 0U) {
            outcome.status = vhdl_numeric_status_null;
            return outcome;
        }
        if (l.width() != r.width()) {
            outcome.status = vhdl_numeric_status_length;
            return outcome;
        }
        // MATCH_TABLE: '-' matches anything; 0/L and 1/H match their class;
        // U, X, Z and W match only '-'.
        const auto level = [](const PackedLogic4& value, const std::size_t index) {
            if (!value.is_logic9()) {
                return value.get(index) == Logic4::one ? 1 : 0;
            }
            switch (value.get_logic9(index)) {
            case Logic9::zero:
            case Logic9::l:
                return 0;
            case Logic9::one:
            case Logic9::h:
                return 1;
            case Logic9::dont_care:
                return 2;
            default:
                return 3;
            }
        };
        bool matched { true };
        for (std::size_t index { }; matched && index < l.width(); ++index) {
            const auto a = level(l, index);
            const auto b = level(r, index);
            matched = a == 2 || b == 2 || (a == b && a < 2);
        }
        outcome.status = matched ? vhdl_numeric_status_true : 0U;
        return outcome;
    }
    case Function::shift_left:
    case Function::shift_right:
    case Function::rotate_left:
    case Function::rotate_right:
    case Function::sll:
    case Function::srl:
    case Function::rol:
    case Function::ror:
    case Function::sla:
    case Function::sra: {
        const auto count = numeric_integer(id, pc, access.read(operand_register(0U)));
        const bool named_shift = function == Function::shift_left
            || function == Function::shift_right
            || function == Function::rotate_left
            || function == Function::rotate_right;
        if (named_shift) {
            natural(count);
        }
        if (left.vector.width() == 0U) {
            return null_result();
        }
        const auto magnitude = count >= 0 ? static_cast<std::uint64_t>(count)
                                          : static_cast<std::uint64_t>(-(count + 1)) + 1U;
        // The basic operation each function applies, by the sign of COUNT
        // (the bodies of "sll" ... "sra"): a SIGNED SHIFT_RIGHT is XSRA,
        // "srl" and a negative "sll" of a SIGNED shift it as UNSIGNED.
        Function basic { Function::shift_left };
        switch (function) {
        case Function::shift_left:
            basic = Function::shift_left;
            break;
        case Function::shift_right:
            basic = signed_vector ? Function::sra : Function::shift_right;
            break;
        case Function::rotate_left:
            basic = Function::rotate_left;
            break;
        case Function::rotate_right:
            basic = Function::rotate_right;
            break;
        case Function::sll:
            basic = count >= 0 ? Function::shift_left : Function::shift_right;
            break;
        case Function::srl:
            basic = count >= 0 ? Function::shift_right : Function::shift_left;
            break;
        case Function::rol:
            basic = count >= 0 ? Function::rotate_left : Function::rotate_right;
            break;
        case Function::ror:
            basic = count >= 0 ? Function::rotate_right : Function::rotate_left;
            break;
        case Function::sla:
            basic = count >= 0 ? Function::shift_left
                : signed_vector ? Function::sra : Function::shift_right;
            break;
        default:
            basic = count >= 0
                ? (signed_vector ? Function::sra : Function::shift_right)
                : Function::shift_left;
            break;
        }
        outcome.payload = numeric_shift(left.vector, basic, magnitude, logic9);
        return outcome;
    }
    case Function::resize: {
        const auto size = natural(
            numeric_integer(id, pc, access.read(operand_register(0U))));
        if (size == 0) {
            return null_result();
        }
        outcome.payload = numeric_resize_payload(left.vector,
            static_cast<std::size_t>(size), signed_vector, logic9);
        return outcome;
    }
    case Function::to_vector: {
        const auto argument = numeric_integer(id, pc, access.read(operand_register(0U)));
        if (!signed_vector) {
            natural(argument);
        }
        const auto size = natural(
            numeric_integer(id, pc, access.read(operand_register(1U))));
        if (size == 0) {
            return null_result();
        }
        if (static_cast<std::uint64_t>(size) > maximum_container_storage_bytes * 8U) {
            container_error(id, pc, "a VHDL array value exceeds the storage budget");
        }
        outcome.payload = converted(argument, static_cast<std::size_t>(size));
        return outcome;
    }
    case Function::none:
        break;
    }
    container_error(id, pc, "malformed NUMERIC_STD operation");
}

} // namespace

void execute_container_operation(const VhdlShaped& operation,
    ContainerRegisterAccess& access, const ProcessId id,
    const InstructionIndex pc)
{
    switch (operation.operation) {
    case VhdlShapedOperation::create: {
        // Without bounds the target is refilled in its own shape.
        const bool refill = operation.operands.empty()
            && operation.directions.empty();
        if ((!refill
                && (operation.operands.size()
                        != 2U * operation.directions.size()
                    || operation.directions.size() != operation.type.vhdl_rank))
            || operation.type.element_width == 0U) {
            container_error(id, pc, "malformed VHDL shaped value creation");
        }
        std::vector<VhdlShapeRange> shape;
        if (refill) {
            shape = access.container(operation.target).shape;
            if (shape.size() != operation.type.vhdl_rank) {
                container_error(id, pc, "malformed VHDL shaped value creation");
            }
        }
        ContainerValue value;
        value.type = operation.type;
        std::uint64_t count { 1U };
        for (std::size_t dimension { };
             dimension < operation.type.vhdl_rank; ++dimension) {
            VhdlShapeRange range;
            if (refill) {
                range = shape[dimension];
            } else {
                range.left = known_index(id, pc,
                    access.read(operation.operands[2U * dimension]));
                range.right = known_index(id, pc,
                    access.read(operation.operands[2U * dimension + 1U]));
                range.descending = operation.directions[dimension] != 0U;
            }
            const auto length = shape_length(range);
            if (length != 0U
                && count > maximum_container_storage_bytes * 8U
                        / operation.type.element_width / length) {
                container_error(id, pc,
                    "a VHDL array value exceeds the storage budget");
            }
            count *= length;
            value.shape.push_back(range);
        }
        const auto& filler = access.read(operation.value);
        const auto width = operation.type.element_width;
        if (filler.width() != width) {
            container_error(id, pc,
                "a VHDL shaped value's element has the wrong width");
        }
        // Every element is the filler: copied in doubling runs, the buffer's
        // first contents never read (insert_bits promotes it to nine values
        // for a nine-valued filler; closure audit 12-17 item 1: a 'U' text of
        // the whole value converted per call was 57% of a record-array call).
        const auto total = static_cast<std::size_t>(count) * width;
        PackedLogic4 payload(total, Logic4::zero);
        if (total != 0U) {
            payload.insert_bits(filler, 0U);
            for (std::size_t filled { width }; filled < total;) {
                const auto run = std::min(filled, total - filled);
                payload.insert_bits(payload.extract_bits(0U, run), filled);
                filled += run;
            }
        } else if (filler.is_logic9()) {
            payload = payload.promoted_to_logic9();
        }
        value.elements.push_back(std::move(payload));
        access.container(operation.target) = std::move(value);
        break;
    }
    case VhdlShapedOperation::query: {
        const auto& source = access.read_container(operation.source);
        require_shaped(id, pc, source);
        if (operation.dimension >= source.shape.size()) {
            container_error(id, pc,
                "a VHDL array attribute names a missing dimension");
        }
        const auto& range = source.shape[operation.dimension];
        const auto destination_width = access.read(operation.value).width();
        const auto width = operation.width != 0U ? operation.width
            : destination_width == 0U ? 64U : destination_width;
        std::int64_t result { };
        switch (operation.attribute) {
        case VhdlShapedAttribute::left:
            result = range.left;
            break;
        case VhdlShapedAttribute::right:
            result = range.right;
            break;
        case VhdlShapedAttribute::low:
            result = range.descending ? range.right : range.left;
            break;
        case VhdlShapedAttribute::high:
            result = range.descending ? range.left : range.right;
            break;
        case VhdlShapedAttribute::length:
            result = static_cast<std::int64_t>(shape_length(range));
            break;
        case VhdlShapedAttribute::ascending:
            result = range.descending ? 0 : 1;
            break;
        }
        access.write(operation.value, signed_register_value(result, width));
        break;
    }
    case VhdlShapedOperation::element_read: {
        const auto& source = access.read_container(operation.source);
        require_shaped(id, pc, source);
        std::vector<std::int64_t> indices;
        indices.reserve(operation.operands.size());
        for (const auto index : operation.operands) {
            indices.push_back(known_index(id, pc, access.read(index)));
        }
        const auto place = shaped_place(id, pc, source, indices,
            operation.inner, operation.width);
        const auto bits = place.width == 0U
            ? PackedLogic4(0U, Logic4::zero)
            : source.elements.front().extract_bits(place.offset, place.width);
        if (indices.size() < source.shape.size() && operation.inner.empty()) {
            // A subarray read into `target` keeps the remaining ranges; one
            // read into `value` must have its length.
            if (operation.target != operation.source) {
                ContainerValue subarray;
                subarray.type = source.type;
                subarray.type.vhdl_rank = static_cast<std::uint32_t>(
                    source.shape.size() - indices.size());
                subarray.shape.assign(source.shape.begin()
                        + static_cast<std::ptrdiff_t>(indices.size()),
                    source.shape.end());
                subarray.elements.push_back(bits);
                access.container(operation.target)
                    = std::move(subarray);
                break;
            }
            if (place.width != operation.width) {
                check_error(id, pc, RunTimeCheck::length,
                    "VHDL array element length does not match its "
                    "context's length");
            }
        }
        access.write(operation.value, bits);
        break;
    }
    case VhdlShapedOperation::element_write: {
        std::vector<std::int64_t> indices;
        indices.reserve(operation.operands.size());
        for (const auto index : operation.operands) {
            indices.push_back(known_index(id, pc, access.read(index)));
        }
        const auto element = access.read(operation.value);
        auto& target = access.container(operation.target);
        require_shaped(id, pc, target);
        const auto place = shaped_place(id, pc, target, indices,
            operation.inner, operation.width);
        if (element.width() != place.width) {
            container_error(id, pc,
                "a VHDL shaped value's element has the wrong width");
        }
        target.elements.front().insert_bits(element, place.offset);
        break;
    }
    case VhdlShapedOperation::to_packed:
    case VhdlShapedOperation::to_result: {
        // A function result's check is reported at the calling statement
        // (statement_source, F-K-V178).
        const auto at = pc;
        const auto& source = access.read_container(operation.source);
        if (aggregate_box(source.type)) {
            auto end = shaped_record_width(id, pc, source);
            if (end != operation.width) {
                check_error(id, at, RunTimeCheck::value_range,
                    "VHDL record value does not match its target's subtype");
            }
            PackedLogic4 packed(end, Logic4::zero);
            read_shaped_record(source, packed, end);
            access.write(operation.value, std::move(packed));
            break;
        }
        require_shaped(id, pc, source);
        if (source.elements.front().width() != operation.width) {
            check_error(id, at, RunTimeCheck::length,
                "VHDL array length " + std::to_string(
                    source.elements.front().width() / source.type.element_width)
                    + " does not match its target's length");
        }
        access.write(operation.value, source.elements.front());
        break;
    }
    case VhdlShapedOperation::from_packed: {
        const auto value = access.read(operation.value);
        auto& target = access.container(operation.target);
        if (aggregate_box(target.type)) {
            auto end = shaped_record_width(id, pc, target);
            if (end != value.width()) {
                check_error(id, pc, RunTimeCheck::value_range,
                    "VHDL record value does not match its target's subtype");
            }
            write_shaped_record(target, value, end);
            break;
        }
        require_shaped(id, pc, target);
        if (target.elements.front().width() != value.width()) {
            check_error(id, pc, RunTimeCheck::length,
                "VHDL array length "
                    + std::to_string(target.type.element_width == 0U
                            ? value.width()
                            : value.width() / target.type.element_width)
                    + " does not match its target's length");
        }
        target.elements.front() = value;
        break;
    }
    case VhdlShapedOperation::slice_read:
    case VhdlShapedOperation::slice_result:
    case VhdlShapedOperation::slice_write:
    case VhdlShapedOperation::slice: {
        if (operation.operands.size() != 2U || operation.directions.size() != 1U) {
            container_error(id, pc, "malformed VHDL slice operation");
        }
        const auto first = known_index(id, pc,
            access.read(operation.operands[0]));
        const auto last = known_index(id, pc,
            access.read(operation.operands[1]));
        const bool descending = operation.directions.front() != 0U;
        // A slice read or written in place is of a one-dimensional value;
        // only a slice into a new value takes the first dimension of an
        // array of arrays, keeping its rows' ranges (8.5).
        if (operation.operation != VhdlShapedOperation::slice) {
            const auto& sliced_value
                = operation.operation == VhdlShapedOperation::slice_write
                ? access.read_container(operation.target)
                : access.read_container(operation.source);
            if (sliced_value.shape.size() != 1U) {
                container_error(id, pc,
                    "a VHDL slice requires a one-dimensional array");
            }
        }
        if (operation.operation == VhdlShapedOperation::slice) {
            const auto& source
                = access.read_container(operation.source);
            require_shaped(id, pc, source);
            const auto place
                = slice_place(id, pc, source, first, last, descending);
            ContainerValue sliced;
            sliced.type = source.type;
            sliced.shape.push_back(VhdlShapeRange { first, last, descending });
            // The element's own ranges stay (8.5).
            sliced.shape.insert(sliced.shape.end(),
                source.shape.begin() + 1, source.shape.end());
            sliced.elements.push_back(place.width == 0U
                    ? PackedLogic4(0U, Logic4::zero)
                    : source.elements.front().extract_bits(
                          place.offset, place.width));
            access.container(operation.target)
                = std::move(sliced);
        } else if (operation.operation == VhdlShapedOperation::slice_read
            || operation.operation == VhdlShapedOperation::slice_result) {
            const auto& source
                = access.read_container(operation.source);
            require_shaped(id, pc, source);
            const auto place
                = slice_place(id, pc, source, first, last, descending);
            if (place.width != operation.width) {
                check_error(id, pc, RunTimeCheck::length,
                    "VHDL slice length does not match its context's length");
            }
            access.write(operation.value, place.width == 0U
                    ? PackedLogic4(0U, Logic4::zero)
                    : source.elements.front().extract_bits(
                          place.offset, place.width));
        } else {
            const auto value = access.read(operation.value);
            auto& target = access.container(operation.target);
            require_shaped(id, pc, target);
            const auto place
                = slice_place(id, pc, target, first, last, descending);
            if (place.width != value.width()) {
                check_error(id, pc, RunTimeCheck::length,
                    "VHDL slice length does not match its value's length");
            }
            if (place.width != 0U) {
                target.elements.front().insert_bits(value, place.offset);
            }
        }
        break;
    }
    case VhdlShapedOperation::assign: {
        const auto source = access.read_container(operation.source);
        auto& target = access.container(operation.target);
        require_shaped(id, pc, source);
        require_shaped(id, pc, target);
        for (std::size_t dimension { }; dimension < target.shape.size();
             ++dimension) {
            if (shape_length(source.shape[dimension])
                != shape_length(target.shape[dimension])) {
                check_error(id, pc, RunTimeCheck::length,
                    "VHDL array length "
                        + std::to_string(shape_length(source.shape[dimension]))
                        + " does not match its target's length");
            }
        }
        target.elements.front() = source.elements.front();
        break;
    }
    case VhdlShapedOperation::equal:
    case VhdlShapedOperation::equal_packed: {
        const auto& source = access.read_container(operation.source);
        require_shaped(id, pc, source);
        // Equal values, whichever form holds them: a Logic9 payload and a
        // Logic4 one of the same STD_ULOGIC values compare equal (9.2.3;
        // R60-4: a filled array of STD_LOGIC_VECTOR compared unequal to
        // the same values copied from an actual).
        const auto same_values = [](const PackedLogic4& left, const PackedLogic4& right) {
            if (left.is_logic9() == right.is_logic9()) {
                return left == right;
            }
            return left.is_logic9() ? left == right.promoted_to_logic9()
                                    : left.promoted_to_logic9() == right;
        };
        bool same { };
        if (operation.operation == VhdlShapedOperation::equal) {
            const auto& other = access.read_container(operation.target);
            require_shaped(id, pc, other);
            // The dimensions both record: one object may record its
            // elements' index range as a further dimension and another,
            // of the same type, not (a formal of unconstrained elements;
            // R61-P4: equal values compared unequal). Equal lengths of the
            // array's own dimensions and equal widths then give equal
            // element lengths.
            same = source.shape.empty() == other.shape.empty()
                && source.elements.front().width()
                    == other.elements.front().width();
            const auto common = std::min(source.shape.size(), other.shape.size());
            for (std::size_t dimension { }; same && dimension < common;
                 ++dimension) {
                same = shape_length(source.shape[dimension])
                    == shape_length(other.shape[dimension]);
            }
            same = same
                && (source.elements.front().width() == 0U
                    || same_values(source.elements.front(), other.elements.front()));
        } else {
            if (operation.operands.size() != 1U) {
                container_error(id, pc, "malformed VHDL array comparison");
            }
            const auto& value = access.read(operation.operands.front());
            same = source.elements.front().width() == value.width()
                && (value.width() == 0U || same_values(source.elements.front(), value));
        }
        access.write(operation.value,
            PackedLogic4::from_aval_bval(1U, same ? 1U : 0U, 0U));
        break;
    }
    case VhdlShapedOperation::append:
    case VhdlShapedOperation::append_packed: {
        auto& target = access.container(operation.target);
        require_shaped(id, pc, target);
        if (target.shape.size() != 1U) {
            container_error(id, pc,
                "VHDL concatenation requires one-dimensional operands");
        }
        PackedLogic4 right;
        std::optional<VhdlShapeRange> right_range;
        if (operation.operation == VhdlShapedOperation::append) {
            const auto& source = access.read_container(operation.source);
            require_shaped(id, pc, source);
            if (source.shape.size() != 1U) {
                container_error(id, pc,
                    "VHDL concatenation requires one-dimensional operands");
            }
            right = source.elements.front();
            right_range = source.shape.front();
        } else {
            if (operation.operands.size() != 1U) {
                container_error(id, pc, "malformed VHDL concatenation");
            }
            right = access.read(operation.operands.front());
        }
        const auto element_width = target.type.element_width;
        if (right.width() % element_width != 0U) {
            container_error(id, pc,
                "a VHDL concatenation operand has a partial element");
        }
        auto& left = target.elements.front();
        auto& range = target.shape.front();
        // A null left operand yields the right one (9.2.5).
        if (shape_length(range) == 0U && right_range) {
            range = *right_range;
            left = right;
            break;
        }
        const auto count = static_cast<std::int64_t>(
            (left.width() + right.width()) / element_width);
        const auto total = left.width() + right.width();
        // (Both parts overwrite the buffer; insert_bits promotes it for a
        // nine-valued part, without a 'U' text of the whole value.)
        PackedLogic4 joined(total, Logic4::zero);
        if (right.width() != 0U) {
            joined.insert_bits(right, 0U);
        }
        if (left.width() != 0U) {
            joined.insert_bits(left, right.width());
        }
        if ((left.is_logic9() || right.is_logic9()) && !joined.is_logic9()) {
            joined = joined.promoted_to_logic9();
        }
        left = std::move(joined);
        range.right = range.descending ? range.left - (count - 1)
                                       : range.left + (count - 1);
        break;
    }
    case VhdlShapedOperation::numeric:
    case VhdlShapedOperation::numeric_relation: {
        const bool relation
            = operation.operation == VhdlShapedOperation::numeric_relation;
        const bool division = operation.numeric == VhdlShapedNumeric::divide
            || operation.numeric == VhdlShapedNumeric::rem
            || operation.numeric == VhdlShapedNumeric::mod;
        auto outcome = evaluate_numeric(
            operation, access, id, pc, relation && division);
        auto status = outcome.status;
        if (relation && division) {
            status = outcome.divmod_zero ? vhdl_numeric_status_true : 0U;
        } else if (!relation) {
            // The body's result: RESULT (SIZE-1 downto 0), or a null
            // array (0 downto 1).
            ContainerValue result;
            result.type = operation.type;
            const auto length
                = static_cast<std::int64_t>(outcome.payload.width());
            result.shape.push_back(length == 0
                    ? VhdlShapeRange { 0, 1, true }
                    : VhdlShapeRange { length - 1, 0, true });
            result.elements.push_back(std::move(outcome.payload));
            access.container(operation.target) = std::move(result);
        }
        const auto width = access.read(operation.value).width();
        access.write(operation.value, PackedLogic4::from_aval_bval(
            width == 0U ? 64U : width, status, 0U));
        break;
    }
    }
}


void Interpreter::Impl::execute_container(
    ProcessState& process,
    const VhdlShaped& operation)
{
    ProcessContainerAccess access { *this, process };
    execute_container_operation(operation, access, process.id, process.pc);
    ++process.pc;
}

} // namespace fsim::runtime::simir
