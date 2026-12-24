// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_values.hpp"

#include "fsim/support/systemverilog_literal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace fsim::elaboration::sv_constant_values {

namespace {

[[nodiscard]] char ascii_lower(const char value) noexcept
{
    return value >= 'A' && value <= 'Z'
        ? static_cast<char>(value + ('a' - 'A'))
        : value;
}

[[nodiscard]] std::string cleaned_digits(const std::string_view text)
{
    std::string result;
    result.reserve(text.size());
    for (const auto character : text) {
        if (character != '_') {
            result.push_back(character);
        }
    }
    return result;
}

[[nodiscard]] bool known(const PackedLogic4& value) noexcept
{
    if (!value.is_logic9()) {
        // Logic4 planes: an X or Z bit has its bval bit set.
        const auto bval = value.bval_words();
        const auto width = value.width();
        for (std::size_t word = 0U; word < bval.size(); ++word) {
            const auto bits = width - 64U * word;
            const auto mask = bits >= 64U ? ~std::uint64_t { 0 }
                                          : (std::uint64_t { 1 } << bits) - 1U;
            if ((bval[word] & mask) != 0U) {
                return false;
            }
        }
        return true;
    }
    for (std::size_t bit = 0U; bit < value.width(); ++bit) {
        const auto state = runtime::to_logic4(value.get_logic9(bit));
        if (state == Logic4::x || state == Logic4::z) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] Scalar scalar_real(
    const double value, const ScalarKind kind) noexcept
{
    return kind == ScalarKind::ShortReal
        ? Scalar { kind,
              std::bit_cast<std::uint32_t>(static_cast<float>(value)) }
        : Scalar { kind, std::bit_cast<std::uint64_t>(value) };
}

} // namespace

bool one(
    const PackedLogic4& value,
    const std::size_t bit) noexcept
{
    return runtime::to_logic4(value.get_logic9(bit)) == Logic4::one;
}

Value make_value(
    PackedLogic4 packed,
    const bool signed_value,
    const bool unsized,
    const frontend::ValueDomain domain)
{
    Value result;
    result.width = static_cast<std::uint32_t>(packed.width());
    result.packed = std::move(packed);
    result.signed_value = signed_value;
    result.unsized = unsized;
    result.domain = domain;
    return result;
}

Value make_known(
    const std::uint64_t input,
    const std::uint32_t width,
    const bool signed_value,
    const bool unsized,
    const frontend::ValueDomain domain)
{
    if (width <= 64U) {
        const auto mask = width == 64U ? ~std::uint64_t { 0 }
                                       : (std::uint64_t { 1 } << width) - 1U;
        return make_value(PackedLogic4::from_aval_bval(width, input & mask, 0U),
            signed_value, unsized, domain);
    }
    auto packed = PackedLogic4 { width, Logic4::zero };
    for (std::uint32_t bit = 0U; bit < width && bit < 64U; ++bit) {
        if (((input >> bit) & 1U) != 0U) {
            packed.set(bit, Logic4::one);
        }
    }
    return make_value(
        std::move(packed), signed_value, unsized, domain);
}

Value make_unknown(
    const std::uint32_t width,
    const bool signed_value)
{
    return make_value(
        PackedLogic4 { width, Logic4::x }, signed_value, false);
}

cpp_int unsigned_integer(const Value& value)
{
    cpp_int result { };
    if (!value.packed.is_logic9() && value.width == value.packed.width()) {
        // The '1' bits: aval set, bval clear.
        const auto aval = value.packed.aval_words();
        const auto bval = value.packed.bval_words();
        for (auto word = aval.size(); word-- > 0U;) {
            const auto bits = value.width - 64U * word;
            const auto mask = bits >= 64U ? ~std::uint64_t { 0 }
                                          : (std::uint64_t { 1 } << bits) - 1U;
            const auto b = word < bval.size() ? bval[word] : 0U;
            result <<= 64U;
            result += aval[word] & ~b & mask;
        }
        return result;
    }
    for (auto bit = value.width; bit-- > 0U;) {
        result <<= 1U;
        if (one(value.packed, bit)) {
            result += 1;
        }
    }
    return result;
}

cpp_int numeric_integer(const Value& value)
{
    auto result = unsigned_integer(value);
    if (value.signed_value && one(value.packed, value.width - 1U)) {
        result -= cpp_int { 1U } << value.width;
    }
    return result;
}

PackedLogic4 packed_integer(
    cpp_int value,
    const std::uint32_t width)
{
    const auto modulus = cpp_int { 1U } << width;
    value %= modulus;
    if (value < 0) {
        value += modulus;
    }
    if (width <= 64U) {
        return PackedLogic4::from_aval_bval(
            width, value.convert_to<std::uint64_t>(), 0U);
    }
    auto packed = PackedLogic4 { width, Logic4::zero };
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        if (boost::multiprecision::bit_test(value, bit)) {
            packed.set(bit, Logic4::one);
        }
    }
    return packed;
}

