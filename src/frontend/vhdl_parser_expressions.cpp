// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <bit>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <new>

namespace fsim::frontend {

void VhdlParser::note_vhdl_access_object(
    const std::string& name, const std::string& identity, const Type& type) {
  vhdl_object_classes_.insert_or_assign(identity, "variable");
  auto mark = std::string_view { type.spelling };
  if (const auto dot = mark.find_last_of('.'); dot != std::string_view::npos) {
    mark.remove_prefix(dot + 1U);
  }
  if (vhdl_access_type_names_.contains(vhdl_name(std::string { mark }))) {
    vhdl_access_object_names_.insert(name);
  } else {
    vhdl_access_object_names_.erase(name);
  }
  if (vhdl_protected_access_type_names_.contains(
          vhdl_name(std::string { mark }))) {
    vhdl_protected_access_object_names_.insert(name);
  } else {
    vhdl_protected_access_object_names_.erase(name);
  }
  if (const auto simple_mark = vhdl_name(std::string { mark });
      vhdl_reflection_type(simple_mark) && !vhdl_source_declares_type(simple_mark)) {
    vhdl_mirror_object_names_.insert(name);
  } else {
    vhdl_mirror_object_names_.erase(name);
  }
  // An object declared with a unit's name hides that unit within its
  // declarative region (IEEE 1076-2008 12.3).
  if (vhdl_physical_unit_names_.contains(identity)) {
    vhdl_unit_hiding_object_names_.insert(identity);
  }
}
namespace {

// The suffix `.all` of any prefix denotes the designated object (IEEE
// 1076-2008 8.3); any other suffix selects a record element.
Expression vhdl_selection_node(
    const std::string_view spelling, Expression prefix, const SourceSpan span)
{
    // The element suffix keeps its lexical form (15.4.3: a basic identifier
    // folded, an extended one as written), the identity typing selects the
    // element by (vhdl::RecordElement::symbol).
    auto name = support::canonical_vhdl_spelling(spelling);
    std::vector<Expression> operands;
    operands.push_back(std::move(prefix));
    if (name == "all") {
        return marked_expression(support::ExpressionMarker::vhdl_dereference,
            { }, std::move(operands), span);
    }
    return marked_expression(support::ExpressionMarker::vhdl_member,
        std::move(name), std::move(operands), span);
}

// A based real literal (IEEE 1076-2008 15.5.3): base # digits . digits #
// with an exponent of the base, as a decimal spelling.
std::optional<std::string> vhdl_based_real_decimal(const std::string_view spelling)
{
    {
        const auto first = spelling.find('#');
        if (first == std::string_view::npos) {
            return std::nullopt;
        }
        const auto second = spelling.find('#', first + 1U);
        if (second == std::string_view::npos) {
            return std::nullopt;
        }
        unsigned base { };
        for (const auto character : spelling.substr(0U, first)) {
            if (character == '_') {
                continue;
            }
            if (character < '0' || character > '9') {
                return std::nullopt;
            }
            base = base * 10U + static_cast<unsigned>(character - '0');
        }
        if (base < 2U || base > 16U) {
            return std::nullopt;
        }
        long double value { };
        long double scale { 1.0L };
        bool fraction { };
        bool digits { };
        for (const auto character : spelling.substr(first + 1U, second - first - 1U)) {
            if (character == '_') {
                continue;
            }
            if (character == '.') {
                if (fraction) {
                    return std::nullopt;
                }
                fraction = true;
                continue;
            }
            const auto lowered = static_cast<char>(
                std::tolower(static_cast<unsigned char>(character)));
            const unsigned digit = lowered >= '0' && lowered <= '9'
                ? static_cast<unsigned>(lowered - '0')
                : lowered >= 'a' && lowered <= 'f'
                ? static_cast<unsigned>(lowered - 'a') + 10U
                : 16U;
            if (digit >= base) {
                return std::nullopt;
            }
            digits = true;
            if (fraction) {
                scale /= static_cast<long double>(base);
                value += static_cast<long double>(digit) * scale;
            } else {
                value = value * static_cast<long double>(base)
                    + static_cast<long double>(digit);
            }
        }
        if (!digits || !fraction) {
            return std::nullopt;
        }
        auto rest = spelling.substr(second + 1U);
        if (!rest.empty()) {
            if (rest.front() != 'e' && rest.front() != 'E') {
                return std::nullopt;
            }
            rest.remove_prefix(1U);
            if (!rest.empty() && rest.front() == '+') {
                rest.remove_prefix(1U);
            }
            long long exponent { };
            const auto parsed = std::from_chars(rest.data(), rest.data() + rest.size(), exponent);
            if (rest.empty() || parsed.ec != std::errc { }
                || parsed.ptr != rest.data() + rest.size()) {
                return std::nullopt;
            }
            value *= std::pow(static_cast<long double>(base),
                static_cast<long double>(exponent));
        }
        std::array<char, 64> buffer { };
        const auto written = std::snprintf(buffer.data(), buffer.size(), "%.17Le", value);
        if (written <= 0 || static_cast<std::size_t>(written) >= buffer.size()) {
            return std::nullopt;
        }
        return std::string { buffer.data(), static_cast<std::size_t>(written) };
    }
}

std::optional<SystemVerilogDecimalLiteral> vhdl_real_payload(
    const std::string_view spelling)
{
    if (spelling.find('#') != std::string_view::npos) {
        const auto decimal = vhdl_based_real_decimal(spelling);
        return decimal ? vhdl_real_payload(*decimal) : std::nullopt;
    }
    std::string compact;
    compact.reserve(spelling.size());
    for (const auto character : spelling) {
        if (character != '_') {
            compact.push_back(character);
        }
    }
    const auto exponent_position = compact.find_first_of("eE");
    if (exponent_position != std::string::npos
        && compact.find_first_of("eE", exponent_position + 1U)
            != std::string::npos) {
        return std::nullopt;
    }
    const auto mantissa = std::string_view{compact}.substr(
        0, exponent_position);
    const auto point = mantissa.find('.');
    if (point == std::string_view::npos
        || point == 0U || point + 1U == mantissa.size()
        || mantissa.find('.', point + 1U) != std::string_view::npos) {
        return std::nullopt;
    }
    std::int64_t exponent{};
    if (exponent_position != std::string::npos) {
        auto text = std::string_view{compact}.substr(
            exponent_position + 1U);
        if (!text.empty() && text.front() == '+') {
            text.remove_prefix(1U);
        }
        const auto parsed = std::from_chars(
            text.data(), text.data() + text.size(), exponent);
        if (text.empty() || parsed.ec != std::errc{}
            || parsed.ptr != text.data() + text.size()) {
            return std::nullopt;
        }
    }
    const auto fractional_digits = mantissa.size() - point - 1U;
    if (fractional_digits
        > static_cast<std::size_t>(
            std::numeric_limits<std::int64_t>::max())
        || exponent < std::numeric_limits<std::int64_t>::min()
                + static_cast<std::int64_t>(fractional_digits)) {
        return std::nullopt;
    }
    exponent -= static_cast<std::int64_t>(fractional_digits);
    std::string digits;
    digits.reserve(mantissa.size() - 1U);
    digits.append(mantissa.substr(0, point));
    digits.append(mantissa.substr(point + 1U));
    const auto first = digits.find_first_not_of('0');
    if (first == std::string::npos) {
        return SystemVerilogDecimalLiteral{
            SystemVerilogDecimalLiteralKind::Real, "0", 0, {}};
    }
    digits.erase(0, first);
    while (digits.size() > 1U && digits.back() == '0') {
        if (exponent == std::numeric_limits<std::int64_t>::max()) {
            return std::nullopt;
        }
        digits.pop_back();
        ++exponent;
    }
    return SystemVerilogDecimalLiteral{
        SystemVerilogDecimalLiteralKind::Real,
        std::move(digits), exponent, {}};
}

} // namespace

std::optional<Expression> VhdlParser::parse_vhdl_bit_string_literal()
{
    std::size_t specifier_offset = 0;
    std::optional<std::size_t> explicit_width;
    if (at(TokenKind::Number) && at(TokenKind::Identifier, 1) && at(TokenKind::StringLiteral, 2)) {
        specifier_offset = 1;
    } else if (!at(TokenKind::Identifier) || !at(TokenKind::StringLiteral, 1)) {
        return std::nullopt;
    }

    const auto specifier = detail::ascii_lower(current(specifier_offset).text);
    if (specifier != "b" && specifier != "o" && specifier != "x" && specifier != "d" && specifier != "ub" && specifier != "uo" && specifier != "ux" && specifier != "sb" && specifier != "so" && specifier != "sx" && specifier != "ud" && specifier != "sd") {
        return std::nullopt;
    }

    const auto start = current();
    bool malformed = specifier == "ud" || specifier == "sd";
    bool representation_failure = false;
    if (specifier_offset != 0) {
        const auto width = detail::decimal_u64(advance().text);
        if (!width || *width > std::numeric_limits<std::size_t>::max() || *width > std::string { }.max_size() - 2U) {
            malformed = true;
            representation_failure = true;
            explicit_width = 0;
        } else {
            explicit_width = static_cast<std::size_t>(*width);
        }
    }
    const auto specifier_token = advance();
    const auto digits_token = advance();
    auto digits = std::string_view { digits_token.text };
    if (digits.size() >= 2 && digits.front() == '"' && digits.back() == '"') {
        digits.remove_prefix(1);
        digits.remove_suffix(1);
    }
    if (specifier_offset != 0 && start.span.end.offset != specifier_token.span.begin.offset) {
        malformed = true;
    }
    if (specifier_token.span.end.offset != digits_token.span.begin.offset) {
        malformed = true;
    }
    // Before VHDL-2008 a bit string literal has at least one digit
    // (IEEE 1076-1993 13.7).
    if (digits.empty() && vhdl_standard_ < VhdlStandard::Vhdl2008) {
        error(digits_token, "FSIM-VHDL-PARSE-298",
            "a VHDL bit string literal requires at least one digit before "
            "VHDL-2008");
    }
    std::string bits;
    try {
        std::size_t ring_start = 0;
        std::optional<char> discarded_character;
        bool discarded_uniform = true;
        const auto discard = [&](const char character) {
            if (!discarded_character) {
                discarded_character = character;
            } else if (*discarded_character != character) {
                discarded_uniform = false;
            }
        };
        const auto append_bit = [&](const char character) {
            if (!explicit_width) {
                bits.push_back(character);
                return;
            }
            if (*explicit_width == 0) {
                discard(character);
                return;
            }
            if (bits.size() < *explicit_width) {
                bits.push_back(character);
                return;
            }
            discard(bits[ring_start]);
            bits[ring_start] = character;
            ring_start = ring_start + 1U == *explicit_width ? 0U : ring_start + 1U;
        };
        const char base = specifier.back();
        const auto append_digit = [&](const char raw, const unsigned radix_width) {
            const auto character = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
            if (std::string_view { "UXZWLH-" }.find(character) != std::string_view::npos) {
                for (unsigned index = 0; index < radix_width; ++index) {
                    append_bit(character);
                }
                return;
            }
            const auto position = std::string_view { "0123456789ABCDEF" }.find(character);
            if (position == std::string_view::npos || position >= (std::size_t { 1 } << radix_width)) {
                // Any other graphic character stands for itself in each
                // position (IEEE 1076-2008 15.8, `UO"2C"` is "010CCC").
                if (!std::isgraph(static_cast<unsigned char>(raw))) {
                    malformed = true;
                    return;
                }
                for (unsigned index = 0; index < radix_width; ++index) {
                    append_bit(raw);
                }
                return;
            }
            for (unsigned shift = radix_width; shift != 0; --shift) {
                append_bit(((position >> (shift - 1)) & 1U) != 0 ? '1' : '0');
            }
        };
        bool previous_underscore = false;
        std::size_t value_character_count = 0;
        const auto consume_underscore = [&](const char raw) {
            if (raw != '_') {
                previous_underscore = false;
                ++value_character_count;
                return false;
            }
            if (previous_underscore || value_character_count == 0) {
                malformed = true;
            }
            previous_underscore = true;
            return true;
        };
        if (base == 'b') {
            for (const char raw : digits) {
                if (consume_underscore(raw)) {
                    continue;
                }
                const auto character = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
                if (std::string_view { "01UXZWLH-" }.find(character) == std::string_view::npos) {
                    malformed = true;
                } else {
                    append_bit(character);
                }
            }
        } else if (base == 'o' || base == 'x') {
            const auto radix_width = base == 'o' ? 3U : 4U;
            for (const char raw : digits) {
                if (consume_underscore(raw)) {
                    continue;
                }
                append_digit(raw, radix_width);
            }
        } else {
            constexpr std::array<std::uint32_t, 10> powers_of_ten {
                1U, 10U, 100U, 1'000U, 10'000U,
                100'000U, 1'000'000U, 10'000'000U, 100'000'000U, 1'000'000'000U
            };
            std::vector<std::uint32_t> limbs { 0U };
            std::uint32_t chunk = 0;
            unsigned chunk_digits = 0;
            const auto flush_chunk = [&]() {
                if (chunk_digits == 0) {
                    return;
                }
                const auto multiplier = powers_of_ten[chunk_digits];
                std::uint64_t carry = chunk;
                for (auto& limb : limbs) {
                    const auto expanded = static_cast<std::uint64_t>(limb) * multiplier + carry;
                    limb = static_cast<std::uint32_t>(expanded);
                    carry = expanded >> 32U;
                }
                if (carry != 0) {
                    limbs.push_back(static_cast<std::uint32_t>(carry));
                }
                chunk = 0;
                chunk_digits = 0;
            };
            for (const char raw : digits) {
                if (consume_underscore(raw)) {
                    continue;
                }
                if (!std::isdigit(static_cast<unsigned char>(raw))) {
                    malformed = true;
                    continue;
                }
                chunk = chunk * 10U + static_cast<std::uint32_t>(raw - '0');
                ++chunk_digits;
                if (chunk_digits == 9) {
                    flush_chunk();
                }
            }
            flush_chunk();
            while (limbs.size() > 1U && limbs.back() == 0U) {
                limbs.pop_back();
            }
            // An empty literal (`D""`) has no bits (IEEE 1076-2008 15.8).
            if (limbs.size() == 1U && limbs.front() == 0U) {
                if (value_character_count != 0) {
                    append_bit('0');
                }
            } else {
                const auto most_significant_bits = 32U - static_cast<unsigned>(std::countl_zero(limbs.back()));
                for (unsigned shift = most_significant_bits; shift != 0; --shift) {
                    append_bit(((limbs.back() >> (shift - 1U)) & 1U) != 0 ? '1' : '0');
                }
                for (auto limb = limbs.rbegin() + 1; limb != limbs.rend(); ++limb) {
                    for (unsigned shift = 32U; shift != 0; --shift) {
                        append_bit(((*limb >> (shift - 1U)) & 1U) != 0 ? '1' : '0');
                    }
                }
            }
        }
        if (previous_underscore) {
            malformed = true;
        }

        if (ring_start != 0) {
            std::rotate(bits.begin(),
                bits.begin() + static_cast<std::ptrdiff_t>(ring_start),
                bits.end());
        }
        if (discarded_character) {
            const char fill = specifier.front() == 's' && !bits.empty() ? bits.front() : '0';
            if (!discarded_uniform || *discarded_character != fill) {
                malformed = true;
            }
            if (specifier.front() == 's' && bits.empty()) {
                malformed = true;
            }
        }
        if (explicit_width && bits.size() < *explicit_width) {
            char extension = '0';
            if (specifier.front() == 's') {
                if (bits.empty()) {
                    malformed = true;
                } else {
                    extension = bits.front();
                }
            }
            bits.insert(bits.begin(), *explicit_width - bits.size(), extension);
        }
    } catch (const std::bad_alloc&) {
        std::string { }.swap(bits);
        malformed = true;
        representation_failure = true;
    } catch (const std::length_error&) {
        std::string { }.swap(bits);
        malformed = true;
        representation_failure = true;
    }
    if (malformed) {
        error(specifier_token, "FSIM-VHDL-PARSE-263",
            representation_failure
                ? "a VHDL bit-string literal cannot be materialized within the "
                  "host-addressable string representation"
                : "a VHDL bit-string literal requires adjacent B/O/X/D, "
                  "UB/UO/UX, or SB/SO/SX syntax, valid separated digits, and "
                  "lossless signed or unsigned adjustment");
    }
    return Expression { ExpressionKind::StringLiteral,
        "\"" + bits + "\"",
        { },
        cover(start.span, digits_token.span),
        { },
        { },
        { },
        bits };
}

// The selectors that may follow a function call or an attribute name,
// which are names themselves (IEEE 1076-2008 8.1): an index or slice, a
// record element, and a value attribute.
Expression VhdlParser::parse_vhdl_name_suffixes(
    Expression prefix, const SourceSpan& start)
{
    for (;;) {
        if (match(TokenKind::LeftParen)) {
            prefix = parse_index_or_slice_suffix(std::move(prefix), start,
                "')' after chained slice", "')' after chained index",
                "FSIM-VHDL-PARSE-033");
            continue;
        }
        if (at(TokenKind::Dot) && at(TokenKind::Identifier, 1)) {
            advance();
            const auto member = advance();
            prefix = vhdl_selection_node(member.text, std::move(prefix),
                cover(start, member.span));
            continue;
        }
        if (at(TokenKind::Apostrophe) && at(TokenKind::Identifier, 1)) {
            advance();
            const auto attribute = advance();
            const auto designator = detail::ascii_lower(attribute.text);
            // A prefix that is an attribute denoting a type or subtype
            // (16.2.2, 16.2.3: O'SUBTYPE, T'BASE, A'ELEMENT,
            // A'DESIGNATED_SUBTYPE).
            const bool type_prefix = prefix.kind == ExpressionKind::Call
                && (prefix.text == "'subtype" || prefix.text == "'base"
                    || prefix.text == "'element"
                    || prefix.text == "'designated_subtype");
            std::vector<Expression> operands { std::move(prefix) };
            // The predefined attributes with a parameter (16.2): an array
            // attribute's dimension, a value or position function of a type
            // or subtype prefix (`O'SUBTYPE'IMAGE(x)`, 16.2.2; of an object
            // prefix, 2019, they have none), a signal attribute's time
            // (16.2.4). A parenthesis after any other attribute indexes or
            // slices its value (8.1).
            const bool value_function = designator == "image"
                || designator == "value" || designator == "pos"
                || designator == "val" || designator == "succ"
                || designator == "pred" || designator == "leftof"
                || designator == "rightof";
            const bool parameter = designator == "left"
                || designator == "right" || designator == "high"
                || designator == "low" || designator == "length"
                || designator == "range" || designator == "reverse_range"
                || designator == "ascending" || designator == "delayed"
                || designator == "stable" || designator == "quiet"
                || (value_function && type_prefix);
            if (parameter && match(TokenKind::LeftParen)) {
                operands.push_back(parse_expression());
                expect(TokenKind::RightParen, "')' after attribute argument",
                    "FSIM-VHDL-PARSE-120");
            }
            prefix = Expression { ExpressionKind::Call, "'" + designator,
                std::move(operands), cover(start, previous().span) };
            continue;
        }
        return prefix;
    }
}

Expression VhdlParser::parse_index_or_slice_suffix(Expression prefix,
    const SourceSpan& start, const std::string_view slice_close,
    const std::string_view index_close, const std::string_view code,
    const bool index_list)
{
    auto first = parse_expression();
    if (match_keyword("downto", true) || match_keyword("to", true)) {
        const auto direction = previous();
        auto last = parse_expression();
        expect(TokenKind::RightParen, slice_close,
            std::string { code });
        return Expression { ExpressionKind::Slice,
            detail::ascii_lower(direction.text),
            { std::move(prefix), std::move(first), std::move(last) },
            cover(start, previous().span) };
    }
    std::vector<Expression> operands;
    operands.push_back(std::move(prefix));
    operands.push_back(std::move(first));
    while (index_list && match(TokenKind::Comma)) {
        operands.push_back(parse_expression());
    }
    expect(TokenKind::RightParen, index_close,
        std::string { code });
    return Expression { ExpressionKind::Index, "index",
        std::move(operands), cover(start, previous().span) };
}

Expression VhdlParser::parse_expression(
    int minimum_precedence, bool allow_conditional)
{
    Expression left = parse_unary();
    // IEEE 1076-2008 9.1: a relation has at most one relational operator and
    // a shift expression one shift operator; a sequence of logical operators
    // repeats one AND, OR, XOR or XNOR, and NAND or NOR takes two relations.
    using Op = support::VhdlOperator;
    Op previous_logical { Op::none };
    bool previous_relational { };
    bool previous_shift { };
    for (;;) {
        const auto operation = binary_operation();
        if (!operation || operation->precedence < minimum_precedence) {
            break;
        }
        if (operation->precedence == 1) {
            if (previous_logical != Op::none
                && (operation->op != previous_logical
                    || operation->op == Op::nand || operation->op == Op::nor)) {
                error(current(), "FSIM-VHDL-PARSE-301",
                    "VHDL logical operators of different kinds, or a repeated NAND "
                    "or NOR, require parentheses");
            }
            previous_logical = operation->op;
        } else if (operation->precedence == 3) {
            if (previous_relational) {
                error(current(), "FSIM-VHDL-PARSE-301",
                    "a VHDL relation has at most one relational operator");
            }
            previous_relational = true;
        } else if (operation->precedence == 4) {
            if (previous_shift) {
                error(current(), "FSIM-VHDL-PARSE-301",
                    "a VHDL shift expression has at most one shift operator");
            }
            previous_shift = true;
        }
        const auto operator_token = advance();
        for (std::size_t index = 1; index < operation->token_count; ++index) {
            advance();
        }
        const std::string symbol {
            support::vhdl_operator_text(operation->op) };
        const auto first_year
            = support::vhdl_operator_first_year(operation->op, false);
        if (first_year == 1993U) {
            require_vhdl_standard(
                operator_token, VhdlStandard::Vhdl1993,
                "the '" + symbol + "' operator",
                "select VHDL-1993 or replace it with an explicitly declared "
                "VHDL-1987 subprogram");
        } else if (first_year == 2008U) {
            require_vhdl_standard(
                operator_token, VhdlStandard::Vhdl2008,
                "the '" + symbol + "' matching operator",
                "select VHDL-2008 or use an ordinary equality operator");
        }
        if (operation->op == Op::power && (at(TokenKind::Plus) || at(TokenKind::Minus))) {
            error(current(), "FSIM-VHDL-PARSE-114",
                "a signed VHDL exponent must be parenthesized");
        }
        // A sign begins only a simple expression (IEEE 1076-2008 9.1), so
        // the right operand of an adding or multiplying operator is unsigned.
        if ((operation->precedence == 5 || operation->precedence == 6)
            && (at(TokenKind::Plus) || at(TokenKind::Minus))) {
            error(current(), "FSIM-VHDL-PARSE-297",
                "a signed operand of a VHDL adding or multiplying operator "
                "must be parenthesized");
        }
        Expression right = parse_expression(
            operation->precedence + 1, allow_conditional);
        const auto combined_span = cover(left.span, right.span);
        left = vhdl_operator_node(ExpressionKind::Binary, operation->op,
            { std::move(left), std::move(right) }, combined_span);
        (void)operator_token;
        if (operation->op == Op::power && at(TokenKind::Power)) {
            error(current(), "FSIM-VHDL-PARSE-114",
                "chained VHDL exponentiation requires parentheses");
        }
    }
    if (minimum_precedence == 0 && allow_conditional
        && match_keyword("when", true)) {
        require_vhdl_standard(
            previous(), VhdlStandard::Vhdl2019, "a conditional expression",
            "select VHDL-2019 or rewrite it as a conditional statement");
        const auto begin_span = left.span;
        auto condition = parse_expression();
        expect_keyword("else", true, "FSIM-VHDL-PARSE-115");
        auto when_false = parse_expression();
        const auto span = cover(begin_span, when_false.span);
        left = Expression {
            ExpressionKind::Conditional,
            "when",
            { std::move(condition),
                std::move(left),
                std::move(when_false) },
            span
        };
    }
    return left;
}

std::optional<VhdlParser::BinaryOperation>
VhdlParser::binary_operation() const
{
    // The operator token(s) at the current position (15.3 delimiters, 15.10
    // reserved words) and the operator they spell (9.2); the precedence of
    // its class (9.1).
    using Op = support::VhdlOperator;
    const auto binary = [](const Op op, const std::size_t token_count = 1U) {
        return BinaryOperation { support::vhdl_operator_precedence(op), op,
            token_count };
    };
    // VHDL gives every logical operator one precedence; an expression does
    // not mix them without parentheses (IEEE 1076-2008 9.1).
    static constexpr std::array<std::pair<std::string_view, Op>, 12> words {
        std::pair { std::string_view { "and" }, Op::and_ },
        std::pair { std::string_view { "or" }, Op::or_ },
        std::pair { std::string_view { "nand" }, Op::nand },
        std::pair { std::string_view { "nor" }, Op::nor },
        std::pair { std::string_view { "xor" }, Op::xor_ },
        std::pair { std::string_view { "xnor" }, Op::xnor },
        std::pair { std::string_view { "sll" }, Op::sll },
        std::pair { std::string_view { "srl" }, Op::srl },
        std::pair { std::string_view { "sla" }, Op::sla },
        std::pair { std::string_view { "sra" }, Op::sra },
        std::pair { std::string_view { "rol" }, Op::rol },
        std::pair { std::string_view { "ror" }, Op::ror },
    };
    for (const auto& [word, op] : words) {
        if (keyword(word, 0, true)) {
            return binary(op);
        }
    }
    if (keyword("mod", 0, true)) {
        return binary(Op::mod);
    }
    if (keyword("rem", 0, true)) {
        return binary(Op::rem);
    }
    const auto relational = [&](const std::size_t offset) -> Op {
        if (at(TokenKind::Assign, offset)) {
            return Op::eq;
        }
        if (at(TokenKind::NotEqual, offset) && current(offset).text == "/=") {
            return Op::ne;
        }
        if (at(TokenKind::Less, offset)) {
            return Op::lt;
        }
        if (at(TokenKind::LessEqual, offset)) {
            return Op::le;
        }
        if (at(TokenKind::Greater, offset)) {
            return Op::gt;
        }
        if (at(TokenKind::GreaterEqual, offset)) {
            return Op::ge;
        }
        return Op::none;
    };
    if (const auto op = relational(0); op != Op::none) {
        return binary(op);
    }
    // The matching relational operators (IEEE 1076-2008 9.2.3): `?`
    // followed by the delimiter of the ordinary one.
    if (at(TokenKind::Question)) {
        static constexpr std::array<Op, 6> matching {
            Op::match_eq, Op::match_ne, Op::match_lt, Op::match_le,
            Op::match_gt, Op::match_ge,
        };
        if (const auto op = relational(1); op != Op::none) {
            return binary(matching[static_cast<std::size_t>(op)
                              - static_cast<std::size_t>(Op::eq)],
                2U);
        }
    }
    if (at(TokenKind::Ampersand)) {
        return binary(Op::concat);
    }
    if (at(TokenKind::Plus)) {
        return binary(Op::plus);
    }
    if (at(TokenKind::Minus)) {
        return binary(Op::minus);
    }
    if (at(TokenKind::Star)) {
        return binary(Op::times);
    }
    if (at(TokenKind::Slash)) {
        return binary(Op::divide);
    }
    if (at(TokenKind::Power)) {
        return binary(Op::power);
    }
    return std::nullopt;
}

Expression VhdlParser::parse_unary()
{
    using Op = support::VhdlOperator;
    if (at(TokenKind::Plus) || at(TokenKind::Minus)) {
        const auto op = at(TokenKind::Plus) ? Op::plus : Op::minus;
        const auto operation = advance();
        if (at(TokenKind::Plus) || at(TokenKind::Minus)) {
            error(current(), "FSIM-VHDL-PARSE-297",
                "a signed operand of a VHDL sign must be parenthesized");
        }
        Expression operand = parse_expression(6);
        const auto span = cover(operation.span, operand.span);
        return vhdl_operator_node(ExpressionKind::Unary, op,
            { std::move(operand) }, span);
    }
    if (keyword("not", 0, true) || keyword("abs", 0, true)) {
        const auto op = keyword("not", 0, true) ? Op::not_ : Op::abs;
        const auto operation = advance();
        if (at(TokenKind::Plus) || at(TokenKind::Minus)) {
            error(current(), "FSIM-VHDL-PARSE-297",
                "a signed operand of a VHDL '"
                    + std::string { support::vhdl_operator_text(op) }
                    + "' operator must be parenthesized");
        }
        Expression operand = parse_unary();
        const auto span = cover(operation.span, operand.span);
        return vhdl_operator_node(ExpressionKind::Unary, op,
            { std::move(operand) }, span);
    }
    // The unary logical (reduction) operators (IEEE 1076-2008 9.2.2).
    static constexpr std::array<std::pair<std::string_view, Op>, 6> logical {
        std::pair { std::string_view { "and" }, Op::and_ },
        std::pair { std::string_view { "or" }, Op::or_ },
        std::pair { std::string_view { "nand" }, Op::nand },
        std::pair { std::string_view { "nor" }, Op::nor },
        std::pair { std::string_view { "xor" }, Op::xor_ },
        std::pair { std::string_view { "xnor" }, Op::xnor },
    };
    for (const auto& [word, op] : logical) {
        if (!keyword(word, 0, true)) {
            continue;
        }
        const auto operation = advance();
        require_vhdl_standard(
            operation, VhdlStandard::Vhdl2008,
            "the unary '" + std::string { support::vhdl_operator_text(op) }
                + "' reduction operator",
            "select VHDL-2008 or call an explicit reduction function");
        Expression operand = parse_unary();
        const auto span = cover(operation.span, operand.span);
        return vhdl_operator_node(ExpressionKind::Unary, op,
            { std::move(operand) }, span);
    }
    if (at(TokenKind::Question) && at(TokenKind::Question, 1)) {
        const auto operation = advance();
        advance();
        require_vhdl_standard(
            operation, VhdlStandard::Vhdl2008,
            "the unary '"
            "??"
            "' condition operator",
            "select VHDL-2008 or compare the operand explicitly");
        Expression operand = parse_unary();
        const auto span = cover(operation.span, operand.span);
        return vhdl_operator_node(ExpressionKind::Unary, Op::condition,
            { std::move(operand) }, span);
    }
    auto primary = parse_primary();
    // An attribute name's prefix may be any name: an indexed or selected
    // name, a dereference, or another attribute (IEEE 1076-2008 8.6).
    // A qualified expression or an aggregate is not a name, so it cannot be
    // an attribute prefix (8.6).
    while (at(TokenKind::Apostrophe) && at(TokenKind::Identifier, 1)
        && ((primary.kind == ExpressionKind::Call
                && primary.marker
                    != support::ExpressionMarker::vhdl_qualified)
            || primary.kind == ExpressionKind::Index
            || primary.kind == ExpressionKind::Slice)) {
        advance();
        const auto attribute = advance();
        std::vector<Expression> operands;
        operands.push_back(std::move(primary));
        if (match(TokenKind::LeftParen)) {
            operands.push_back(parse_expression());
            expect(TokenKind::RightParen, "')' after attribute argument",
                "FSIM-VHDL-PARSE-120");
        }
        const auto span = cover(operands.front().span, previous().span);
        primary = Expression { ExpressionKind::Call,
            "'" + vhdl_name(attribute.text), std::move(operands), span };
    }
    return primary;
}

Expression VhdlParser::parse_primary()
{
    // A function call whose name is an operator symbol, optionally selected
    // ("and"(a, b), STD.STANDARD."<"(a, b)), is the operator applied to its
    // actuals (IEEE 1076-2008 4.5.2, 9.3.4): overload resolution is that of
    // the operator.
    {
        std::size_t lookahead { };
        while (at(TokenKind::Identifier, lookahead)
            && at(TokenKind::Dot, lookahead + 1U)) {
            lookahead += 2U;
        }
        const auto symbol = at(TokenKind::StringLiteral, lookahead)
                && at(TokenKind::LeftParen, lookahead + 1U)
            ? detail::ascii_lower(
                  string_literal_text(current(lookahead)))
            : std::string { };
        // The operator symbol (4.2: a string literal that is one of the
        // operators of 9.2) is the designator; its operator, assigned here
        // once, decides the call's form.
        const auto op = support::vhdl_operator_of_symbol(symbol);
        if (op != support::VhdlOperator::none) {
            const auto start = current();
            std::optional<std::string> selected_operator_prefix;
            if (lookahead != 0U) {
                std::string prefix;
                for (std::size_t index { }; index < lookahead; index += 2U) {
                    if (!prefix.empty()) {
                        prefix.push_back('.');
                    }
                    prefix += current(index).text;
                }
                selected_operator_prefix = std::move(prefix);
            }
            for (std::size_t index { }; index <= lookahead; ++index) {
                advance();
            }
            expect(TokenKind::LeftParen, "'(' after operator symbol",
                "FSIM-VHDL-PARSE-034");
            std::vector<Expression> actuals;
            do {
                if (at(TokenKind::Identifier) && at(TokenKind::Arrow, 1)) {
                    advance();
                    advance();
                }
                actuals.push_back(parse_expression());
            } while (match(TokenKind::Comma));
            expect(TokenKind::RightParen,
                "')' after operator symbol actuals", "FSIM-VHDL-PARSE-034");
            const auto span = cover(start.span, previous().span);
            if (actuals.size() == 2U && support::has_binary_form(op)) {
                auto expression = vhdl_operator_node(ExpressionKind::Binary,
                    op, std::move(actuals), span);
                expression.selected_operator_prefix
                    = std::move(selected_operator_prefix);
                expression.vhdl_operator_symbol_call = true;
                return parse_vhdl_name_suffixes(
                    std::move(expression), start.span);
            }
            if (actuals.size() == 1U && support::has_unary_form(op)) {
                auto expression = vhdl_operator_node(ExpressionKind::Unary,
                    op, std::move(actuals), span);
                expression.selected_operator_prefix
                    = std::move(selected_operator_prefix);
                expression.vhdl_operator_symbol_call = true;
                return parse_vhdl_name_suffixes(
                    std::move(expression), start.span);
            }
            error(start, "FSIM-VHDL-PARSE-300",
                "an operator symbol function call requires the operator's "
                "number of actuals");
            return vhdl_operator_node(ExpressionKind::Unary, op,
                std::move(actuals), span);
        }
    }
    if (match_keyword("new", true)) {
        const auto allocator = previous();
        const auto subtype_start = current();
        const auto subtype_first = index_;
        auto allocated_type = parse_vhdl_type(true, true);
        // IEEE 1076-2019 9.3.5, 9.3.7: the allocator `new
        // qualified_expression` names a type mark (a simple, expanded or
        // attribute name: identifiers joined by '.' or an apostrophe), never
        // a subtype indication with a constraint or a resolution
        // indication; after one of those the allocator is `new
        // subtype_indication` and ends before the apostrophe.
        bool type_mark_only = index_ > subtype_first
            && tokens_[subtype_first].kind == TokenKind::Identifier;
        for (auto at = subtype_first + 1U; type_mark_only && at < index_;
             at += 2U) {
            type_mark_only = at + 1U < index_
                && (tokens_[at].kind == TokenKind::Dot
                    || tokens_[at].kind == TokenKind::Apostrophe)
                && tokens_[at + 1U].kind == TokenKind::Identifier;
        }
        Expression subtype { ExpressionKind::Identifier, { }, { },
            cover(subtype_start.span, previous().span) };
        subtype.marker = support::ExpressionMarker::vhdl_subtype;
        subtype.marker_argument = allocated_type.spelling;
        const auto append_constraint =
            [&](const DiscreteRangeExpression& constraint) {
                subtype.operands.push_back(
                    Expression { ExpressionKind::Binary,
                        constraint.descending ? "downto" : "to",
                        { constraint.left, constraint.right },
                        constraint.span });
            };
        if (allocated_type.discrete_range_expression) {
            append_constraint(*allocated_type.discrete_range_expression);
        }
        for (const auto& constraint : allocated_type.vhdl_array_constraints) {
            append_constraint(constraint);
        }
        // The element constraint of an array of unconstrained arrays (UVVM
        // avalon_st_vvc: `new t_slv_array(0 to n-1)(w-1 downto 0)`,
        // 5.3.2.2): one node after the index ranges, its ranges as operands.
        for (const auto& element : allocated_type.vhdl_element_constraints) {
            // The array's own element: one unnamed step (a record
            // element's constraint names its element).
            if (element.path.size() != 1U || !element.path.front().empty()
                || element.ranges.empty()) {
                continue;
            }
            std::vector<Expression> ranges;
            for (const auto& range : element.ranges) {
                ranges.push_back(Expression { ExpressionKind::Binary,
                    range.descending ? "downto" : "to",
                    { range.left, range.right }, range.span });
            }
            const auto span = cover(ranges.front().span, ranges.back().span);
            subtype.operands.push_back(marked_expression(
                support::ExpressionMarker::vhdl_element_constraint, { },
                std::move(ranges), span));
        }
        std::vector<Expression> operands { std::move(subtype) };
        auto operation = support::ExpressionMarker::vhdl_new;
        if (type_mark_only && match(TokenKind::Apostrophe)) {
            operation = support::ExpressionMarker::vhdl_new_qualified;
            operands.push_back(parse_primary());
        }
        return marked_expression(operation, { }, std::move(operands),
            cover(allocator.span, previous().span));
    }
    if (match_keyword("null", true)) {
        const auto token = previous();
        return marked_expression(support::ExpressionMarker::vhdl_null, { },
            { }, token.span);
    }
    if (keyword("true", 0, true) || keyword("false", 0, true)) {
        const auto token = advance();
        return Expression {
            ExpressionKind::BooleanLiteral, vhdl_name(token.text), { }, token.span
        };
    }
    if (auto bit_string = parse_vhdl_bit_string_literal()) {
        return std::move(*bit_string);
    }
    if (at(TokenKind::Number)) {
        const auto token = advance();
        // The base of a based literal is 2 to 16 (IEEE 1076-2008 15.5.3).
        if (const auto hash = token.text.find('#'); hash != std::string::npos) {
            std::string base;
            for (const auto character : token.text.substr(0U, hash)) {
                if (character != '_') {
                    base.push_back(character);
                }
            }
            const auto value = detail::decimal_u64(base);
            if (!value || *value < 2U || *value > 16U) {
                error(token, "FSIM-VHDL-PARSE-299",
                    "the base of a VHDL based literal must be 2 to 16");
            }
        }
        Expression literal {
            ExpressionKind::IntegerLiteral, token.text, { }, token.span
        };
        if (token.text.find('.') != std::string::npos) {
            literal.systemverilog_decimal_literal =
                vhdl_real_payload(token.text);
            if (!literal.systemverilog_decimal_literal) {
                error(token, "FSIM-VHDL-PARSE-296",
                    "malformed or unsupported VHDL real literal '"
                        + token.text + "'");
            } else {
                literal.systemverilog_scalar_kind =
                    SystemVerilogScalarKind::Real;
                if (token.text.find('#') != std::string::npos) {
                    literal.text = vhdl_based_real_decimal(token.text).value_or(literal.text);
                }
            }
        }
        static constexpr std::array<std::string_view, 34>
            physical_literal_terminators {
                "after", "begin", "case", "downto", "else",
                "elsif", "end", "exit", "for", "generate",
                "if", "in", "inertial", "is", "loop",
                "next", "of", "on", "open", "others",
                "range", "reject", "report", "return", "select",
                "severity", "then", "to", "transport", "unaffected",
                "units", "until", "wait", "when"
            };
        if (at(TokenKind::Identifier) && !binary_operation() && std::ranges::find(physical_literal_terminators, vhdl_name(current().text)) == physical_literal_terminators.end()) {
            const auto unit = advance();
            // The unit by identity (15.4: `u` and `\u\` are different
            // units; F-K-V162). A unit name is a name (5.2.4.1, 8.1): an
            // expanded name `5 work.p.cm` keeps its written spelling for
            // typing to resolve (8.3); the argument is its last part.
            auto argument = vhdl_identity_key(unit);
            auto end = unit.span;
            std::optional<std::string> selected;
            while (at(TokenKind::Dot) && at(TokenKind::Identifier, 1)) {
                advance();
                const auto part = advance();
                if (!selected) {
                    selected = std::string { unit.text };
                }
                *selected += '.';
                *selected += part.text;
                argument = vhdl_identity_key(part);
                end = part.span;
            }
            auto physical = marked_expression(
                support::ExpressionMarker::vhdl_physical, std::move(argument),
                { std::move(literal) }, cover(token.span, end));
            physical.vhdl_selected_name_spelling = std::move(selected);
            return physical;
        }
        return literal;
    }
    if (at(TokenKind::CharacterLiteral)) {
        const auto token = advance();
        return Expression { ExpressionKind::LogicLiteral, token.text, { }, token.span };
    }
    if (at(TokenKind::StringLiteral)) {
        const auto token = advance();
        // An expanded name whose prefix is an operator symbol names a
        // declaration of that operator function (`"+".d`, IEEE 1076-2008
        // 8.3).
        if (at(TokenKind::Dot) && at(TokenKind::Identifier, 1)) {
            advance();
            const auto part = advance();
            // Operator functions are declared under their symbol without
            // quotes.
            auto text = string_literal_text(token);
            std::ranges::transform(text, text.begin(),
                [](const unsigned char character) {
                    return static_cast<char>(std::tolower(character));
                });
            return Expression { ExpressionKind::Identifier,
                text + "." + vhdl_name(part.text), { },
                cover(token.span, part.span) };
        }
        return Expression {
            ExpressionKind::StringLiteral, token.text, { }, token.span, { }, { }, { },
            string_literal_text(token)
        };
    }
    if (match(TokenKind::ShiftLeft)) {
        const auto start = previous();
        require_vhdl_standard(
            start, VhdlStandard::Vhdl2008, "an external name",
            "select VHDL-2008 or pass the object through an ordinary interface");
        // A signal or constant of another design entity or block (IEEE
        // 1076-2008 8.7); an elaborated constant is read through its static
        // value.
        if (!match_keyword("signal", true)
            && !match_keyword("constant", true)) {
            error(current(), "FSIM-VHDL-PARSE-276",
                "bounded external names require the signal or constant "
                "object class");
            if (at(TokenKind::Identifier)) {
                advance();
            }
        }

        // An absolute pathname starts with `.`, a relative one may go up
        // with `^.`; a generate statement label takes its literal index
        // (IEEE 1076-2008 8.7).
        std::string target;
        // The pathname as components for analysis (gate BE H6): an empty
        // name marks an absolute pathname, each `^` one level up, then the
        // pathname elements, each with its generate index (an integer
        // literal, or an Invalid placeholder for the next index operand).
        support::RareVector<NameComponent> components;
        if (match(TokenKind::Dot)) {
            target = ".";
            components.push_back({ std::string { }, false, { } });
        }
        while (at(TokenKind::Caret) && at(TokenKind::Dot, 1U)) {
            advance();
            advance();
            target += "^.";
            components.push_back({ std::string { "^" }, false, { } });
        }
        const auto first = expect_identifier("external signal path");
        // A generate index that is not a literal (`g(N)`) is a globally
        // static expression; the path keeps a `(#k)` placeholder for the
        // k-th index expression, evaluated at elaboration.
        std::vector<Expression> path_indices;
        const auto path_element = [&](const Token& part) {
            target += vhdl_name(part.text);
            NameComponent component { vhdl_name(part.text), false, { } };
            if (at(TokenKind::LeftParen) && at(TokenKind::Number, 1U)
                && at(TokenKind::RightParen, 2U)) {
                advance();
                const auto literal = advance();
                target += "(" + literal.text + ")";
                component.indices.push_back(Expression {
                    ExpressionKind::IntegerLiteral, literal.text, { },
                    literal.span });
                advance();
            } else if (at(TokenKind::LeftParen)) {
                advance();
                target += "(#" + std::to_string(path_indices.size()) + ")";
                path_indices.push_back(parse_expression(0, false));
                // A placeholder: the index is the path node's next operand.
                component.indices.push_back(Expression {
                    ExpressionKind::Invalid, { }, { },
                    path_indices.back().span });
                expect(TokenKind::RightParen,
                    "')' after external path generate index",
                    "FSIM-VHDL-PARSE-277");
            }
            components.push_back(std::move(component));
        };
        path_element(first);
        while (match(TokenKind::Dot)) {
            const auto part = expect_identifier("external signal path element");
            target += '.';
            path_element(part);
        }
        if (at(TokenKind::LeftParen) || at(TokenKind::Caret)) {
            error(current(), "FSIM-VHDL-PARSE-277",
                "bounded external signal names support local or absolute "
                "dot-separated paths");
        }
        expect(TokenKind::Colon, "':' before external-name subtype indication",
            "FSIM-VHDL-PARSE-278");
        const auto external_type = parse_vhdl_type(true, true);
        expect(TokenKind::ShiftRight, "'>>' after external signal name",
            "FSIM-VHDL-PARSE-279");
        Expression subtype {
            ExpressionKind::Identifier,
            { },
            { },
            cover(first.span, previous().span)
        };
        subtype.marker = support::ExpressionMarker::vhdl_subtype;
        subtype.marker_argument = external_type.spelling;
        // Only a written constraint fixes the width; a bare unconstrained
        // mark takes the shape of the object denoted.
        subtype.call_result_width
            = external_type.packed_range || external_type.packed_range_expression
            ? external_type.width().value_or(0)
            : 0U;
        subtype.call_result_domain = external_type.domain;
        subtype.call_result_signed = external_type.is_signed;
        subtype.nominal_type = external_type.nominal_type;
        subtype.builtin_nominal = external_type.builtin_nominal;
        // The path names the object through the design hierarchy (8.7),
        // resolved at elaboration: it is no name resolved by visibility.
        Expression path { ExpressionKind::Identifier, target,
            std::move(path_indices), first.span };
        path.vhdl_not_a_name = true;
        path.name_components = std::move(components);
        auto external = marked_expression(
            support::ExpressionMarker::vhdl_external, { },
            { std::move(path), std::move(subtype) },
            cover(start.span, previous().span));
        // An external name is a name; an element or record element of the
        // object it denotes is selected by suffix (IEEE 1076-2008 8.3, 8.7).
        if ((at(TokenKind::Dot) && at(TokenKind::Identifier, 1))
            || at(TokenKind::LeftParen)) {
            return parse_vhdl_name_suffixes(std::move(external), start.span);
        }
        return external;
    }
    if (match_keyword("case", true)) {
        const auto start = previous();
        require_vhdl_standard(
            start, VhdlStandard::Vhdl2008, "a case expression",
            "select VHDL-2008 or rewrite it as a case statement");
        const auto selector = parse_expression(0, false);
        expect_keyword("is", true, "FSIM-VHDL-PARSE-270");

        struct CaseExpressionAlternative {
            std::vector<Expression> choices;
            Expression value;
        };
        std::vector<CaseExpressionAlternative> alternatives;
        std::optional<Expression> default_value;
        bool saw_true = false;
        bool saw_false = false;
        do {
            expect_keyword("when", true, "FSIM-VHDL-PARSE-271");
            std::vector<Expression> choices;
            bool others = false;
            do {
                if (match_keyword("others", true)) {
                    others = true;
                    choices.push_back(Expression { ExpressionKind::Identifier,
                        "others", { }, previous().span });
                    choices.back().marker
                        = support::ExpressionMarker::vhdl_others_choice;
                } else {
                    auto choice = parse_expression(0, false);
                    if (match_keyword("to", true)
                        || match_keyword("downto", true)) {
                        const auto direction = previous();
                        auto right = parse_expression(0, false);
                        const auto span = cover(choice.span, right.span);
                        choice = Expression {
                            ExpressionKind::Binary,
                            detail::ascii_lower(direction.text),
                            { std::move(choice), std::move(right) },
                            span
                        };
                    }
                    if (choice.kind == ExpressionKind::BooleanLiteral) {
                        saw_true = saw_true || choice.text == "true";
                        saw_false = saw_false || choice.text == "false";
                    }
                    choices.push_back(std::move(choice));
                }
            } while (match(TokenKind::Pipe));
            if (others && choices.size() != 1) {
                error(previous(), "FSIM-VHDL-PARSE-272",
                    "others must be the only choice in a case-expression "
                    "alternative");
            }
            expect(TokenKind::Arrow, "'=>' after case-expression choices",
                "FSIM-VHDL-PARSE-273");
            auto value = parse_expression();
            if (others) {
                if (default_value) {
                    error(previous(), "FSIM-VHDL-PARSE-274",
                        "a case expression has more than one others alternative");
                }
                default_value = std::move(value);
            } else {
                alternatives.push_back(
                    CaseExpressionAlternative { std::move(choices), std::move(value) });
            }
            if (!match(TokenKind::Comma)) {
                break;
            }
            if (default_value) {
                error(previous(), "FSIM-VHDL-PARSE-274",
                    "the others case-expression alternative must be last");
            }
        } while (!at_end() && keyword("when", 0, true));

        if (!default_value) {
            if (!(saw_true && saw_false) || alternatives.empty()) {
                error(start, "FSIM-VHDL-PARSE-275",
                    "a bounded case expression requires a final others "
                    "alternative unless Boolean choices are exhaustive");
            }
            if (alternatives.empty()) {
                return Expression {
                    ExpressionKind::Invalid, "case", { }, start.span
                };
            }
            default_value = std::move(alternatives.back().value);
            alternatives.pop_back();
        }

        const auto choice_condition =
            [&](const Expression& choice) {
                if (choice.kind == ExpressionKind::Binary
                    && choice.operands.size() == 2
                    && (choice.text == "to"
                        || choice.text == "downto")) {
                    const bool ascending = choice.text == "to";
                    using Op = support::VhdlOperator;
                    auto lower = vhdl_operator_node(ExpressionKind::Binary,
                        ascending ? Op::ge : Op::le,
                        { selector, choice.operands[0] },
                        cover(selector.span, choice.operands[0].span));
                    auto upper = vhdl_operator_node(ExpressionKind::Binary,
                        ascending ? Op::le : Op::ge,
                        { selector, choice.operands[1] },
                        cover(selector.span, choice.operands[1].span));
                    const auto span = cover(lower.span, upper.span);
                    return vhdl_operator_node(ExpressionKind::Binary,
                        Op::and_, { std::move(lower), std::move(upper) },
                        span);
                }
                return vhdl_operator_node(ExpressionKind::Binary,
                    support::VhdlOperator::eq, { selector, choice },
                    cover(selector.span, choice.span));
            };

        auto result = std::move(*default_value);
        for (auto alternative = alternatives.rbegin();
            alternative != alternatives.rend(); ++alternative) {
            auto condition = choice_condition(alternative->choices.front());
            for (std::size_t choice = 1;
                choice < alternative->choices.size(); ++choice) {
                auto next = choice_condition(alternative->choices[choice]);
                const auto span = cover(condition.span, next.span);
                condition = vhdl_operator_node(ExpressionKind::Binary,
                    support::VhdlOperator::or_,
                    { std::move(condition), std::move(next) }, span);
            }
            const auto span = cover(start.span, result.span);
            result = Expression {
                ExpressionKind::Conditional,
                "when",
                { std::move(condition),
                    std::move(alternative->value),
                    std::move(result) },
                span
            };
            result.vhdl_not_a_name = true;
        }
        return result;
    }
    // The reserved word `open` as an actual (6.5.7.1): not a name.
    if (at(TokenKind::Identifier) && keyword("open", 0, true)) {
        const auto keyword_token = advance();
        Expression open { ExpressionKind::Identifier, "open", { },
            keyword_token.span };
        open.vhdl_not_a_name = true;
        return open;
    }
    if (at(TokenKind::Identifier)) {
        const auto name_index = index_;
        const auto name = advance();
        std::string canonical = vhdl_name(name.text);
        // The parser's classification sets are keyed by identifier
        // identity (15.4: `f` and `\f\` differ; F-K-V162): the name's own
        // while `canonical` is still its decoded name.
        const auto simple_key = [&] {
            return canonical == vhdl_name(name.text) ? vhdl_identity_key(name)
                                                     : canonical;
        };
        // `f generic map (...) (args)` calls an implicit instance of the
        // generic function `f` (IEEE 1076-2019 9.3.4).
        canonical = parse_vhdl_call_generic_map(
            name, std::move(canonical), false);
        // An attribute of an external-name alias other than a name
        // attribute applies to the object it denotes (IEEE 1076-2008 6.6.2).
        const bool object_attribute = at(TokenKind::Apostrophe)
            && at(TokenKind::Identifier, 1)
            && vhdl_name(current(1).text) != "simple_name"
            && vhdl_name(current(1).text) != "path_name"
            && vhdl_name(current(1).text) != "instance_name"
            && vhdl_name(current(1).text) != "stable"
            && vhdl_name(current(1).text) != "quiet"
            && vhdl_name(current(1).text) != "delayed";
        if (const auto external = vhdl_external_aliases_.find(canonical);
            external != vhdl_external_aliases_.end()
            && (!at(TokenKind::Apostrophe) || object_attribute)
            && (!at(TokenKind::Dot) || at(TokenKind::Identifier, 1))) {
            auto expression = external->second;
            expression.span = name.span;
            // An element or record element of the object an external-name
            // alias denotes is selected by suffix (IEEE 1076-2008 6.6.2,
            // 8.3, 8.7).
            if (at(TokenKind::Dot) || at(TokenKind::LeftParen)
                || object_attribute) {
                return parse_vhdl_name_suffixes(
                    std::move(expression), name.span);
            }
            return expression;
        }
        std::string selected_spelling { name.text };
        // Keep the source spelling of a selected name only when an extended
        // identifier makes it differ from the canonical text.
        const auto attach_selected_spelling
            = [&selected_spelling](Expression& expression) {
                  if (selected_spelling.find('\\') != std::string::npos) {
                      expression.vhdl_selected_name_spelling
                          = selected_spelling;
                  }
              };
        Expression selected { ExpressionKind::Identifier, canonical, { }, name.span };
        attach_selected_spelling(selected);
        // The result of a parameterless function call is the prefix of a
        // selected record element (IEEE 1076-2008 8.3).
        if (vhdl_parameterless_function_names_.contains(simple_key())
            && !vhdl_object_classes_.contains(simple_key())
            && std::ranges::find(vhdl_enclosing_function_names_, canonical)
                == vhdl_enclosing_function_names_.end()
            && at(TokenKind::Dot) && at(TokenKind::Identifier, 1)
            && vhdl_name(current(1).text) != "all") {
            return parse_vhdl_name_suffixes(std::move(selected), name.span);
        }
        bool saw_dereference = false;
        bool method_result = false;
        // An index or element selected through an access object reaches
        // the designated object (IEEE 1076-2008 8.3).
        // So does an array attribute of an access object (8.3, 16.2.3).
        const auto array_attribute = [&] {
            if (!at(TokenKind::Apostrophe) || !at(TokenKind::Identifier, 1)) {
                return false;
            }
            const auto attribute = vhdl_name(current(1).text);
            return attribute == "length" || attribute == "low"
                || attribute == "high" || attribute == "left"
                || attribute == "right" || attribute == "range"
                || attribute == "reverse_range" || attribute == "ascending";
        };
        if (vhdl_access_object_names_.contains(canonical)
            && (at(TokenKind::LeftParen) || array_attribute()
                || (at(TokenKind::Dot) && at(TokenKind::Identifier, 1)
                    && vhdl_name(current(1).text) != "all"))) {
            selected = marked_expression(
                support::ExpressionMarker::vhdl_dereference, { },
                { std::move(selected) }, name.span);
            saw_dereference = true;
        }
        while (match(TokenKind::Dot)) {
            // A selected name's suffix can be a character literal, which is
            // case sensitive (IEEE 1076-2019 8.3).
            const bool character_part = at(TokenKind::CharacterLiteral);
            const auto part = character_part
                ? advance()
                : expect_identifier("selected name");
            const auto canonical_part = character_part
                ? part.text
                : vhdl_name(part.text);
            // A parenthesized range after `.all` is a slice, which stays an
            // explicit dereference.
            const auto parenthesized_range = [&] {
                int depth { };
                for (std::size_t offset { };; ++offset) {
                    const auto& token = current(offset);
                    if (token.kind == TokenKind::EndOfFile) {
                        return false;
                    }
                    if (token.kind == TokenKind::LeftParen) {
                        ++depth;
                    } else if (token.kind == TokenKind::RightParen) {
                        if (--depth == 0) {
                            return false;
                        }
                    } else if (depth == 1
                        && token.kind == TokenKind::Identifier
                        && (vhdl_name(token.text) == "to"
                            || vhdl_name(token.text) == "downto"
                            || vhdl_name(token.text) == "range")) {
                        return true;
                    }
                }
            };
            if (canonical_part == "all" && !saw_dereference
                && ((at(TokenKind::Apostrophe)
                        && at(TokenKind::Identifier, 1)
                        && vhdl_name(current(1).text) == "length")
                    || (at(TokenKind::LeftParen)
                        && !parenthesized_range()))) {
                // `l.all'length` and `l.all(i)` are the implicit
                // dereferences `l'length` and `l(i)` (IEEE 1076-2008 8.3).
                selected.text = canonical;
                selected.span = cover(name.span, part.span);
            } else if (canonical_part == "all" && !saw_dereference
                && (vhdl_protected_access_object_names_.contains(canonical)
                    || vhdl_mirror_object_names_.contains(
                        canonical.substr(0, canonical.find('.'))))
                && at(TokenKind::Dot) && at(TokenKind::Identifier, 1)) {
                // `p.all.m` names a method of the protected object `p`
                // designates (IEEE 1076-2019 5.4.1).
                selected_spelling += '.';
                selected_spelling += part.text;
                canonical += ".all";
                selected.text = canonical;
                selected.span = cover(name.span, part.span);
                attach_selected_spelling(selected);
            } else if (canonical_part == "all") {
                // Only the name before the first dereference is spelled
                // out; `pp.all.all` dereferences the dereference.
                if (!saw_dereference) {
                    selected.text = canonical;
                }
                selected.span = cover(name.span, part.span);
                selected = marked_expression(
                    support::ExpressionMarker::vhdl_dereference, { },
                    { std::move(selected) }, cover(name.span, part.span));
                saw_dereference = true;
            } else if (saw_dereference || method_result) {
                // The element suffix in its lexical form (15.4.3).
                selected = marked_expression(
                    support::ExpressionMarker::vhdl_member,
                    character_part ? part.text
                                   : support::canonical_vhdl_spelling(part.text),
                    { std::move(selected) }, cover(name.span, part.span));
            } else {
                selected_spelling += '.';
                selected_spelling += part.text;
                canonical += '.';
                canonical += canonical_part;
                selected.text = canonical;
                selected.span = cover(name.span, part.span);
                attach_selected_spelling(selected);
                // The result of a parameterless method call on a protected
                // object prefixes a selected record element (8.3).
                const auto prefix = canonical.substr(0, canonical.find('.'));
                if (const auto object = vhdl_object_classes_.find(
                        prefix == vhdl_name(name.text)
                            ? vhdl_identity_key(name)
                            : prefix);
                    canonical.find('.') == canonical.rfind('.')
                    && object != vhdl_object_classes_.end()
                    && object->second == "variable"
                    && vhdl_parameterless_function_names_.contains(
                        character_part ? canonical_part
                                       : vhdl_identity_key(part))
                    && at(TokenKind::Dot) && at(TokenKind::Identifier, 1)
                    && vhdl_name(current(1).text) != "all") {
                    method_result = true;
                }
            }
        }
        if (const auto api = vhdl_simulator_api(selected.text);
            api != VhdlSimulatorApi::none) {
            require_vhdl_standard(
                name, vhdl_simulator_api_standard(api),
                "the STD.ENV simulator, data, and time interface",
                "select VHDL-2019 or remove the STD.ENV reference");
        }
        if (saw_dereference || method_result) {
            for (;;) {
                if (match(TokenKind::LeftParen)) {
                    selected = parse_index_or_slice_suffix(
                        std::move(selected), name.span,
                        "')' after dereferenced slice",
                        "')' after dereferenced index",
                        "FSIM-VHDL-PARSE-251");
                    continue;
                }
                if (!match(TokenKind::Dot)) {
                    break;
                }
                const auto member = expect_identifier("selected dereferenced element");
                selected = vhdl_selection_node(member.text,
                    std::move(selected), cover(name.span, member.span));
            }
            return selected;
        }
        // A signature after the prefix of an attribute name selects one of
        // several overloaded subprograms or enumeration literals (IEEE
        // 1076-2019 8.6); analysis matches it for a user-defined attribute.
        std::shared_ptr<const VhdlAliasSignature> prefix_signature;
        if (at(TokenKind::LeftBracket)) {
            std::size_t depth { };
            std::size_t offset { };
            for (; index_ + offset < tokens_.size(); ++offset) {
                const auto kind = current(offset).kind;
                if (kind == TokenKind::LeftBracket) {
                    ++depth;
                } else if (kind == TokenKind::RightBracket && --depth == 0U) {
                    break;
                } else if (kind == TokenKind::Semicolon) {
                    break;
                }
            }
            if (depth == 0U && at(TokenKind::Apostrophe, offset + 1U)
                && at(TokenKind::Identifier, offset + 2U)) {
                advance();
                if (auto parsed = parse_vhdl_alias_signature()) {
                    prefix_signature = std::make_shared<const VhdlAliasSignature>(
                        std::move(*parsed));
                }
            }
        }
        if (match(TokenKind::Apostrophe)) {
            if (at(TokenKind::LeftParen)) {
                auto value = parse_primary();
                auto qualified = marked_expression(
                    support::ExpressionMarker::vhdl_qualified, canonical,
                    { std::move(value) }, cover(name.span, previous().span));
                attach_selected_spelling(qualified);
                return qualified;
            }
            auto attribute = expect_identifier("attribute designator");
            const auto designator = vhdl_name(attribute.text);
            // T'BASE (IEEE 1076-2019 16.2.2) stays an attribute name: the
            // base type it denotes is typing's decision (the analyzed type
            // of the prefix), never the prefix's spelling.
            // `R'VALUE` of a range attribute R is R's range record: an
            // aggregate of R's bounds and direction (IEEE 1076-2019 16.2.6).
            if ((designator == "range" || designator == "reverse_range")
                && vhdl_standard_ >= VhdlStandard::Vhdl2019) {
                std::size_t offset { };
                if (at(TokenKind::LeftParen)) {
                    std::size_t depth { };
                    for (; index_ + offset < tokens_.size(); ++offset) {
                        if (at(TokenKind::LeftParen, offset)) {
                            ++depth;
                        } else if (at(TokenKind::RightParen, offset)
                            && --depth == 0U) {
                            ++offset;
                            break;
                        }
                    }
                }
                if (at(TokenKind::Apostrophe, offset)
                    && keyword("value", offset + 1U, true)
                    && !at(TokenKind::LeftParen, offset + 2U)) {
                    const auto make = [&](const TokenKind kind,
                                          std::string text) {
                        Token token;
                        token.kind = kind;
                        token.text = std::move(text);
                        token.span = attribute.span;
                        return token;
                    };
                    const auto prefix_end = index_ - 2U;
                    const std::vector<Token> prefix(
                        tokens_.begin()
                            + static_cast<std::ptrdiff_t>(name_index),
                        tokens_.begin()
                            + static_cast<std::ptrdiff_t>(prefix_end));
                    const std::vector<Token> dimension(
                        tokens_.begin() + static_cast<std::ptrdiff_t>(index_),
                        tokens_.begin()
                            + static_cast<std::ptrdiff_t>(index_ + offset));
                    const bool reverse = designator == "reverse_range";
                    std::vector<Token> replacement;
                    const auto attribute_of = [&](const std::string& which) {
                        replacement.insert(
                            replacement.end(), prefix.begin(), prefix.end());
                        replacement.push_back(make(TokenKind::Apostrophe, "'"));
                        replacement.push_back(make(TokenKind::Identifier, which));
                        replacement.insert(replacement.end(),
                            dimension.begin(), dimension.end());
                    };
                    replacement.push_back(make(TokenKind::LeftParen, "("));
                    replacement.push_back(make(TokenKind::Identifier, "left"));
                    replacement.push_back(make(TokenKind::Arrow, "=>"));
                    attribute_of(reverse ? "right" : "left");
                    replacement.push_back(make(TokenKind::Comma, ","));
                    replacement.push_back(make(TokenKind::Identifier, "right"));
                    replacement.push_back(make(TokenKind::Arrow, "=>"));
                    attribute_of(reverse ? "left" : "right");
                    replacement.push_back(make(TokenKind::Comma, ","));
                    replacement.push_back(
                        make(TokenKind::Identifier, "direction"));
                    replacement.push_back(make(TokenKind::Arrow, "=>"));
                    replacement.push_back(
                        make(TokenKind::Identifier, "range_direction"));
                    replacement.push_back(make(TokenKind::Apostrophe, "'"));
                    replacement.push_back(make(TokenKind::Identifier, "val"));
                    replacement.push_back(make(TokenKind::LeftParen, "("));
                    replacement.push_back(make(TokenKind::Identifier, "boolean"));
                    replacement.push_back(make(TokenKind::Apostrophe, "'"));
                    replacement.push_back(make(TokenKind::Identifier, "pos"));
                    replacement.push_back(make(TokenKind::LeftParen, "("));
                    if (!reverse) {
                        replacement.push_back(make(TokenKind::Identifier, "not"));
                    }
                    attribute_of("ascending");
                    replacement.push_back(make(TokenKind::RightParen, ")"));
                    replacement.push_back(make(TokenKind::RightParen, ")"));
                    replacement.push_back(make(TokenKind::RightParen, ")"));
                    const auto first = tokens_.begin()
                        + static_cast<std::ptrdiff_t>(name_index);
                    tokens_.erase(first,
                        tokens_.begin()
                            + static_cast<std::ptrdiff_t>(index_ + offset + 2U));
                    tokens_.insert(tokens_.begin()
                            + static_cast<std::ptrdiff_t>(name_index),
                        replacement.begin(), replacement.end());
                    index_ = name_index;
                    return parse_primary();
                }
            }
            static constexpr std::array<std::string_view, 36> supported_attributes {
                "left", "right", "low", "high",
                "length", "ascending", "event", "last_value",
                "last_event", "last_active", "stable", "quiet",
                "active", "transaction", "delayed", "driving",
                "driving_value", "pos", "val", "succ",
                "pred", "leftof", "rightof", "range",
                "reverse_range", "image", "value", "simple_name",
                "instance_name", "path_name", "subtype", "element",
                "index", "designated_subtype", "reflect", "converse"
            };
            if (std::ranges::find(supported_attributes, designator) == supported_attributes.end()) {
                // A user-defined attribute name (IEEE 1076-2019 8.6, 7.2):
                // the attribute of the named entity its prefix denotes, by
                // visibility. Analysis decides the named entity, the
                // attribute declaration and the specification decorating
                // it, and gives the name that specification's value. An
                // expression in parentheses is not part of it (8.6): it
                // indexes or slices the value, and `.e` selects an element.
                auto prefix = Expression {
                    ExpressionKind::Identifier, canonical, { }, name.span };
                attach_selected_spelling(prefix);
                Expression value { ExpressionKind::Call, "'" + designator,
                    { std::move(prefix) }, cover(name.span, attribute.span) };
                value.vhdl_attribute_signature = std::move(prefix_signature);
                for (;;) {
                    if (match(TokenKind::Dot)) {
                        const auto member = expect_identifier("selected attribute element");
                        value = vhdl_selection_node(member.text,
                            std::move(value),
                            cover(name.span, member.span));
                        continue;
                    }
                    if (!match(TokenKind::LeftParen)) {
                        break;
                    }
                    value = parse_index_or_slice_suffix(
                        std::move(value), name.span, "')' after slice",
                        "')' after index", "FSIM-VHDL-PARSE-033");
                }
                // The value is itself a prefix (`x'a'right`).
                return parse_vhdl_name_suffixes(
                    std::move(value), name.span);
            }
            if (designator == "ascending" || designator == "reverse_range"
                || designator == "image" || designator == "value"
                || designator == "delayed" || designator == "quiet"
                || designator == "transaction" || designator == "active"
                || designator == "last_event" || designator == "last_active"
                || designator == "driving" || designator == "driving_value"
                || designator == "simple_name" || designator == "instance_name"
                || designator == "path_name") {
                require_vhdl_standard(
                    attribute, VhdlStandard::Vhdl1993,
                    "the predefined '" + designator + " attribute",
                    "select VHDL-1993 or later");
            }
            if (designator == "subtype" || designator == "element") {
                require_vhdl_standard(
                    attribute, VhdlStandard::Vhdl2008,
                    "the predefined '" + designator + " attribute",
                    "select VHDL-2008");
            }
            if (designator == "index" || designator == "designated_subtype"
                || designator == "reflect" || designator == "converse") {
                require_vhdl_standard(
                    attribute, VhdlStandard::Vhdl2019,
                    "the predefined '" + designator + " attribute",
                    "select VHDL-2019");
            }
            if (designator == "index" || designator == "designated_subtype"
                || designator == "converse") {
                error(attribute, "FSIM-VHDL-SEM-113",
                    "the predefined '" + designator
                        + " attribute does not denote a value expression");
            }
            auto attribute_prefix = Expression {
                ExpressionKind::Identifier, canonical, { }, name.span };
            attach_selected_spelling(attribute_prefix);
            std::vector<Expression> operands {
                std::move(attribute_prefix)
            };
            // A signal attribute without a parameter denotes a value, which
            // a following parenthesis indexes or slices (IEEE 1076-2008
            // 16.2.4, 8.1).
            const bool parameterless_signal_attribute
                = designator == "event" || designator == "active"
                || designator == "last_event" || designator == "last_active"
                || designator == "last_value" || designator == "driving"
                || designator == "driving_value"
                || designator == "transaction";
            if (!parameterless_signal_attribute
                && match(TokenKind::LeftParen)) {
                operands.push_back(parse_expression());
                expect(TokenKind::RightParen, "')' after attribute argument",
                    "FSIM-VHDL-PARSE-120");
            }
            const bool object_shorthand =
                vhdl_standard_ >= VhdlStandard::Vhdl2019
                && (designator == "pos" || designator == "succ"
                    || designator == "pred" || designator == "leftof"
                    || designator == "rightof" || designator == "image");
            const bool possible_object_shorthand =
                operands.size() == 1U && designator != "val"
                && (designator == "pos" || designator == "succ"
                    || designator == "pred" || designator == "leftof"
                    || designator == "rightof" || designator == "image");
            if (possible_object_shorthand
                && vhdl_standard_ < VhdlStandard::Vhdl2019) {
                require_vhdl_standard(
                    attribute, VhdlStandard::Vhdl2019,
                    "object-prefix shorthand for the predefined '"
                        + designator + " attribute",
                    "select VHDL-2019 or supply the required parenthesized "
                    "argument to a type-mark attribute");
            }
            const bool requires_argument =
                (designator == "pos" || designator == "val"
                    || designator == "succ" || designator == "pred"
                    || designator == "leftof" || designator == "rightof"
                    || designator == "image" || designator == "value")
                && !object_shorthand;
            if (requires_argument && operands.size() != 2) {
                error(attribute, "FSIM-VHDL-PARSE-142",
                    "enumeration attribute '" + attribute.text + "' requires one parenthesized argument");
            }
            if (designator == "reflect" && operands.size() != 1) {
                error(attribute, "FSIM-VHDL-SEM-113",
                    "the predefined 'reflect attribute does not accept an "
                    "argument");
            }
            return parse_vhdl_name_suffixes(
                Expression { ExpressionKind::Call, "'" + designator,
                    std::move(operands), cover(name.span, previous().span) },
                name.span);
        }
        if (match(TokenKind::LeftParen)) {
            if (at(TokenKind::RightParen)) {
                // An actual parameter part or index list is never empty;
                // a call without actuals has no parentheses (IEEE 1076-2008
                // 9.3.4).
                error(current(), "FSIM-VHDL-PARSE-303",
                    "VHDL parentheses after a name cannot be empty");
            }
            auto base = Expression {
                ExpressionKind::Identifier, canonical, { }, name.span };
            attach_selected_spelling(base);
            std::vector<Expression> arguments;
            std::vector<std::string> argument_names;
            bool saw_named = false;
            // Individually associated subelements of one formal become one
            // named aggregate actual (IEEE 1076-2008 6.5.7.1).
            std::vector<std::pair<std::string,
                std::vector<VhdlIndividualPart>>> individual;
            if (!at(TokenKind::RightParen)) {
                do {
                    std::string argument_name;
                    if (vhdl_individual_formal_ahead()) {
                        saw_named = true;
                        const auto part_span = current().span;
                        VhdlIndividualPart part;
                        auto formal = parse_vhdl_individual_part(part);
                        auto group = std::ranges::find(individual, formal,
                            &std::pair<std::string,
                                std::vector<VhdlIndividualPart>>::first);
                        if (group == individual.end()) {
                            individual.emplace_back(formal,
                                std::vector<VhdlIndividualPart> { });
                            group = std::prev(individual.end());
                            arguments.push_back(Expression {
                                ExpressionKind::Aggregate, "", { },
                                part_span });
                            argument_names.push_back(std::move(formal));
                        }
                        group->second.push_back(std::move(part));
                        continue;
                    }
                    if (at(TokenKind::Identifier) && at(TokenKind::Arrow, 1)) {
                        saw_named = true;
                        argument_name = vhdl_selected_part(advance().text);
                        advance();
                    } else if (saw_named) {
                        error(current(), "FSIM-VHDL-SEM-073",
                            "a positional function-call actual cannot follow a "
                            "named actual");
                    }
                    auto argument = parse_expression();
                    if (argument_name.empty() && (keyword("downto", 0, true) || keyword("to", 0, true))) {
                        const auto first_span = argument.span;
                        advance();
                        const auto direction = previous();
                        auto second = parse_expression();
                        if (arguments.empty() && at(TokenKind::RightParen)) {
                            expect(TokenKind::RightParen, "')' after slice",
                                "FSIM-VHDL-PARSE-033");
                            auto slice = Expression { ExpressionKind::Slice,
                                detail::ascii_lower(direction.text),
                                { base, std::move(argument), std::move(second) },
                                cover(name.span, previous().span) };
                            // A slice is a name and may itself be sliced or
                            // indexed (`v(1 to 10)(2 to 9)`).
                            while (match(TokenKind::LeftParen)) {
                                slice = parse_index_or_slice_suffix(
                                    std::move(slice), name.span,
                                    "')' after chained slice",
                                    "')' after chained index",
                                    "FSIM-VHDL-PARSE-033", false);
                            }
                            return slice;
                        }
                        argument = Expression { ExpressionKind::Binary,
                            detail::ascii_lower(direction.text),
                            { std::move(argument), std::move(second) },
                            cover(first_span, previous().span) };
                    }
                    arguments.push_back(std::move(argument));
                    argument_names.push_back(std::move(argument_name));
                } while (match(TokenKind::Comma));
            }
            expect(TokenKind::RightParen, "')' after arguments",
                "FSIM-VHDL-PARSE-033");
            for (const auto& [formal, parts] : individual) {
                for (std::size_t index { }; index < arguments.size(); ++index) {
                    if (argument_names[index] == formal
                        && arguments[index].kind == ExpressionKind::Aggregate
                        && arguments[index].operands.empty()) {
                        arguments[index] = build_vhdl_individual_aggregate(
                            parts, arguments[index].span);
                        // Not a written aggregate (9.3.3): the subelement
                        // associations of one formal (4.3.2.2, 6.5.7.1).
                        arguments[index].marker = support::ExpressionMarker::
                            vhdl_formal_subelements;
                        break;
                    }
                }
            }
            Expression call { ExpressionKind::Call, std::move(canonical),
                std::move(arguments), cover(name.span, previous().span) };
            attach_selected_spelling(call);
            if (saw_named) {
                call.call_argument_names = std::move(argument_names);
            }
            for (;;) {
                if (match(TokenKind::LeftParen)) {
                    // A function call is a prefix of an indexed name or a
                    // slice in every revision (IEEE 1076-1993 6.1). All
                    // selectors of one parenthesized suffix form one Index
                    // node; a nested array applies another suffix.
                    call = parse_index_or_slice_suffix(std::move(call),
                        name.span, "')' after chained slice",
                        "')' after chained index", "FSIM-VHDL-PARSE-033");
                    continue;
                }
                if (!match(TokenKind::Dot)) {
                    break;
                }
                // A function call is the prefix of a selected name in
                // every revision (IEEE 1076-1993 6.3).
                const auto member = expect_identifier("selected record element");
                call = vhdl_selection_node(member.text, std::move(call),
                    cover(name.span, member.span));
            }
            return call;
        }
        if (vhdl_physical_unit_names_.contains(simple_key())
            && !vhdl_unit_hiding_object_names_.contains(simple_key())) {
            return marked_expression(support::ExpressionMarker::vhdl_physical,
                simple_key(),
                { Expression { ExpressionKind::IntegerLiteral, "1", { },
                    name.span } },
                name.span);
        }
        auto expression = Expression {
            ExpressionKind::Identifier, std::move(canonical), { }, name.span
        };
        expression.vhdl_selected_name_spelling
            = std::move(selected.vhdl_selected_name_spelling);
        return expression;
    }
    if (match(TokenKind::LeftParen)) {
        const auto open = previous();
        auto first = parse_expression();
        if (!at(TokenKind::Arrow) && !at(TokenKind::Comma) && !at(TokenKind::Pipe) && !keyword("to", 0, true) && !keyword("downto", 0, true)) {
            expect(TokenKind::RightParen, "')' after expression",
                "FSIM-VHDL-PARSE-034");
            first.span = span_from(open, previous());
            return first;
        }

        Expression aggregate;
        aggregate.kind = ExpressionKind::Aggregate;
        bool named_association = false;
        bool saw_others = false;
        const auto append_association = [&](Expression head) {
            const auto choice_with_optional_range = [&]() {
                const auto left_span = head.span;
                if (!match_keyword("to", true) && !match_keyword("downto", true)) {
                    return head;
                }
                const auto direction = previous();
                Expression right;
                if (at(TokenKind::Arrow) || at(TokenKind::Pipe) || at(TokenKind::Comma) || at(TokenKind::RightParen) || at_end()) {
                    error(current(), "FSIM-VHDL-PARSE-149",
                        "expected a right bound in aggregate range "
                        "choice");
                    right = Expression { ExpressionKind::Invalid, { }, { }, current().span };
                } else {
                    right = parse_expression();
                }
                return Expression { ExpressionKind::Binary,
                    detail::ascii_lower(direction.text),
                    { std::move(head), std::move(right) },
                    cover(left_span, previous().span) };
            };
            std::vector<Expression> choices;
            choices.push_back(choice_with_optional_range());
            while (match(TokenKind::Pipe)) {
                if (at(TokenKind::Arrow) || at(TokenKind::Comma) || at(TokenKind::RightParen) || at_end()) {
                    error(current(), "FSIM-VHDL-PARSE-150",
                        "expected an aggregate choice after '|'");
                    break;
                }
                head = parse_expression();
                choices.push_back(choice_with_optional_range());
            }
            if (match(TokenKind::Arrow)) {
                named_association = true;
                std::size_t others_count = 0;
                for (auto& choice_expression : choices) {
                    // Boolean and character literals choose elements of
                    // arrays indexed by BOOLEAN or a character type.
                    if (choice_expression.kind == ExpressionKind::StringLiteral || choice_expression.kind == ExpressionKind::Aggregate) {
                        error(previous(), "FSIM-VHDL-PARSE-132",
                            "an aggregate choice must be a record element, "
                            "others, or a locally static discrete expression or "
                            "range");
                    }
                    if (choice_expression.kind == ExpressionKind::Identifier) {
                        // An element-name choice keeps its lexical form
                        // (15.4.3: a basic identifier folded, an extended
                        // one as written), which names one element.
                        choice_expression.text = support::canonical_vhdl_spelling(
                            choice_expression.text);
                        if (choice_expression.text == "others") {
                            ++others_count;
                            choice_expression.marker
                                = support::ExpressionMarker::vhdl_others_choice;
                        }
                    }
                }
                if (others_count != 0) {
                    if (choices.size() != 1) {
                        error(previous(), "FSIM-VHDL-SEM-041",
                            "others must be the only choice in its aggregate "
                            "association");
                    }
                    if (saw_others) {
                        error(previous(), "FSIM-VHDL-SEM-039",
                            "an aggregate has more than one others "
                            "association");
                    }
                    saw_others = true;
                }
                std::string choice;
                auto choice_marker = support::ExpressionMarker::vhdl_array_choice;
                if (choices.size() == 1 && choices.front().kind == ExpressionKind::Identifier) {
                    // An extended element name keeps its written form
                    // (15.4.3: \F\ names no element f).
                    choice = !choices.front().vhdl_selected_name_spelling
                        ? choices.front().text
                        : support::canonical_vhdl_spelling(
                            *choices.front().vhdl_selected_name_spelling);
                    choice_marker = others_count != 0
                        ? support::ExpressionMarker::vhdl_others_choice
                        : support::ExpressionMarker::none;
                }
                Expression value;
                if (at(TokenKind::Comma) || at(TokenKind::RightParen) || at_end()) {
                    error(current(), "FSIM-VHDL-PARSE-133",
                        "expected a value after aggregate =>");
                    value = Expression { ExpressionKind::Invalid, { }, { }, current().span };
                } else {
                    value = parse_expression();
                }
                push_aggregate_choice(aggregate, std::move(choice), choice_marker);
                aggregate.aggregate_choice_expressions.push_back(std::move(choices));
                aggregate.operands.push_back(std::move(value));
                return;
            }
            if (choices.size() != 1 || (choices.front().kind == ExpressionKind::Binary && (choices.front().text == "to" || choices.front().text == "downto"))) {
                error(current(), "FSIM-VHDL-PARSE-151",
                    "an aggregate choice list or range must be followed "
                    "by =>");
            }
            if (named_association) {
                error(current(), "FSIM-VHDL-SEM-038",
                    "a positional aggregate association cannot "
                    "follow a named association");
            }
            aggregate.aggregate_choices.emplace_back();
            aggregate.aggregate_choice_expressions.emplace_back();
            aggregate.operands.push_back(std::move(choices.front()));
        };
        append_association(std::move(first));
        while (match(TokenKind::Comma)) {
            if (saw_others) {
                error(previous(), "FSIM-VHDL-SEM-039",
                    "the others aggregate association must be last");
            }
            if (at(TokenKind::RightParen) || at_end()) {
                error(current(), "FSIM-VHDL-PARSE-133",
                    "expected an aggregate association after ','");
                break;
            }
            append_association(parse_expression());
        }
        expect(TokenKind::RightParen, "')' after expression",
            "FSIM-VHDL-PARSE-034");
        aggregate.span = span_from(open, previous());
        return aggregate;
    }

    const auto invalid = advance();
    error(invalid, "FSIM-VHDL-PARSE-035", "expected expression");
    return Expression { ExpressionKind::Invalid, invalid.text, { }, invalid.span };
}

void VhdlParser::infer_process_edge(Process& process)
{
    if (process.statements.size() != 1 || process.statements.front().kind != StatementKind::If || !process.statements.front().else_statements.empty()) {
        return;
    }
    const auto& condition = process.statements.front().condition;
    if (condition.kind != ExpressionKind::Call || condition.operands.size() != 1 || condition.operands.front().kind != ExpressionKind::Identifier) {
        return;
    }
    EdgeKind edge = EdgeKind::Any;
    if (condition.text == "rising_edge") {
        edge = EdgeKind::Positive;
    } else if (condition.text == "falling_edge") {
        edge = EdgeKind::Negative;
    } else {
        return;
    }
    const auto& signal = condition.operands.front().text;
    for (auto& sensitivity : process.sensitivities) {
        if (sensitivity.signal == signal) {
            sensitivity.edge = edge;
        }
    }
}

} // namespace fsim::frontend
