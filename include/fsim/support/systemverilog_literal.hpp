// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fsim::support {

/// Whether `text` is a based literal written signed: an `s` after the
/// apostrophe (`8'shf0`; IEEE 1800-2023 5.7.1).
[[nodiscard]] constexpr bool systemverilog_based_literal_signed(
    const std::string_view text) noexcept
{
    const auto quote = text.find('\'');
    return quote != std::string_view::npos && quote + 1U < text.size()
        && (text[quote + 1U] == 's' || text[quote + 1U] == 'S');
}

/// The widest literal whose bits are made; 5.7.1 asks for at least 2^16.
inline constexpr std::uint64_t maximum_systemverilog_literal_width
    = std::uint64_t { 1 } << 24U;

/// A number as SystemVerilog source writes it (IEEE 1800-2023 5.7).
struct SystemVerilogLiteral {
    enum class Form : std::uint8_t {
        decimal, ///< `659`: signed, unsized
        based, ///< `8'shF0`, `'o17`
        fill, ///< `'0`, `'1`, `'x`, `'z`: every bit of its context
        real, ///< `1.5`, `2e3` (5.7.2)
    };

    Form form { Form::decimal };
    /// The size constant; none for an unsized literal.
    std::optional<std::uint64_t> size;
    bool is_signed { };
    /// The sign a folded constant's text starts with; source writes it as an
    /// operator, which applies to the value.
    bool negative { };
    /// `b`, `o`, `d` or `h`.
    char base { 'd' };
    /// The digits in lower case without `_`, `?` as `z` (5.7.1); of a real
    /// literal its whole text.
    std::string digits;

    /// Whether a digit is x or z.
    [[nodiscard]] bool unknown() const noexcept;
    /// The bits the literal has where no context extends it: its size, else
    /// at least 32 and as many as its value needs, 1 for a fill.
    [[nodiscard]] std::uint64_t width() const;
    /// The least width that holds the digits and a leading zero, at most
    /// width(): bits above it only repeat that zero.
    [[nodiscard]] std::uint64_t significant_width() const;
    /// The digits' value in `width` bits, most significant first, of `0`,
    /// `1`, `x` and `z`: cut on the left, or extended with zeros or the
    /// leftmost x or z. A signed literal is not extended with its sign: ask
    /// for width() and extend the result. Not for a real literal.
    [[nodiscard]] std::string bits(std::uint64_t width) const;
    /// The value as a signed integer, read with the literal's width and
    /// sign; none with x or z digits or outside the 64-bit range.
    [[nodiscard]] std::optional<std::int64_t> integer() const;
    /// The value's bits as an unsigned number, whatever the sign; none with
    /// x or z digits or a 1 above the 64th bit.
    [[nodiscard]] std::optional<std::uint64_t> word() const;
    /// The nearest value of a real literal; none for others and when it is
    /// not finite.
    [[nodiscard]] std::optional<double> real() const;
};

/// The size constant before the apostrophe of a based literal, which 5.7.1
/// requires to be nonzero; none when it has none or no decimal number.
[[nodiscard]] std::optional<std::uint64_t> systemverilog_literal_size(
    std::string_view text);

/// The literal `text` spells, none when 5.7 does not allow it.
[[nodiscard]] std::optional<SystemVerilogLiteral> systemverilog_literal(
    std::string_view text);

} // namespace fsim::support