Value resized(Value value, const std::uint32_t width)
{
    value.scalar.reset();
    if (value.width == width) {
        return value;
    }
    const auto logic9 = value.packed.is_logic9();
    auto packed = PackedLogic4 { width, Logic4::zero };
    if (logic9) {
        packed = packed.promoted_to_logic9();
    }
    // An unsized fill literal (`'0`, `'1`, `'x`, `'z`) sets every bit of
    // its target (IEEE 1800-2017 5.7.1).
    if (value.unsized && value.width == 1U && width > 1U) {
        if (logic9) {
            packed.fill(value.packed.get_logic9(0U));
        } else {
            packed.fill(value.packed.get(0U));
        }
        value.packed = std::move(packed);
        value.width = width;
        return value;
    }
    if (width > value.width && value.width != 0U) {
        const auto sign = value.packed.get_logic9(value.width - 1U);
        const auto sign_logic4 = runtime::to_logic4(sign);
        const bool unsized_unknown_extension
            = value.unsized
            && (sign_logic4 == Logic4::x || sign_logic4 == Logic4::z);
        if (unsized_unknown_extension || value.signed_value) {
            if (logic9) {
                packed.fill(sign);
            } else {
                packed.fill(sign_logic4);
            }
        }
    }
    const auto copied = std::min(width, value.width);
    packed.insert_bits(value.packed.extract_bits(0U, copied), 0U);
    value.packed = std::move(packed);
    value.width = width;
    value.packed_range = semantic::sv::PackedRange {
        static_cast<std::int64_t>(width - 1U), 0, std::nullopt,
        std::nullopt, true, { }
    };
    return value;
}

void convert_to_two_state(Value& value)
{
    auto converted = PackedLogic4 { value.width, Logic4::zero };
    for (std::uint32_t bit = 0U; bit < value.width; ++bit) {
        if (runtime::to_logic4(value.packed.get_logic9(bit))
            == Logic4::one) {
            converted.set(bit, Logic4::one);
        }
    }
    value.packed = std::move(converted);
}

std::optional<Value> parse_canonical(
    const std::string_view text)
{
    // The fields in the order canonical() writes them.
    auto rest = text;
    const auto expect = [&](const std::string_view token) {
        const auto matches = rest.starts_with(token);
        rest.remove_prefix(matches ? token.size() : 0U);
        return matches;
    };
    const auto number = [&](const std::string_view marker, auto& value) {
        if (!expect(marker)) {
            return false;
        }
        const auto parsed = std::from_chars(
            rest.data(), rest.data() + rest.size(), value);
        rest.remove_prefix(
            static_cast<std::size_t>(parsed.ptr - rest.data()));
        return parsed.ec == std::errc { };
    };
    unsigned unbounded { };
    std::uint32_t width { };
    unsigned signed_value { };
    unsigned unsized { };
    unsigned domain { };
    std::size_t nominal_size { };
    if (!number("svconst-v3:b=", unbounded) || !number(":w=", width)
        || !number(":s=", signed_value) || !number(":u=", unsized)
        || !number(":d=", domain) || !number(":n=", nominal_size)
        || !expect(":") || nominal_size > rest.size()) {
        return std::nullopt;
    }
    const auto nominal = rest.substr(0U, nominal_size);
    rest.remove_prefix(nominal_size);
    if (!expect(":v=") || width == 0U || width > maximum_constant_width
        || rest.size() != width || unbounded > 1U || signed_value > 1U
        || unsized > 1U
        || domain > static_cast<unsigned>(frontend::ValueDomain::String)) {
        return std::nullopt;
    }
    auto result = make_value(PackedLogic4::from_msb_string(rest),
        signed_value == 1U, unsized == 1U,
        static_cast<frontend::ValueDomain>(domain));
    result.unbounded = unbounded == 1U;
    result.nominal_type = nominal;
    return result;
}

