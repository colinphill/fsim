// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/systemverilog_literal.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <vector>

namespace fsim::support {
namespace {

    [[nodiscard]] constexpr bool decimal_digit(const char value) noexcept
    {
        return value >= '0' && value <= '9';
    }

    [[nodiscard]] constexpr char lower(const char value) noexcept
    {
        return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a')
                                            : value;
    }

    [[nodiscard]] constexpr bool space(const char value) noexcept
    {
        return value == ' ' || value == '\t' || value == '\n' || value == '\r'
            || value == '\f' || value == '\v';
    }

    [[nodiscard]] std::string_view trimmed(std::string_view text) noexcept
    {
        while (!text.empty() && space(text.front())) {
            text.remove_prefix(1U);
        }
        while (!text.empty() && space(text.back())) {
            text.remove_suffix(1U);
        }
        return text;
    }

    /// The digits of `text`. `_` is legal anywhere in a number but as its
    /// first character (5.7.1), so after a base too, and means nothing.
    [[nodiscard]] std::optional<std::string> digits_of(
        const std::string_view text, const bool starts_number = true)
    {
        if (text.empty() || (starts_number && text.front() == '_')) {
            return std::nullopt;
        }
        std::string digits;
        digits.reserve(text.size());
        for (const char character : text) {
            if (character != '_') {
                digits.push_back(character == '?' ? 'z' : lower(character));
            }
        }
        if (digits.empty()) {
            return std::nullopt;
        }
        return digits;
    }

    [[nodiscard]] constexpr unsigned bits_per_digit(const char base) noexcept
    {
        return base == 'b' ? 1U : base == 'o' ? 3U : 4U;
    }

    [[nodiscard]] constexpr unsigned digit_value(const char digit) noexcept
    {
        return decimal_digit(digit) ? static_cast<unsigned>(digit - '0')
            : digit >= 'a' && digit <= 'f'
            ? static_cast<unsigned>(digit - 'a') + 10U
            : std::numeric_limits<unsigned>::max();
    }

    [[nodiscard]] constexpr bool unknown_digit(const char digit) noexcept
    {
        return digit == 'x' || digit == 'z';
    }

    /// A decimal number's 32-bit words, least significant first, without
    /// leading zero words.
    [[nodiscard]] std::vector<std::uint32_t> decimal_words(const std::string_view digits)
    {
        std::vector<std::uint32_t> words;
        for (std::size_t first { }; first < digits.size();) {
            const auto count = std::min<std::size_t>(9U, digits.size() - first);
            std::uint32_t group { };
            std::uint32_t scale { 1U };
            for (std::size_t index { }; index < count; ++index) {
                group = group * 10U + digit_value(digits[first + index]);
                scale *= 10U;
            }
            std::uint64_t carry { group };
            for (auto& word : words) {
                carry += std::uint64_t { word } * scale;
                word = static_cast<std::uint32_t>(carry);
                carry >>= 32U;
            }
            if (carry != 0U) {
                words.push_back(static_cast<std::uint32_t>(carry));
            }
            first += count;
        }
        return words;
    }

    /// Whether `text` is a real literal's token (5.7.2): digits on both
    /// sides of the point, an exponent with digits.
    [[nodiscard]] bool real_token(const std::string_view text) noexcept
    {
        std::size_t position { };
        const auto digits = [&] {
            const auto first = position;
            while (position < text.size() && decimal_digit(text[position])) {
                ++position;
            }
            return position != first;
        };
        if (!digits()) {
            return false;
        }
        bool real { };
        if (position < text.size() && text[position] == '.') {
            ++position;
            real = digits();
            if (!real) {
                return false;
            }
        }
        if (position < text.size() && text[position] == 'e') {
            ++position;
            if (position < text.size() && (text[position] == '+' || text[position] == '-')) {
                ++position;
            }
            real = digits();
        }
        return real && position == text.size();
    }

} // namespace

std::optional<std::uint64_t> systemverilog_literal_size(const std::string_view text)
{
    const auto quote = text.find('\'');
    if (quote == std::string_view::npos) {
        return std::nullopt;
    }
    const auto size = digits_of(trimmed(text.substr(0U, quote)));
    if (!size) {
        return std::nullopt;
    }
    std::uint64_t value { };
    const auto [end, error] = std::from_chars(
        size->data(), size->data() + size->size(), value);
    if (end != size->data() + size->size()) {
        return std::nullopt;
    }
    // A size no 64-bit value holds is beyond every limit either way.
    if (error == std::errc::result_out_of_range) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return error == std::errc { } ? std::optional { value } : std::nullopt;
}

std::optional<SystemVerilogLiteral> systemverilog_literal(std::string_view text)
{
    using Form = SystemVerilogLiteral::Form;
    SystemVerilogLiteral literal;
    text = trimmed(text);
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
        literal.negative = text.front() == '-';
        text = trimmed(text.substr(1U));
    }
    const auto quote = text.find('\'');
    if (quote == std::string_view::npos) {
        auto digits = digits_of(text);
        if (!digits) {
            return std::nullopt;
        }
        literal.digits = std::move(*digits);
        if (std::ranges::all_of(literal.digits, decimal_digit)) {
            literal.is_signed = true;
            return literal;
        }
        if (!real_token(literal.digits)) {
            return std::nullopt;
        }
        literal.form = Form::real;
        return literal;
    }
    auto rest = text.substr(quote + 1U);
    if (quote == 0U && rest.size() == 1U) {
        const auto digit = rest.front() == '?' ? 'z' : lower(rest.front());
        if (digit != '0' && digit != '1' && !unknown_digit(digit)) {
            return std::nullopt;
        }
        literal.form = Form::fill;
        literal.base = 'b';
        literal.digits.assign(1U, digit);
        return literal;
    }
    if (quote != 0U) {
        const auto value = systemverilog_literal_size(text);
        if (!value || *value == 0U) {
            return std::nullopt;
        }
        literal.size = value;
    }
    literal.form = Form::based;
    if (!rest.empty() && lower(rest.front()) == 's') {
        literal.is_signed = true;
        rest.remove_prefix(1U);
    }
    if (rest.empty()) {
        return std::nullopt;
    }
    literal.base = lower(rest.front());
    if (literal.base != 'b' && literal.base != 'o' && literal.base != 'd'
        && literal.base != 'h') {
        return std::nullopt;
    }
    auto digits = digits_of(trimmed(rest.substr(1U)), false);
    if (!digits) {
        return std::nullopt;
    }
    literal.digits = std::move(*digits);
    const auto valid = literal.base == 'd'
        // One x or z digit stands for every bit of a decimal literal.
        ? (literal.digits.size() == 1U && unknown_digit(literal.digits.front()))
            || std::ranges::all_of(literal.digits, decimal_digit)
        : std::ranges::all_of(literal.digits, [&](const char digit) {
              return unknown_digit(digit)
                  || digit_value(digit) < (1U << bits_per_digit(literal.base));
          });
    return valid ? std::optional { std::move(literal) } : std::nullopt;
}

