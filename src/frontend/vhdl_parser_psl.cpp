// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

namespace fsim::frontend {
namespace {

    [[nodiscard]] VhdlPslVerificationUnitKind verification_unit_kind(
        const std::string_view text)
    {
        if (detail::iequals(text, "vprop")) {
            return VhdlPslVerificationUnitKind::Property;
        }
        if (detail::iequals(text, "vmode")) {
            return VhdlPslVerificationUnitKind::Mode;
        }
        return VhdlPslVerificationUnitKind::Unit;
    }

    [[nodiscard]] VhdlPslDeclarationKind declaration_kind(
        const std::string_view text)
    {
        if (detail::iequals(text, "sequence")) {
            return VhdlPslDeclarationKind::Sequence;
        }
        if (detail::iequals(text, "property")) {
            return VhdlPslDeclarationKind::Property;
        }
        if (detail::iequals(text, "endpoint")) {
            return VhdlPslDeclarationKind::Endpoint;
        }
        return VhdlPslDeclarationKind::Boolean;
    }

    [[nodiscard]] VhdlPslDirectiveKind directive_kind(
        const std::string_view text)
    {
        if (detail::iequals(text, "assume")) {
            return VhdlPslDirectiveKind::Assume;
        }
        if (detail::iequals(text, "restrict")) {
            return VhdlPslDirectiveKind::Restrict;
        }
        if (detail::iequals(text, "cover")) {
            return VhdlPslDirectiveKind::Cover;
        }
        return VhdlPslDirectiveKind::Assert;
    }

} // namespace

void VhdlParser::skip_vhdl_psl_markers()
{
    while (match(TokenKind::PslDirective)) {
    }
}

bool VhdlParser::parse_vhdl_psl_declaration(DesignUnit& unit)
{
    const auto before = position();
    bool comment_embedded = match(TokenKind::PslDirective);
    skip_vhdl_psl_markers();
    const bool default_clock = keyword("default", 0, true)
        && keyword("clock", 1, true);
    if (!default_clock
        && !any_keyword(
            { "boolean", "sequence", "property", "endpoint" }, true)) {
        rewind(before);
        return false;
    }

    const auto start = advance();
    VhdlPslDeclaration declaration;
    declaration.comment_embedded = comment_embedded;
    if (default_clock) {
        declaration.kind = VhdlPslDeclarationKind::DefaultClock;
        (void)advance();
    } else {
        declaration.kind = declaration_kind(start.text);
        skip_vhdl_psl_markers();
        if (!at(TokenKind::Identifier)) {
            error(current(), "FSIM-VHDL-PSL-002",
                "a PSL declaration requires an identifier");
        } else {
            const auto name = advance();
            declaration.name = vhdl_name(name.text);
            declaration.name_token = name;
        }
    }

    skip_vhdl_psl_markers();
    if (!default_clock && match(TokenKind::LeftParen)) {
        std::vector<Token> formal_tokens;
        std::size_t nested = 0;
        // Formal_Parameter ::= Param_Spec PSL_Identifier { , PSL_Identifier }
        // (IEEE 1850-2010 6.5, Syntax 6-57); Param_Spec ::= const
        // | [const | mutable] Value_Parameter | Temporal_Parameter, with
        // Value_Parameter ::= hdltype HDL_VARIABLE_TYPE | boolean | bit
        // | bitvector | numeric | string and Temporal_Parameter ::= sequence
        // | property (PSL keywords, 4.2.1: compared lexically).
        const auto flush_formal = [&]() {
            if (formal_tokens.empty()) {
                error(current(), "FSIM-VHDL-PSL-005",
                    "a PSL formal parameter cannot be empty");
                return;
            }
            // The identifier list ends the formal parameter.
            auto first_name = formal_tokens.size();
            while (first_name != 0U
                && formal_tokens[first_name - 1U].kind == TokenKind::Identifier) {
                --first_name;
                if (first_name == 0U
                    || formal_tokens[first_name - 1U].kind != TokenKind::Comma) {
                    break;
                }
                --first_name;
            }
            const auto word = [&](const std::size_t index) {
                return index < first_name
                        && formal_tokens[index].kind == TokenKind::Identifier
                    ? vhdl_name(formal_tokens[index].text)
                    : std::string { };
            };
            const auto value_class = [](const std::string& text) {
                return text == "boolean" || text == "bit" || text == "bitvector"
                    || text == "numeric" || text == "string";
            };
            std::size_t spec_end { };
            const auto head = word(0U);
            if (head == "sequence" || head == "property") {
                spec_end = 1U;
            } else if (head == "hdltype") {
                spec_end = first_name;
            } else if (head == "const" || head == "mutable") {
                const auto next = word(1U);
                spec_end = value_class(next) ? 2U
                    : next == "hdltype" ? first_name
                    : head == "const" ? 1U : 0U;
            } else if (value_class(head)) {
                spec_end = 1U;
            }
            const bool hdl_type = head == "hdltype" || word(1U) == "hdltype";
            if (spec_end == 0U || spec_end != first_name
                || first_name >= formal_tokens.size()
                || (hdl_type && first_name < (head == "hdltype" ? 2U : 3U))) {
                error(formal_tokens.front(), "FSIM-VHDL-PSL-005",
                    "a PSL formal parameter is a parameter kind (const, "
                    "mutable, hdltype, boolean, bit, bitvector, numeric, "
                    "string, sequence or property) followed by its "
                    "identifiers (IEEE 1850-2010 6.5)");
                formal_tokens.clear();
                return;
            }
            for (auto index = first_name; index < formal_tokens.size();
                 index += 2U) {
                VhdlPslFormal formal;
                formal.name = vhdl_name(formal_tokens[index].text);
                formal.name_token = formal_tokens[index];
                formal.profile_tokens.assign(
                    formal_tokens.begin(),
                    formal_tokens.begin()
                        + static_cast<std::ptrdiff_t>(first_name));
                formal.span = span_from(formal_tokens.front(), formal_tokens[index]);
                if (std::ranges::any_of(
                        declaration.formals, [&](const auto& existing) {
                            return existing.name == formal.name;
                        })) {
                    error(formal.name_token, "FSIM-VHDL-PSL-005",
                        "duplicate PSL formal parameter '" + formal.name + "'");
                } else {
                    declaration.formals.push_back(std::move(formal));
                }
            }
            formal_tokens.clear();
        };
        while (!at_end()) {
            skip_vhdl_psl_markers();
            if (at(TokenKind::RightParen) && nested == 0) {
                flush_formal();
                (void)advance();
                break;
            }
            if (at(TokenKind::Semicolon) && nested == 0) {
                flush_formal();
                (void)advance();
                continue;
            }
            if (at(TokenKind::LeftParen) || at(TokenKind::LeftBracket)
                || at(TokenKind::LeftBrace)) {
                ++nested;
            } else if (at(TokenKind::RightParen) || at(TokenKind::RightBracket)
                || at(TokenKind::RightBrace)) {
                if (nested == 0) {
                    error(current(), "FSIM-VHDL-PSL-005",
                        "a PSL formal parameter list is unbalanced");
                    break;
                }
                --nested;
            }
            formal_tokens.push_back(advance());
        }
        if (at_end()) {
            error(start, "FSIM-VHDL-PSL-005",
                "an unterminated PSL formal parameter list was started here");
        }
    }

    skip_vhdl_psl_markers();
    // DEF_SYM is `is` in the VHDL flavor (IEEE 1850-2010 4.3.2.9,
    // Syntax 4-10); `=` and `:=` are other flavors' DEF_SYM.
    if (!match_keyword("is", true)) {
        error(current(), "FSIM-VHDL-PSL-002",
            "a PSL declaration requires 'is' (IEEE 1850-2010 4.3.2.9)");
    }

    std::size_t nesting = 0;
    while (!at_end()) {
        skip_vhdl_psl_markers();
        if (at(TokenKind::Semicolon) && nesting == 0) {
            break;
        }
        if (at(TokenKind::LeftParen) || at(TokenKind::LeftBracket)
            || at(TokenKind::LeftBrace)) {
            ++nesting;
        } else if (at(TokenKind::RightParen) || at(TokenKind::RightBracket)
            || at(TokenKind::RightBrace)) {
            if (nesting == 0) {
                break;
            }
            --nesting;
        }
        declaration.body_tokens.push_back(advance());
    }
    if (declaration.body_tokens.empty()) {
        error(start, "FSIM-VHDL-PSL-002",
            "a PSL declaration requires a body expression");
    }
    if (!match(TokenKind::Semicolon)) {
        error(start, "FSIM-VHDL-PSL-002",
            "a PSL declaration must end with ';'");
    }
    declaration.span = span_from(start, previous());

    if (default_clock) {
        if (std::ranges::any_of(
                unit.vhdl_psl_declarations, [](const auto& existing) {
                    return existing.kind == VhdlPslDeclarationKind::DefaultClock;
                })) {
            error(start, "FSIM-VHDL-PSL-004",
                "a VHDL declarative region may contain only one PSL default "
                "clock declaration");
            return true;
        }
    } else if (!declaration.name.empty()
        && std::ranges::any_of(
            unit.vhdl_psl_declarations, [&](const auto& existing) {
                return !existing.name.empty()
                    && existing.name == declaration.name;
            })) {
        error(*declaration.name_token, "FSIM-VHDL-PSL-003",
            "duplicate PSL declaration '" + declaration.name + "'");
        return true;
    }
    unit.vhdl_psl_declarations.push_back(std::move(declaration));
    return true;
}

// A concurrent assertion whose condition uses a PSL temporal operator, which
// no VHDL expression can contain, is a PSL assertion directive (IEEE
// 1076-2008 11.5).
bool VhdlParser::psl_property_follows() const
{
    static constexpr std::array temporal {
        std::string_view { "always" }, std::string_view { "never" },
        std::string_view { "eventually" }, std::string_view { "next" },
        std::string_view { "next_a" }, std::string_view { "next_e" },
        std::string_view { "next_event" }, std::string_view { "until" },
        std::string_view { "until_" }, std::string_view { "before" },
        std::string_view { "before_" }, std::string_view { "within" },
        std::string_view { "abort" }, std::string_view { "async_abort" },
        std::string_view { "sync_abort" },
    };
    std::size_t nesting { };
    for (std::size_t offset = 1U;; ++offset) {
        const auto& token = current(offset);
        if (token.kind == TokenKind::EndOfFile
            || (token.kind == TokenKind::Semicolon && nesting == 0U)) {
            return false;
        }
        if (token.kind == TokenKind::LeftParen) {
            ++nesting;
        } else if (token.kind == TokenKind::RightParen && nesting != 0U) {
            --nesting;
        }
        if (token.kind == TokenKind::ThinArrow
            || token.kind == TokenKind::LeftBrace) {
            return true;
        }
        if (token.kind == TokenKind::Identifier
            && std::ranges::find(temporal, vhdl_name(token.text))
                != temporal.end()) {
            return true;
        }
    }
}

bool VhdlParser::parse_vhdl_psl_directive(
    DesignUnit& unit, std::optional<Token> label, const bool marker_consumed)
{
    const auto before = position();
    bool comment_embedded = marker_consumed;
    if (!marker_consumed) {
        comment_embedded = match(TokenKind::PslDirective);
    }
    skip_vhdl_psl_markers();
    if (!label && at(TokenKind::Identifier) && at(TokenKind::Colon, 1)) {
        label = advance();
        (void)advance();
        skip_vhdl_psl_markers();
    }
    if (!any_keyword({ "assert", "assume", "restrict", "cover" }, true)) {
        rewind(before);
        return false;
    }
    // An unmarked VHDL `assert` remains the ordinary VHDL assertion statement
    // unless the explicit PSL `property` introducer removes the ambiguity.
    if (!comment_embedded && keyword("assert", 0, true)
        && unit.kind != UnitKind::VhdlPslVerificationUnit
        && !keyword("property", 1, true)
        && !psl_property_follows()) {
        rewind(before);
        return false;
    }

    const auto start = advance();
    VhdlPslDirective directive;
    directive.kind = directive_kind(start.text);
    directive.comment_embedded = comment_embedded;
    if (label) {
        directive.label = vhdl_name(label->text);
        directive.label_token = *label;
    }
    skip_vhdl_psl_markers();
    (void)match_keyword("property", true);
    std::size_t nesting = 0;
    // IEEE 1850-2010 7.1.1, 7.1.4 (1076-2019 11.1, 11.5 NOTE 4): an assert
    // or cover directive is `assert Property [ report String ] ;`; the
    // reserved word `report` ends the property at nesting level 0, and the
    // String (a VHDL expression of type STRING, 1850 5.1.3) runs to the
    // terminating ';'. Assume and restrict directives have no report clause.
    bool report_clause = false;
    while (!at_end()) {
        skip_vhdl_psl_markers();
        if (at(TokenKind::Semicolon) && nesting == 0) {
            break;
        }
        if (nesting == 0 && keyword("report", 0, true)) {
            report_clause = true;
            break;
        }
        // A PSL directive has no severity clause (1850-2010 7.1; 1076-2019
        // 11.5 NOTE 4 names only `report`): the reserved word ends the
        // property and the directive is not terminated by it.
        if (keyword("severity", 0, true)) {
            break;
        }
        if (at(TokenKind::LeftParen) || at(TokenKind::LeftBracket)
            || at(TokenKind::LeftBrace)) {
            ++nesting;
        } else if (at(TokenKind::RightParen) || at(TokenKind::RightBracket)
            || at(TokenKind::RightBrace)) {
            if (nesting == 0) {
                break;
            }
            --nesting;
        }
        directive.property_tokens.push_back(advance());
    }
    bool report_valid = true;
    if (report_clause) {
        const auto report = advance();
        std::vector<Token> report_tokens;
        std::size_t report_nesting = 0;
        while (!at_end()) {
            skip_vhdl_psl_markers();
            if ((at(TokenKind::Semicolon) && report_nesting == 0)
                || keyword("severity", 0, true)) {
                break;
            }
            if (at(TokenKind::LeftParen)) {
                ++report_nesting;
            } else if (at(TokenKind::RightParen)) {
                if (report_nesting == 0) {
                    break;
                }
                --report_nesting;
            }
            report_tokens.push_back(advance());
        }
        report_valid = !report_tokens.empty()
            && (directive.kind == VhdlPslDirectiveKind::Assert
                || directive.kind == VhdlPslDirectiveKind::Cover);
        if (!report_valid) {
            error(report, "FSIM-VHDL-PSL-006",
                "a PSL report clause requires a String and belongs to an "
                "assert or cover directive only (IEEE 1850-2010 7.1)");
        } else {
            directive.report_tokens = std::move(report_tokens);
        }
    }
    if (keyword("severity", 0, true)) {
        error(current(), "FSIM-VHDL-PSL-006",
            "a PSL directive has no severity clause; it ends after its "
            "property or report String (IEEE 1850-2010 7.1)");
        report_valid = false;
        while (!at_end() && !at(TokenKind::Semicolon)) {
            (void)advance();
        }
    }
    const bool terminated = match(TokenKind::Semicolon);
    if (report_valid && (directive.property_tokens.empty() || !terminated)) {
        error(start, "FSIM-VHDL-PSL-006",
            "a PSL directive requires a property and terminating ';'");
    }
    directive.span = span_from(label ? *label : start, previous());
    if (!directive.label.empty()
        && std::ranges::any_of(
            unit.vhdl_psl_directives, [&](const auto& existing) {
                return !existing.label.empty()
                    && existing.label == directive.label;
            })) {
        error(*directive.label_token, "FSIM-VHDL-PSL-007",
            "duplicate PSL directive label '" + directive.label + "'");
        return true;
    }
    unit.vhdl_psl_directives.push_back(std::move(directive));
    return true;
}

DesignUnit VhdlParser::parse_vhdl_psl_verification_unit(
    const Token& start, const bool comment_embedded)
{
    ExternalAliasUnit external_aliases { *this };
    DesignUnit unit;
    const VhdlDeclarationIndexes::Frame unit_declarations{
        declaration_indexes_, unit};
    unit.kind = UnitKind::VhdlPslVerificationUnit;
    unit.language = Language::Vhdl2008;
    unit.vhdl_psl_verification_unit = VhdlPslVerificationUnit {
        verification_unit_kind(start.text), { }, comment_embedded
    };
    skip_vhdl_psl_markers();
    if (at(TokenKind::Identifier)) {
        const auto name = advance();
        unit.name = vhdl_name(name.text);
        unit.vhdl_extended_name
            = support::is_extended_vhdl_identifier(name.text);
    } else {
        error(current(), "FSIM-VHDL-PSL-001",
            "a PSL verification unit requires a name");
    }

    skip_vhdl_psl_markers();
    if (!match(TokenKind::LeftParen)) {
        error(current(), "FSIM-VHDL-PSL-001",
            "a PSL verification unit requires a parenthesized VHDL target");
    } else {
        std::size_t depth = 1;
        while (!at_end() && depth != 0) {
            skip_vhdl_psl_markers();
            if (match(TokenKind::LeftParen)) {
                ++depth;
                unit.vhdl_psl_verification_unit->target_tokens.push_back(previous());
            } else if (match(TokenKind::RightParen)) {
                --depth;
                if (depth != 0) {
                    unit.vhdl_psl_verification_unit->target_tokens.push_back(previous());
                }
            } else {
                unit.vhdl_psl_verification_unit->target_tokens.push_back(advance());
            }
        }
        if (depth != 0
            || unit.vhdl_psl_verification_unit->target_tokens.empty()) {
            error(start, "FSIM-VHDL-PSL-001",
                "a PSL verification-unit target is empty or unbalanced");
        }
        // The entity the unit is bound to is its primary unit name: the unit
        // depends on it and runs in its instances (IEEE 1850-2010 7.2).
        const auto& target = unit.vhdl_psl_verification_unit->target_tokens;
        if (depth == 0 && (target.size() == 1U || target.size() == 4U)
            && target.front().kind == TokenKind::Identifier) {
            unit.primary_name = vhdl_name(target.front().text);
            unit.vhdl_extended_primary_name
                = support::is_extended_vhdl_identifier(target.front().text);
        }
    }

    skip_vhdl_psl_markers();
    if (!match(TokenKind::LeftBrace)) {
        error(current(), "FSIM-VHDL-PSL-001",
            "a PSL verification unit requires a braced body");
    }
    while (!at_end()) {
        if (match(TokenKind::RightBrace)) {
            break;
        }
        if (parse_vhdl_psl_declaration(unit)
            || parse_vhdl_psl_directive(unit)) {
            continue;
        }
        skip_vhdl_psl_markers();
        if (match(TokenKind::RightBrace)) {
            break;
        }
        const auto unexpected = advance();
        error(unexpected, "FSIM-VHDL-PSL-008",
            "unsupported PSL verification-unit item '" + unexpected.text + "'");
        skip_to_semicolon();
    }
    if (at_end() && previous().kind != TokenKind::RightBrace) {
        error(start, "FSIM-VHDL-PSL-001",
            "an unterminated PSL verification unit was started here");
    }
    skip_vhdl_psl_markers();
    (void)match(TokenKind::Semicolon);
    unit.span = span_from(start, previous());
    return unit;
}

} // namespace fsim::frontend