std::optional<Value> parse_literal(
    const std::string_view spelling,
    const bool integer_literal,
    std::string& error)
{
    if (const auto canonical = parse_canonical(spelling)) {
        return canonical;
    }
    const auto quote = spelling.find('\'');
    if (quote == std::string_view::npos) {
        if (!integer_literal) {
            return std::nullopt;
        }
        auto digits = cleaned_digits(spelling);
        auto negative = false;
        if (!digits.empty()
            && (digits.front() == '-' || digits.front() == '+')) {
            negative = digits.front() == '-';
            digits.erase(digits.begin());
        }
        if (digits.empty()
            || !std::ranges::all_of(digits, [](const char digit) {
                   return digit >= '0' && digit <= '9';
               })) {
            error = "SystemVerilog decimal literal contains an invalid digit";
            return std::nullopt;
        }
        if (digits.size() > maximum_constant_work_units) {
            error = "SystemVerilog decimal literal exceeds the constant-"
                    "evaluation work limit";
            return std::nullopt;
        }
        cpp_int value { };
        for (const auto digit : digits) {
            value *= 10U;
            value += static_cast<unsigned>(digit - '0');
        }
        if (negative) {
            value = -value;
        }
        const auto magnitude_value = value < 0 ? -value : value;
        const auto magnitude = magnitude_value == 0
            ? 1U
            : static_cast<unsigned>(
                boost::multiprecision::msb(magnitude_value) + 1U);
        const auto width = std::max(32U, magnitude + 1U);
        if (width > maximum_constant_width) {
            error = "SystemVerilog decimal literal exceeds the constant-width "
                    "resource limit";
            return std::nullopt;
        }
        return make_value(
            packed_integer(value, width), true, true);
    }

    auto width_text = spelling.substr(0U, quote);
    auto suffix = spelling.substr(quote + 1U);
    const bool signed_value
        = support::systemverilog_based_literal_signed(spelling);
    if (signed_value) {
        suffix.remove_prefix(1U);
    }
    if (width_text.empty() && suffix.size() == 1U) {
        const auto digit = ascii_lower(suffix.front());
        if (digit == '0' || digit == '1'
            || digit == 'x' || digit == 'z' || digit == '?') {
            const auto state = digit == '0' ? Logic4::zero
                : digit == '1' ? Logic4::one
                : digit == 'x' ? Logic4::x
                               : Logic4::z;
            return make_value(
                PackedLogic4 { 1U, state }, false, true);
        }
    }
    if (suffix.size() < 2U) {
        error = "SystemVerilog based literal is missing a base or digits";
        return std::nullopt;
    }
    const auto base = ascii_lower(suffix.front());
    suffix.remove_prefix(1U);
    const auto digits = cleaned_digits(suffix);
    if (digits.empty()) {
        error = "SystemVerilog based literal has no digits";
        return std::nullopt;
    }
    std::optional<std::uint32_t> explicit_width;
    if (!width_text.empty()) {
        const auto cleaned_width = cleaned_digits(width_text);
        explicit_width = parse_integer<std::uint32_t>(cleaned_width);
        if (!explicit_width || *explicit_width == 0U
            || *explicit_width > maximum_constant_width) {
            error = "SystemVerilog constant width exceeds the constant-width "
                    "resource limit";
            return std::nullopt;
        }
    }
    if (base == 'd') {
        const auto unknown = std::ranges::find_if(
            digits, [](const char digit) {
                const auto folded = ascii_lower(digit);
                return folded == 'x' || folded == 'z' || folded == '?';
            });
        if (unknown != digits.end()) {
            if (digits.size() != 1U) {
                error = "a decimal SystemVerilog based literal may use only "
                        "one x, z, or ? digit";
                return std::nullopt;
            }
            const auto width = explicit_width.value_or(32U);
            return make_value(
                PackedLogic4 { width,
                    ascii_lower(*unknown) == 'x' ? Logic4::x : Logic4::z },
                signed_value, !explicit_width);
        }
        cpp_int value { };
        for (const auto digit : digits) {
            if (digit < '0' || digit > '9') {
                error = "SystemVerilog decimal literal contains an invalid "
                        "digit";
                return std::nullopt;
            }
            value *= 10U;
            value += static_cast<unsigned>(digit - '0');
        }
        const auto magnitude = value == 0
            ? 1U
            : static_cast<unsigned>(boost::multiprecision::msb(value) + 1U);
        const auto width = explicit_width.value_or(std::max(
            32U, magnitude + (signed_value ? 1U : 0U)));
        return make_value(
            packed_integer(value, width), signed_value, !explicit_width);
    }

    const auto digit_width = base == 'b' ? 1U
        : base == 'o' ? 3U
        : base == 'h' ? 4U
                      : 0U;
    const auto numeric_base = base == 'b' ? 2U
        : base == 'o' ? 8U
        : base == 'h' ? 16U
                      : 0U;
    if (digit_width == 0U) {
        error = "SystemVerilog based literal uses an unsupported base";
        return std::nullopt;
    }
    if (digits.size() > maximum_constant_width / digit_width) {
        error = "SystemVerilog based literal exceeds the constant-width "
                "resource limit";
        return std::nullopt;
    }
    const auto width = explicit_width.value_or(std::max<std::uint32_t>(
        32U, static_cast<std::uint32_t>(digits.size() * digit_width)));
    auto packed = PackedLogic4 { width, Logic4::zero };
    std::uint32_t output_bit { };
    for (auto digit = digits.rbegin();
        digit != digits.rend() && output_bit < width; ++digit) {
        const auto folded = ascii_lower(*digit);
        if (folded == 'x' || folded == 'z' || folded == '?') {
            const auto state = folded == 'x' ? Logic4::x : Logic4::z;
            for (std::uint32_t bit = 0U;
                bit < digit_width && output_bit < width;
                ++bit, ++output_bit) {
                packed.set(output_bit, state);
            }
            continue;
        }
        unsigned digit_value { };
        if (folded >= '0' && folded <= '9') {
            digit_value = static_cast<unsigned>(folded - '0');
        } else if (folded >= 'a' && folded <= 'f') {
            digit_value = 10U + static_cast<unsigned>(folded - 'a');
        } else {
            error = "SystemVerilog based literal contains an invalid digit";
            return std::nullopt;
        }
        if (digit_value >= numeric_base) {
            error = "SystemVerilog based literal digit is outside its base";
            return std::nullopt;
        }
        for (std::uint32_t bit = 0U;
            bit < digit_width && output_bit < width;
            ++bit, ++output_bit) {
            if (((digit_value >> bit) & 1U) != 0U) {
                packed.set(output_bit, Logic4::one);
            }
        }
    }
    // A leftmost x or z digit extends through the remaining bits
    // (IEEE 1800-2017 5.7.1).
    if (!digits.empty()) {
        const auto leading = ascii_lower(digits.front());
        if (leading == 'x' || leading == 'z' || leading == '?') {
            for (; output_bit < width; ++output_bit) {
                packed.set(output_bit,
                    leading == 'x' ? Logic4::x : Logic4::z);
            }
        }
    }
    return make_value(
        std::move(packed), signed_value, !explicit_width);
}

