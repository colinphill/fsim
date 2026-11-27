// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace fsim::support {

/// The lexical identity of a VHDL operator: the operator symbol written in
/// the source (IEEE 1076-2019 9.2, 15.3), assigned once by the parser from
/// the token it reads (gate BD2 E7.0). It says which symbol was written,
/// never which operation applies: that is typing's result (12.5;
/// semantic::vhdl::applied_operator), which may be a predefined operation
/// or an explicitly declared function of the same designator. `none` on a
/// node that is no operator (a range or slice direction, a call, a name).
enum class VhdlOperator : std::uint8_t {
    none,
    condition, // ??                      (9.2.9, 2008)
    and_, or_, nand, nor, xor_, xnor, // logical (9.2.2; unary = reduction, 2008)
    eq, ne, lt, le, gt, ge, // relational  (9.2.3)
    match_eq, match_ne, match_lt, match_le, match_gt, match_ge, // ?= ?/= ?< ?<= ?> ?>= (2008)
    sll, srl, sla, sra, rol, ror, // shift (9.2.4, 1993)
    plus, minus, concat, // adding (9.2.5); + and - are also signs (9.2.6)
    times, divide, mod, rem, // multiplying (9.2.7)
    power, abs, not_, // miscellaneous (9.2.8)
    last = not_,
};

/// The symbol of each operator as the parser stores it (word operators in
/// lower case), indexed by the enumerator; empty for none.
inline constexpr std::array<std::string_view,
    static_cast<std::size_t>(VhdlOperator::last) + 1U>
    vhdl_operator_texts {
        "", "??",
        "and", "or", "nand", "nor", "xor", "xnor",
        "=", "/=", "<", "<=", ">", ">=",
        "?=", "?/=", "?<", "?<=", "?>", "?>=",
        "sll", "srl", "sla", "sra", "rol", "ror",
        "+", "-", "&",
        "*", "/", "mod", "rem",
        "**", "abs", "not",
    };

/// The operator's symbol, for display (diagnostics, traces, VHPI names) and
/// for the designator an operator node looks up (4.2, 12.3). Readers that
/// decide what an operator does never compare it.
[[nodiscard]] constexpr std::string_view vhdl_operator_text(
    const VhdlOperator op) noexcept
{
    const auto index = static_cast<std::size_t>(op);
    return index < vhdl_operator_texts.size() ? vhdl_operator_texts[index]
                                              : std::string_view { };
}

/// The operator a symbol denotes (15.3 delimiters, 15.10 reserved words):
/// `symbol` as the parser lowers it (a word operator in lower case, the
/// text of an operator symbol "..." without its quotes); none for any
/// other text. Called only where the symbol is read from the source: the
/// parser, an operator-symbol designator (4.2), the HIR builders' verify
/// check, and the rewrites that make an operator node of a call whose
/// callee denotes an operator (6.6.3, 4.9). A bounded table of the 35
/// symbols of 9.2.
[[nodiscard]] constexpr VhdlOperator vhdl_operator_of_symbol(
    const std::string_view symbol) noexcept
{
    if (symbol.empty() || symbol.size() > 4U) {
        return VhdlOperator::none;
    }
    for (std::size_t index = 1U; index < vhdl_operator_texts.size(); ++index) {
        if (vhdl_operator_texts[index] == symbol) {
            return static_cast<VhdlOperator>(index);
        }
    }
    return VhdlOperator::none;
}

// ---- operator classes (9.2) --------------------------------------------

/// and or nand nor xor xnor (9.2.2): binary logical, or unary reduction.
[[nodiscard]] constexpr bool is_logical(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::and_ && op <= VhdlOperator::xnor;
}

/// = /= < <= > >= (9.2.3), the ordinary relational operators.
[[nodiscard]] constexpr bool is_relational(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::eq && op <= VhdlOperator::ge;
}

/// ?= ?/= ?< ?<= ?> ?>= (9.2.3, 2008), the matching relational operators.
[[nodiscard]] constexpr bool is_matching(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::match_eq && op <= VhdlOperator::match_ge;
}

/// Either kind of relational operator: the operators of a relation (9.1).
[[nodiscard]] constexpr bool is_relation_operator(const VhdlOperator op) noexcept
{
    return is_relational(op) || is_matching(op);
}

/// sll srl sla sra rol ror (9.2.4).
[[nodiscard]] constexpr bool is_shift(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::sll && op <= VhdlOperator::ror;
}

/// + - & as binary adding operators (9.2.5).
[[nodiscard]] constexpr bool is_adding(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::plus && op <= VhdlOperator::concat;
}

/// + - as signs (9.2.6), the unary form of two adding operators.
[[nodiscard]] constexpr bool is_sign(const VhdlOperator op) noexcept
{
    return op == VhdlOperator::plus || op == VhdlOperator::minus;
}

/// * / mod rem (9.2.7).
[[nodiscard]] constexpr bool is_multiplying(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::times && op <= VhdlOperator::rem;
}

/// ** abs not (9.2.8).
[[nodiscard]] constexpr bool is_miscellaneous(const VhdlOperator op) noexcept
{
    return op >= VhdlOperator::power && op <= VhdlOperator::not_;
}

/// ?? (9.2.9, 2008).
[[nodiscard]] constexpr bool is_condition(const VhdlOperator op) noexcept
{
    return op == VhdlOperator::condition;
}

/// Whether the operator has a unary form: a sign, abs, not, ??, or (2008) a
/// logical reduction (9.2.2, 9.2.6, 9.2.8, 9.2.9).
[[nodiscard]] constexpr bool has_unary_form(const VhdlOperator op) noexcept
{
    return is_sign(op) || is_logical(op) || op == VhdlOperator::abs
        || op == VhdlOperator::not_ || op == VhdlOperator::condition;
}

/// Whether the operator has a binary form: every operator but abs, not, ??.
[[nodiscard]] constexpr bool has_binary_form(const VhdlOperator op) noexcept
{
    return op != VhdlOperator::none && op != VhdlOperator::abs
        && op != VhdlOperator::not_ && op != VhdlOperator::condition;
}

/// The precedence class of a binary operator (9.1, 9.2: lowest first):
/// 1 logical, 3 relational, 4 shift, 5 adding, 6 multiplying, 7 **; 0 for an
/// operator with no binary form. (2 is the class of the unary condition
/// operator ??, which takes no left operand.)
[[nodiscard]] constexpr int vhdl_operator_precedence(const VhdlOperator op) noexcept
{
    return is_logical(op)            ? 1
        : is_relation_operator(op)   ? 3
        : is_shift(op)               ? 4
        : is_adding(op)              ? 5
        : is_multiplying(op)         ? 6
        : op == VhdlOperator::power  ? 7
                                     : 0;
}

// ---- editions -----------------------------------------------------------

/// The first edition of IEEE 1076 (as its year: 1987, 1993 or 2008) in
/// which the operator exists in the given form: xnor and the shift
/// operators came with 1993; ??, the matching operators and the unary
/// logical (reduction) operators with 2008; every other one is 1987.
[[nodiscard]] constexpr unsigned vhdl_operator_first_year(
    const VhdlOperator op, const bool unary) noexcept
{
    if (op == VhdlOperator::condition || is_matching(op)
        || (unary && is_logical(op))) {
        return 2008U;
    }
    if (op == VhdlOperator::xnor || is_shift(op)) {
        return 1993U;
    }
    return 1987U;
}

} // namespace fsim::support
