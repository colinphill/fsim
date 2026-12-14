// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include <mutex>

namespace fsim::frontend {

namespace {

[[nodiscard]] bool vhdl_token_is(const Token& token, const std::string_view word)
{
    return token.kind == TokenKind::Identifier
        && detail::ascii_lower(token.text) == word;
}

[[nodiscard]] std::string context_identifier(const std::string_view spelling)
{
    return support::is_extended_vhdl_identifier(spelling)
        ? std::string { spelling }
        : detail::vhdl_name(spelling);
}

[[nodiscard]] std::size_t selected_name_part_count(
    const std::string_view spelling)
{
    std::size_t count { };
    return support::visit_vhdl_selected_name(spelling,
               [&](std::string_view) { ++count; })
        ? count
        : 0U;
}

// A generic subprogram declares its generic clause after the designator
// (`function f generic (...) parameter (...) return t`; IEEE 1076-2008
// 4.2.1). The parser reads a generic clause that precedes the subprogram
// keyword, so the clause is moved in front of `[pure|impure] function`.
void move_vhdl_generic_subprogram_headers(std::vector<Token>& tokens)
{
    for (std::size_t index { }; index + 3U < tokens.size(); ++index) {
        if (!vhdl_token_is(tokens[index], "function")
            && !vhdl_token_is(tokens[index], "procedure")) {
            continue;
        }
        const auto& designator = tokens[index + 1U];
        if ((designator.kind != TokenKind::Identifier
                && designator.kind != TokenKind::StringLiteral)
            || !vhdl_token_is(tokens[index + 2U], "generic")
            || tokens[index + 3U].kind != TokenKind::LeftParen) {
            continue;
        }
        std::size_t depth { };
        auto end = index + 3U;
        for (; end < tokens.size(); ++end) {
            if (tokens[end].kind == TokenKind::LeftParen) {
                ++depth;
            } else if (tokens[end].kind == TokenKind::RightParen
                && --depth == 0U) {
                break;
            }
        }
        if (end >= tokens.size()) {
            return;
        }
        const auto start = index > 0U
                && (vhdl_token_is(tokens[index - 1U], "pure")
                    || vhdl_token_is(tokens[index - 1U], "impure"))
            ? index - 1U
            : index;
        std::rotate(tokens.begin() + static_cast<std::ptrdiff_t>(start),
            tokens.begin() + static_cast<std::ptrdiff_t>(index + 2U),
            tokens.begin() + static_cast<std::ptrdiff_t>(end + 1U));
        index = end;
    }
}

// Verify mode (FSIM_VERIFY_LOOKUP_INDEXES=1) only: every identifier token of
// the unit, (source offset, written text) in source order, for the HIR
// builder's check of each declaration's vhdl_spelling against the tokens of
// its own span (gate BD2 m44, F-K-V152). The parser sets vhdl_spelling from
// the declaration's own name token; nothing reads this list in production.
void record_vhdl_verify_identifiers(
    DesignUnit& unit, const std::vector<Token>& tokens)
{
    if (unit.span.empty()) {
        return;
    }
    const auto offset_of = [](const Token& token) {
        return token.span.begin.offset;
    };
    for (auto token = std::ranges::lower_bound(
             tokens, unit.span.begin.offset, { }, offset_of);
         token != tokens.end()
         && token->span.begin.offset < unit.span.end.offset;
         ++token) {
        if (token->kind == TokenKind::Identifier
            && token->span.source_name == unit.span.source_name) {
            unit.vhdl_verify_identifiers.emplace_back(
                token->span.begin.offset, token->text);
        }
    }
    std::ranges::sort(unit.vhdl_verify_identifiers);
}

}  // namespace

VhdlParser::VhdlParser(LexResult lexed, const VhdlStandard standard)
    : ParserBase(std::move(lexed.tokens), std::move(lexed.diagnostics))
    , vhdl_standard_(standard)
{
    move_vhdl_generic_subprogram_headers(tokens_);
}

ParseResult VhdlParser::run()
{
    ParsedDesign design;
    std::vector<VhdlContextItem> pending_context;
    // The context clause precedes use clauses that the unit's declarative
    // region adds itself.
    const auto attach_context = [&](DesignUnit& unit) {
        unit.vhdl_context.insert(unit.vhdl_context.begin(),
            std::make_move_iterator(pending_context.begin()),
            std::make_move_iterator(pending_context.end()));
        pending_context.clear();
    };
    while (!at_end()) {
        numeric_bit_context_ = std::ranges::any_of(pending_context, [](const VhdlContextItem& item) {
            return item.kind == VhdlContextItemKind::UseClause && std::ranges::any_of(item.selected_names, [](const std::string_view name) {
                return name == "ieee.numeric_bit" || name.starts_with("ieee.numeric_bit.");
            });
        });
        if (at(TokenKind::PslDirective)) {
            const auto marker = advance();
            skip_vhdl_psl_markers();
            if (any_keyword({ "vunit", "vprop", "vmode" }, true)) {
                const auto start = advance();
                auto unit = parse_vhdl_psl_verification_unit(start, true);
                attach_context(unit);
                unit.span = cover(marker.span, unit.span);
                design.units.push_back(std::move(unit));
            } else {
                error(marker, "FSIM-VHDL-PSL-009",
                    "a top-level embedded PSL comment must start a vunit, vprop, "
                    "or vmode verification unit");
                skip_to_semicolon();
            }
        } else if (any_keyword({ "vunit", "vprop", "vmode" }, true)) {
            const auto start = advance();
            auto unit = parse_vhdl_psl_verification_unit(start, false);
            attach_context(unit);
            design.units.push_back(std::move(unit));
        } else if (keyword("context", 0, true) && at(TokenKind::Identifier, 1) && keyword("is", 2, true)) {
            const auto start = advance();
            (void)require_vhdl_standard(
                start,
                VhdlStandard::Vhdl2008,
                "context declarations",
                "replace the declaration with explicit library and use clauses");
            auto unit = parse_context_declaration(start);
            unit.vhdl_context.insert(unit.vhdl_context.begin(),
                std::make_move_iterator(pending_context.begin()),
                std::make_move_iterator(pending_context.end()));
            pending_context.clear();
            design.units.push_back(std::move(unit));
        } else if (any_keyword({ "library", "use", "context" }, true)) {
            if (auto item = parse_context_item()) {
                pending_context.push_back(std::move(*item));
            }
        } else if (match_keyword("entity", true)) {
            auto unit = parse_entity(previous());
            attach_context(unit);
            design.units.push_back(std::move(unit));
        } else if (match_keyword("architecture", true)) {
            auto unit = parse_architecture(previous());
            attach_context(unit);
            design.units.push_back(std::move(unit));
        } else if (match_keyword("configuration", true)) {
            auto unit = parse_vhdl_configuration(previous());
            attach_context(unit);
            design.units.push_back(std::move(unit));
        } else if (match_keyword("package", true)) {
            const auto start = previous();
            if (match_keyword("body", true)) {
                auto unit = parse_package(start, true);
                attach_context(unit);
                design.units.push_back(std::move(unit));
            } else if (keyword("new", 2, true)) {
                // A design-unit package instantiation (IEEE 1076-2019 4.9,
                // 13.1): an instance unit, no declarations of its own.
                auto unit = parse_vhdl_library_package_instance(start);
                attach_context(unit);
                design.units.push_back(std::move(unit));
            } else {
                auto unit = parse_package(start);
                attach_context(unit);
                design.units.push_back(std::move(unit));
            }
        } else {
            const auto unexpected = advance();
            error(unexpected, "FSIM-VHDL-UNSUPPORTED-001",
                "unsupported VHDL design unit or context item '" + unexpected.text + "'");
            skip_to_semicolon();
        }
    }
    if (semantic::lookup_verify_enabled()) {
        for (auto& unit : design.units) {
            record_vhdl_verify_identifiers(unit, tokens_);
        }
    }
    if (!pending_context.empty()) {
        error(Token { TokenKind::EndOfFile, { }, pending_context.front().span, { } },
            "FSIM-VHDL-PARSE-264",
            "VHDL context clauses must be followed by a library unit");
    }
    for (const auto& unit : design.units) {
        for (const auto& declaration : unit.type_aliases) {
            if (declaration.declaration_kind != TypeDeclarationKind::VhdlIncomplete) {
                continue;
            }
            diagnostics_.push_back(Diagnostic {
                DiagnosticSeverity::Error,
                "FSIM-VHDL-SEM-097",
                "incomplete VHDL type '" + declaration.name + "' has no full declaration in the same declarative region",
                declaration.span,
                { } });
        }
    }
    analyze_vhdl_psl(design);
    {
        std::vector<std::string> references;
        const auto basic = [](const Token& token) {
            return token.kind == TokenKind::Identifier && !token.text.empty()
                && token.text.front() != '\\';
        };
        for (std::size_t index = 0; index + 2U < tokens_.size(); ++index) {
            const auto& library = tokens_[index];
            if (!basic(library) || tokens_[index + 1U].kind != TokenKind::Dot
                || !basic(tokens_[index + 2U])) {
                continue;
            }
            const auto name = detail::ascii_lower(library.text);
            if (name != "std" && name != "ieee") {
                continue;
            }
            references.push_back(
                name + "." + detail::ascii_lower(tokens_[index + 2U].text));
        }
        std::ranges::sort(references);
        references.erase(std::ranges::unique(references).begin(), references.end());
        for (auto& unit : design.units) {
            unit.vhdl_library_unit_references = references;
        }
    }
    design.vhdl_profile_compatible = vhdl_profile_compatible_;
    design.vhdl_token_count = tokens_.size();
    return ParseResult { std::move(design), std::move(diagnostics_) };
}

SourceSpan VhdlParser::span_from(const Token& first, const Token& last)
{
    return cover(first.span, last.span);
}

std::string VhdlParser::string_literal_text(const Token& token)
{
    if (token.text.size() >= 2 && token.text.front() == '"' && token.text.back() == '"') {
        const auto spelling = token.text.substr(1, token.text.size() - 2);
        std::string result;
        result.reserve(spelling.size());
        for (std::size_t index = 0; index < spelling.size(); ++index) {
            result.push_back(spelling[index]);
            if (spelling[index] == '"' && index + 1 < spelling.size() && spelling[index + 1] == '"') {
                ++index;
            }
        }
        return result;
    }
    return token.text;
}

std::optional<VhdlContextItem> VhdlParser::parse_context_item()
{
    const auto start = advance();
    const auto context_kind = detail::iequals(start.text, "library")
        ? VhdlContextItemKind::LibraryClause
        : detail::iequals(start.text, "use")
        ? VhdlContextItemKind::UseClause
        : VhdlContextItemKind::ContextReference;

    if (context_kind == VhdlContextItemKind::ContextReference) {
        (void)require_vhdl_standard(
            start,
            VhdlStandard::Vhdl2008,
            "context references",
            "expand the referenced context into explicit library and use clauses");
    }

    if (context_kind == VhdlContextItemKind::ContextReference && at(TokenKind::Identifier) && keyword("is", 1, true)) {
        error(start, "FSIM-VHDL-UNSUPPORTED-015",
            "a context declaration cannot be nested where a context "
            "reference is required");
        while (!at_end()) {
            if (match_keyword("end", true)) {
                match_keyword("context", true);
                if (at(TokenKind::Identifier)) {
                    advance();
                }
                skip_to_semicolon();
                break;
            }
            advance();
        }
        return std::nullopt;
    }

    VhdlContextItem item;
    item.kind = context_kind;
    std::string selected_name;
    bool malformed = false;
    while (!at_end() && !at(TokenKind::Semicolon)) {
        if (match(TokenKind::Comma)) {
            if (selected_name.empty() || selected_name.back() == '.') {
                malformed = true;
            } else {
                item.selected_names.push_back(std::move(selected_name));
                selected_name.clear();
            }
            continue;
        }
        if (at(TokenKind::Dot)) {
            if (selected_name.empty() || selected_name.back() == '.') {
                malformed = true;
            } else {
                selected_name.push_back('.');
            }
            advance();
            continue;
        }
        if (at(TokenKind::Identifier)) {
            const auto identifier = advance();
            if (!selected_name.empty() && selected_name.back() != '.') {
                malformed = true;
            } else {
                selected_name += context_identifier(identifier.text);
            }
            continue;
        }
        // A use clause may select an operator symbol (`use pkg."+";`,
        // IEEE 1076-2008 12.4).
        if (at(TokenKind::StringLiteral)
            && context_kind == VhdlContextItemKind::UseClause
            && !selected_name.empty() && selected_name.back() == '.') {
            selected_name += advance().text;
            continue;
        }
        malformed = true;
        advance();
    }
    if (!selected_name.empty() && selected_name.back() != '.') {
        item.selected_names.push_back(std::move(selected_name));
    } else {
        malformed = true;
    }
    if (!match(TokenKind::Semicolon)) {
        malformed = true;
    }
    std::unordered_set<std::string_view> unique_names;
    for (const auto& name : item.selected_names) {
        const auto part_count = selected_name_part_count(name);
        const bool valid_shape = context_kind == VhdlContextItemKind::LibraryClause ? part_count == 1
            : context_kind == VhdlContextItemKind::UseClause                        ? part_count >= 2
                                                                                    : part_count == 2;
        if (!valid_shape || !unique_names.insert(name).second) {
            malformed = true;
        }
    }
    if (malformed) {
        error(start, "FSIM-VHDL-PARSE-044",
            "malformed or unterminated VHDL context clause");
    }
    // A use clause in a declarative region makes the package's names visible
    // for the rest of the design unit (IEEE 1076-2008 12.4); the unit's
    // context clause resets this flag for the next unit.
    if (item.kind == VhdlContextItemKind::UseClause) {
        for (const auto& name : item.selected_names) {
            numeric_bit_context_ = numeric_bit_context_
                || name == "ieee.numeric_bit"
                || name.starts_with("ieee.numeric_bit.");
        }
    }
    item.span = span_from(start, previous());
    if (item.kind == VhdlContextItemKind::UseClause && !malformed) {
        use_vhdl_external_aliases(item);
    }
    return item;
}

void VhdlParser::use_vhdl_external_aliases(const VhdlContextItem& item)
{
    auto& visible = vhdl_external_alias_units_ == 0U
        ? vhdl_context_external_aliases_
        : vhdl_external_aliases_;
    for (const auto& name : item.selected_names) {
        // `[library.]package.all` or `[library.]package.alias`.
        const auto parts = support::split_vhdl_selected_name(name);
        if (parts.size() < 2U) {
            continue;
        }
        const auto package = vhdl_primary_external_aliases_.find(
            std::string { parts[parts.size() - 2U] });
        if (package == vhdl_primary_external_aliases_.end()) {
            continue;
        }
        const std::string suffix { parts.back() };
        if (suffix == "all") {
            for (const auto& [alias, expression] : package->second) {
                visible.insert_or_assign(alias, expression);
            }
        } else if (const auto alias = package->second.find(suffix);
                   alias != package->second.end()) {
            visible.insert_or_assign(alias->first, alias->second);
        }
    }
}

Token VhdlParser::expect_identifier(std::string_view description)
{
    if (at(TokenKind::Identifier) && is_vhdl_reserved_word(current().text, vhdl_standard_)) {
        // `all` is a reserved-word designator in selected names and sensitivity
        // lists, both of which intentionally reuse this identifier helper.
        // A design unit may not be named `all` (IEEE 1076-1993 13.9).
        const bool unit_name = description == "entity name"
            || description == "package name"
            || description == "architecture name";
        if ((detail::iequals(current().text, "all") && !unit_name)
            || description == "attribute designator"
            || description == "attribute entity class") {
            return advance();
        }
        const auto reserved = advance();
        error(reserved, "FSIM-VHDL-LEX-002",
            "reserved word '" + reserved.text + "' cannot be used as a VHDL-" + std::string(to_string(vhdl_standard_)) + " identifier; use an extended identifier or select an "
                                                                                                                         "older language revision where the word is not reserved");
        return reserved;
    }
    return expect(TokenKind::Identifier, description, "FSIM-VHDL-PARSE-001");
}

bool VhdlParser::require_vhdl_standard(const Token& token,
    const VhdlStandard minimum,
    const std::string_view feature,
    const std::string_view migration)
{
    if (vhdl_standard_ >= minimum) {
        return true;
    }
    vhdl_profile_compatible_ = false;
    error(token, "FSIM-FE-VHSTD-003",
        std::string(feature) + " requires VHDL-" + std::string(to_string(minimum)) + " or later, but this source "
                                                                                     "selects VHDL-"
            + std::string(to_string(vhdl_standard_)) + "; " + std::string(migration));
    return false;
}

DesignUnit VhdlParser::parse_context_declaration(const Token& start)
{
    ExternalAliasUnit external_aliases { *this };
    DesignUnit unit;
    const VhdlDeclarationIndexes::Frame unit_declarations{
        declaration_indexes_, unit};
    unit.kind = UnitKind::VhdlContext;
    unit.language = Language::Vhdl2008;
    const auto name = expect_identifier("context name");
    unit.name = vhdl_name(name.text);
    unit.vhdl_extended_name = support::is_extended_vhdl_identifier(name.text);
    expect_keyword("is", true, "FSIM-VHDL-PARSE-090");
    while (!at_end() && !keyword("end", 0, true)) {
        if (any_keyword({ "library", "use", "context" }, true)) {
            if (auto item = parse_context_item()) {
                // 13.3: no library clause of a context declaration defines
                // the library logical name WORK, and no selected name of a
                // use clause or context reference in it has WORK as its
                // prefix (an extended identifier \work\ is another name,
                // 15.4.3).
                for (const auto& selected : item->selected_names) {
                    const auto parts
                        = support::split_vhdl_selected_name(selected);
                    const bool library_clause = item->kind
                        == VhdlContextItemKind::LibraryClause;
                    if (!parts.empty() && (library_clause || parts.size() > 1U)
                        && support::equal_ignoring_ascii_case(parts.front(), "work")) {
                        diagnostics_.push_back(Diagnostic {
                            DiagnosticSeverity::Error, "FSIM-VHDL-PARSE-304",
                            library_clause
                                ? "a library clause in a context declaration "
                                  "defines the library logical name WORK "
                                  "(IEEE 1076-2008 13.3)"
                                : "a selected name in a context declaration has "
                                  "the library logical name WORK as its prefix "
                                  "(IEEE 1076-2008 13.3)",
                            item->span, { } });
                        break;
                    }
                }
                unit.vhdl_context.push_back(std::move(*item));
            }
            continue;
        }
        const auto declaration = advance();
        error(declaration, "FSIM-VHDL-UNSUPPORTED-024",
            "unsupported context declaration item '" + declaration.text + "'");
        skip_to_semicolon();
    }
    expect_keyword("end", true, "FSIM-VHDL-PARSE-091");
    (void)match_keyword("context", true);
    if (at(TokenKind::Identifier)) {
        const auto end_name = advance();
        if (vhdl_name(end_name.text) != unit.name) {
            error(end_name, "FSIM-VHDL-PARSE-092",
                "context end name does not match '" + unit.name + "'");
        }
    }
    expect(TokenKind::Semicolon, "';' after context declaration",
        "FSIM-VHDL-PARSE-093");
    unit.span = span_from(start, previous());
    return unit;
}

DesignUnit VhdlParser::parse_local_vhdl_package(const Token& start, const bool body)
{
    // A local package is a declarative item of the unit being parsed, not a
    // design unit: the state the parser keeps for that unit (named types,
    // the secondary unit key, use clauses of nested declarative parts,
    // implicit subprogram instances of calls) stays the unit's.
    auto saved_types = vhdl_named_types_;
    auto saved_kinds = vhdl_named_type_kinds_;
    auto saved_context = std::move(deferred_context_items_);
    auto saved_functions = std::move(pending_call_function_instances_);
    auto saved_procedures = std::move(pending_call_procedure_instances_);
    deferred_context_items_.clear();
    pending_call_function_instances_.clear();
    pending_call_procedure_instances_.clear();
    auto nested = parse_package(start, body);
    vhdl_named_types_ = std::move(saved_types);
    vhdl_named_type_kinds_ = std::move(saved_kinds);
    pending_call_function_instances_ = std::move(saved_functions);
    pending_call_procedure_instances_ = std::move(saved_procedures);
    // Its use clauses (of its own declarative part and of the subprograms
    // in it) are the enclosing unit's context items: the analysis places
    // each in the innermost region whose span holds it (12.4).
    deferred_context_items_ = std::move(saved_context);
    for (auto& item : nested.vhdl_context) {
        deferred_context_items_.push_back(std::move(item));
    }
    nested.vhdl_context.clear();
    return nested;
}

DesignUnit VhdlParser::parse_package(const Token& start, const bool body)
{
    vhdl_named_types_.clear();
    vhdl_named_type_kinds_.clear();
    ExternalAliasUnit external_aliases { *this };
    DesignUnit unit;
    const VhdlDeclarationIndexes::Frame unit_declarations{
        declaration_indexes_, unit};
    unit.kind = UnitKind::VhdlPackage;
    unit.language = Language::Vhdl2008;
    const auto name = expect_identifier("package name");
    unit.name = vhdl_name(name.text);
    unit.vhdl_extended_name = support::is_extended_vhdl_identifier(name.text);
    if (body) {
        // Package bodies share the package design-unit kind so existing package
        // lookup stays stable; primary_name distinguishes the secondary body
        // unit until elaboration merges its bounded subprogram bodies.
        unit.primary_name = unit.name;
        unit.vhdl_extended_primary_name = unit.vhdl_extended_name;
        external_aliases.secondary_of(unit.name);
    } else {
        external_aliases.primary(unit.name);
    }
    expect_keyword("is", true, "FSIM-VHDL-PARSE-086");
    while (!at_end() && !keyword("end", 0, true)) {
        if (parse_vhdl_psl_declaration(unit)) {
            continue;
        }
        if (keyword("generic", 0, true) && vhdl_generic_clause_precedes_subprogram()) {
            const auto generic_start = advance();
            parse_vhdl_generic_subprogram(unit, generic_start, true);
        } else if (!body && match_keyword("generic", true)) {
            // Packages have generic clauses from VHDL-2008 (4.7).
            (void)require_vhdl_standard(previous(), VhdlStandard::Vhdl2008,
                "a package generic clause",
                "select VHDL-2008 or declare the parameters as constants");
            parse_vhdl_generics(unit, previous());
        } else if (match_keyword("constant", true)) {
            parse_package_constant(unit, previous(), body);
        } else if ((keyword("pure", 0, true) || keyword("impure", 0, true)) && keyword("function", 1, true)) {
            const bool pure = match_keyword("pure", true);
            if (!pure) {
                (void)match_keyword("impure", true);
            }
            const auto function_start = expect_keyword("function", true);
            parse_vhdl_function_item(unit, function_start, pure, true);
        } else if (match_keyword("function", true)) {
            parse_vhdl_function_item(unit, previous(), true, true);
        } else if (match_keyword("procedure", true)) {
            parse_vhdl_procedure_item(unit, previous(), true);
        } else if (match_keyword("file", true)) {
            parse_vhdl_file_declaration(unit.variables, previous());
        } else if (keyword("use", 0, true)) {
            // A use clause in a declarative region (IEEE 1076-2008 12.4) is
            // treated as part of the unit's context clause.
            if (auto item = parse_context_item()) {
                unit.vhdl_context.push_back(std::move(*item));
            }
        } else if (!body && match_keyword("signal", true)) {
            // Package signals (IEEE 1076-2008 4.7, 6.4.2.3).
            parse_signal_declaration(unit.signals, &unit.parameters);
        } else if (match_keyword("shared", true)) {
            // Package shared variables (IEEE 1076-2008 4.7, 4.8, 6.4.2.4).
            parse_vhdl_shared_variable(unit, previous());
        } else if (vhdl_sequential_local_package_depth_ != 0U
            && match_keyword("variable", true)) {
            // A package declared in a process statement, subprogram body or
            // protected type body declares ordinary variables (4.7).
            parse_vhdl_shared_variable(unit, previous(), false);
        } else if (match_keyword("view", true)) {
            parse_vhdl_mode_view_declaration(
                unit.type_aliases, previous());
        } else if (match_keyword("type", true)) {
            parse_type_declaration(unit, previous());
        } else if (match_keyword("subtype", true)) {
            parse_subtype_declaration(unit, previous());
        } else if (match_keyword("alias", true)) {
            parse_vhdl_object_alias(
                unit.type_aliases, unit.signal_aliases, previous());
        } else if (!body && match_keyword("component", true)) {
            const auto component_start = previous();
            auto declaration = parse_vhdl_component_declaration(
                component_start, unit.vhdl_component_declarations.size());
            declaration.region = VhdlComponentDeclarationRegion::Package;
            declaration.owner_name = unit.name;
            add_vhdl_component_declaration(unit.vhdl_component_declarations,
                std::move(declaration), component_start);
        } else if (match_keyword("attribute", true)) {
            parse_vhdl_attribute_declaration(unit, previous());
        } else if (match_keyword("group", true)) {
            parse_vhdl_group_declaration(unit, previous());
        } else if (match_keyword("disconnect", true)) {
            parse_vhdl_disconnection_specification(
                unit.vhdl_disconnections, previous());
        } else if (keyword("package", 0, true) && keyword("new", 3, true)) {
            // A package instantiation in a package declarative region
            // (IEEE 1076-2008 4.7, 4.9).
            const auto package_start = advance();
            parse_local_vhdl_package_instantiation(
                unit.package_instances, package_start);
        } else if (vhdl_standard_ >= VhdlStandard::Vhdl2008
            && keyword("package", 0, true)
            && (keyword("body", 1, true)
                || (at(TokenKind::Identifier, 1) && keyword("is", 2, true)))) {
            // A package declaration or body in a package declarative region
            // (IEEE 1076-2008 4.7, 4.8; earlier standards forbid it).
            const auto nested_start = advance();
            const bool nested_body = match_keyword("body", true);
            unit.vhdl_local_packages.push_back(
                parse_local_vhdl_package(nested_start, nested_body));
        } else if (match(TokenKind::PslDirective)) {
            error(previous(), "FSIM-VHDL-PSL-009",
                "a PSL directive is not legal in a package declarative region");
            skip_to_semicolon();
        } else {
            const auto declaration = advance();
            error(declaration, "FSIM-VHDL-UNSUPPORTED-022",
                "unsupported package declaration '" + declaration.text + "'");
            skip_to_semicolon();
        }
    }
    if (body) {
        expect_keyword("end", true, "FSIM-VHDL-PARSE-166");
        if (keyword("package", 0, true)) {
            (void)require_vhdl_standard(
                current(), VhdlStandard::Vhdl1993,
                "the 'package body' keywords after 'end'",
                "select VHDL-1993 or omit the keywords");
            (void)advance();
            (void)match_keyword("body", true);
        }
        if (at(TokenKind::Identifier)) {
            const auto end_name = advance();
            if (vhdl_name(end_name.text) != unit.name) {
                error(end_name, "FSIM-VHDL-SEM-047",
                    "package body end name does not match '" + unit.name + "'");
            }
        }
        expect(TokenKind::Semicolon, "';' after package body",
            "FSIM-VHDL-PARSE-167");
    } else {
        // 4.7: a simple name at the end repeats the package's.
        parse_vhdl_end("package", unit.name);
    }
    flush_pending_call_instances(unit);
    for (auto& item : deferred_context_items_) {
        unit.vhdl_context.push_back(std::move(item));
    }
    deferred_context_items_.clear();
    unit.span = span_from(start, previous());
    return unit;
}

void VhdlParser::parse_package_constant(DesignUnit& unit, const Token& start,
    const bool body)
{
    std::vector<Token> names;
    names.push_back(expect_identifier("package constant name"));
    while (match(TokenKind::Comma)) {
        names.push_back(expect_identifier("package constant name"));
    }
    expect(TokenKind::Colon, "':' after package constant names",
        "FSIM-VHDL-PARSE-087");
    const auto type_start = position();
    const auto type = parse_vhdl_type(true);
    // A deferred constant's subtype indication and its full declaration's
    // conform (IEEE 1076-2019 4.8, 4.10).
    const auto type_lexemes = vhdl_lexical_elements(tokens_, type_start, position());
    Expression value;
    bool deferred = false;
    if (match(TokenKind::ColonEqual)) {
        value = parse_expression();
    } else if (!body) {
        deferred = true;
    } else {
        error(current(), "FSIM-VHDL-PARSE-088",
            "a package constant requires a default expression");
    }
    expect(TokenKind::Semicolon, "';' after package constant declaration",
        "FSIM-VHDL-PARSE-089");
    // A deferred constant is named before its full declaration only in a
    // default expression of a local generic, local port or formal parameter
    // (IEEE 1076-2008 4.8).
    if (body) {
        if (const auto pending = vhdl_pending_deferred_constants_.find(unit.name);
            pending != vhdl_pending_deferred_constants_.end()) {
            const auto references = [&](const auto& self, const Expression& node)
                -> const Expression* {
                // By identity (15.4): an extended name keeps its written
                // spelling on the node (F-K-V162).
                if (node.kind == ExpressionKind::Identifier
                    && pending->second.contains(
                        node.vhdl_selected_name_spelling
                                && support::is_extended_vhdl_identifier(
                                    *node.vhdl_selected_name_spelling)
                            ? *node.vhdl_selected_name_spelling
                            : vhdl_name(node.text))) {
                    return &node;
                }
                for (const auto& operand : node.operands) {
                    if (const auto* found = self(self, operand)) {
                        return found;
                    }
                }
                return nullptr;
            };
            if (const auto* early = references(references, value)) {
                error(start, "FSIM-VHDL-SEM-130",
                    "deferred constant '" + vhdl_name(early->text)
                        + "' is named before its full declaration");
            }
            for (const auto& constant_name : names) {
                pending->second.erase(vhdl_identity_key(constant_name));
            }
        }
    } else if (deferred) {
        for (const auto& constant_name : names) {
            vhdl_pending_deferred_constants_[unit.name].insert(
                vhdl_identity_key(constant_name));
        }
    }
    for (const auto& constant_name : names) {
        const auto canonical = vhdl_name(constant_name.text);
        const auto identity = vhdl_identity_key(constant_name);
        if (vhdl_declares("vhdl-package-constant-duplicate", unit.parameters, identity)) {
            error(constant_name, "FSIM-VHDL-SEM-020",
                "duplicate package constant declaration '" + canonical + "'");
            continue;
        }
        auto declaration = ParameterDeclaration {
            canonical, type, value, true, span_from(start, previous()),
            ParameterKind::Value, std::nullopt
        };
        declaration.vhdl_deferred = deferred;
        declaration.vhdl_subtype_lexemes = type_lexemes;
        declaration.vhdl_spelling = vhdl_written_spelling(constant_name);
        unit.parameters.push_back(std::move(declaration));
    }
}

DesignUnit VhdlParser::parse_entity(const Token& start)
{
    vhdl_named_types_.clear();
    vhdl_named_type_kinds_.clear();
    ExternalAliasUnit external_aliases { *this };
    DesignUnit unit;
    const VhdlDeclarationIndexes::Frame unit_declarations{
        declaration_indexes_, unit};
    unit.kind = UnitKind::VhdlEntity;
    unit.language = Language::Vhdl2008;
    const auto name = expect_identifier("entity name");
    unit.name = vhdl_name(name.text);
    external_aliases.primary(unit.name);
    unit.vhdl_extended_name = support::is_extended_vhdl_identifier(name.text);
    expect_keyword("is", true, "FSIM-VHDL-PARSE-002");

    bool entity_ports_seen = false;
    while (!at_end() && !keyword("begin", 0, true)
        && !keyword("end", 0, true)) {
        if (parse_vhdl_psl_declaration(unit)) {
            continue;
        }
        if (keyword("generic", 0, true) && vhdl_generic_clause_precedes_subprogram()) {
            const auto generic_start = advance();
            parse_vhdl_generic_subprogram(unit, generic_start, true);
        } else if (match_keyword("port", true)) {
            if (entity_ports_seen) {
                error(previous(), "FSIM-VHDL-PARSE-302",
                    "an entity header has at most one port clause");
            }
            parse_vhdl_ports(unit);
            entity_ports_seen = true;
        } else if (match_keyword("generic", true)) {
            if (entity_ports_seen) {
                // The generic clause precedes the port clause (IEEE
                // 1076-2008 6.5.6.1).
                error(previous(), "FSIM-VHDL-SEM-117",
                    "a generic clause must precede the port clause");
            } else if (!unit.parameters.empty()) {
                error(previous(), "FSIM-VHDL-PARSE-302",
                    "an entity header has at most one generic clause");
            }
            parse_vhdl_generics(unit, previous());
        } else if ((keyword("pure", 0, true) || keyword("impure", 0, true)) && keyword("function", 1, true)) {
            const bool pure = match_keyword("pure", true);
            if (!pure) {
                (void)match_keyword("impure", true);
            }
            const auto function_start = expect_keyword("function", true);
            parse_vhdl_function_item(unit, function_start, pure, true);
        } else if (match_keyword("function", true)) {
            parse_vhdl_function_item(unit, previous(), true, true);
        } else if (match_keyword("procedure", true)) {
            parse_vhdl_procedure_item(unit, previous(), true);
        } else if (match_keyword("file", true)) {
            parse_vhdl_file_declaration(unit.variables, previous());
        } else if (keyword("use", 0, true)) {
            // A use clause in a declarative region (IEEE 1076-2008 12.4) is
            // treated as part of the unit's context clause.
            if (auto item = parse_context_item()) {
                unit.vhdl_context.push_back(std::move(*item));
            }
        } else if (match_keyword("constant", true)) {
            // Entity declarative constants (IEEE 1076-2008 3.2.3), retained
            // as local values after the generics.
            GenerateBody declarations;
            const VhdlDeclarationIndexes::Frame declarations_declarations{
                declaration_indexes_, declarations};
            declarations.constants = std::move(unit.parameters);
            parse_vhdl_generate_constant(declarations, previous());
            unit.parameters = std::move(declarations.constants);
        } else if (match_keyword("signal", true)) {
            // Entity declarative signals (IEEE 1076-2008 3.2.3).
            parse_signal_declaration(unit.signals, &unit.parameters);
        } else if (match_keyword("shared", true)) {
            // Shared variables are entity declarative items too (IEEE
            // 1076-2008 3.2.3).
            parse_vhdl_shared_variable(unit, previous());
        } else if (match_keyword("disconnect", true)) {
            parse_vhdl_disconnection_specification(
                unit.vhdl_disconnections, previous());
        } else if (keyword("package", 0, true)
            && (keyword("body", 1, true)
                || (at(TokenKind::Identifier, 1) && keyword("is", 2, true)
                    && !keyword("new", 3, true)))) {
            // A package declaration or body in an entity or architecture
            // declarative part (IEEE 1076-2008 3.2.3, 3.3.2, 4.7, 4.8): a
            // declaration of the unit's region with its own nested region.
            const auto package_start = advance();
            const bool package_body = match_keyword("body", true);
            (void)require_vhdl_standard(package_start, VhdlStandard::Vhdl2008,
                package_body ? "a package body in an entity or architecture"
                             : "a package declaration in an entity or architecture",
                "select VHDL-2008 or declare the package as a design unit");
            unit.vhdl_local_packages.push_back(
                parse_local_vhdl_package(package_start, package_body));
        } else if (match_keyword("package", true)) {
            const auto package_start = previous();
            parse_local_vhdl_package_instantiation(
                unit.package_instances, package_start);
        } else if (match_keyword("view", true)) {
            parse_vhdl_mode_view_declaration(
                unit.type_aliases, previous());
        } else if (match_keyword("type", true)) {
            parse_type_declaration(unit, previous());
        } else if (match_keyword("subtype", true)) {
            parse_subtype_declaration(unit, previous());
        } else if (match_keyword("alias", true)) {
            parse_vhdl_object_alias(
                unit.type_aliases, unit.signal_aliases, previous());
        } else if (match_keyword("component", true)) {
            const auto component_start = previous();
            auto declaration = parse_vhdl_component_declaration(
                component_start, unit.vhdl_component_declarations.size());
            declaration.region = VhdlComponentDeclarationRegion::Entity;
            declaration.owner_name = unit.name;
            add_vhdl_component_declaration(unit.vhdl_component_declarations,
                std::move(declaration), component_start);
        } else if (match_keyword("attribute", true)) {
            parse_vhdl_attribute_declaration(unit, previous());
        } else if (match_keyword("group", true)) {
            parse_vhdl_group_declaration(unit, previous());
        } else if (match(TokenKind::PslDirective)) {
            error(previous(), "FSIM-VHDL-PSL-009",
                "this embedded PSL item is not a declaration in the entity "
                "declarative region");
            skip_to_semicolon();
        } else {
            const auto declaration = advance();
            error(declaration, "FSIM-VHDL-UNSUPPORTED-003",
                "unsupported entity declaration '" + declaration.text + "'");
            skip_to_semicolon();
        }
    }

    if (match_keyword("begin", true)) {
        while (!at_end() && !keyword("end", 0, true)) {
            const auto statement_start = current();
            const auto statements = unit.concurrent_statements.size();
            const auto instances = unit.instances.size();
            const auto generates = unit.generate_regions.size();
            parse_concurrent_statement(unit);
            // Entity statements are passive (IEEE 1076-2008 3.2.4): no
            // signal assignments, instances or generate statements.
            const bool assignment = std::any_of(
                unit.concurrent_statements.begin()
                    + static_cast<std::ptrdiff_t>(statements),
                unit.concurrent_statements.end(),
                [](const Statement& statement) {
                    return statement.kind == StatementKind::Assignment;
                });
            if (assignment || unit.instances.size() != instances
                || unit.generate_regions.size() != generates) {
                error(statement_start, "FSIM-VHDL-SEM-115",
                    "an entity statement part may contain only passive "
                    "concurrent assertions, procedure calls and processes");
            }
        }
    }

    // 3.2.1: a simple name at the end repeats the entity's.
    parse_vhdl_end("entity", unit.name);
    flush_pending_call_instances(unit);
    for (auto& item : deferred_context_items_) {
        unit.vhdl_context.push_back(std::move(item));
    }
    deferred_context_items_.clear();
    unit.span = span_from(start, previous());
    return unit;
}

void VhdlParser::add_vhdl_generic(DesignUnit& unit,
    ParameterDeclaration generic,
    const Token& name)
{
    const auto canonical = generic.name;
    // An interface subprogram or package generic arrives with the spelling
    // its own parse took from its name token.
    if (generic.vhdl_spelling.empty() && name.kind == TokenKind::Identifier) {
        generic.vhdl_spelling = vhdl_written_spelling(name);
    }
    // The same identifier (15.4: \g\ and g differ) declared twice.
    const auto identity = vhdl_declared_identity_key(generic);
    const auto type_conflict = generic.kind == ParameterKind::Type
        && (vhdl_named_types_.contains(canonical)
            || vhdl_declares("vhdl-generic-type-conflict", unit.type_aliases, identity));
    const auto object_conflict
        = vhdl_declares("vhdl-generic-port-conflict", unit.ports,
              identity)
        || vhdl_declares("vhdl-generic-signal-conflict", unit.signals, identity);
    if (type_conflict) {
        error(name, "FSIM-VHDL-SEM-036",
            "interface type generic '" + canonical + "' conflicts with a bounded type declaration");
        return;
    }
    if (object_conflict) {
        error(name, "FSIM-VHDL-SEM-014",
            "generic '" + canonical + "' conflicts with an object declaration");
        return;
    }
    if (vhdl_declares("vhdl-generic-duplicate", unit.parameters,
            identity)) {
        error(name, "FSIM-VHDL-SEM-013",
            "duplicate generic declaration '" + canonical + "'");
        return;
    }
    unit.parameters.push_back(std::move(generic));
}

void VhdlParser::parse_vhdl_generics(DesignUnit& unit, const Token& start,
    const bool expect_terminating_semicolon)
{
    expect(TokenKind::LeftParen, "'(' after generic", "FSIM-VHDL-PARSE-050");
    const auto end_declaration = [&] {
        if (!match(TokenKind::Semicolon) && !at(TokenKind::RightParen)) {
            error(current(), "FSIM-VHDL-PARSE-052",
                "expected ';' between generic declarations");
            skip_to_semicolon();
        }
    };
    // An interface package or subprogram generic, named by its declaration.
    const auto add_interface_generic = [&](ParameterDeclaration generic) {
        Token name;
        name.kind = TokenKind::Identifier;
        name.text = generic.name;
        name.span = generic.span;
        add_vhdl_generic(unit, std::move(generic), name);
        end_declaration();
    };
    while (!at_end() && !at(TokenKind::RightParen)) {
        if (match_keyword("package", true)) {
            const auto package_start = previous();
            require_vhdl_standard(
                package_start, VhdlStandard::Vhdl2008,
                "an interface package generic",
                "select VHDL-2008 or replace it with an ordinary value generic");
            auto generic = parse_vhdl_interface_package(package_start);
            add_interface_generic(std::move(generic));
            continue;
        }
        if (keyword("function", 0, true)
            || ((keyword("pure", 0, true) || keyword("impure", 0, true))
                && keyword("function", 1, true))) {
            const bool pure = !match_keyword("impure", true);
            (void)match_keyword("pure", true);
            const auto function_start = expect_keyword("function", true);
            require_vhdl_standard(
                function_start, VhdlStandard::Vhdl2008,
                "an interface function generic",
                "select VHDL-2008 or declare the subprogram outside the generic "
                "interface");
            add_interface_generic(
                parse_vhdl_interface_function(function_start, pure));
            continue;
        }
        if (match_keyword("procedure", true)) {
            const auto procedure_start = previous();
            require_vhdl_standard(
                procedure_start, VhdlStandard::Vhdl2008,
                "an interface procedure generic",
                "select VHDL-2008 or declare the subprogram outside the generic "
                "interface");
            auto generic = parse_vhdl_interface_procedure(procedure_start);
            add_interface_generic(std::move(generic));
            continue;
        }
        if (match_keyword("type", true)) {
            const auto type_start = previous();
            require_vhdl_standard(
                type_start, VhdlStandard::Vhdl2008,
                "an interface type generic",
                "select VHDL-2008 or pass an object of a concrete subtype");
            const auto name = expect_identifier("interface type generic name");
            ParameterDeclaration generic;
            generic.name = vhdl_name(name.text);
            generic.kind = ParameterKind::Type;
            if (match_keyword("is", true)) {
                require_vhdl_standard(
                    previous(), VhdlStandard::Vhdl2019,
                    "a classified unspecified interface type",
                    "select VHDL-2019 or use the unclassified 'type T' form");
                generic.type = parse_vhdl_unspecified_type(type_start);
                generic.type.vhdl_unspecified->inference_identity =
                    vhdl_declaration_identity(type_start, generic.name);
            } else if (match(TokenKind::ColonEqual)) {
                error(previous(), "FSIM-VHDL-UNSUPPORTED-028",
                    "a VHDL interface type does not use a value-like default");
                (void)parse_vhdl_type(true);
            }
            generic.span = span_from(type_start, previous());
            add_vhdl_generic(unit, std::move(generic), name);
            end_declaration();
            continue;
        }
        InterfaceObjectClass object_class = InterfaceObjectClass::Constant;
        if (!match_keyword("constant", true) && (match_keyword("variable", true) || match_keyword("signal", true) || match_keyword("file", true))) {
            error(previous(), "FSIM-VHDL-SEM-076",
                "a VHDL value generic must have constant object class");
        }
        std::vector<Token> names;
        names.push_back(expect_identifier("generic name"));
        while (match(TokenKind::Comma)) {
            names.push_back(expect_identifier("generic name"));
        }
        expect(TokenKind::Colon, "':' after generic name", "FSIM-VHDL-PARSE-051");
        PortDirection direction = PortDirection::Input;
        if (!match_keyword("in", true) && (match_keyword("out", true) || match_keyword("inout", true) || match_keyword("buffer", true))) {
            direction = PortDirection::Unknown;
            error(previous(), "FSIM-VHDL-SEM-077",
                "a VHDL value generic must have input mode");
        }
        const auto type = parse_vhdl_type(true);
        const auto packed_width = type.width();
        const bool supported_packed = type.packed_range && type.packed_members.empty() && packed_width && *packed_width != 0 && *packed_width <= std::numeric_limits<std::uint32_t>::max() && (type.domain == ValueDomain::Bit2 || type.domain == ValueDomain::Logic4 || type.domain == ValueDomain::Logic9);
        if (type.named_type.empty() && !(type.builtin_nominal && type.nominal_type == "time") && (type.packed_range ? !supported_packed && type.domain != ValueDomain::String : (type.domain != ValueDomain::Integer && type.domain != ValueDomain::Boolean && type.domain != ValueDomain::Bit2 && type.domain != ValueDomain::Logic4 && type.domain != ValueDomain::Logic9 && (type.domain != ValueDomain::String || type.spelling.substr(type.spelling.find_last_of('.') == std::string::npos ? 0 : type.spelling.find_last_of('.') + 1) == "line")))) {
            error(names.front(), "FSIM-VHDL-UNSUPPORTED-018",
                "this generic type is outside the scalar integer, Boolean, bit, "
                "SimIR-representable packed logic, and physical-time subset");
        }
        Expression default_value;
        if (match(TokenKind::ColonEqual)) {
            default_value = parse_expression();
        }
        for (const auto& name : names) {
            add_vhdl_generic(unit,
                ParameterDeclaration {
                    vhdl_name(name.text), type, default_value, false,
                    span_from(name, previous()), ParameterKind::Value,
                    std::nullopt, object_class, direction },
                name);
        }
        if (!match(TokenKind::Semicolon) && !at(TokenKind::RightParen)) {
            error(current(), "FSIM-VHDL-PARSE-052",
                "expected ';' between generic declarations");
            skip_to_semicolon();
        }
    }
    expect(TokenKind::RightParen, "')' after generic declarations",
        "FSIM-VHDL-PARSE-053");
    if (expect_terminating_semicolon) {
        expect(TokenKind::Semicolon, "';' after generic clause",
            "FSIM-VHDL-PARSE-054");
    }
    (void)start;
}

void VhdlParser::parse_vhdl_ports(DesignUnit& unit)
{
    expect(TokenKind::LeftParen, "'(' after port", "FSIM-VHDL-PARSE-003");
    if (at(TokenKind::RightParen)) {
        // A port clause lists at least one interface (IEEE 1076-2008 6.5.6.3).
        error(current(), "FSIM-VHDL-PARSE-302", "a VHDL port clause cannot be empty");
    }
    while (!at_end() && !at(TokenKind::RightParen)) {
        // A port is an interface signal declaration, which may name its
        // class (IEEE 1076-2008 6.5.2), or a VHDL-2019 interface variable
        // declaration of a shared variable (IEEE 1076-2019 6.5.6.3).
        const bool variable_port = vhdl_standard_ >= VhdlStandard::Vhdl2019
            && match_keyword("variable", true);
        if (!variable_port) {
            (void)match_keyword("signal", true);
        }
        std::vector<Token> names;
        names.push_back(expect_identifier("port name"));
        while (match(TokenKind::Comma)) {
            names.push_back(expect_identifier("port name"));
        }
        expect(TokenKind::Colon, "':' after port name", "FSIM-VHDL-PARSE-004");

        PortDirection direction = PortDirection::Unknown;
        bool linkage { };
        std::optional<VhdlModeViewIndication> mode_view;
        Type type;
        if (match_keyword("in", true)) {
            direction = PortDirection::Input;
        } else if (match_keyword("out", true)) {
            direction = PortDirection::Output;
        } else if (match_keyword("inout", true)) {
            direction = PortDirection::Inout;
        } else if (match_keyword("buffer", true)) {
            direction = PortDirection::Buffer;
        } else if (match_keyword("linkage", true)) {
            // A linkage port is only associated, never read or updated
            // (IEEE 1076-2008 6.5.2); it connects like an inout port.
            direction = PortDirection::Inout;
            linkage = true;
        } else if (match_keyword("view", true)) {
            auto parsed = parse_vhdl_mode_view_indication(previous());
            type = std::move(parsed.type);
            mode_view = std::move(parsed.indication);
        } else if (at(TokenKind::Identifier)) {
            // An omitted mode is `in` (IEEE 1076-2008 6.5.2).
            direction = PortDirection::Input;
        } else {
            error(current(), "FSIM-VHDL-PARSE-005", "expected VHDL port mode");
        }

        std::string resolution_function;
        if (!mode_view && !keyword("type", 0, true)) {
            resolution_function = parse_vhdl_resolution_indication(true);
        }
        if (!mode_view) {
            type = parse_vhdl_type(true, true);
            if (!resolution_function.empty()) {
                type.vhdl_resolution_function = std::move(resolution_function);
            }
        }
        // Interface signal declarations accept the guarded signal kind after
        // the subtype indication (IEEE 1076-2008 6.5.2, 6.4.2.3). Preserve
        // the existing representation so bus semantics reach HIR lowering.
        const std::uint8_t guarded_kind =
            match_keyword("bus", true) ? 1U : 0U;
        std::optional<Expression> default_value;
        if (match(TokenKind::ColonEqual)) {
            // Ports of every mode may have a default; for out, inout and
            // buffer ports it initializes the port's driver (IEEE
            // 1076-2008 6.5.6.3).
            default_value = parse_expression();
        }
        for (const auto& name : names) {
            const auto canonical = vhdl_name(name.text);
            // The same identifier (15.4: \p\ and p differ) declared twice.
            const auto identity = vhdl_identity_key(name);
            if (vhdl_declares("vhdl-port-duplicate", unit.ports,
                    identity)) {
                error(name, "FSIM-VHDL-SEM-002",
                    "duplicate port declaration '" + canonical + "'");
            } else if (vhdl_declares("vhdl-port-generic-conflict", unit.parameters, identity)) {
                error(name, "FSIM-VHDL-SEM-014",
                    "port '" + canonical + "' conflicts with a generic declaration");
            } else {
                unit.ports.push_back(SignalDeclaration { canonical,
                    vhdl_interface_object_type(type, name),
                    direction,
                    true,
                    span_from(name, previous()),
                    std::nullopt,
                    { },
                    { },
                    default_value,
                    mode_view });
                unit.ports.back().vhdl_linkage = linkage;
                unit.ports.back().vhdl_guarded_kind = guarded_kind;
                unit.ports.back().vhdl_variable_port = variable_port;
                unit.ports.back().vhdl_spelling = vhdl_written_spelling(name);
            }
        }

        if (!match(TokenKind::Semicolon) && !at(TokenKind::RightParen)) {
            error(current(), "FSIM-VHDL-PARSE-006",
                "expected ';' between port declarations");
            skip_to_semicolon();
        }
    }
    expect(TokenKind::RightParen, "')' after port declarations",
        "FSIM-VHDL-PARSE-007");
    expect(TokenKind::Semicolon, "';' after port clause", "FSIM-VHDL-PARSE-008");
}

VhdlParser::ParsedVhdlModeViewIndication
VhdlParser::parse_vhdl_mode_view_indication(const Token& start)
{
    require_vhdl_standard(
        start,
        VhdlStandard::Vhdl2019,
        "a view-based interface declaration",
        "select VHDL-2019 or declare ordinary scalar interface modes");

    ParsedVhdlModeViewIndication result;
    // A mode view name may be V'CONVERSE, the view with each mode
    // reversed (IEEE 1076-2019 6.5.2, 16.2.6).
    const auto match_converse = [&] {
        if (at(TokenKind::Apostrophe) && at(TokenKind::Identifier, 1)
            && keyword("converse", 1, true)) {
            advance();
            advance();
            result.indication.converse = true;
        }
    };
    if (match(TokenKind::LeftParen)) {
        result.indication.kind = VhdlModeViewIndicationKind::array;
        result.indication.view = parse_vhdl_selected_name(
            "array element mode view name");
        match_converse();
        expect(
            TokenKind::RightParen,
            "')' after array mode view name",
            "FSIM-VHDL-PARSE-288");
    } else {
        result.indication.kind = VhdlModeViewIndicationKind::record;
        result.indication.view = parse_vhdl_selected_name(
            "record mode view name");
        match_converse();
    }
    if (match_keyword("of", true)) {
        result.indication.explicit_subtype = true;
        result.type = parse_vhdl_type(true, true);
    }
    result.indication.span = span_from(start, previous());
    return result;
}

Type VhdlParser::parse_vhdl_unspecified_type(const Token &start) {
    Type type;
    auto info = std::make_shared<VhdlUnspecifiedTypeInfo>();
    info->inference_identity = vhdl_declaration_identity(start, { });

    const auto accept_box = [&](const std::string_view description) {
        expect(TokenKind::Less, "'<' in " + std::string(description),
            "FSIM-VHDL-PARSE-286");
        expect(TokenKind::Greater, "'>' in " + std::string(description),
            "FSIM-VHDL-PARSE-286");
    };
    const auto named_incomplete_type = [&]() {
        const auto first = expect_identifier("incomplete type mark");
        // The type mark as written (6.3); an extended identifier keeps its
        // written form (15.4.3).
        const auto written_part = [&](const std::string& text) {
            return text.starts_with('\\') ? text : vhdl_name(text);
        };
        Type component;
        component.spelling = vhdl_name(first.text);
        component.vhdl_written_type_mark = written_part(first.text);
        while (match(TokenKind::Dot)) {
            const auto selected = expect_identifier("selected incomplete type mark");
            component.spelling += '.';
            component.spelling += vhdl_name(selected.text);
            component.vhdl_written_type_mark += '.';
            component.vhdl_written_type_mark += written_part(selected.text);
        }
        component.named_type = component.spelling;
        component.named_type_span = cover(first.span, previous().span);
        component.vhdl_written_type_mark_span = component.named_type_span;
        // `T range <>`: an index subtype definition, so the array interface
        // type is unconstrained (6.5.3.2, 5.3.2.1).
        if (match_keyword("range", true)) {
            accept_box("incomplete index subtype");
            info->unconstrained = true;
        }
        return component;
    };
    const auto incomplete_subtype = [&]() {
        if (keyword("type", 0, true)) {
            return parse_vhdl_type(true, true);
        }
        return named_incomplete_type();
    };

    if (match_keyword("private", true)) {
        info->type_class = VhdlUnspecifiedTypeClass::Private;
    } else if (match(TokenKind::Less)) {
        expect(TokenKind::Greater, "'>' in scalar unspecified type",
            "FSIM-VHDL-PARSE-286");
        info->type_class = VhdlUnspecifiedTypeClass::Scalar;
    } else if (match(TokenKind::LeftParen)) {
        accept_box("discrete unspecified type");
        expect(TokenKind::RightParen, "')' after discrete unspecified type",
            "FSIM-VHDL-PARSE-286");
        info->type_class = VhdlUnspecifiedTypeClass::Discrete;
    } else if (match_keyword("range", true)) {
        accept_box("numeric unspecified type");
        if (match(TokenKind::Dot)) {
            accept_box("floating unspecified type");
            info->type_class = VhdlUnspecifiedTypeClass::Floating;
        } else {
            info->type_class = VhdlUnspecifiedTypeClass::Integer;
        }
    } else if (match_keyword("units", true)) {
        accept_box("physical unspecified type");
        info->type_class = VhdlUnspecifiedTypeClass::Physical;
    } else if (match_keyword("array", true)) {
        info->type_class = VhdlUnspecifiedTypeClass::Array;
        expect(TokenKind::LeftParen, "'(' after array",
            "FSIM-VHDL-PARSE-286");
        do {
            info->component_types.push_back(incomplete_subtype());
            ++info->array_index_count;
        } while (match(TokenKind::Comma));
        expect(TokenKind::RightParen, "')' after incomplete array indexes",
            "FSIM-VHDL-PARSE-286");
        expect_keyword("of", true, "FSIM-VHDL-PARSE-286");
        info->component_types.push_back(incomplete_subtype());
    } else if (match_keyword("access", true)) {
        info->type_class = VhdlUnspecifiedTypeClass::Access;
        info->component_types.push_back(incomplete_subtype());
    } else if (match_keyword("file", true)) {
        info->type_class = VhdlUnspecifiedTypeClass::File;
        expect_keyword("of", true, "FSIM-VHDL-PARSE-286");
        info->component_types.push_back(incomplete_subtype());
    } else {
        error(current(), "FSIM-VHDL-PARSE-286",
            "expected a private, scalar, discrete, integer, physical, "
            "floating, array, access, or file unspecified type category");
        if (!at_end()) {
            advance();
        }
    }
    info->span = span_from(start, previous());
    type.named_type_span = info->span;
    type.vhdl_unspecified = std::move(info);
    return type;
}

Type VhdlParser::parse_vhdl_type(const bool allow_integer,
    const bool /*runtime_base_integer_only*/)
{
    const auto begin = position();
    auto type = parse_vhdl_type_mark_and_constraint(allow_integer);
    // The type mark as written: the selected name at the start (6.3).
    if (!type.vhdl_unspecified && begin < tokens_.size()
        && tokens_[begin].kind == TokenKind::Identifier) {
        const auto end = position();
        // An extended identifier keeps its written form (15.4.3): decoded,
        // `\T\` would denote the basic identifier T.
        const auto part = [&](const std::string& text) {
            return text.starts_with('\\') ? text : vhdl_name(text);
        };
        auto written = part(tokens_[begin].text);
        auto last = tokens_[begin].span;
        for (auto index = begin + 1U; index + 1U < end
             && tokens_[index].kind == TokenKind::Dot
             && tokens_[index + 1U].kind == TokenKind::Identifier;
             index += 2U) {
            written += '.';
            written += part(tokens_[index + 1U].text);
            last = tokens_[index + 1U].span;
        }
        type.vhdl_written_type_mark = std::move(written);
        type.vhdl_written_type_mark_span = cover(tokens_[begin].span, last);
    }
    return type;
}

Type VhdlParser::parse_vhdl_type_mark_and_constraint(const bool allow_integer)
{
    if (match_keyword("type", true)) {
        const auto start = previous();
        require_vhdl_standard(
            start, VhdlStandard::Vhdl2019,
            "an unspecified interface type",
            "select VHDL-2019 or name a concrete subtype");
        std::optional<Token> implicit_name;
        if (at(TokenKind::Identifier) && keyword("is", 1, true)) {
            implicit_name = advance();
        }
        expect_keyword("is", true, "FSIM-VHDL-PARSE-286");
        auto type = parse_vhdl_unspecified_type(start);
        if (implicit_name) {
            type.vhdl_unspecified->inference_identity += ":"
                + vhdl_name(implicit_name->text);
        }
        return type;
    }
    const auto first = expect_identifier("subtype indication");
    std::string spelling = vhdl_name(first.text);
    while (match(TokenKind::Dot)) {
        const auto selected = expect_identifier("selected type name");
        spelling += '.';
        spelling += vhdl_name(selected.text);
    }

    // `T'BASE` is allowed only as the prefix of the name of another
    // attribute (IEEE 1076-2019 16.2.2), never as a type mark (6.3).
    if (at(TokenKind::Apostrophe) && keyword("base", 1, true)) {
        advance();
        error(advance(), "FSIM-VHDL-SEM-113",
            "the predefined attribute 'base is allowed only as the prefix of "
            "another attribute, not as a type mark (IEEE 1076-2019 16.2.2)");
    }
    // `obj'subtype` denotes the subtype of an object (IEEE 1076-2008
    // 16.2.2); the HIR resolves the object.
    if (at(TokenKind::Apostrophe) && keyword("subtype", 1, true)) {
        advance();
        const auto attribute = advance();
        require_vhdl_standard(
            attribute, VhdlStandard::Vhdl2008,
            "the predefined 'subtype attribute",
            "select VHDL-2008 or name the subtype explicitly");
        Type type;
        type.spelling = spelling;
        type.vhdl_object_subtype = spelling;
        type.named_type_span = cover(first.span, previous().span);
        return type;
    }
    VhdlPredefinedSubtypeAttribute subtype_attribute {
        VhdlPredefinedSubtypeAttribute::None
    };
    std::optional<Expression> subtype_attribute_dimension;
    if (at(TokenKind::Apostrophe)
        && at(TokenKind::Identifier, 1)
        && (keyword("index", 1, true)
            || keyword("element", 1, true)
            || keyword("designated_subtype", 1, true))) {
        advance();
        const auto attribute = expect_identifier(
            "subtype-valued attribute designator");
        const auto designator = vhdl_name(attribute.text);
        require_vhdl_standard(
            attribute,
            designator == "element" ? VhdlStandard::Vhdl2008
                                    : VhdlStandard::Vhdl2019,
            "the predefined '" + designator + " subtype attribute",
            "select a later VHDL revision or name the resulting subtype "
            "explicitly");
        if (designator == "element") {
            // `A'element` is the element subtype of an array type or
            // object (IEEE 1076-2008 16.2.2).
            subtype_attribute = VhdlPredefinedSubtypeAttribute::Element;
        } else if (designator == "index") {
            subtype_attribute = VhdlPredefinedSubtypeAttribute::Index;
            if (match(TokenKind::LeftParen)) {
                subtype_attribute_dimension = parse_expression();
                if (match(TokenKind::Comma)) {
                    error(previous(), "FSIM-VHDL-SEM-113",
                        "the predefined 'index attribute accepts at most one "
                        "dimension");
                    while (!at_end() && !at(TokenKind::RightParen)) {
                        advance();
                    }
                }
                expect(TokenKind::RightParen,
                    "')' after 'index dimension", "FSIM-VHDL-PARSE-294");
            }
        } else if (designator == "designated_subtype") {
            subtype_attribute =
                VhdlPredefinedSubtypeAttribute::DesignatedSubtype;
            if (match(TokenKind::LeftParen)) {
                error(previous(), "FSIM-VHDL-SEM-113",
                    "the predefined 'designated_subtype attribute does not "
                    "accept an argument");
                while (!at_end() && !at(TokenKind::RightParen)) {
                    advance();
                }
                expect(TokenKind::RightParen,
                    "')' after 'designated_subtype", "FSIM-VHDL-PARSE-294");
            }
        } else {
            error(attribute, "FSIM-VHDL-SEM-113",
                "predefined attribute '" + attribute.text
                    + "' does not denote a subtype");
        }
    }

    Type type;
    type.spelling = spelling;
    if (subtype_attribute != VhdlPredefinedSubtypeAttribute::None) {
        // The prefix may name an object rather than a type; the HIR
        // projection looks it up like `obj'subtype`.
        type.vhdl_object_subtype = spelling;
        type.named_type_span = cover(first.span, previous().span);
    }
    type.vhdl_predefined_subtype_attribute = subtype_attribute;
    type.vhdl_predefined_subtype_attribute_dimension =
        std::move(subtype_attribute_dimension);
    const auto simple_name = spelling.substr(spelling.find_last_of('.') == std::string::npos
            ? 0
            : spelling.find_last_of('.') + 1);
    if (simple_name == "file_open_kind" || simple_name == "file_open_status") {
        require_vhdl_standard(
            first, VhdlStandard::Vhdl1993,
            "the predefined " + simple_name + " type",
            "select VHDL-1993 or later, or replace the file-open profile");
    }
    // RANGE_DIRECTION is predefined only from VHDL-2019 (16.3); earlier
    // sources may declare their own type of that name.
    const bool predefined_range_direction = simple_name == "range_direction"
        && (spelling.find('.') != std::string::npos
            || !vhdl_source_declares_type(simple_name));
    if (predefined_range_direction) {
        require_vhdl_standard(
            first, VhdlStandard::Vhdl2019,
            "the predefined range_direction type",
            "select VHDL-2019 or declare an explicit enumeration type");
    }
    // These names are predefined only from VHDL-2008; earlier sources may
    // declare their own types with the same names.
    if ((simple_name == "boolean_vector" || simple_name == "integer_vector"
            || simple_name == "real_vector" || simple_name == "time_vector")
        && vhdl_standard_ < VhdlStandard::Vhdl2008
        && (spelling.find('.') != std::string::npos
            || !vhdl_source_declares_type(simple_name))) {
        require_vhdl_standard(
            first, VhdlStandard::Vhdl2008,
            "the predefined " + simple_name + " type",
            "select VHDL-2008 or declare an explicit array type");
    }
    if (const auto reflection = vhdl_reflection_type(simple_name)) {
        require_vhdl_standard(
            first, VhdlStandard::Vhdl2019,
            "the STD.REFLECTION " + simple_name + " type",
            "select VHDL-2019 or remove the reflection API use");
        type = *reflection;
    } else if (simple_name == "bit"
        || (simple_name == "bit_vector"
            // A source type named BIT_VECTOR hides STD.STANDARD's
            // (IEEE 1076-2008 12.3).
            && !(spelling.find('.') == std::string::npos
                && vhdl_source_declares_type(simple_name)))) {
        type.domain = ValueDomain::Bit2;
    } else if (simple_name == "std_logic" || simple_name == "std_logic_vector" || simple_name == "std_ulogic" || simple_name == "std_ulogic_vector") {
        type.domain = ValueDomain::Logic9;
    } else if (simple_name == "signed" || simple_name == "unsigned") {
        type.domain = numeric_bit_context_ || spelling.starts_with("ieee.numeric_bit.")
            ? ValueDomain::Bit2
            : ValueDomain::Logic9;
        type.is_signed = simple_name == "signed";
    } else if (simple_name == "ufixed" || simple_name == "sfixed" || simple_name == "unresolved_ufixed" || simple_name == "unresolved_sfixed") {
        type.domain = ValueDomain::Logic9;
        type.is_signed = simple_name == "sfixed" || simple_name == "unresolved_sfixed";
    } else if (simple_name == "float" || simple_name == "unresolved_float" || simple_name == "u_float") {
        type.domain = ValueDomain::Logic9;
    } else if (simple_name == "float32" || simple_name == "unresolved_float32" || simple_name == "u_float32") {
        // The range is the declaration's (IEEE.FLOAT_GENERIC_PKG
        // `subtype UNRESOLVED_float32 is UNRESOLVED_float (8 downto -23)`),
        // never one supplied by spelling: an alias or a further subtype of
        // it would otherwise be constrained twice (6.3).
        type.domain = ValueDomain::Logic9;
    } else if (simple_name == "boolean") {
        type.domain = ValueDomain::Boolean;
    } else if (simple_name == "string" || simple_name == "line") {
        type.domain = ValueDomain::String;
    } else if (simple_name == "real") {
        type.domain = ValueDomain::Bit2;
        type.systemverilog_scalar = SystemVerilogScalarKind::Real;
        type.is_signed = true;
        type.packed_range = PackedRange { 63, 0, true };
        type.nominal_type = "real";
        type.builtin_nominal = true;
        type.vhdl_type_declaration = type.nominal_type;
        type.builtin_declaration = true;
    } else if (simple_name == "side") {
        type.domain = ValueDomain::Bit2;
        type.packed_range = PackedRange { 0, 0, true };
        type.enumeration_literals = { "right", "left" };
    } else if (const auto* enumeration
               = support::find_vhdl_standard_enumeration(simple_name);
               enumeration != nullptr
               && (simple_name != "range_direction"
                   || predefined_range_direction)) {
        type.domain = ValueDomain::Bit2;
        type.packed_range = PackedRange {
            static_cast<std::int64_t>(
                support::vhdl_standard_enumeration_width(*enumeration))
                - 1,
            0, true };
        type.enumeration_literals.assign(
            enumeration->literals.begin(), enumeration->literals.end());
    } else if (simple_name == "time"
        || (simple_name == "delay_length"
            && vhdl_standard_ >= VhdlStandard::Vhdl1993)) {
        // A 64-bit representation only: the range of STD.STANDARD's TIME
        // and of DELAY_LENGTH (TIME range 0 fs to TIME'HIGH, IEEE 1076-2008
        // 16.3) is given by analysis from the STANDARD row the mark denotes
        // (12.3, 12.4), and a design's own type of that name has its own
        // range and representation, never one decided by the spelling.
        // (A packed range would be read as an index constraint, 5.3.2.2.)
        type.domain = ValueDomain::Integer;
        type.is_signed = true;
        type.vhdl_integer_storage_width = 64U;
        type.nominal_type = "time";
        type.builtin_nominal = true;
        type.vhdl_type_declaration = type.nominal_type;
        type.builtin_declaration = true;
    } else if (simple_name == "integer" || simple_name == "natural" || simple_name == "positive") {
        // An integer representation only: the mark's range is the one of
        // the declaration analysis resolves it to (12.3, 12.4), the
        // STANDARD row of INTEGER, NATURAL or POSITIVE (16.3) or a design's
        // own type of that name, never one decided by the spelling.
        type = vhdl_predefined_integer_type(vhdl_standard_, simple_name);
        type.integer_range.reset();
    } else if ((simple_name == "index" || simple_name == "natural_index"
                   || simple_name == "positive_index"
                   || simple_name == "dimension")
        && (spelling.starts_with("std.reflection.")
            || (spelling.find('.') == std::string::npos
                && vhdl_source_uses_reflection()
                && !vhdl_source_declares_type(simple_name)))) {
        // STD.REFLECTION's INDEX spans INTEGER's range; NATURAL_INDEX,
        // POSITIVE_INDEX and DIMENSION are its subtypes (IEEE 1076-2019
        // 16.12).
        require_vhdl_standard(
            first, VhdlStandard::Vhdl2019,
            "the STD.REFLECTION " + simple_name + " type",
            "select VHDL-2019 or remove the reflection API use");
        type = vhdl_predefined_integer_type(vhdl_standard_,
            simple_name == "index" ? "integer"
                : simple_name == "natural_index" ? "natural"
                                                 : "positive");
        type.spelling = simple_name;
    }
    if (type.domain == ValueDomain::Unknown
        && type.nominal_type.empty()) {
        type.named_type = spelling;
        type.named_type_span = cover(first.span, previous().span);
    } else if (type.domain == ValueDomain::Integer && !allow_integer) {
        error(first, "FSIM-VHDL-UNSUPPORTED-014",
            "VHDL integer-family objects are parsed but not executable "
            "in this frontend slice");
    }

    if (match_keyword("range", true)) {
        const auto range_start = previous();
        auto parsed_range = parse_vhdl_discrete_range(false);
        if (!parsed_range) {
            error(current(), "FSIM-VHDL-PARSE-009",
                "expected 'to' or 'downto' in discrete subtype constraint");
            parsed_range.emplace();
        }
        auto left_expression = std::move(parsed_range->left);
        auto right_expression = std::move(parsed_range->right);
        // Keep a range attribute's direction alongside its endpoint
        // expressions. Equal endpoints cannot encode whether the source was
        // ascending or descending.
        const bool descending = parsed_range->descending
            && !parsed_range->direction_from_bounds;
        const auto left = simple_vhdl_integer_constant(left_expression);
        const auto right = simple_vhdl_integer_constant(right_expression);
        if (type.domain == ValueDomain::Integer) {
            type.integer_base_range = type.integer_range;
            type.integer_base_range_expression = type.integer_range_expression;
            if (left && right) {
                type.integer_range = IntegerRange { *left, *right, descending };
            } else {
                type.integer_range.reset();
            }
            type.integer_range_expression = IntegerRangeExpression {
                std::move(left_expression), std::move(right_expression),
                cover(range_start.span, previous().span), descending,
                parsed_range->direction_from_bounds
            };
        } else {
            type.discrete_range_expression = DiscreteRangeExpression {
                std::move(left_expression), std::move(right_expression),
                cover(range_start.span, previous().span), descending,
                parsed_range->direction_from_bounds
            };
        }
    } else if (at(TokenKind::LeftParen) && vhdl_record_constraint_ahead()) {
        // A record constraint (IEEE 1076-2008 5.3.3.1).
        advance();
        parse_vhdl_record_constraint(type, { });
    } else if (match(TokenKind::LeftParen)) {
        const auto range_start = previous();
        if (type.domain == ValueDomain::Integer) {
            error(range_start, "FSIM-VHDL-PARSE-009",
                "an integer subtype constraint uses 'range', not a packed "
                "parenthesized range");
        }
        do {
            // An `open` index leaves that dimension unconstrained
            // (IEEE 1076-2008 5.3.2.1).
            if (match_keyword("open", true)) {
                continue;
            }
            auto constraint = parse_vhdl_discrete_range(true);
            if (!constraint) {
                error(current(), "FSIM-VHDL-PARSE-009",
                    "an index constraint requires a discrete range, a range "
                    "attribute or a discrete subtype name");
                constraint.emplace();
            }
            type.vhdl_array_constraints.push_back(std::move(*constraint));
        } while (match(TokenKind::Comma));
        expect(TokenKind::RightParen, "')' after range", "FSIM-VHDL-PARSE-010");
        if (type.vhdl_array_constraints.size() > 1 && type.domain != ValueDomain::Unknown) {
            error(range_start, "FSIM-VHDL-UNSUPPORTED-027",
                "a built-in scalar or vector subtype cannot have multiple "
                "array constraints");
        }
        if (type.vhdl_array_constraints.size() == 1) {
            const auto& constraint = type.vhdl_array_constraints.front();
            const auto left = simple_vhdl_integer_constant(constraint.left);
            const auto right = simple_vhdl_integer_constant(constraint.right);
            if (left && right) {
                type.packed_range = PackedRange { *left, *right, constraint.descending };
            }
            type.packed_range_expression = PackedRangeExpression {
                constraint.left, constraint.right,
                cover(range_start.span, previous().span), constraint.descending
            };
        }
        if (at(TokenKind::LeftParen)) {
            // An array element constraint follows the index constraint.
            parse_vhdl_element_constraints(type, { std::string { } });
        }
    }
    return type;
}

std::optional<std::size_t> VhdlParser::skip_vhdl_parentheses(
    std::size_t lookahead) const
{
    std::size_t depth = 0;
    do {
        if (at(TokenKind::LeftParen, lookahead)) {
            ++depth;
        } else if (at(TokenKind::RightParen, lookahead)) {
            --depth;
        } else if (at(TokenKind::EndOfFile, lookahead)) {
            return std::nullopt;
        }
        ++lookahead;
    } while (depth != 0);
    return lookahead;
}

bool VhdlParser::vhdl_record_constraint_ahead()
{
    // `(name(...)` or `(name(...)(...)` followed by ',' or ')': a record
    // element constraint rather than an index range such as `f(x) to 3`.
    if (!at(TokenKind::LeftParen) || !at(TokenKind::Identifier, 1)
        || !at(TokenKind::LeftParen, 2)) {
        return false;
    }
    std::size_t lookahead = 2;
    while (at(TokenKind::LeftParen, lookahead)) {
        const auto closed = skip_vhdl_parentheses(lookahead);
        if (!closed) {
            return false;
        }
        lookahead = *closed;
    }
    return at(TokenKind::Comma, lookahead)
        || at(TokenKind::RightParen, lookahead);
}

void VhdlParser::parse_vhdl_record_constraint(
    Type& type, const std::vector<std::string>& path)
{
    // The opening parenthesis has been consumed.
    do {
        auto element_path = path;
        // A step keeps the element identifier's lexical form (IEEE
        // 1076-2019 15.4.3: a basic identifier folded, an extended one as
        // written), which names one element (vhdl::step_names_element).
        element_path.push_back(support::canonical_vhdl_spelling(
            expect_identifier("record element name").text));
        if (!at(TokenKind::LeftParen)) {
            error(current(), "FSIM-VHDL-PARSE-009",
                "a record element constraint requires a parenthesized "
                "constraint");
            break;
        }
        parse_vhdl_element_constraints(type, std::move(element_path));
    } while (match(TokenKind::Comma));
    expect(TokenKind::RightParen, "')' after record constraint",
        "FSIM-VHDL-PARSE-010");
}

void VhdlParser::parse_vhdl_element_constraints(
    Type& type, std::vector<std::string> path)
{
    while (at(TokenKind::LeftParen)) {
        if (vhdl_record_constraint_ahead()) {
            advance();
            parse_vhdl_record_constraint(type, path);
            return;
        }
        advance();
        VhdlElementConstraint constraint;
        constraint.path = path;
        do {
            if (match_keyword("open", true)) {
                continue;
            }
            auto range = parse_vhdl_discrete_range(true);
            if (!range) {
                error(current(), "FSIM-VHDL-PARSE-009",
                    "an index constraint requires a discrete range, a "
                    "range attribute or a discrete subtype name");
                range.emplace();
            }
            constraint.ranges.push_back(std::move(*range));
        } while (match(TokenKind::Comma));
        expect(TokenKind::RightParen, "')' after range",
            "FSIM-VHDL-PARSE-010");
        if (!constraint.ranges.empty()) {
            type.vhdl_element_constraints.push_back(std::move(constraint));
        }
        path.push_back(std::string { });
    }
}

bool VhdlParser::vhdl_source_declares_type(const std::string& name)
{
    if (!vhdl_source_type_names_) {
        auto& names = vhdl_source_type_names_.emplace();
        for (std::size_t index = 0; index + 2U < tokens_.size(); ++index) {
            const auto& marker = tokens_[index];
            const auto& declared = tokens_[index + 1U];
            if (marker.kind == TokenKind::Identifier
                && declared.kind == TokenKind::Identifier
                && (detail::ascii_lower(marker.text) == "type"
                    || detail::ascii_lower(marker.text) == "subtype")) {
                names.insert(vhdl_name(declared.text));
            }
        }
    }
    return vhdl_source_type_names_->contains(name);
}

bool VhdlParser::vhdl_source_uses_reflection()
{
    if (!vhdl_source_uses_reflection_) {
        bool uses {};
        for (std::size_t index = 0; !uses && index + 2U < tokens_.size();
             ++index) {
            uses = tokens_[index].kind == TokenKind::Identifier
                && tokens_[index + 1U].kind == TokenKind::Dot
                && tokens_[index + 2U].kind == TokenKind::Identifier
                && detail::ascii_lower(tokens_[index].text) == "std"
                && detail::ascii_lower(tokens_[index + 2U].text)
                    == "reflection";
        }
        vhdl_source_uses_reflection_ = uses;
    }
    return *vhdl_source_uses_reflection_;
}

std::optional<DiscreteRangeExpression> VhdlParser::parse_vhdl_discrete_range(
    const bool allow_subtype_name)
{
    const auto start = current().span;
    auto first = parse_expression();
    const auto bounded = [&](const bool descending) {
        auto right = parse_expression();
        return DiscreteRangeExpression {
            std::move(first), std::move(right),
            cover(start, previous().span), descending };
    };
    if (match_keyword("downto", true)) {
        return bounded(true);
    }
    if (match_keyword("to", true)) {
        return bounded(false);
    }
    const bool name = allow_subtype_name
        && first.kind == ExpressionKind::Identifier;
    if (name && match_keyword("range", true)) {
        // `T range <range>`: the range constraint supplies the bounds.
        return parse_vhdl_discrete_range(false);
    }
    const bool attribute = first.kind == ExpressionKind::Call
        && !first.operands.empty()
        && (first.text == "'range" || first.text == "'reverse_range");
    if (!attribute && !name) {
        return std::nullopt;
    }
    const bool reverse = attribute && first.text == "'reverse_range";
    std::vector<Expression> operands;
    if (attribute) {
        operands = first.operands;
    } else {
        operands.push_back(first);
    }
    DiscreteRangeExpression range {
        Expression { ExpressionKind::Call, reverse ? "'right" : "'left",
            operands, first.span },
        Expression { ExpressionKind::Call, reverse ? "'left" : "'right",
            operands, first.span },
        cover(start, previous().span),
        true,
    };
    range.direction_from_bounds = true;
    return range;
}

void VhdlParser::parse_vhdl_end(std::string_view expected_kind,
    std::string_view expected_name)
{
    expect_keyword("end", true, "FSIM-VHDL-PARSE-012");
    if (keyword(expected_kind, 0, true)) {
        // The kind keyword after `end` is VHDL-1993 syntax (IEEE 1076-1993
        // 1.1.1, 1.2, 4.3: [ entity ] [ architecture ] [ package ] ...).
        (void)require_vhdl_standard(
            current(), VhdlStandard::Vhdl1993,
            "the '" + std::string { expected_kind } + "' keyword after 'end'",
            "select VHDL-1993 or omit the keyword");
        (void)advance();
    }
    if (at(TokenKind::Identifier)) {
        const auto end_name = advance();
        // The simple name at the end repeats the unit's (IEEE 1076-2008
        // 3.3.1, 3.2.1, 4.7).
        if (!expected_name.empty() && vhdl_name(end_name.text) != expected_name) {
            error(end_name, "FSIM-VHDL-SEM-123",
                "the name at the end of the " + std::string { expected_kind }
                    + " does not repeat its name '" + std::string { expected_name } + "'");
        }
    }
    expect(TokenKind::Semicolon, "';' after end clause", "FSIM-VHDL-PARSE-013");
}

DesignUnit VhdlParser::parse_architecture(const Token& start)
{
    vhdl_named_types_.clear();
    vhdl_named_type_kinds_.clear();
    ExternalAliasUnit external_aliases { *this };
    DesignUnit unit;
    const VhdlDeclarationIndexes::Frame unit_declarations{
        declaration_indexes_, unit};
    unit.kind = UnitKind::VhdlArchitecture;
    unit.language = Language::Vhdl2008;
    const auto name = expect_identifier("architecture name");
    unit.name = vhdl_name(name.text);
    unit.vhdl_extended_name = support::is_extended_vhdl_identifier(name.text);
    expect_keyword("of", true, "FSIM-VHDL-PARSE-014");
    const auto entity = expect_identifier("entity name");
    unit.primary_name = vhdl_name(entity.text);
    external_aliases.secondary_of(unit.primary_name);
    unit.vhdl_extended_primary_name
        = support::is_extended_vhdl_identifier(entity.text);
    expect_keyword("is", true, "FSIM-VHDL-PARSE-015");

    while (!at_end() && !keyword("begin", 0, true)) {
        if (parse_vhdl_psl_declaration(unit)) {
            continue;
        }
        if (keyword("generic", 0, true) && vhdl_generic_clause_precedes_subprogram()) {
            const auto generic_start = advance();
            parse_vhdl_generic_subprogram(unit, generic_start, true);
        } else if (keyword("use", 0, true)) {
            // A use clause in a declarative region (IEEE 1076-2008 12.4) is
            // treated as part of the unit's context clause.
            if (auto item = parse_context_item()) {
                unit.vhdl_context.push_back(std::move(*item));
            }
        } else if (match_keyword("signal", true)) {
            parse_signal_declaration(unit.signals, &unit.parameters);
        } else if (match_keyword("shared", true)) {
            parse_vhdl_shared_variable(unit, previous());
        } else if (match_keyword("file", true)) {
            parse_vhdl_file_declaration(unit.variables, previous());
        } else if (match_keyword("alias", true)) {
            parse_vhdl_object_alias(
                unit.type_aliases, unit.signal_aliases, previous());
        } else if (match_keyword("constant", true)) {
            GenerateBody declarations;
            const VhdlDeclarationIndexes::Frame declarations_declarations{
                declaration_indexes_, declarations};
            declarations.constants = std::move(unit.parameters);
            parse_vhdl_generate_constant(declarations, previous());
            unit.parameters = std::move(declarations.constants);
        } else if ((keyword("pure", 0, true) || keyword("impure", 0, true)) && keyword("function", 1, true)) {
            const bool pure = match_keyword("pure", true);
            if (!pure) {
                (void)match_keyword("impure", true);
            }
            const auto function_start = expect_keyword("function", true);
            parse_vhdl_function_item(unit, function_start, pure, true);
        } else if (match_keyword("function", true)) {
            parse_vhdl_function_item(unit, previous(), true, true);
        } else if (match_keyword("procedure", true)) {
            parse_vhdl_procedure_item(unit, previous(), true);
        } else if (keyword("package", 0, true)
            && (keyword("body", 1, true)
                || (at(TokenKind::Identifier, 1) && keyword("is", 2, true)
                    && !keyword("new", 3, true)))) {
            // A package declaration or body in an entity or architecture
            // declarative part (IEEE 1076-2008 3.2.3, 3.3.2, 4.7, 4.8): a
            // declaration of the unit's region with its own nested region.
            const auto package_start = advance();
            const bool package_body = match_keyword("body", true);
            (void)require_vhdl_standard(package_start, VhdlStandard::Vhdl2008,
                package_body ? "a package body in an entity or architecture"
                             : "a package declaration in an entity or architecture",
                "select VHDL-2008 or declare the package as a design unit");
            unit.vhdl_local_packages.push_back(
                parse_local_vhdl_package(package_start, package_body));
        } else if (match_keyword("package", true)) {
            const auto package_start = previous();
            parse_local_vhdl_package_instantiation(
                unit.package_instances, package_start);
        } else if (match_keyword("view", true)) {
            parse_vhdl_mode_view_declaration(
                unit.type_aliases, previous());
        } else if (match_keyword("type", true)) {
            parse_type_declaration(unit, previous());
        } else if (match_keyword("subtype", true)) {
            parse_subtype_declaration(unit, previous());
        } else if (match_keyword("component", true)) {
            const auto component_start = previous();
            auto declaration = parse_vhdl_component_declaration(
                component_start, unit.vhdl_component_declarations.size());
            declaration.region = VhdlComponentDeclarationRegion::Architecture;
            declaration.owner_name = unit.name;
            add_vhdl_component_declaration(unit.vhdl_component_declarations,
                std::move(declaration), component_start);
        } else if (match_keyword("for", true)) {
            const auto specification = parse_vhdl_component_configuration(previous(), false);
            unit.vhdl_configuration_specifications.push_back(
                std::move(specification));
        } else if (match_keyword("attribute", true)) {
            parse_vhdl_attribute_declaration(unit, previous());
        } else if (match_keyword("group", true)) {
            parse_vhdl_group_declaration(unit, previous());
        } else if (match_keyword("disconnect", true)) {
            parse_vhdl_disconnection_specification(
                unit.vhdl_disconnections, previous());
        } else if (match(TokenKind::PslDirective)) {
            error(previous(), "FSIM-VHDL-PSL-009",
                "this embedded PSL item is not a declaration in the architecture "
                "declarative region");
            skip_to_semicolon();
        } else {
            const auto declaration = advance();
            error(declaration, "FSIM-VHDL-UNSUPPORTED-004",
                "unsupported architecture declaration '" + declaration.text + "'");
            skip_to_semicolon();
        }
    }
    expect_keyword("begin", true, "FSIM-VHDL-PARSE-016");

    while (!at_end() && !keyword("end", 0, true)) {
        parse_concurrent_statement(unit);
    }
    apply_vhdl_disconnection_specifications(
        unit.signals,
        unit.vhdl_disconnections,
        unit.concurrent_statements);
    // A disconnection specification of the architecture also applies to
    // the guarded assignments of its blocks and generate statements to its
    // signals, unless a nested declaration hides the signal (IEEE 1076-2008
    // 7.4, 12.3).
    if (!unit.vhdl_disconnections.empty()) {
        const auto apply_nested = [&](const auto& self,
                                      std::vector<GenerateRegion>& regions,
                                      const std::vector<SignalDeclaration>&
                                          visible) -> void {
            const auto apply_body = [&](GenerateBody& body) {
                const VhdlDeclarationIndexes::Frame body_declarations {
                    declaration_indexes_, body
                };
                std::vector<SignalDeclaration> remaining;
                for (const auto& signal : visible) {
                    if (vhdl_named("vhdl-generate-visible-signal",
                            body.signals, signal.name,
                            [](const SignalDeclaration&) { return true; })
                        == nullptr) {
                        remaining.push_back(signal);
                    }
                }
                std::vector<Statement> undecided;
                for (auto& statement : body.concurrent_statements) {
                    if (!statement.vhdl_disconnection_delay) {
                        undecided.push_back(statement);
                    }
                }
                apply_vhdl_disconnection_specifications(
                    remaining, unit.vhdl_disconnections, undecided);
                std::size_t next { };
                for (auto& statement : body.concurrent_statements) {
                    if (!statement.vhdl_disconnection_delay) {
                        statement.vhdl_disconnection_delay
                            = undecided[next].vhdl_disconnection_delay;
                        ++next;
                    }
                }
                self(self, body.generate_regions, remaining);
            };
            for (auto& region : regions) {
                apply_body(region.then_body);
                apply_body(region.else_body);
                for (auto& alternative : region.alternatives) {
                    apply_body(alternative.body);
                }
            }
        };
        apply_nested(apply_nested, unit.generate_regions, unit.signals);
    }
    // Configuration specifications of nested blocks bind their instances by
    // label (IEEE 1076-2008 7.3).
    for (auto& specification : block_configuration_specifications_) {
        unit.vhdl_configuration_specifications.push_back(
            std::move(specification));
    }
    block_configuration_specifications_.clear();
    parse_vhdl_end("architecture", unit.name);
    flush_pending_call_instances(unit);
    for (auto& item : deferred_context_items_) {
        unit.vhdl_context.push_back(std::move(item));
    }
    deferred_context_items_.clear();
    unit.span = span_from(start, previous());
    return unit;
}

} // namespace fsim::frontend