Truth truth(const Value& value) noexcept
{
    // A real value is true when nonzero, a chandle when not null (12.4).
    if (value.scalar) {
        if (const auto real = value.scalar->real()) {
            return *real != 0.0 ? Truth::true_value : Truth::false_value;
        }
        return value.scalar->bits != 0U ? Truth::true_value
                                         : Truth::false_value;
    }
    // Planes word by word: a one bit decides truth, else any X/Z bit
    // (bval set) leaves it unknown (11.4.7).
    if (!value.packed.is_logic9() && value.packed.width() == value.width) {
        const auto aval = value.packed.aval_words();
        const auto bval = value.packed.bval_words();
        bool unknown_bits { };
        const auto words = std::min<std::size_t>(
            aval.size(), (std::size_t { value.width } + 63U) / 64U);
        for (std::size_t word = 0U; word < words; ++word) {
            const auto low = word * 64U;
            const auto mask = low + 64U <= value.width
                ? ~std::uint64_t { 0 }
                : width_mask(static_cast<std::uint32_t>(value.width - low));
            const auto b = word < bval.size() ? bval[word] & mask : 0U;
            if ((aval[word] & ~b & mask) != 0U) {
                return Truth::true_value;
            }
            unknown_bits = unknown_bits || b != 0U;
        }
        return unknown_bits ? Truth::unknown : Truth::false_value;
    }
    bool unknown { };
    for (std::uint32_t bit = 0U; bit < value.width; ++bit) {
        const auto state = runtime::to_logic4(value.packed.get_logic9(bit));
        if (state == Logic4::one) {
            return Truth::true_value;
        }
        unknown = unknown || state == Logic4::x || state == Logic4::z;
    }
    return unknown ? Truth::unknown : Truth::false_value;
}

Value logical_result(const Truth value)
{
    if (value == Truth::unknown) {
        return make_unknown(1U, false);
    }
    return make_known(
        value == Truth::true_value ? 1U : 0U, 1U, false, false);
}

