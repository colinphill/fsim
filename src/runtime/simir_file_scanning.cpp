// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/file_scanning.hpp"

#include "fsim/runtime/simir.hpp"
#include "fsim/support/vhdl_time.hpp"
#include "fsim/frontend/input_format.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/runtime/file_operations.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <bit>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <boost/multiprecision/cpp_int.hpp>

namespace fsim::runtime::simir {
namespace {

    [[nodiscard]] bool space(const std::int32_t character) noexcept
    {
        return character >= 0
            && std::isspace(static_cast<unsigned char>(character)) != 0;
    }

    [[nodiscard]] bool vhdl_textio_space(
        const std::int32_t character) noexcept
    {
        return character == ' ' || character == '\t' || character == 0xa0;
    }

    class Scanner {
    public:
        Scanner(
            const std::function<std::int32_t()>& read_value,
            const std::function<void(std::int32_t)>& unread_value)
            : read_(read_value)
            , unread_(unread_value)
        {
        }

        [[nodiscard]] std::int32_t read()
        {
            const auto value = read_();
            if (value >= 0)
                ++consumed_;
            return value;
        }
        void unread(const std::int32_t character)
        {
            if (character >= 0) {
                unread_(character);
                if (consumed_ > 0)
                    --consumed_;
            }
        }
        [[nodiscard]] bool skip_space(const bool vhdl_textio = false)
        {
            auto character = read();
            while (vhdl_textio ? vhdl_textio_space(character)
                               : space(character))
                character = read();
            unread(character);
            return character >= 0;
        }

        enum class Match : std::uint8_t { matched,
            mismatch,
            eof };
        [[nodiscard]] Match match(const std::string_view literal)
        {
            for (std::size_t index = 0; index < literal.size(); ++index) {
                const auto expected = static_cast<unsigned char>(literal[index]);
                if (space(expected)) {
                    while (index + 1U < literal.size()
                        && space(static_cast<unsigned char>(literal[index + 1U]))) {
                        ++index;
                    }
                    (void)skip_space();
                    continue;
                }
                const auto character = read();
                if (character < 0)
                    return Match::eof;
                if (character != expected) {
                    unread(character);
                    return Match::mismatch;
                }
            }
            return Match::matched;
        }
        [[nodiscard]] std::size_t consumed() const noexcept
        {
            return consumed_;
        }

    private:
        const std::function<std::int32_t()>& read_;
        const std::function<void(std::int32_t)>& unread_;
        std::size_t consumed_ { };
    };

    void negate_known(PackedLogic4& value)
    {
        bool carry = true;
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            const bool inverted = value.get(bit) == Logic4::zero;
            value.set(bit, inverted != carry ? Logic4::one : Logic4::zero);
            carry = inverted && carry;
        }
    }

    [[nodiscard]] std::optional<std::int64_t> decimal_order_of_magnitude(
        const std::string_view text) noexcept
    {
        std::size_t index { };
        if (!text.empty() && (text.front() == '+' || text.front() == '-'))
            ++index;
        std::size_t integer_digits { };
        std::size_t significand_digits { };
        std::optional<std::size_t> first_nonzero;
        bool fractional = false;
        while (index < text.size()
            && text[index] != 'e' && text[index] != 'E') {
            if (text[index] == '.') {
                fractional = true;
                ++index;
                continue;
            }
            if (text[index] < '0' || text[index] > '9')
                return std::nullopt;
            if (!fractional)
                ++integer_digits;
            if (!first_nonzero && text[index] != '0')
                first_nonzero = significand_digits;
            ++significand_digits;
            ++index;
        }
        if (significand_digits == 0U || !first_nonzero)
            return std::nullopt;

        std::int64_t exponent { };
        if (index < text.size()) {
            ++index;
            bool exponent_negative = false;
            if (index < text.size()
                && (text[index] == '+' || text[index] == '-')) {
                exponent_negative = text[index] == '-';
                ++index;
            }
            if (index == text.size())
                return std::nullopt;
            constexpr std::int64_t maximum_exponent = 1'000'000'000;
            for (; index < text.size(); ++index) {
                const auto character = text[index];
                if (character < '0' || character > '9')
                    return std::nullopt;
                const auto digit = static_cast<std::int64_t>(character - '0');
                exponent = std::min(
                    maximum_exponent, exponent * 10 + digit);
            }
            if (exponent_negative)
                exponent = -exponent;
        }

        const auto integral_digits
            = static_cast<std::int64_t>(integer_digits);
        const auto leading_zeroes
            = static_cast<std::int64_t>(*first_nonzero);
        return integral_digits - leading_zeroes - 1 + exponent;
    }

    [[nodiscard]] std::optional<SystemVerilogScalarValue>
    real_overflow_infinity(
        const std::string_view text,
        const SystemVerilogScalarKind target) noexcept
    {
        const auto order = decimal_order_of_magnitude(text);
        if (!order)
            return std::nullopt;
        const auto maximum_exponent = target
                == SystemVerilogScalarKind::ShortReal
            ? std::numeric_limits<float>::max_exponent10
            : std::numeric_limits<double>::max_exponent10;
        if (*order < maximum_exponent)
            return std::nullopt;
        const bool negative = !text.empty() && text.front() == '-';
        if (target == SystemVerilogScalarKind::ShortReal) {
            const auto infinity = std::numeric_limits<float>::infinity();
            return SystemVerilogScalarValue::shortreal(
                negative ? -infinity : infinity);
        }
        const auto infinity = std::numeric_limits<double>::infinity();
        return target == SystemVerilogScalarKind::Realtime
            ? SystemVerilogScalarValue::realtime(
                  negative ? -infinity : infinity)
            : SystemVerilogScalarValue::real(
                  negative ? -infinity : infinity);
    }