bool SystemVerilogLiteral::unknown() const noexcept
{
    return form != Form::real && std::ranges::any_of(digits, unknown_digit);
}

std::uint64_t SystemVerilogLiteral::width() const
{
    if (size) {
        return *size;
    }
    if (form == Form::fill) {
        return 1U;
    }
    std::uint64_t needed { };
    if (base != 'd') {
        needed = std::uint64_t { digits.size() } * bits_per_digit(base);
    } else if (!unknown()) {
        const auto words = decimal_words(digits);
        if (!words.empty()) {
            needed = (words.size() - 1U) * 32U
                + static_cast<unsigned>(std::numeric_limits<std::uint32_t>::digits
                    - std::countl_zero(words.back()));
        }
        needed += is_signed ? 1U : 0U;
    }
    return std::max<std::uint64_t>(32U, needed);
}

std::uint64_t SystemVerilogLiteral::significant_width() const
{
    const auto held = base == 'd' ? decimal_words(digits).size() * 32U
                                  : digits.size() * bits_per_digit(base);
    return std::min<std::uint64_t>(width(), held + 1U);
}

std::string SystemVerilogLiteral::bits(const std::uint64_t width) const
{
    const bool filled = form == Form::fill || (base == 'd' && unknown());
    if (filled) {
        return std::string(width, digits.front());
    }
    const char pad = unknown_digit(digits.front()) ? digits.front() : '0';
    std::string result(width, pad);
    if (base == 'd') {
        const auto words = decimal_words(digits);
        for (std::uint64_t bit { }; bit < width && bit / 32U < words.size(); ++bit) {
            if (((words[bit / 32U] >> (bit % 32U)) & 1U) != 0U) {
                result[width - 1U - bit] = '1';
            }
        }
        return result;
    }
    const auto step = bits_per_digit(base);
    std::uint64_t bit { };
    for (auto digit = digits.rbegin(); digit != digits.rend() && bit < width; ++digit) {
        for (unsigned index { }; index < step && bit < width; ++index, ++bit) {
            result[width - 1U - bit] = unknown_digit(*digit) ? *digit
                : ((digit_value(*digit) >> index) & 1U) != 0U ? '1'
                                                               : '0';
        }
    }
    return result;
}

std::optional<std::int64_t> SystemVerilogLiteral::integer() const
{
    if (form == Form::real || unknown()) {
        return std::nullopt;
    }
    const auto all = bits(significant_width());
    const bool sign = is_signed && all.size() == width() && all.front() == '1';
    // Bits above the 64th only repeat the sign of a value in range.
    const auto kept = std::min<std::size_t>(all.size(), 64U);
    const auto above = std::string_view { all }.substr(0U, all.size() - kept);
    if (above.find(sign ? '0' : '1') != std::string_view::npos) {
        return std::nullopt;
    }
    std::uint64_t value { sign ? ~std::uint64_t { } : 0U };
    for (const char bit : std::string_view { all }.substr(all.size() - kept)) {
        value = (value << 1U) | (bit == '1' ? 1U : 0U);
    }
    const bool top = (value >> 63U) != 0U;
    if (negative) {
        // The least value's magnitude is no positive 64-bit value.
        const auto least = std::uint64_t { 1U } << 63U;
        if ((top && !sign && value != least) || (sign && value == least)) {
            return std::nullopt;
        }
        value = ~value + 1U;
    } else if (top != sign) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(value);
}

std::optional<std::uint64_t> SystemVerilogLiteral::word() const
{
    if (form == Form::real || unknown()) {
        return std::nullopt;
    }
    std::uint64_t value { };
    for (const char bit : bits(significant_width())) {
        if ((value >> 63U) != 0U) {
            return std::nullopt;
        }
        value = (value << 1U) | (bit == '1' ? 1U : 0U);
    }
    return value;
}

std::optional<double> SystemVerilogLiteral::real() const
{
    if (form != Form::real) {
        return std::nullopt;
    }
    double value { };
    const auto [end, error] = std::from_chars(digits.data(),
        digits.data() + digits.size(), value, std::chars_format::general);
    if (error != std::errc { } || end != digits.data() + digits.size()
        || !std::isfinite(value)) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

} // namespace fsim::support