std::optional<SmallWords> small_words(const Value& value)
{
    if (value.width == 0U || value.width > 64U || value.packed.is_logic9()
        || value.packed.width() != value.width) {
        return std::nullopt;
    }
    const auto aval = value.packed.aval_words();
    const auto bval = value.packed.bval_words();
    const auto mask = width_mask(value.width);
    return SmallWords { (aval.empty() ? 0U : aval[0]) & mask,
        (bval.empty() ? 0U : bval[0]) & mask };
}

std::int64_t small_signed(const std::uint64_t value,
    const std::uint32_t width) noexcept
{
    if (width >= 64U) {
        return static_cast<std::int64_t>(value);
    }
    const auto sign = std::uint64_t { 1 } << (width - 1U);
    return static_cast<std::int64_t>((value ^ sign) - sign);
}

Value common_operand(
    Value value,
    const std::uint32_t width,
    const bool signed_value)
{
    // An unsized fill literal (`'0`, `'1`, `'x`, `'z`) sets every bit of
    // the context width (5.7.1).
    if (value.unsized && value.width == 1U && width > 1U) {
        value.packed = runtime::PackedLogic4(
            width, value.packed.get(0));
        value.width = width;
        value.signed_value = signed_value;
        return value;
    }
    // Operands take the context's signedness before they are extended
    // (11.8.1).
    value.signed_value = signed_value;
    value = resized(std::move(value), width);
    value.signed_value = signed_value;
    return value;
}

int compare_known(const Value& left, const Value& right)
{
    const auto width = std::max(left.width, right.width);
    const auto signed_comparison
        = left.signed_value && right.signed_value;
    const auto lhs = common_operand(left, width, signed_comparison);
    const auto rhs = common_operand(right, width, signed_comparison);
    const auto lhs_value = signed_comparison
        ? numeric_integer(lhs) : unsigned_integer(lhs);
    const auto rhs_value = signed_comparison
        ? numeric_integer(rhs) : unsigned_integer(rhs);
    return lhs_value < rhs_value ? -1 : lhs_value > rhs_value ? 1 : 0;
}

Value bitwise(
    const Value& left,
    const Value& right,
    const std::string_view operation)
{
    const auto width = std::max(left.width, right.width);
    const auto signed_value = left.signed_value && right.signed_value;
    const auto lhs = common_operand(left, width, signed_value);
    const auto rhs = common_operand(right, width, signed_value);
    auto packed = PackedLogic4 { width, Logic4::zero };
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        const auto left_state
            = runtime::to_logic4(lhs.packed.get_logic9(bit));
        const auto right_state
            = runtime::to_logic4(rhs.packed.get_logic9(bit));
        const auto left_known
            = left_state == Logic4::zero || left_state == Logic4::one;
        const auto right_known
            = right_state == Logic4::zero || right_state == Logic4::one;
        const auto left_one = left_state == Logic4::one;
        const auto right_one = right_state == Logic4::one;
        auto state = Logic4::x;
        if (operation == "&") {
            state = (!left_one && left_known)
                    || (!right_one && right_known)
                ? Logic4::zero
                : left_one && right_one ? Logic4::one : Logic4::x;
        } else if (operation == "|") {
            state = left_one || right_one ? Logic4::one
                : left_known && right_known ? Logic4::zero : Logic4::x;
        } else if (left_known && right_known) {
            auto result = left_one != right_one;
            if (operation == "~^" || operation == "^~") {
                result = !result;
            }
            state = result ? Logic4::one : Logic4::zero;
        }
        packed.set(bit, state);
    }
    return make_value(
        std::move(packed), signed_value, false,
        lhs.domain == rhs.domain ? lhs.domain
                                 : frontend::ValueDomain::Logic4);
}

Truth wildcard_equal(
    const Value& left,
    const Value& right)
{
    const auto width = std::max(left.width, right.width);
    const auto signed_value = left.signed_value && right.signed_value;
    const auto lhs = common_operand(left, width, signed_value);
    const auto rhs = common_operand(right, width, signed_value);
    auto unknown = false;
    for (std::uint32_t bit = 0U; bit < width; ++bit) {
        const auto expected
            = runtime::to_logic4(rhs.packed.get_logic9(bit));
        if (expected == Logic4::x || expected == Logic4::z) {
            continue;
        }
        const auto actual
            = runtime::to_logic4(lhs.packed.get_logic9(bit));
        if (actual == Logic4::x || actual == Logic4::z) {
            unknown = true;
        } else if (actual != expected) {
            return Truth::false_value;
        }
    }
    return unknown ? Truth::unknown : Truth::true_value;
}