    [[nodiscard]] std::optional<InputScanValue> finish_packed_scan(
        PackedLogic4 value,
        const bool negative,
        const InputScanTarget& target)
    {
        bool unknown = false;
        bool nonzero = false;
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            const auto state = value.get(bit);
            unknown = unknown || state == Logic4::x || state == Logic4::z;
            nonzero = nonzero || state == Logic4::one;
            if (target.two_state && (state == Logic4::x || state == Logic4::z)) {
                value.set(bit, Logic4::zero);
            }
        }
        if (target.scalar_kind == SystemVerilogScalarKind::Chandle
            && (unknown || nonzero)) {
            return std::nullopt;
        }
        if (negative) {
            if (unknown && !target.two_state) {
                value.fill(Logic4::x);
            } else {
                negate_known(value);
            }
        }
        return InputScanValue { std::move(value), { }, false };
    }

    [[nodiscard]] std::optional<InputScanValue> packed_digits(
        std::string token,
        const InputScanFormat format,
        const InputScanTarget& target)
    {
        if (target.scalar_kind != SystemVerilogScalarKind::None
            && target.scalar_kind != SystemVerilogScalarKind::Chandle) {
            token.erase(std::remove(token.begin(), token.end(), '_'), token.end());
            const auto scalar = scan_systemverilog_scalar(
                token, target.scalar_kind);
            auto scalar_value = scalar.value;
            if (!scalar) {
                const bool real_target
                    = target.scalar_kind == SystemVerilogScalarKind::Real
                    || target.scalar_kind == SystemVerilogScalarKind::Realtime
                    || target.scalar_kind == SystemVerilogScalarKind::ShortReal;
                if (format != InputScanFormat::real
                    || scalar.error != SystemVerilogScalarError::Overflow
                    || !real_target) {
                    return std::nullopt;
                }
                const auto infinity
                    = real_overflow_infinity(token, target.scalar_kind);
                if (!infinity)
                    return std::nullopt;
                scalar_value = *infinity;
            }
            auto packed = encode_systemverilog_scalar_payload(scalar_value);
            if (!packed)
                return std::nullopt;
            return InputScanValue { std::move(packed.value), { }, false };
        }
        if (format == InputScanFormat::boolean_value) {
            std::ranges::transform(token, token.begin(), [](const char character) {
                return static_cast<char>(std::tolower(
                    static_cast<unsigned char>(character)));
            });
            if (token != "true" && token != "false")
                return std::nullopt;
            PackedLogic4 value(target.width, Logic4::zero);
            if (token == "true")
                value.set(0, Logic4::one);
            return InputScanValue { std::move(value), { }, false };
        }
        bool negative = false;
        if (!token.empty() && (token.front() == '+' || token.front() == '-')) {
            negative = token.front() == '-';
            token.erase(token.begin());
        }
        std::string digits;
        digits.reserve(token.size());
        for (const auto character : token) {
            if (character != '_')
                digits.push_back(character);
        }
        if (digits.empty())
            return std::nullopt;

        if (format == InputScanFormat::decimal
            || format == InputScanFormat::unsigned_decimal) {
            bool unknown = false;
            bool high_impedance = true;
            PackedLogic4 value(target.width, Logic4::zero);
            for (const auto character : digits) {
                if (character >= '0' && character <= '9') {
                    if (unknown)
                        return std::nullopt;
                    auto carry = static_cast<unsigned>(character - '0');
                    for (std::size_t bit = 0; bit < value.width(); ++bit) {
                        const auto expanded = (value.get(bit) == Logic4::one ? 10U : 0U) + carry;
                        value.set(bit, (expanded & 1U) != 0U ? Logic4::one : Logic4::zero);
                        carry = expanded >> 1U;
                    }
                } else if (character == 'x' || character == 'X'
                    || character == '?' || character == 'z'
                    || character == 'Z') {
                    unknown = true;
                    high_impedance = high_impedance
                        && (character == 'z' || character == 'Z');
                } else {
                    return std::nullopt;
                }
            }
            if (unknown) {
                value.fill(high_impedance ? Logic4::z : Logic4::x);
            }
            return finish_packed_scan(
                std::move(value), negative, target);
        }

        unsigned bits { };
        if (format == InputScanFormat::binary)
            bits = 1;
        else if (format == InputScanFormat::octal)
            bits = 3;
        else
            bits = 4;
        if (format == InputScanFormat::hexadecimal && digits.size() > 2U
            && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
            digits.erase(0, 2);
        }
        if (format == InputScanFormat::binary && digits.size() > 2U
            && digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B')) {
            digits.erase(0, 2);
        }
        if (format == InputScanFormat::octal && digits.size() > 2U
            && digits[0] == '0' && (digits[1] == 'o' || digits[1] == 'O')) {
            digits.erase(0, 2);
        }
        if (digits.empty())
            return std::nullopt;
        const auto digit_mask = (1U << bits) - 1U;
        PackedLogic4 value(target.width, Logic4::zero);
        std::size_t offset = 0;
        for (auto iterator = digits.rbegin(); iterator != digits.rend(); ++iterator) {
            const auto character = *iterator;
            unsigned digit { };
            std::optional<Logic4> unknown_state;
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = 10U + static_cast<unsigned>(character - 'a');
            } else if (character >= 'A' && character <= 'F') {
                digit = 10U + static_cast<unsigned>(character - 'A');
            } else if (character == 'x' || character == 'X'
                || character == '?' || character == 'z'
                || character == 'Z') {
                unknown_state = character == 'z' || character == 'Z'
                    ? Logic4::z
                    : Logic4::x;
            } else {
                return std::nullopt;
            }
            if (!unknown_state && digit > digit_mask)
                return std::nullopt;
            for (unsigned bit = 0; bit < bits
                && offset + bit < value.width();
                ++bit) {
                value.set(
                    offset + bit,
                    unknown_state.value_or(
                        (digit & (1U << bit)) != 0U
                            ? Logic4::one
                            : Logic4::zero));
            }
            offset += bits;
        }
        return finish_packed_scan(
            std::move(value), negative, target);
    }

    [[nodiscard]] std::optional<InputScanValue> packed_vhdl_radix_digits(
        std::string_view token,
        const InputScanFormat format,
        const InputScanTarget& target)
    {
        const auto bits_per_digit = format == InputScanFormat::octal
            ? 3U
            : format == InputScanFormat::hexadecimal ? 4U : 0U;
        if (bits_per_digit == 0U || target.width == 0U) {
            return std::nullopt;
        }
        const auto expected_digits
            = (static_cast<std::size_t>(target.width)
                  + bits_per_digit - 1U)
            / bits_per_digit;
        std::string digits;
        digits.reserve(token.size());
        for (const auto character : token) {
            if (character != '_') {
                digits.push_back(character);
            }
        }
        if (digits.size() != expected_digits) {
            return std::nullopt;
        }

        PackedLogic4 value(target.width, Logic4::zero);
        std::size_t bit_offset { };
        for (auto iterator = digits.rbegin(); iterator != digits.rend();
            ++iterator) {
            const auto character = *iterator;
            unsigned digit { };
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned>(character - '0');
            } else if (format == InputScanFormat::hexadecimal
                && character >= 'a' && character <= 'f') {
                digit = 10U + static_cast<unsigned>(character - 'a');
            } else if (format == InputScanFormat::hexadecimal
                && character >= 'A' && character <= 'F') {
                digit = 10U + static_cast<unsigned>(character - 'A');
            } else {
                return std::nullopt;
            }
            const auto maximum_digit = (1U << bits_per_digit) - 1U;
            if (digit > maximum_digit) {
                return std::nullopt;
            }
            for (unsigned bit = 0; bit < bits_per_digit; ++bit) {
                const auto set = (digit & (1U << bit)) != 0U;
                if (bit_offset + bit >= value.width()) {
                    if (set) {
                        return std::nullopt;
                    }
                    continue;
                }
                value.set(bit_offset + bit,
                    set ? Logic4::one : Logic4::zero);
            }
            bit_offset += bits_per_digit;
        }
        return InputScanValue { std::move(value), { }, false };
    }

    [[nodiscard]] InputScanValue packed_text(
        const std::string_view text, const InputScanTarget& target)
    {
        return { pack_file_text(text, target.width), { }, false };
    }

    [[nodiscard]] std::uint32_t native_word(
        const std::string_view bytes, const std::size_t offset)
    {
        std::uint32_t result { };
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            const auto shift = std::endian::native == std::endian::little
                ? byte * 8U
                : (3U - byte) * 8U;
            result |= static_cast<std::uint32_t>(
                          static_cast<unsigned char>(bytes[offset + byte]))
                << shift;
        }
        return result;
    }

    [[nodiscard]] std::optional<InputScanValue> packed_unformatted(
        const std::string_view bytes,
        const InputScanFormat format,
        const InputScanTarget& target)
    {
        PackedLogic4 value(target.width, Logic4::zero);
        if (format == InputScanFormat::unformatted2) {
            const auto words = (static_cast<std::size_t>(target.width) + 31U)
                / 32U;
            const auto expected = words * 4U;
            if (bytes.size() != expected)
                return std::nullopt;
            for (std::size_t word = 0; word < words; ++word) {
                const auto payload = native_word(bytes, word * 4U);
                for (std::size_t bit = 0;
                    bit < 32U && word * 32U + bit < value.width();
                    ++bit) {
                    value.set(
                        word * 32U + bit,
                        (payload & (UINT32_C(1) << bit)) != 0U
                            ? Logic4::one
                            : Logic4::zero);
                }
            }
        } else {
            const auto words = (static_cast<std::size_t>(target.width) + 31U)
                / 32U;
            if (bytes.size() != words * 8U)
                return std::nullopt;
            for (std::size_t word = 0; word < words; ++word) {
                const auto aval = native_word(bytes, word * 8U);
                const auto bval = native_word(bytes, word * 8U + 4U);
                for (std::size_t bit = 0;
                    bit < 32U && word * 32U + bit < value.width();
                    ++bit) {
                    const bool a = (aval & (UINT32_C(1) << bit)) != 0U;
                    const bool b = (bval & (UINT32_C(1) << bit)) != 0U;
                    value.set(
                        word * 32U + bit,
                        !b ? (a ? Logic4::one : Logic4::zero)
                           : (a ? Logic4::x : Logic4::z));
                }
            }
        }
        return finish_packed_scan(std::move(value), false, target);
    }

    [[nodiscard]] bool numeric_character(
        const std::int32_t character,
        const InputScanFormat format,
        const std::string_view text,
        const bool vhdl_textio) noexcept
    {
        if (character < 0)
            return false;
        const bool first = text.empty();
        if (format == InputScanFormat::boolean_value) {
            return (character >= 'a' && character <= 'z')
                || (character >= 'A' && character <= 'Z');
        }
        if (format == InputScanFormat::real
            || format == InputScanFormat::time) {
            if (format == InputScanFormat::time) {
                const bool digit = character >= '0' && character <= '9';
                const bool decimal_or_exponent
                    = character == '.' || character == 'e'
                    || character == 'E';
                const bool sign = (character == '+' || character == '-')
                    && (first || (!text.empty()
                        && (text.back() == 'e' || text.back() == 'E')));
                return digit || decimal_or_exponent || sign;
            }
            // Floating-point fields have no underscores (IEEE 1800-2023
            // Table 21-7).
            return (character >= '0' && character <= '9') || character == '.'
                || character == 'e' || character == 'E'
                || character == '+' || character == '-';
        }
        if (first && (character == '+' || character == '-'))
            return true;
        if (vhdl_textio
            && (format == InputScanFormat::decimal
                || format == InputScanFormat::unsigned_decimal)) {
            return (character >= '0' && character <= '9')
                || character == '_';
        }
        // Integer fields accept underscores anywhere (Table 21-7).
        if (character == '_') {
            return true;
        }
        if (character == '?' || character == 'x' || character == 'X'
            || character == 'z' || character == 'Z')
            return true;
        if (character >= '0' && character <= '9') {
            if (format == InputScanFormat::binary)
                return character <= '1';
            if (format == InputScanFormat::octal)
                return character <= '7';
            return true;
        }
        return format == InputScanFormat::hexadecimal
            && ((character >= 'a' && character <= 'f')
                || (character >= 'A' && character <= 'F'));
    }

    using boost::multiprecision::cpp_int;

    struct ParsedDecimalTime {
        cpp_int significand;
        std::int64_t exponent10 { };
        bool negative { };
    };

    [[nodiscard]] std::optional<ParsedDecimalTime> parse_decimal_time(
        const std::string_view text)
    {
        if (text.empty() || text.size() > maximum_string_bytes)
            return std::nullopt;
        std::size_t index { };
        ParsedDecimalTime result;
        if (text[index] == '+' || text[index] == '-') {
            result.negative = text[index] == '-';
            if (++index == text.size())
                return std::nullopt;
        }

        bool decimal_point { };
        bool exponent_seen { };
        bool digit_seen { };
        std::uint32_t fractional_digits { };
        while (index < text.size()) {
            const auto character = text[index];
            if (character >= '0' && character <= '9') {
                digit_seen = true;
                result.significand *= 10;
                result.significand += character - '0';
                if (decimal_point)
                    ++fractional_digits;
                ++index;
                continue;
            }
            if (character == '.' && !decimal_point && !exponent_seen) {
                decimal_point = true;
                ++index;
                continue;
            }
            if ((character == 'e' || character == 'E')
                && !exponent_seen && digit_seen) {
                exponent_seen = true;
                ++index;
                bool exponent_negative { };
                if (index < text.size()
                    && (text[index] == '+' || text[index] == '-')) {
                    exponent_negative = text[index] == '-';
                    ++index;
                }
                if (index == text.size())
                    return std::nullopt;
                std::int64_t exponent { };
                bool exponent_digit_seen { };
                for (; index < text.size(); ++index) {
                    const auto digit = text[index];
                    if (digit < '0' || digit > '9')
                        return std::nullopt;
                    exponent_digit_seen = true;
                    if (exponent > 8192)
                        return std::nullopt;
                    exponent = exponent * 10 + digit - '0';
                    if (exponent > 8192)
                        return std::nullopt;
                }
                if (!exponent_digit_seen)
                    return std::nullopt;
                result.exponent10 = exponent_negative ? -exponent : exponent;
                break;
            }
            return std::nullopt;
        }
        if (!digit_seen)
            return std::nullopt;
        result.exponent10 -= fractional_digits;
        return result;
    }

    [[nodiscard]] cpp_int power_of_ten(const std::uint32_t exponent)
    {
        auto result = cpp_int { 1 };
        for (std::uint32_t index = 0; index < exponent; ++index)
            result *= 10;
        return result;
    }

    [[nodiscard]] std::optional<InputScanValue> packed_time(
        const std::string_view text,
        const InputScanTarget& target,
        const std::uint64_t time_unit_femtoseconds,
        const SystemVerilogTimeFormat& time_format)
    {
        const bool real_target
            = target.scalar_kind == SystemVerilogScalarKind::Real
            || target.scalar_kind == SystemVerilogScalarKind::Realtime
            || target.scalar_kind == SystemVerilogScalarKind::ShortReal;
        if (!real_target || target.width == 0U || time_format.units < -15
            || time_format.units > 0
            || time_format.precision > maximum_string_bytes
            || time_format.resolution_femtoseconds == 0U) {
            return std::nullopt;
        }
        const auto module_unit = time_unit_femtoseconds
                == std::numeric_limits<std::uint64_t>::max()
            ? time_format.resolution_femtoseconds
            : time_unit_femtoseconds;
        if (module_unit == 0U)
            return std::nullopt;
        const auto parsed = parse_decimal_time(text);
        if (!parsed)
            return std::nullopt;

        // $timeformat precision rounds the scanned real before conversion to
        // the caller's local time unit. Keep this decimal step exact so ties
        // do not depend on the host floating-point mode.
        const auto precision_scale = power_of_ten(time_format.precision);
        const auto precision_exponent = parsed->exponent10
            + static_cast<std::int64_t>(time_format.precision);
        cpp_int rounded_decimal;
        if (precision_exponent >= 0) {
            if (precision_exponent > 8192)
                return std::nullopt;
            rounded_decimal = parsed->significand
                * power_of_ten(static_cast<std::uint32_t>(precision_exponent));
        } else {
            if (precision_exponent < -8192)
                rounded_decimal = 0;
            else {
                const auto divisor = power_of_ten(
                    static_cast<std::uint32_t>(-precision_exponent));
                rounded_decimal = parsed->significand / divisor;
                const auto remainder = parsed->significand % divisor;
                if (remainder * 2 >= divisor)
                    ++rounded_decimal;
            }
        }

        const auto timeformat_unit_femtoseconds = power_of_ten(
            static_cast<std::uint32_t>(time_format.units + 15));
        const cpp_int numerator = rounded_decimal
            * timeformat_unit_femtoseconds;
        const cpp_int denominator = precision_scale * module_unit;
        if (denominator == 0)
            return std::nullopt;

        auto value = numerator.convert_to<long double>()
            / denominator.convert_to<long double>();
        if (parsed->negative)
            value = -value;
        if (!std::isfinite(value)
            || value > std::numeric_limits<double>::max()
            || value < -std::numeric_limits<double>::max()) {
            return std::nullopt;
        }
        const auto converted = convert_systemverilog_scalar(
            SystemVerilogScalarValue::real(static_cast<double>(value)),
            target.scalar_kind,
            SystemVerilogScalarRounding::NearestAwayFromZero);
        if (!converted)
            return std::nullopt;
        const auto packed = encode_systemverilog_scalar_payload(
            converted.value);
        if (!packed)
            return std::nullopt;
        return InputScanValue { packed.value, { }, false };
    }

    [[nodiscard]] bool valid_vhdl_numeric_separators(
        const std::string_view text) noexcept
    {
        for (std::size_t index = 0U; index < text.size(); ++index) {
            if (text[index] == '_'
                && (index == 0U || index + 1U == text.size()
                    || text[index - 1U] < '0' || text[index - 1U] > '9'
                    || text[index + 1U] < '0' || text[index + 1U] > '9')) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool valid_vhdl_real_literal(
        const std::string_view text) noexcept
    {
        std::size_t index { };
        if (!text.empty() && (text.front() == '+' || text.front() == '-')) {
            ++index;
        }
        const auto consume_integer = [&]() {
            if (index >= text.size()
                || text[index] < '0' || text[index] > '9') {
                return false;
            }
            ++index;
            while (index < text.size()) {
                if (text[index] >= '0' && text[index] <= '9') {
                    ++index;
                    continue;
                }
                if (text[index] != '_'
                    || index + 1U >= text.size()
                    || text[index + 1U] < '0'
                    || text[index + 1U] > '9') {
                    break;
                }
                index += 2U;
            }
            return true;
        };
        if (!consume_integer()) {
            return false;
        }
        // The fraction is optional: READ of a REAL accepts an integer
        // literal value such as "+4" (IEEE 1076-2008 16.4).
        if (index < text.size() && text[index] == '.') {
            ++index;
            if (!consume_integer()) {
                return false;
            }
        }
        if (index < text.size()
            && (text[index] == 'e' || text[index] == 'E')) {
            ++index;
            if (index < text.size()
                && (text[index] == '+' || text[index] == '-')) {
                ++index;
            }
            if (!consume_integer()) {
                return false;
            }
        }
        return index == text.size();
    }

    // A VHDL TIME literal read by TEXTIO, `1994 ns` or `2.5 us`, in project
    // ticks of `resolution` femtoseconds; a value below the resolution
    // truncates toward zero (IEEE 1076-2008 5.2.4.2).
    [[nodiscard]] std::optional<InputScanValue> packed_vhdl_time(
        const std::string_view text,
        const InputScanTarget& target,
        const std::uint64_t resolution)
    {
        const auto separator = text.find(' ');
        if (separator == std::string_view::npos || resolution == 0U
            || target.width == 0U || target.width > 64U) {
            return std::nullopt;
        }
        const auto unit_name = text.substr(separator + 1U);
        const auto unit_femtoseconds
            = support::vhdl_time_unit_femtoseconds(unit_name);
        if (!unit_femtoseconds) {
            return std::nullopt;
        }
        std::string number;
        for (const auto character : text.substr(0U, separator)) {
            if (character != '_') {
                number.push_back(character);
            }
        }
        const bool real_literal = number.find_first_of(".") != std::string::npos;
        if (real_literal ? !valid_vhdl_real_literal(number)
                         : number.find_first_not_of("0123456789+-eE")
                             != std::string::npos) {
            return std::nullopt;
        }
        // Exact integer arithmetic when the literal and unit allow it.
        cpp_int ticks;
        if (!real_literal && number.find_first_of("eE") == std::string::npos) {
            ticks = cpp_int { number } * *unit_femtoseconds
                / static_cast<std::uint64_t>(resolution);
        } else {
            char* end { };
            const auto value = std::strtod(number.c_str(), &end);
            if (end == number.c_str() || *end != '\0') {
                return std::nullopt;
            }
            const auto scaled = value * static_cast<double>(*unit_femtoseconds)
                / static_cast<double>(resolution);
            if (!std::isfinite(scaled) || std::abs(scaled) > 9.2e18) {
                return std::nullopt;
            }
            ticks = cpp_int { static_cast<std::int64_t>(scaled) };
        }
        if (ticks > std::numeric_limits<std::int64_t>::max()
            || ticks < std::numeric_limits<std::int64_t>::min()) {
            return std::nullopt;
        }
        const auto signed_ticks = ticks.convert_to<std::int64_t>();
        return InputScanValue { PackedLogic4::from_aval_bval(target.width,
            static_cast<std::uint64_t>(signed_ticks), 0U),
            std::string { }, false };
    }

    [[nodiscard]] std::tuple<std::string, bool, bool> read_conversion_text(
        Scanner& scanner,
        const InputScanConversion& conversion,
        const std::string_view hierarchy_path,
        const bool vhdl_textio,
        const bool vhdl_textio_2008,
        const bool vhdl_textio_radix_read_2008,
        const bool vhdl_textio_sread)
    {
        std::string text;
        bool eof = false;
        if (conversion.format == InputScanFormat::hierarchy) {
            return { std::string { hierarchy_path }, true, false };
        }
        const bool unformatted = conversion.format
                == InputScanFormat::unformatted2
            || conversion.format == InputScanFormat::unformatted4;
        const auto default_limit = unformatted
            ? conversion.format == InputScanFormat::unformatted2
                ? ((static_cast<std::size_t>(conversion.target.width) + 31U)
                      / 32U)
                    * 4U
                : ((static_cast<std::size_t>(conversion.target.width) + 31U)
                      / 32U)
                    * 8U
            : conversion.format == InputScanFormat::character
            ? 1U
            : static_cast<std::uint32_t>(maximum_string_bytes);
        // The executor resolves this sentinel from the destination
        // STRING's retained constraint. A null STRING completes without
        // consuming any LINE characters.
        if (vhdl_textio
            && conversion.format == InputScanFormat::string
            && conversion.maximum_characters == 0U
            && !vhdl_textio_sread) {
            return { std::move(text), true, false };
        }
        const auto limit = conversion.maximum_characters == 0
            ? default_limit
            : unformatted
            ? std::min<std::size_t>(
                  default_limit, conversion.maximum_characters)
            : conversion.maximum_characters;
        if (vhdl_textio_sread
            && conversion.format == InputScanFormat::string) {
            (void)scanner.skip_space(true);
            while (text.size() < conversion.maximum_characters) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                if (vhdl_textio_space(character)) {
                    scanner.unread(character);
                    break;
                }
                text.push_back(static_cast<char>(character));
            }
            return { std::move(text), true, eof };
        }
        if (vhdl_textio
            && conversion.format == InputScanFormat::string) {
            while (text.size() < limit) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                text.push_back(static_cast<char>(character));
            }
            const bool complete = text.size() == limit;
            return { std::move(text), complete, eof };
        }
        // A TIME value: an abstract literal, then its unit name (IEEE
        // 1076-2008 16.4 READ, 15.5.3).
        if (vhdl_textio && conversion.format == InputScanFormat::time) {
            (void)scanner.skip_space(true);
            std::string number;
            for (;;) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                const auto value = static_cast<char>(character);
                const bool sign = (value == '-' || value == '+')
                    && (number.empty() || number.back() == 'e'
                        || number.back() == 'E');
                if (!(std::isdigit(static_cast<unsigned char>(value)) != 0
                        || value == '.' || value == '_' || value == 'e'
                        || value == 'E' || sign)) {
                    scanner.unread(character);
                    break;
                }
                number.push_back(value);
            }
            (void)scanner.skip_space(true);
            std::string unit;
            for (;;) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                if (std::isalpha(character) == 0) {
                    scanner.unread(character);
                    break;
                }
                unit.push_back(static_cast<char>(
                    std::tolower(static_cast<unsigned char>(character))));
            }
            const bool complete = !number.empty() && !unit.empty();
            return { number + " " + unit, complete, eof };
        }
        if (vhdl_textio
            && conversion.format == InputScanFormat::binary) {
            (void)scanner.skip_space(true);
            std::size_t bit_count { };
            while (bit_count < conversion.target.width
                && text.size() < maximum_string_bytes) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                if (character == '_' && vhdl_textio_2008) {
                    if (bit_count == 0U
                        || text.size() + 1U >= maximum_string_bytes) {
                        scanner.unread(character);
                        break;
                    }
                    const auto next = scanner.read();
                    if (next != '0' && next != '1') {
                        scanner.unread(next);
                        scanner.unread(character);
                        break;
                    }
                    text.push_back('_');
                    text.push_back(static_cast<char>(next));
                    ++bit_count;
                    continue;
                }
                if (character != '0' && character != '1') {
                    scanner.unread(character);
                    break;
                }
                text.push_back(static_cast<char>(character));
                ++bit_count;
            }
            const bool complete = bit_count == conversion.target.width;
            return { std::move(text), complete, eof };
        }
        if (vhdl_textio_radix_read_2008
            && (conversion.format == InputScanFormat::octal
                || conversion.format == InputScanFormat::hexadecimal)) {
            (void)scanner.skip_space(true);
            const auto bits_per_digit = conversion.format
                    == InputScanFormat::octal
                ? 3U
                : 4U;
            const auto expected_digits
                = (static_cast<std::size_t>(conversion.target.width)
                      + bits_per_digit - 1U)
                / bits_per_digit;
            std::size_t digit_count { };
            bool previous_underline { };
            while (digit_count < expected_digits
                && text.size() < maximum_string_bytes) {
                const auto character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                const bool digit = conversion.format == InputScanFormat::octal
                    ? character >= '0' && character <= '7'
                    : (character >= '0' && character <= '9')
                        || (character >= 'a' && character <= 'f')
                        || (character >= 'A' && character <= 'F');
                if (digit) {
                    text.push_back(static_cast<char>(character));
                    ++digit_count;
                    previous_underline = false;
                } else if (character == '_' && digit_count != 0U
                    && !previous_underline) {
                    text.push_back('_');
                    previous_underline = true;
                } else {
                    scanner.unread(character);
                    break;
                }
            }
            return { std::move(text),
                digit_count == expected_digits, eof };
        }
        if (vhdl_textio
            && conversion.format == InputScanFormat::boolean_value) {
            (void)scanner.skip_space(true);
            auto character = scanner.read();
            if (character < 0) {
                return { std::move(text), false, true };
            }
            const auto first = static_cast<char>(std::tolower(
                static_cast<unsigned char>(character)));
            if (first != 't' && first != 'f') {
                scanner.unread(character);
                return { std::move(text), false, false };
            }
            text.push_back(static_cast<char>(character));
            for (;;) {
                character = scanner.read();
                if (character < 0) {
                    eof = true;
                    break;
                }
                const bool identifier_character
                    = (character >= 'a' && character <= 'z')
                    || (character >= 'A' && character <= 'Z')
                    || (character >= '0' && character <= '9')
                    || character == '_';
                if (!identifier_character) {
                    scanner.unread(character);
                    break;
                }
                text.push_back(static_cast<char>(character));
            }
            std::ranges::transform(text, text.begin(), [](const char value) {
                return static_cast<char>(std::tolower(
                    static_cast<unsigned char>(value)));
            });
            const bool valid = text == "true" || text == "false";
            return { std::move(text), valid, eof };
        }
        if (conversion.format != InputScanFormat::character && !unformatted
            && !(vhdl_textio
                && conversion.format == InputScanFormat::string)) {
            (void)scanner.skip_space(vhdl_textio);
        }
        while (text.size() < limit) {
            const auto character = scanner.read();
            if (character < 0) {
                eof = true;
                break;
            }
            const bool numeric_vhdl_textio = vhdl_textio
                && (conversion.format == InputScanFormat::decimal
                    || conversion.format
                        == InputScanFormat::unsigned_decimal
                    || conversion.format == InputScanFormat::real);
            if (numeric_vhdl_textio && character == '_') {
                const auto previous_is_digit = !text.empty()
                    && text.back() >= '0' && text.back() <= '9';
                if (!previous_is_digit || text.size() + 1U >= limit) {
                    scanner.unread(character);
                    break;
                }
                const auto next = scanner.read();
                if (next < '0' || next > '9') {
                    scanner.unread(next);
                    scanner.unread(character);
                    break;
                }
                text.push_back('_');
                text.push_back(static_cast<char>(next));
                continue;
            }
            const bool accepted = unformatted
                || conversion.format == InputScanFormat::character
                || (conversion.format == InputScanFormat::string
                        ? !space(character)
                        : numeric_character(character, conversion.format,
                              text, vhdl_textio));
            if (!accepted) {
                scanner.unread(character);
                break;
            }
            text.push_back(static_cast<char>(character));
        }
        const bool complete_character =
            (conversion.format != InputScanFormat::character && !unformatted)
            || text.size() == limit;
        return { std::move(text), complete_character, eof };
    }

} // namespace

