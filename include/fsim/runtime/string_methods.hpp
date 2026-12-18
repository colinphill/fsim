// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/packed_value.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::runtime::simir {

enum class StringMethodOperator : std::uint8_t;
struct StringMethod;
struct SystemVerilogTimeFormat;
struct StringMethodResult {
    std::optional<std::uint32_t> integer;
    std::optional<std::uint64_t> scalar_bits;
    std::optional<std::string> string;
};

[[nodiscard]] std::uint32_t string_getc(
    std::string_view value, std::optional<std::int32_t> index);
[[nodiscard]] std::int32_t string_compare(
    std::string_view lhs, std::string_view rhs,
    bool case_insensitive);
/// The order of two strings of STD_ULOGIC characters by element position
/// (StringMethodOperator::vhdl_logic9_compare).
[[nodiscard]] std::int32_t string_compare_logic9(
    std::string_view lhs, std::string_view rhs);
/// The position of a STD_ULOGIC character (U X 0 1 Z W L H -: 0 .. 8);
/// any other byte orders after them, by its value.
[[nodiscard]] constexpr unsigned logic9_character_rank(const unsigned char byte) noexcept
{
    switch (byte) {
    case 'U': return 0U;
    case 'X': return 1U;
    case '0': return 2U;
    case '1': return 3U;
    case 'Z': return 4U;
    case 'W': return 5U;
    case 'L': return 6U;
    case 'H': return 7U;
    case '-': return 8U;
    default: return 16U + byte;
    }
}
[[nodiscard]] std::string string_change_case(
    std::string_view value, bool uppercase);
[[nodiscard]] std::string string_substr(
    std::string_view value,
    std::optional<std::int32_t> first,
    std::optional<std::int32_t> last);
void string_putc(
    std::string& value,
    std::optional<std::int32_t> index,
    std::optional<std::uint32_t> character);
[[nodiscard]] std::int32_t string_to_integer(
    std::string_view value, unsigned radix);
[[nodiscard]] std::string string_from_integer(
    std::int32_t value, unsigned radix);
// TO_HSTRING and TO_OSTRING (IEEE 1076-2019 16.7) of the STD_ULOGIC_VECTOR
// whose element characters are `elements`; a SIGNED value (sign_extend)
// extends to whole groups with its leftmost element.
[[nodiscard]] std::string vhdl_logic9_radix_string(
    std::string_view elements, bool hexadecimal, bool sign_extend = false);
[[nodiscard]] std::uint32_t checked_vhdl_textio_field_width(
    const PackedLogic4& value);
// The element representations in the string representation of a
// composite value (IEEE 1076-2019 5.7, 16.2.2): the comma-separated items
// of a parenthesized list, or each character of a character string as a
// character literal. Surrounding whitespace is ignored; nullopt when the
// text has no such form.
[[nodiscard]] std::optional<std::vector<std::string>>
vhdl_composite_value_elements(std::string_view text, bool character_string);
/// Whether a string method changes its source (putc and the *toa
/// methods, IEEE 1800-2023 6.16): only those need the string itself.
[[nodiscard]] bool string_method_changes_source(
    StringMethodOperator operation) noexcept;
/// A method that only reads its source (every other method).
[[nodiscard]] StringMethodResult execute_string_method(
    StringMethodOperator operation,
    std::string_view source,
    std::string_view argument,
    std::optional<std::int32_t> first,
    std::optional<std::int32_t> second,
    std::optional<std::uint64_t> first_bits = std::nullopt,
    std::uint64_t resolution_femtoseconds = 0U);
[[nodiscard]] StringMethodResult execute_string_method(
    StringMethodOperator operation,
    std::string& source,
    std::string_view argument,
    std::optional<std::int32_t> first,
    std::optional<std::int32_t> second,
    std::optional<std::uint64_t> first_bits = std::nullopt,
    // Nonzero for T'VALUE of TIME (vhdl_physical_value over a table of
    // femtosecond unit scales): the value is returned in simulation ticks of
    // this many femtoseconds, truncated toward zero (IEEE 1076-2019 5.2.4.2).
    std::uint64_t resolution_femtoseconds = 0U);
void execute_string_format(
    const StringMethod& operation,
    std::string& destination,
    const PackedLogic4& packed_value,
    std::string_view string_value,
    std::uint64_t tick,
    const SystemVerilogTimeFormat& time_format);

} // namespace fsim::runtime::simir