std::optional<std::uint64_t> nonnegative_count(
    const Value& value,
    std::string& error)
{
    if (!value.known()) {
        error = "constant count contains X or Z";
        return std::nullopt;
    }
    const auto integer = numeric_integer(value);
    if (integer < 0
        || integer > std::numeric_limits<std::uint64_t>::max()) {
        error = "constant count must be nonnegative and fit the bounded "
                "64-bit resource range";
        return std::nullopt;
    }
    return integer.convert_to<std::uint64_t>();
}

void append_packed(Value& destination, const Value& operand)
{
    const auto logic9
        = destination.packed.is_logic9() || operand.packed.is_logic9();
    auto packed = PackedLogic4 { destination.width, Logic4::zero };
    if (logic9) {
        packed = packed.promoted_to_logic9();
    }
    const auto retained = destination.width > operand.width
        ? destination.width - operand.width : 0U;
    for (std::uint32_t bit = 0U; bit < retained; ++bit) {
        if (logic9) {
            packed.set_logic9(
                bit + operand.width,
                destination.packed.get_logic9(bit));
        } else {
            packed.set(
                bit + operand.width, destination.packed.get(bit));
        }
    }
    const auto copied = std::min(operand.width, destination.width);
    for (std::uint32_t bit = 0U; bit < copied; ++bit) {
        if (logic9) {
            packed.set_logic9(bit, operand.packed.get_logic9(bit));
        } else {
            packed.set(bit, operand.packed.get(bit));
        }
    }
    destination.packed = std::move(packed);
}

ScalarKind scalar_kind(
    const semantic::sv::ScalarKind kind) noexcept
{
    return static_cast<ScalarKind>(kind);
}

ScalarKind scalar_kind(
    const semantic::sv::TypeReference& type) noexcept
{
    return frontend::systemverilog_scalar_kind(type.builtin);
}

ScalarKind promote_scalar_kind(
    const ScalarKind left, const ScalarKind right) noexcept
{
    if (left == ScalarKind::Chandle || right == ScalarKind::Chandle) {
        return ScalarKind::Chandle;
    }
    if (left == ScalarKind::Real || right == ScalarKind::Real) {
        return ScalarKind::Real;
    }
    if (left == ScalarKind::Realtime || right == ScalarKind::Realtime) {
        return ScalarKind::Realtime;
    }
    if (left == ScalarKind::ShortReal || right == ScalarKind::ShortReal) {
        return ScalarKind::ShortReal;
    }
    if (left == ScalarKind::Time || right == ScalarKind::Time) {
        return ScalarKind::Time;
    }
    return ScalarKind::None;
}

Scalar scalar_integer(
    const std::int64_t value,
    const ScalarKind kind) noexcept
{
    return { kind, std::bit_cast<std::uint64_t>(value) };
}

namespace {

std::optional<std::uint64_t> physical_unit_femtoseconds(
    const std::string_view unit) noexcept
{
    if (unit == "fs") {
        return 1U;
    }
    if (unit == "ps") {
        return 1'000U;
    }
    if (unit == "ns") {
        return 1'000'000U;
    }
    if (unit == "us") {
        return 1'000'000'000U;
    }
    if (unit == "ms") {
        return 1'000'000'000'000U;
    }
    if (unit == "s") {
        return 1'000'000'000'000'000U;
    }
    return std::nullopt;
}

std::uint64_t scalar_time_scale(
    const std::string_view spelling) noexcept
{
    if (spelling.empty()) {
        return 1U;
    }
    std::uint64_t magnitude { };
    const auto parsed = std::from_chars(
        spelling.data(), spelling.data() + spelling.size(), magnitude);
    if (parsed.ec != std::errc { } || parsed.ptr == spelling.data()) {
        return 1U;
    }
    const auto suffix = std::string_view {
        parsed.ptr,
        static_cast<std::size_t>(
            spelling.data() + spelling.size() - parsed.ptr)
    };
    const auto factor = physical_unit_femtoseconds(suffix);
    if (!factor
        || magnitude > std::numeric_limits<std::uint64_t>::max() / *factor) {
        return 1U;
    }
    return magnitude * *factor;
}

std::optional<double> exact_decimal(
    const semantic::sv::DecimalLiteral& literal,
    std::string& error)
{
    const auto spelling = literal.digits + "e"
        + std::to_string(literal.decimal_exponent);
    double value { };
    const auto parsed = std::from_chars(
        spelling.data(), spelling.data() + spelling.size(), value,
        std::chars_format::scientific);
    if (parsed.ec != std::errc { }
        || parsed.ptr != spelling.data() + spelling.size()
        || !std::isfinite(value)) {
        error = "real/time literal is outside deterministic IEEE-754 range";
        return std::nullopt;
    }
    return value;
}

} // namespace