PackedLogic4 pack_file_text(
    const std::string_view text, const std::uint32_t width)
{
    PackedLogic4 value(width, Logic4::zero);
    std::size_t offset = 0;
    for (auto iterator = text.rbegin(); iterator != text.rend(); ++iterator) {
        const auto character = static_cast<unsigned char>(*iterator);
        for (unsigned bit = 0; bit < 8U && offset + bit < value.width(); ++bit) {
            value.set(
                offset + bit,
                (character & (1U << bit)) != 0U ? Logic4::one : Logic4::zero);
        }
        offset += 8U;
    }
    return value;
}

namespace {

// IEEE 1076-2019 16.7, the READ, OREAD and HREAD of the package
// STD_LOGIC_1164 for STD_ULOGIC and STD_ULOGIC_VECTOR, step by step as the
// package body does them. The target is assigned 'U' first and keeps that
// value unless the read succeeds. The characters the body takes from the
// line with its own READ (including the one that makes the read fail) are
// consumed, and so is the white space it skips.
InputScanResult scan_vhdl_logic9(
    const FileScan& operation, Scanner& scanner)
{
    InputScanResult result;
    result.values.resize(operation.conversions.size());
    const auto& conversion = operation.conversions.front();
    const std::size_t width = conversion.target.width;
    const auto format = conversion.format;
    const bool scalar = format == InputScanFormat::vhdl_logic9_scalar;
    const bool octal = format == InputScanFormat::vhdl_logic9_octal;
    const bool hexadecimal
        = format == InputScanFormat::vhdl_logic9_hexadecimal;
    const bool radix = octal || hexadecimal;
    const std::string_view name = scalar
        ? "STD_LOGIC_1164.READ(STD_ULOGIC) "
        : octal       ? "STD_LOGIC_1164.OREAD "
        : hexadecimal ? "STD_LOGIC_1164.HREAD "
                      : "STD_LOGIC_1164.READ(STD_ULOGIC_VECTOR) ";
    result.values.front() = InputScanValue {
        PackedLogic4::from_logic9_msb_string(std::string(width, 'U')),
        { }, false
    };
    const auto fail = [&](std::string message) {
        result.diagnostic = std::move(message);
        result.assignments = 0;
        result.consumed = scanner.consumed();
    };
    const auto succeed = [&](const std::string_view elements) {
        result.values.front() = InputScanValue {
            PackedLogic4::from_logic9_msb_string(elements), { }, false
        };
        result.assignments = 1;
        result.consumed = scanner.consumed();
    };
    const auto logic9_literal = [](const std::int32_t character) {
        return character >= 0
            && std::string_view { "UX01ZWLH-" }.find(
                   static_cast<char>(character))
            != std::string_view::npos;
    };
    const auto illegal_character = [&](const std::int32_t character) {
        fail(std::string { name } + "Error: Character '"
            + static_cast<char>(character)
            + "' read, expected STD_ULOGIC literal.");
    };
    const auto end_of_string = [&] {
        fail(std::string { name } + "End of string encountered");
    };
    (void)scanner.skip_space(true);
    if (scalar) {
        const auto character = scanner.read();
        if (character < 0) {
            end_of_string();
        } else if (!logic9_literal(character)) {
            illegal_character(character);
        } else {
            succeed(std::string_view { "UX01ZWLH-" }.substr(
                std::string_view { "UX01ZWLH-" }.find(
                    static_cast<char>(character)), 1U));
        }
        return result;
    }
    if (width == 0U) {
        // A read into a null array succeeds after skipping white space.
        result.assignments = 1;
        result.consumed = scanner.consumed();
        return result;
    }
    // The body's handling of `_` in the vector reads: not first, and not
    // twice in a row.
    bool previous_underscore = false;
    const auto underscore = [&](const std::size_t index) {
        if (index == 0U) {
            fail(std::string { name } + "String begins with an \"_\"");
            return false;
        }
        if (previous_underscore) {
            fail(std::string { name }
                + "Two underscores detected in input string \"__\"");
            return false;
        }
        previous_underscore = true;
        return true;
    };
    if (!radix) {
        std::string elements;
        elements.reserve(width);
        while (elements.size() < width) {
            const auto character = scanner.read();
            if (character < 0) {
                end_of_string();
                return result;
            }
            if (character == '_') {
                if (!underscore(elements.size())) {
                    return result;
                }
                continue;
            }
            if (!logic9_literal(character)) {
                illegal_character(character);
                return result;
            }
            elements.push_back(static_cast<char>(character));
            previous_underscore = false;
        }
        succeed(elements);
        return result;
    }
    const std::size_t bits = octal ? 3U : 4U;
    const std::size_t digits = (width + bits - 1U) / bits;
    const std::size_t pad = digits * bits - width;
    std::string elements;
    elements.reserve(digits * bits);
    std::size_t index = 0U;
    while (index < digits) {
        const auto character = scanner.read();
        if (character < 0) {
            end_of_string();
            return result;
        }
        if (character == '_') {
            if (!underscore(index)) {
                return result;
            }
            continue;
        }
        // Char2TriBits and Char2QuadBits.
        if (character == 'Z' || character == 'X') {
            elements.append(bits, static_cast<char>(character));
        } else {
            std::int32_t value = -1;
            if (character >= '0' && character <= '9') {
                value = character - '0';
            } else if (hexadecimal && character >= 'A' && character <= 'F') {
                value = character - 'A' + 10;
            } else if (hexadecimal && character >= 'a' && character <= 'f') {
                value = character - 'a' + 10;
            }
            if (value < 0 || value >= (octal ? 8 : 16)) {
                fail(std::string { name } + "Error: Read a '"
                    + static_cast<char>(character)
                    + (octal ? "', expected an Octal character (0-7)."
                             : "', expected a Hex character (0-F)."));
                return result;
            }
            for (std::size_t bit = bits; bit-- > 0U;) {
                elements.push_back(
                    ((value >> static_cast<int>(bit)) & 1) != 0 ? '1' : '0');
            }
        }
        ++index;
        previous_underscore = false;
    }
    // `or (sv (0 to pad-1)) = '1'`: the vector was truncated.
    if (elements.substr(0U, pad).find('1') != std::string::npos) {
        fail(std::string { name } + "Vector truncated");
        return result;
    }
    succeed(std::string_view { elements }.substr(pad));
    return result;
}

// The READ, OREAD and HREAD of the Synopsys STD_LOGIC_TEXTIO package
// (third_party/synopsys-ieee/std_logic_textio.vhdl, 1987 edition tree) for
// STD_ULOGIC and STD_ULOGIC_VECTOR, step by step as its body does them (T:
// that file). They differ from the 1164 package in: white space is ' ', CR
// and HT only (T:95-98, T:117-120); the characters after the first are read
// as one string with no skipping and checked afterwards (T:128-135); no
// underscore handling; a failed READ yields all 'U' (T:100-102, T:122-126);
// OREAD and HREAD accept digits only (no X or Z digits, T:275-280), a failed
// one leaves the wrapper's all-'0' temporary (T:546-602) and an odd length
// returns before reading (T:338-341, T:481-484). The messages are those of the
// body's assertions (reported by the caller when GOOD is absent, severity
// ERROR).
InputScanResult scan_vhdl_synopsys_logic9(
    const FileScan& operation, Scanner& scanner)
{
    InputScanResult result;
    result.values.resize(operation.conversions.size());
    const auto& conversion = operation.conversions.front();
    const std::size_t width = conversion.target.width;
    const auto format = conversion.format;
    const bool scalar = format == InputScanFormat::vhdl_logic9_scalar;
    const bool octal = format == InputScanFormat::vhdl_logic9_octal;
    const bool hexadecimal
        = format == InputScanFormat::vhdl_logic9_hexadecimal;
    const bool radix = octal || hexadecimal;
    // The value of a failed read: 'U' for READ, the wrapper's '0' for the
    // radix reads.
    const auto failed_value = [&] {
        return InputScanValue {
            PackedLogic4::from_logic9_msb_string(
                std::string(width, radix ? '0' : 'U')),
            { }, false
        };
    };
    result.values.front() = failed_value();
    const auto fail = [&](std::string message) {
        result.diagnostic = std::move(message);
        result.assignments = 0;
        result.consumed = scanner.consumed();
    };
    const auto succeed = [&](const std::string_view elements) {
        result.values.front() = InputScanValue {
            PackedLogic4::from_logic9_msb_string(elements), { }, false
        };
        result.assignments = 1;
        result.consumed = scanner.consumed();
    };
    const auto logic9_literal = [](const std::int32_t character) {
        return character >= 0
            && std::string_view { "UX01ZWLH-" }.find(
                   static_cast<char>(character))
            != std::string_view::npos;
    };
    const std::string_view read_name = scalar
        ? "READ(STD_ULOGIC) "
        : "READ(STD_ULOGIC_VECTOR) ";
    const std::string_view radix_name = octal ? "OREAD " : "HREAD ";
    const auto illegal_character = [&](const std::int32_t character) {
        fail(std::string { read_name } + "Error: Character '"
            + static_cast<char>(character)
            + "' read, expected STD_ULOGIC literal.");
    };
    const auto illegal_digit = [&](const std::int32_t character) {
        fail(std::string { radix_name } + "Error: Read a '"
            + static_cast<char>(character)
            + (octal ? "', expected an Octal character (0-7)."
                     : "', expected a Hex character (0-F)."));
    };
    const std::size_t bits = octal ? 3U : 4U;
    if (radix && width % bits != 0U) {
        // T:338-341, T:481-484: returns before reading anything.
        fail(std::string { radix_name }
            + "Error: Trying to read vector with an odd (non multiple of "
            + (octal ? "3" : "4") + ") length");
        result.consumed = 0U;
        return result;
    }
    // The loop `read(l, c); exit when c /= ' ' and c /= CR and c /= HT`
    // (T:95-98); at the end of the line the READ of the CHARACTER fails and
    // the body goes on with the variable's initial NUL.
    std::int32_t first = scanner.read();
    while (first == ' ' || first == '\r' || first == '\t') {
        first = scanner.read();
    }
    if (first < 0) {
        fail(std::string { radix ? radix_name : read_name }
            + "End of string encountered");
        return result;
    }
    if (width == 0U) {
        scanner.unread(first);
        result.assignments = 1;
        result.consumed = scanner.consumed();
        return result;
    }
    if (!radix) {
        if (!logic9_literal(first)) {
            illegal_character(first);
            return result;
        }
        std::string elements(1U, static_cast<char>(first));
        if (!scalar) {
            // `read(l, s)` of the other length-1 characters (T:128).
            std::string rest;
            for (std::size_t index = 1U; index < width; ++index) {
                const auto character = scanner.read();
                if (character < 0) {
                    fail(std::string { read_name }
                        + "End of string encountered");
                    return result;
                }
                rest.push_back(static_cast<char>(character));
            }
            for (const auto character : rest) {
                if (!logic9_literal(static_cast<unsigned char>(character))) {
                    illegal_character(
                        static_cast<unsigned char>(character));
                    return result;
                }
            }
            elements += rest;
        }
        succeed(elements);
        return result;
    }
    // Char2QuadBits / Char2TriBits (T:240-282, T:410-432): digits only.
    const auto digit_bits = [&](const std::int32_t character)
        -> std::optional<std::string> {
        std::int32_t value = -1;
        if (character >= '0' && character <= '9') {
            value = character - '0';
        } else if (hexadecimal && character >= 'A' && character <= 'F') {
            value = character - 'A' + 10;
        } else if (hexadecimal && character >= 'a' && character <= 'f') {
            value = character - 'a' + 10;
        }
        if (value < 0 || value >= (octal ? 8 : 16)) {
            return std::nullopt;
        }
        std::string text;
        for (std::size_t bit = bits; bit-- > 0U;) {
            text.push_back(
                ((value >> static_cast<int>(bit)) & 1) != 0 ? '1' : '0');
        }
        return text;
    };
    const auto head = digit_bits(first);
    if (!head) {
        illegal_digit(first);
        return result;
    }
    std::string elements = *head;
    const std::size_t digits = width / bits;
    std::string rest;
    for (std::size_t index = 1U; index < digits; ++index) {
        const auto character = scanner.read();
        if (character < 0) {
            // `read(L, s, ok)` fails (T:354-357, T:497-501).
            fail(std::string { radix_name }
                + "Error: Failed to read the STRING");
            return result;
        }
        rest.push_back(static_cast<char>(character));
    }
    for (const auto character : rest) {
        const auto text = digit_bits(static_cast<unsigned char>(character));
        if (!text) {
            illegal_digit(static_cast<unsigned char>(character));
            return result;
        }
        elements += *text;
    }
    succeed(elements);
    return result;
}

InputScanResult scan_formatted_input_impl(
    const FileScan& operation,
    const std::function<std::int32_t()>& read,
    const std::function<void(std::int32_t)>& unread,
    const SystemVerilogTimeFormat* const time_format)
{
    Scanner scanner { read, unread };
    if (vhdl_textio_logic9(operation)) {
        return scan_vhdl_logic9(operation, scanner);
    }
    if (vhdl_textio_logic9_synopsys(operation)) {
        return scan_vhdl_synopsys_logic9(operation, scanner);
    }
    const bool vhdl_textio_line = vhdl_textio_read(operation);
    const bool vhdl_textio_2008 = vhdl_textio_read_2008(operation);
    const bool radix_read_2008 = vhdl_textio_radix_read_2008(operation);
    const bool is_vhdl_textio_sread = vhdl_textio_sread(operation);
    InputScanResult result;
    result.values.resize(operation.conversions.size());
    for (std::size_t index = 0; index < operation.conversions.size(); ++index) {
        const auto& conversion = operation.conversions[index];
        const auto prefix = vhdl_textio_line
            ? Scanner::Match::matched
            : scanner.match(conversion.prefix);
        if (prefix != Scanner::Match::matched) {
            if (prefix == Scanner::Match::eof && result.assignments == 0)
                result.assignments = -1;
            result.consumed = scanner.consumed();
            return result;
        }
        auto [text, complete, eof] = read_conversion_text(
            scanner, conversion, operation.hierarchy_path,
            vhdl_textio_line, vhdl_textio_2008,
            radix_read_2008, is_vhdl_textio_sread);
        const bool empty_string_read = vhdl_textio_line
            && conversion.format == InputScanFormat::string
            && conversion.maximum_characters == 0U && complete;
        // A field of only underscores (and a sign) holds no digit, so it
        // is not a conversion.
        const bool integer_field = !vhdl_textio_line
            && (conversion.format == InputScanFormat::binary
                || conversion.format == InputScanFormat::octal
                || conversion.format == InputScanFormat::decimal
                || conversion.format == InputScanFormat::hexadecimal);
        const bool digitless = integer_field && !text.empty()
            && std::ranges::all_of(text, [](const char character) {
                   return character == '_' || character == '+'
                       || character == '-';
               });
        if ((!is_vhdl_textio_sread && text.empty()
                && !empty_string_read
                && conversion.format != InputScanFormat::hierarchy)
            || !complete || digitless) {
            if (eof && result.assignments == 0)
                result.assignments = -1;
            result.consumed = scanner.consumed();
            return result;
        }
        if (conversion.suppress) {
            if (conversion.format == InputScanFormat::time) {
                if (!parse_decimal_time(text)
                    || (time_format != nullptr
                        && (time_format->units < -15
                            || time_format->units > 0
                            || time_format->precision > maximum_string_bytes
                            || time_format->resolution_femtoseconds == 0U
                            || operation.time_unit_femtoseconds == 0U))) {
                    result.consumed = scanner.consumed();
                    return result;
                }
            }
            continue;
        }
        std::optional<InputScanValue> value;
        const auto sread_length = text.size();
        const bool unformatted = conversion.format
                == InputScanFormat::unformatted2
            || conversion.format == InputScanFormat::unformatted4;
        const bool text_format = conversion.format == InputScanFormat::character
            || conversion.format == InputScanFormat::string
            || conversion.format == InputScanFormat::hierarchy;
        if (unformatted) {
            value = packed_unformatted(
                text, conversion.format, conversion.target);
        } else if (text_format) {
            const bool string_target = conversion.target.kind
                    == InputScanTargetKind::string_register
                || conversion.target.kind == InputScanTargetKind::string_object;
            if (is_vhdl_textio_sread && string_target
                && text.size() < conversion.maximum_characters) {
                // Elements after STRLEN are unspecified by TextIO SREAD;
                // spaces keep the fixed-length STRING representation intact.
                text.resize(conversion.maximum_characters, ' ');
            }
            value = string_target
                ? InputScanValue { PackedLogic4 { 1, Logic4::zero }, std::move(text), true }
                : packed_text(text, conversion.target);
        } else {
            const bool valid_textio_number
                = !vhdl_textio_line
                || radix_read_2008
                || (conversion.format == InputScanFormat::real
                        ? valid_vhdl_real_literal(text)
                        : ((conversion.format != InputScanFormat::decimal
                                && conversion.format
                                    != InputScanFormat::unsigned_decimal)
                            || valid_vhdl_numeric_separators(text)));
            if (vhdl_textio_line
                && conversion.format == InputScanFormat::time) {
                value = time_format != nullptr
                    ? packed_vhdl_time(text, conversion.target,
                          time_format->resolution_femtoseconds)
                    : std::nullopt;
            } else if (valid_textio_number
                && conversion.format == InputScanFormat::time) {
                value = time_format != nullptr
                    ? packed_time(text, conversion.target,
                          operation.time_unit_femtoseconds, *time_format)
                    : std::nullopt;
            } else {
                value = valid_textio_number
                    ? (radix_read_2008
                        ? packed_vhdl_radix_digits(
                              text, conversion.format, conversion.target)
                        : packed_digits(std::move(text), conversion.format,
                              conversion.target))
                    : std::nullopt;
            }
        }
        if (!value) {
            result.consumed = scanner.consumed();
            return result;
        }
        result.values[index] = std::move(value);
        if (is_vhdl_textio_sread) {
            result.assignments = static_cast<std::int32_t>(sread_length);
        } else {
            ++result.assignments;
        }
    }
    (void)scanner.match(operation.trailing_text);
    result.consumed = scanner.consumed();
    return result;
}

} // namespace