std::optional<Scalar> parse_scalar_identity(
    const std::string_view identity)
{
    constexpr auto prefix = std::string_view { "svscalar-v1:k=" };
    if (!identity.starts_with(prefix)) {
        return std::nullopt;
    }
    const auto bits_marker = identity.find(":b=", prefix.size());
    if (bits_marker == std::string_view::npos) {
        return std::nullopt;
    }
    const auto kind_text = identity.substr(
        prefix.size(), bits_marker - prefix.size());
    const auto bits_text = identity.substr(bits_marker + 3U);
    const auto kind = parse_integer<unsigned>(kind_text);
    std::uint64_t bits { };
    const auto parsed = std::from_chars(
        bits_text.data(), bits_text.data() + bits_text.size(), bits, 16);
    if (!kind || *kind > static_cast<unsigned>(ScalarKind::Chandle)
        || bits_text.empty() || bits_text.size() > 16U
        || parsed.ec != std::errc { }
        || parsed.ptr != bits_text.data() + bits_text.size()) {
        return std::nullopt;
    }
    return Scalar { static_cast<ScalarKind>(*kind), bits };
}

bool real_family(const ScalarKind kind) noexcept
{
    return kind == ScalarKind::Real || kind == ScalarKind::ShortReal
        || kind == ScalarKind::Realtime;
}

Value real_value(double input, const ScalarKind kind)
{
    const auto scalar = scalar_real(input, kind);
    // A shortreal keeps single precision.
    const auto value = scalar.real().value_or(input);
    Value result;
    if (std::isfinite(value)) {
        const cpp_int integer { std::round(value) };
        const auto magnitude = boost::multiprecision::abs(integer);
        const auto bits = magnitude == 0
            ? 1U
            : static_cast<std::uint32_t>(
                  boost::multiprecision::msb(magnitude) + 1U);
        const auto width = std::max<std::uint32_t>(64U, bits + 1U);
        result = make_value(packed_integer(integer, width), true, false,
            frontend::ValueDomain::Bit2);
    } else {
        result = make_known(0U, 64U, true, false, frontend::ValueDomain::Bit2);
    }
    result.scalar = scalar;
    return result;
}

std::optional<Value> array_element_value(
    const std::string_view text)
{
    std::int64_t integer { };
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), integer);
    if (parsed.ec == std::errc { } && parsed.ptr == text.data() + text.size()) {
        return make_known(static_cast<std::uint64_t>(integer), 64U, true,
            false, frontend::ValueDomain::Bit2);
    }
    if (auto value = parse_canonical(text)) {
        return value;
    }
    if (const auto scalar = parse_scalar_identity(text);
        scalar && real_family(scalar->kind)) {
        return real_value(scalar->real().value_or(0.0), scalar->kind);
    }
    return std::nullopt;
}

std::optional<double> real_of(const Value& value)
{
    if (value.scalar) {
        if (const auto real = value.scalar->real()) {
            return real;
        }
        if (value.scalar->kind == ScalarKind::Chandle) {
            return std::nullopt;
        }
        if (const auto integral = value.scalar->integral()) {
            return static_cast<double>(*integral);
        }
        return std::nullopt;
    }
    if (value.unbounded || value.width == 0U) {
        return std::nullopt;
    }
    return numeric_integer(value).convert_to<double>();
}

std::optional<Value> convert_value_kind(
    Value value, const ScalarKind kind, std::string& error)
{
    if (real_family(kind)) {
        const auto real = real_of(value);
        if (!real) {
            error = "constant value does not convert to a real type";
            return std::nullopt;
        }
        return real_value(*real, kind);
    }
    if (kind == ScalarKind::Chandle) {
        if (!value.scalar || value.scalar->kind != ScalarKind::Chandle) {
            error = "only null converts to a chandle constant";
            return std::nullopt;
        }
        return value;
    }
    value.scalar.reset();
    return value;
}

Value chandle_value(const std::uint64_t bits)
{
    auto result = make_known(bits, 64U, false, false,
        frontend::ValueDomain::Bit2);
    result.scalar = Scalar { ScalarKind::Chandle, bits };
    return result;
}