InputScanResult scan_formatted_input(
    const FileScan& operation,
    const std::function<std::int32_t()>& read,
    const std::function<void(std::int32_t)>& unread)
{
    return scan_formatted_input_impl(operation, read, unread, nullptr);
}

InputScanResult scan_formatted_input(
    const FileScan& operation,
    const std::function<std::int32_t()>& read,
    const std::function<void(std::int32_t)>& unread,
    const SystemVerilogTimeFormat& time_format)
{
    return scan_formatted_input_impl(operation, read, unread, &time_format);
}

InputScanResult scan_formatted_string(
    const FileScan& operation, const std::string_view input)
{
    std::size_t offset { };
    const std::function<std::int32_t()> read = [&]() {
        return offset < input.size()
            ? static_cast<std::int32_t>(static_cast<unsigned char>(input[offset++]))
            : -1;
    };
    const std::function<void(std::int32_t)> unread = [&](const std::int32_t value) {
        if (value >= 0 && offset > 0)
            --offset;
    };
    return scan_formatted_input(operation, read, unread);
}

InputScanResult scan_formatted_string(
    const FileScan& operation,
    const std::string_view input,
    const SystemVerilogTimeFormat& time_format)
{
    std::size_t offset { };
    const std::function<std::int32_t()> read = [&]() {
        return offset < input.size()
            ? static_cast<std::int32_t>(static_cast<unsigned char>(input[offset++]))
            : -1;
    };
    const std::function<void(std::int32_t)> unread = [&](const std::int32_t value) {
        if (value >= 0 && offset > 0)
            --offset;
    };
    return scan_formatted_input(operation, read, unread, time_format);
}

bool size_vhdl_textio_string_reads(FileScan& operation,
    const std::function<std::optional<std::size_t>(const InputScanTarget&)>&
        string_length)
{
    if (!vhdl_textio_read(operation) || vhdl_textio_sread(operation)) {
        return true;
    }
    for (auto& conversion : operation.conversions) {
        if (conversion.maximum_characters != 0U
            || conversion.format != InputScanFormat::string) {
            continue;
        }
        const auto length = string_length(conversion.target);
        if (!length) {
            continue;
        }
        if (*length > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        conversion.maximum_characters = static_cast<std::uint32_t>(*length);
    }
    return true;
}

void consume_scanned_source(const FileScan& operation, std::string& source,
    const InputScanResult& scanned)
{
    if (operation.consume_string_source) {
        source.erase(0, std::min(source.size(), scanned.consumed));
    }
}

InputScanFormat runtime_input_format(const frontend::InputScanFormat format)
{
    switch (format) {
    case frontend::InputScanFormat::Binary:
        return InputScanFormat::binary;
    case frontend::InputScanFormat::Octal:
        return InputScanFormat::octal;
    case frontend::InputScanFormat::Decimal:
        return InputScanFormat::decimal;
    case frontend::InputScanFormat::UnsignedDecimal:
        return InputScanFormat::unsigned_decimal;
    case frontend::InputScanFormat::Hexadecimal:
        return InputScanFormat::hexadecimal;
    case frontend::InputScanFormat::Character:
        return InputScanFormat::character;
    case frontend::InputScanFormat::String:
        return InputScanFormat::string;
    case frontend::InputScanFormat::Real:
        return InputScanFormat::real;
    case frontend::InputScanFormat::Unformatted2:
        return InputScanFormat::unformatted2;
    case frontend::InputScanFormat::Unformatted4:
        return InputScanFormat::unformatted4;
    case frontend::InputScanFormat::Hierarchy:
        return InputScanFormat::hierarchy;
    case frontend::InputScanFormat::Time:
        return InputScanFormat::time;
    }
    throw std::logic_error { "invalid input scan format" };
}

bool input_scan_target_accepts(
    const InputScanTarget& target, const InputScanFormat format) noexcept
{
    const bool text = format == InputScanFormat::string
        || format == InputScanFormat::character
        || format == InputScanFormat::hierarchy;
    if (target.kind == InputScanTargetKind::string_register
        || target.kind == InputScanTargetKind::string_object) {
        return text;
    }
    switch (target.scalar_kind) {
    case SystemVerilogScalarKind::None:
        return format != InputScanFormat::real;
    case SystemVerilogScalarKind::Time:
        return format == InputScanFormat::decimal
            || format == InputScanFormat::unsigned_decimal
            || format == InputScanFormat::real;
    case SystemVerilogScalarKind::Chandle:
        return format == InputScanFormat::hexadecimal;
    default:
        return frontend::is_real_scalar_kind(target.scalar_kind)
            && format == InputScanFormat::real;
    }
}

bool apply_runtime_scan_format(FileScan& operation, const std::string_view format)
{
    const auto parsed = frontend::parse_input_format(format);
    if (!parsed.valid) {
        return false;
    }
    if (operation.plusarg_value
        && (parsed.conversions.size() != 1U
            || parsed.conversions.front().suppress)) {
        return false;
    }
    std::vector<InputScanConversion> conversions;
    conversions.reserve(parsed.conversions.size());
    std::size_t target { };
    for (const auto& parsed_conversion : parsed.conversions) {
        InputScanConversion conversion;
        conversion.prefix = parsed_conversion.prefix;
        conversion.format = runtime_input_format(parsed_conversion.format);
        conversion.maximum_characters = parsed_conversion.maximum_characters;
        conversion.suppress = parsed_conversion.suppress;
        if (operation.plusarg_value
            && (conversion.format == InputScanFormat::unformatted2
                || conversion.format == InputScanFormat::unformatted4
                || conversion.format == InputScanFormat::hierarchy
                || conversion.format == InputScanFormat::time)) {
            return false;
        }
        if (!conversion.suppress) {
            if (target >= operation.conversions.size()) {
                return false;
            }
            conversion.target = operation.conversions[target++].target;
            if (!input_scan_target_accepts(
                    conversion.target, conversion.format)) {
                return false;
            }
        }
        conversions.push_back(std::move(conversion));
    }
    if (target != operation.conversions.size()) {
        return false;
    }
    operation.conversions = std::move(conversions);
    operation.trailing_text = parsed.trailing_text;
    return true;
}

std::optional<std::string> plusarg_format_prefix(
    const std::string_view user_string)
{
    auto parsed = frontend::parse_input_format(user_string);
    if (!parsed.valid || parsed.conversions.size() != 1U
        || parsed.conversions.front().suppress) {
        return std::nullopt;
    }
    return std::move(parsed.conversions.front().prefix);
}

std::optional<std::string_view> select_plusarg(
    const std::vector<std::string>& plusargs, const std::string_view query,
    const bool format_query)
{
    std::optional<std::string> prefix;
    if (format_query) {
        prefix = plusarg_format_prefix(query);
        if (!prefix) {
            return std::nullopt;
        }
    }
    const std::string_view wanted = prefix ? std::string_view { *prefix } : query;
    for (const auto& argument : plusargs) {
        auto candidate = std::string_view { argument };
        if (candidate.starts_with('+')) {
            candidate.remove_prefix(1);
        }
        if (candidate.starts_with(wanted)) {
            return candidate;
        }
    }
    return std::nullopt;
}

void complete_plusarg_value(const FileScan& operation,
    const std::string_view source, InputScanResult& scanned)
{
    if (!operation.plusarg_value || operation.conversions.size() != 1U
        || scanned.values.size() != 1U || scanned.values.front()) {
        return;
    }
    // With no matching plusarg the source is empty and the variable is not
    // modified.
    const auto& conversion = operation.conversions.front();
    if (source.empty() || !source.starts_with(conversion.prefix)) {
        return;
    }
    auto remainder = source;
    remainder.remove_prefix(conversion.prefix.size());
    const bool empty = std::ranges::all_of(
        remainder, [](const char character) { return character == '_'; });
    const auto& target = conversion.target;
    InputScanValue value;
    if (target.kind == InputScanTargetKind::string_register
        || target.kind == InputScanTargetKind::string_object) {
        value.string = true;
    } else {
        const bool two_state = target.two_state
            || target.scalar_kind != SystemVerilogScalarKind::None;
        value.packed = PackedLogic4(target.width,
            empty || two_state ? Logic4::zero : Logic4::x);
    }
    scanned.values.front() = std::move(value);
    scanned.assignments = 1;
}

bool file_scan_complete(
    const FileScan& operation, const InputScanResult& scanned) noexcept
{
    if (vhdl_textio_sread(operation)) {
        return scanned.values.size() == 1U
            && scanned.values.front().has_value();
    }
    const auto expected = std::ranges::count_if(operation.conversions,
        [](const InputScanConversion& conversion) {
            return !conversion.suppress;
        });
    return scanned.assignments == static_cast<std::int32_t>(expected);
}

} // namespace fsim::runtime::simir