std::optional<Scalar> scalar_of(const Value& value,
    const ScalarKind kind, std::string& error)
{
    if (value.scalar) {
        return value.scalar;
    }
    if (value.unbounded) {
        error = "symbolic unbounded '$' is not a scalar constant";
        return std::nullopt;
    }
    const auto integer = numeric_integer(value);
    if (integer < std::numeric_limits<std::int64_t>::min()
        || integer > std::numeric_limits<std::int64_t>::max()) {
        error = "integral constant is outside the signed 64-bit scalar range";
        return std::nullopt;
    }
    return scalar_integer(integer.convert_to<std::int64_t>(),
        kind == ScalarKind::Time ? ScalarKind::Time : ScalarKind::None);
}

std::optional<Value> decimal_value(
    const semantic::sv::DecimalLiteral& literal,
    const semantic::sv::CompilationContext* const context,
    std::string& error)
{
    const auto value = exact_decimal(literal, error);
    if (!value || literal.kind != semantic::sv::DecimalLiteralKind::time) {
        return value ? std::optional { real_value(*value, ScalarKind::Real) }
                     : std::nullopt;
    }
    const auto factor = physical_unit_femtoseconds(literal.time_unit);
    const auto scale = context != nullptr
        ? scalar_time_scale(context->time_unit) : 1U;
    if (!factor || scale == 0U) {
        error = "time literal has an invalid unit or evaluation context";
        return std::nullopt;
    }
    const auto precision = context != nullptr
        ? scalar_time_scale(context->time_precision) : 0U;
    auto femtoseconds = *value * static_cast<double>(*factor);
    if (precision != 0U) {
        femtoseconds = std::round(femtoseconds / static_cast<double>(precision))
            * static_cast<double>(precision);
    }
    return real_value(
        femtoseconds / static_cast<double>(scale), ScalarKind::Realtime);
}

} // namespace fsim::elaboration::sv_constant_values

namespace fsim::elaboration {

bool HirSystemVerilogConstant::known() const noexcept
{
    return !unbounded && sv_constant_values::known(packed);
}

std::optional<std::int64_t>
HirSystemVerilogConstant::integer_value() const noexcept
{
    if (!known()) {
        return std::nullopt;
    }
    const auto value = sv_constant_values::numeric_integer(*this);
    if (value < std::numeric_limits<std::int64_t>::min()
        || value > std::numeric_limits<std::int64_t>::max()) {
        return std::nullopt;
    }
    return value.convert_to<std::int64_t>();
}

std::string HirSystemVerilogConstant::display() const
{
    if (scalar) {
        return scalar->display();
    }
    if (unbounded) {
        return "$";
    }
    if (known()) {
        if (const auto integer = integer_value()) {
            return std::to_string(*integer);
        }
        if (!signed_value && width <= 64U) {
            if (const auto value = packed.known_unsigned_value()) {
                return std::to_string(*value);
            }
        }
    }
    auto bits = packed.to_msb_string();
    std::ranges::transform(bits, bits.begin(), sv_constant_values::ascii_lower);
    return std::to_string(width) + (signed_value ? "'sb" : "'b")
        + bits;
}

std::string HirSystemVerilogConstant::canonical() const
{
    if (scalar) {
        return scalar->canonical();
    }
    if (text) {
        return semantic::systemverilog_string_identity(*text);
    }
    auto bits = packed.to_msb_string();
    std::ranges::transform(bits, bits.begin(), sv_constant_values::ascii_lower);
    return "svconst-v3:b=" + std::to_string(unbounded ? 1U : 0U)
        + ":w=" + std::to_string(width)
        + ":s=" + std::to_string(signed_value ? 1U : 0U)
        + ":u=" + std::to_string(unsized ? 1U : 0U)
        + ":d=" + std::to_string(static_cast<unsigned>(domain))
        + ":n=" + std::to_string(nominal_type.size()) + ':'
        + nominal_type + ":v=" + bits;
}

std::string HirSystemVerilogConstant::canonical_with_range() const
{
    auto key = canonical();
    if (!packed_range) {
        return key;
    }
    const auto& range = *packed_range;
    const auto bound = [&](const auto& value) {
        key += value ? ':' + std::to_string(*value) : std::string { ":-" };
    };
    const auto expression = [&](const auto& value) {
        key += value ? ':' + std::to_string(value->value())
                     : std::string { ":-" };
    };
    key += ":r";
    bound(range.left);
    bound(range.right);
    expression(range.left_expression);
    expression(range.right_expression);
    key += ':' + std::to_string(range.source.value()) + ':'
        + (range.descending ? 'd' : 'a')
        + (range.element_signed ? 's' : 'u');
    return key;
}

} // namespace fsim::elaboration
