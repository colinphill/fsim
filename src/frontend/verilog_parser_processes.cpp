// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/output_format.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/stack_growth.hpp"

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::frontend {

[[nodiscard]] std::optional<StandardRevision>
verilog_system_service_standard(std::string_view name);

[[maybe_unused]] constexpr std::string_view
    kRetiredCaseMatchPatternDiagnostic = "FSIM-SV-UNSUPPORTED-042";
[[maybe_unused]] constexpr std::string_view
    kRetiredCaseMatchGuardDiagnostic = "FSIM-SV-UNSUPPORTED-043";

namespace {

    [[nodiscard]] OutputFormat default_output_format(
        const std::string_view task) noexcept
    {
        if (task.ends_with('b'))
            return OutputFormat::Binary;
        if (task.ends_with('h'))
            return OutputFormat::Hexadecimal;
        if (task.ends_with('o'))
            return OutputFormat::Octal;
        return OutputFormat::Decimal;
    }

} // namespace

Process VerilogParser::parse_initial()
{
    const auto source_order = systemverilog_source_order();
    const auto start = expect_keyword("initial", false, "FSIM-SV-PARSE-013");
    current_procedural_names_.clear();
    current_procedural_types_.clear();
    Process process;
    process.kind = ProcessKind::Initial;
    process.systemverilog_source_order = source_order;
    const auto body_begin = index_;
    auto body = parse_statement();
    const auto body_end = index_;
    if (body) {
        if (body->kind == StatementKind::Block
            && body->label.empty()
            && body->systemverilog_imports.empty()
            && body->type_aliases.empty()) {
            process.body_block = body->span;
            process.variables = std::move(body->declarations);
            process.statements = std::move(body->statements);
        } else {
            process.statements.push_back(std::move(*body));
        }
    }
    process.span = span_from(start, previous());
    record_procedure_clock_inference(process, 0U, 0U, body_begin, body_end);
    current_procedural_names_.clear();
    current_procedural_types_.clear();
    return process;
}

Process VerilogParser::parse_final()
{
    const auto source_order = systemverilog_source_order();
    const auto start = keyword("final")
            || (language_ == Language::Verilog2005
                && at(TokenKind::Identifier)
                && current().text == "final")
        ? advance()
        : expect_keyword("final", false, "FSIM-SV-PARSE-111");
    (void)require_standard(
        "a final process",
        StandardRevision::SystemVerilog2005,
        start,
        "FSIM-SV-PARSE-347");
    current_procedural_names_.clear();
    current_procedural_types_.clear();
    Process process;
    process.kind = ProcessKind::Final;
    process.systemverilog_source_order = source_order;
    if (language_ == Language::Verilog2005) {
        error(
            start,
            "FSIM-VERILOG-SEM-006",
            "final procedures require SystemVerilog");
    }
    auto body = parse_statement();
    if (body) {
        if (body->kind == StatementKind::Block
            && body->label.empty()
            && body->systemverilog_imports.empty()
            && body->type_aliases.empty()) {
            process.body_block = body->span;
            process.variables = std::move(body->declarations);
            process.statements = std::move(body->statements);
        } else {
            process.statements.push_back(std::move(*body));
        }
    }

    const auto inspect =
        [&](const auto& self,
            const std::vector<Statement>& statements,
            bool& has_suspension,
            bool& has_nonblocking) -> void {
        for (const auto& statement : statements) {
            has_suspension = has_suspension
                || statement.kind == StatementKind::Delay
                || statement.kind == StatementKind::WaitOn
                || statement.kind == StatementKind::WaitUntil
                || statement.kind == StatementKind::WaitOrder
                // $finish and $stop are legal and end the simulation at
                // once (IEEE 1800-2017 9.2.3).
                || (statement.kind == StatementKind::Assignment
                    && statement.procedural_assignment_control
                        != ProceduralAssignmentControl::None);
            has_nonblocking = has_nonblocking
                || (statement.kind == StatementKind::Assignment
                    && statement.assignment_kind
                        == AssignmentKind::NonBlocking);
            self(
                self, statement.statements,
                has_suspension, has_nonblocking);
            self(
                self, statement.else_statements,
                has_suspension, has_nonblocking);
            for (const auto& alternative :
                statement.case_alternatives) {
                self(
                    self, alternative.statements,
                    has_suspension, has_nonblocking);
            }
        }
    };
    bool has_suspension = false;
    bool has_nonblocking = false;
    inspect(
        inspect, process.statements,
        has_suspension, has_nonblocking);
    if (has_suspension) {
        error(
            start,
            "FSIM-SV-SEM-032",
            "a final procedure cannot contain a timing control or wait");
    }
    if (has_nonblocking) {
        error(
            start,
            "FSIM-SV-SEM-033",
            "a final procedure cannot contain a nonblocking assignment");
    }
    process.span = span_from(start, previous());
    current_procedural_names_.clear();
    current_procedural_types_.clear();
    return process;
}


std::optional<Statement> VerilogParser::parse_statement()
{
    // Nested statements recurse through here; the parse continues on a
    // fresh stack segment when this one is nearly used up, so nesting is
    // bounded by memory.
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack([&] { return parse_statement(); });
    }
    const auto source_order = systemverilog_source_order();
    if (language_ == Language::SystemVerilog2017
        && (keyword("randcase") || keyword("randsequence"))) {
        const auto start = advance();
        auto generated = start.text == "randcase" ? parse_randcase(start)
                                                   : parse_randsequence(start);
        if (generated) {
            generated->systemverilog_source_order = source_order;
        }
        return generated;
    }
    // The statement is returned in place; deeply nested statements recurse
    // through here, so the block construction stays out of this frame.
    const auto mark = hoisted_statements_.size();
    ++statement_hoist_depth_;
    if (verilog_attribute_instance_start()) {
        parse_verilog_attribute_instances();
    }
    std::optional<Statement> statement;
    if (auto conditional = parse_matches_conditional_assignment()) {
        statement = std::move(conditional);
    } else if (keyword("if")) {
        const auto start = advance();
        statement = parse_if_statement(start);
    } else {
        statement = parse_statement_unhoisted();
    }
    --statement_hoist_depth_;
    if (hoisted_statements_.size() != mark) {
        prepend_hoisted_statements(statement, mark);
    }
    if (statement) {
        statement->systemverilog_source_order = source_order;
    }
    return statement;
}

void VerilogParser::prepend_hoisted_statements(
    std::optional<Statement>& statement, const std::size_t mark)
{
    std::vector<Statement> hoisted(
        std::make_move_iterator(hoisted_statements_.begin()
            + static_cast<std::ptrdiff_t>(mark)),
        std::make_move_iterator(hoisted_statements_.end()));
    hoisted_statements_.resize(mark);
    if (!statement) {
        return;
    }
    if (statement->kind == StatementKind::Loop) {
        error(Token { TokenKind::Identifier, "", hoisted.front().span, { } },
            "FSIM-SV-UNSUPPORTED-047",
            "an assignment inside a loop control expression is not "
            "supported");
        return;
    }
    auto block = std::make_unique<Statement>();
    block->kind = StatementKind::Block;
    block->span = statement->span;
    block->statements = std::move(hoisted);
    block->statements.push_back(std::move(*statement));
    statement = std::move(*block);
}

// `lhs = e matches p [&&& g] ? x : y;` (IEEE 1800-2017 12.6.3) is
// `if (e matches p [&&& g]) lhs = x; else lhs = y;`, which binds the pattern
// variables for `x` as the conditional operator does.
[[gnu::noinline]] std::optional<Statement>
VerilogParser::parse_matches_conditional_assignment()
{
    if (language_ != Language::SystemVerilog2017
        || current(0).kind != TokenKind::Identifier) {
        return std::nullopt;
    }
    std::size_t depth { };
    std::optional<std::size_t> assignment;
    std::optional<std::size_t> matches;
    std::optional<std::size_t> question;
    std::optional<std::size_t> colon;
    std::size_t nested { };
    std::size_t offset { };
    for (;; ++offset) {
        const auto& token = current(offset);
        if (token.kind == TokenKind::EndOfFile) {
            return std::nullopt;
        }
        if (token.kind == TokenKind::LeftParen
            || token.kind == TokenKind::LeftBracket
            || token.kind == TokenKind::LeftBrace) {
            ++depth;
            continue;
        }
        if (token.kind == TokenKind::RightParen
            || token.kind == TokenKind::RightBracket
            || token.kind == TokenKind::RightBrace) {
            if (depth == 0U) {
                return std::nullopt;
            }
            --depth;
            continue;
        }
        if (depth != 0U) {
            continue;
        }
        if (token.kind == TokenKind::Semicolon) {
            break;
        }
        if (!assignment) {
            if (token.kind == TokenKind::Assign
                || token.kind == TokenKind::LessEqual) {
                assignment = offset;
            } else if (token.kind == TokenKind::Identifier
                && is_system_verilog_2012_keyword(token.text)) {
                return std::nullopt;
            }
        } else if (!matches) {
            if (token.kind == TokenKind::Identifier
                && token.text == "matches") {
                matches = offset;
            }
        } else if (!question) {
            if (token.kind == TokenKind::Question) {
                question = offset;
            }
        } else if (!colon) {
            if (token.kind == TokenKind::Question) {
                ++nested;
            } else if (token.kind == TokenKind::Colon) {
                if (nested == 0U) {
                    colon = offset;
                } else {
                    --nested;
                }
            }
        }
    }
    if (!assignment || !matches || !question || !colon
        || *assignment == 0U) {
        return std::nullopt;
    }
    const auto start = current(0);
    const auto range = [&](std::vector<Token>& tokens,
                           const std::size_t first, const std::size_t last) {
        for (std::size_t index = first; index < last; ++index) {
            tokens.push_back(current(index));
        }
    };
    const auto append = [&](std::vector<Token>& tokens,
                            const std::string_view text) {
        for (auto& token : synthetic_tokens(text, start.span)) {
            tokens.push_back(std::move(token));
        }
    };
    std::vector<Token> tokens = synthetic_tokens("if (", start.span);
    range(tokens, *assignment + 1U, *question);
    append(tokens, ")");
    range(tokens, 0U, *assignment + 1U);
    range(tokens, *question + 1U, *colon);
    append(tokens, "; else");
    range(tokens, 0U, *assignment + 1U);
    range(tokens, *colon + 1U, offset);
    append(tokens, ";");
    index_ += offset + 1U;
    return parse_generated_statement(std::move(tokens), start.span);
}

[[gnu::noinline]] std::optional<Statement>
VerilogParser::parse_if_statement(const Token& start)
{
    // In a unique, unique0 or priority if, an else-if continues the series
    // of conditions and a begin-end around a nested if ends it (IEEE
    // 1800-2023 12.4.2): such a block is kept.
    const bool qualified_chain = std::exchange(qualified_if_chain_, false);
    // `if (e matches p [&&& g]) s1 else s2` (IEEE 1800-2017 12.6.2) is the
    // case statement `case (e) matches p [&&& g]: s1 default: s2`. A chain
    // `e1 matches p1 &&& e2 matches p2 &&& g` nests one such case per
    // `matches` clause, each with the else branch as its default; boolean
    // clauses guard the clause before them, and pattern identifiers stay
    // visible to later clauses (IEEE 1800-2023 12.6.3).
    if (language_ == Language::SystemVerilog2017 && at(TokenKind::LeftParen)) {
        std::size_t depth { };
        std::optional<std::size_t> matches_offset;
        // Each clause is [begin, end) between top-level `&&&` tokens, with
        // the offset of its top-level `matches`, if any.
        struct Clause {
            std::size_t begin { };
            std::size_t end { };
            std::optional<std::size_t> matches;
        };
        std::vector<Clause> clauses { Clause { 1U, 1U, std::nullopt } };
        std::size_t offset { };
        for (;; ++offset) {
            const auto& token = current(offset);
            if (token.kind == TokenKind::EndOfFile) {
                break;
            }
            if (token.kind == TokenKind::LeftParen) {
                ++depth;
            } else if (token.kind == TokenKind::RightParen) {
                if (--depth == 0U) {
                    break;
                }
            } else if (depth == 1U && token.kind == TokenKind::Identifier
                && token.text == "matches") {
                if (!matches_offset) {
                    matches_offset = offset;
                }
                if (!clauses.back().matches) {
                    clauses.back().matches = offset;
                }
            } else if (depth == 1U && token.kind == TokenKind::AndAndAnd) {
                clauses.back().end = offset;
                clauses.push_back(Clause { offset + 1U, offset + 1U,
                    std::nullopt });
            }
        }
        clauses.back().end = offset;
        if (matches_offset && current(offset).kind == TokenKind::RightParen
            && clauses.front().matches) {
            std::vector<Statement> selections;
            for (std::size_t clause = 0U; clause < clauses.size();) {
                const auto& head = clauses[clause];
                std::vector<Token> tokens
                    = synthetic_tokens("case (", start.span);
                for (auto index = head.begin; index < *head.matches; ++index) {
                    tokens.push_back(current(index));
                }
                for (auto& token : synthetic_tokens(") matches", start.span)) {
                    tokens.push_back(std::move(token));
                }
                for (auto index = *head.matches + 1U; index < head.end;
                     ++index) {
                    tokens.push_back(current(index));
                }
                // The boolean clauses after it guard this pattern.
                bool guarded { };
                for (++clause;
                     clause < clauses.size() && !clauses[clause].matches;
                     ++clause) {
                    for (auto& token : synthetic_tokens(
                             guarded ? "&& (" : "&&& (", start.span)) {
                        tokens.push_back(std::move(token));
                    }
                    for (auto index = clauses[clause].begin;
                         index < clauses[clause].end; ++index) {
                        tokens.push_back(current(index));
                    }
                    for (auto& token : synthetic_tokens(")", start.span)) {
                        tokens.push_back(std::move(token));
                    }
                    guarded = true;
                }
                for (auto& token :
                    synthetic_tokens(": ; endcase", start.span)) {
                    tokens.push_back(std::move(token));
                }
                auto selection
                    = parse_generated_statement(std::move(tokens), start.span);
                if (!selection || selection->kind != StatementKind::Case
                    || selection->case_alternatives.size() != 1U) {
                    error(start, "FSIM-SV-PARSE-019",
                        "malformed if-matches statement");
                    return std::nullopt;
                }
                selection->generated_role
                    = support::GeneratedStatementRole::if_matches;
                selections.push_back(std::move(*selection));
            }
            index_ += offset + 1U;
            std::optional<Statement> true_branch = parse_statement();
            std::optional<Statement> false_branch;
            if (match_keyword("else")) {
                false_branch = parse_statement();
            }
            const auto span = span_from(start, previous());
            for (auto selection = selections.rbegin();
                 selection != selections.rend(); ++selection) {
                auto& matched = selection->case_alternatives.front();
                matched.statements.clear();
                if (true_branch) {
                    matched.statements.push_back(std::move(*true_branch));
                }
                if (false_branch) {
                    CaseAlternative otherwise;
                    otherwise.is_default = true;
                    otherwise.statements.push_back(*false_branch);
                    selection->case_alternatives.push_back(
                        std::move(otherwise));
                }
                selection->span = span;
                true_branch = std::move(*selection);
            }
            return true_branch;
        }
    }
    Statement statement;
    statement.kind = StatementKind::If;
    expect(TokenKind::LeftParen, "'(' after if", "FSIM-SV-PARSE-018");
    statement.condition = parse_expression();
    expect(TokenKind::RightParen, "')' after if condition",
        "FSIM-SV-PARSE-019");
    if (auto true_branch = parse_statement()) {
        if (true_branch->kind == StatementKind::Block
            && true_branch->label.empty()
            && true_branch->declarations.empty()
            && true_branch->systemverilog_imports.empty()
            && true_branch->type_aliases.empty()) {
            statement.statements = std::move(true_branch->statements);
        } else {
            statement.statements.push_back(std::move(*true_branch));
        }
    }
    if (match_keyword("else")) {
        qualified_if_chain_ = qualified_chain && keyword("if");
        auto false_branch = parse_statement();
        qualified_if_chain_ = false;
        if (false_branch) {
            if (false_branch->kind == StatementKind::Block
                && false_branch->label.empty()
                && false_branch->declarations.empty()
                && false_branch->systemverilog_imports.empty()
                && false_branch->type_aliases.empty()
                && !(qualified_chain
                    && false_branch->statements.size() == 1U
                    && false_branch->statements.front().kind
                        == StatementKind::If)) {
                statement.else_statements = std::move(false_branch->statements);
            } else {
                statement.else_statements.push_back(
                    std::move(*false_branch));
            }
        }
    }
    statement.span = span_from(start, previous());
    return statement;
}

std::optional<Statement> VerilogParser::parse_statement_unhoisted()
{
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return parse_statement_unhoisted(); });
    }
    // Attribute instances may precede a statement (IEEE 1800-2017 5.12).
    if (verilog_attribute_instance_start()) {
        parse_verilog_attribute_instances();
    }
    std::optional<Token> assertion_label;
    // A statement label names the block it precedes (IEEE 1800-2017
    // 9.3.5): `name: begin ... end: name`.
    if (at(TokenKind::Identifier) && at(TokenKind::Colon, 1)
        && (keyword("begin", 2) || keyword("fork", 2))) {
        const auto label = advance();
        advance();
        (void)require_standard("a statement label",
            StandardRevision::SystemVerilog2005, label, "FSIM-SV-PARSE-347");
        pending_block_label_ = label.text;
    } else if (language_ == Language::SystemVerilog2017
        && at(TokenKind::Identifier) && at(TokenKind::Colon, 1)
        && !keyword_reserved(keyword_set_, current().text)
        && (keyword("assert", 2) || keyword("assume", 2)
            || keyword("cover", 2)
            || (keyword("expect", 2) && at(TokenKind::LeftParen, 3)))) {
        // A label on an immediate assertion names it (9.3.5, 16.3); one on a
        // concurrent assertion statement names that assertion (16.14.6), and
        // one on an expect statement names the statement (9.3.5, 37.60).
        assertion_label = advance();
        (void)advance();
    } else if (language_ == Language::SystemVerilog2017
        && at(TokenKind::Identifier) && at(TokenKind::Colon, 1)
        && !keyword_reserved(keyword_set_, current().text)
        && !keyword("restrict", 2)) {
        // A label on any other statement (9.3.5).
        const auto label = advance();
        (void)advance();
        (void)require_standard("a statement label",
            StandardRevision::SystemVerilog2005, label, "FSIM-SV-PARSE-347");
        const bool for_loop = keyword("for");
        const bool foreach_loop = keyword("foreach");
        auto labeled = parse_statement_unhoisted();
        if (!labeled) {
            return labeled;
        }
        return label_statement(
            label, for_loop, foreach_loop, std::move(*labeled));
    }
    if (const auto required = verilog_system_service_standard(current().text)) {
        note_system_service_standard(current().text, *required, current());
    }
    // A system task argument may name a hierarchical scope
    // (`$printtimescale(top)`, `$dumpvars(1, top)`) or an assertion
    // (`$assertoff(0, a1)`, IEEE 1800-2023 20.11) rather than an object of
    // this unit; it is resolved when the task runs, so it is not reported
    // as undeclared here.
    struct ContextRestore {
        bool& flag;
        bool saved;
        ~ContextRestore() { flag = saved; }
    } const system_task_context { implicit_net_context_, implicit_net_context_ };
    // Value-formatting tasks ($display, $fwrite, ...) take values, which
    // are checked like any other operand.
    static constexpr std::array scope_tasks {
        std::string_view { "$printtimescale" },
        std::string_view { "$dumpvars" }, std::string_view { "$dumpports" },
        std::string_view { "$scope" }, std::string_view { "$list" },
        std::string_view { "$showvars" }, std::string_view { "$showscopes" },
        std::string_view { "$countdrivers" }, std::string_view { "$deposit" },
        std::string_view { "$sdf_annotate" },
        std::string_view { "$assertcontrol" }, std::string_view { "$asserton" },
        std::string_view { "$assertoff" }, std::string_view { "$assertkill" },
        std::string_view { "$assertpasson" },
        std::string_view { "$assertpassoff" },
        std::string_view { "$assertfailon" },
        std::string_view { "$assertfailoff" },
        std::string_view { "$assertnonvacuouson" },
        std::string_view { "$assertvacuousoff" },
    };
    if (at(TokenKind::Identifier) && current().text.starts_with('$')
        && std::ranges::find(scope_tasks, std::string_view { current().text })
            != scope_tasks.end()) {
        implicit_net_context_ = true;
    }
    const auto require_sv2005 = [&](const std::string_view feature,
                                    const Token& token) {
        (void)require_standard(feature, StandardRevision::SystemVerilog2005,
            token, "FSIM-SV-PARSE-347");
    };
    if (match(TokenKind::ThinArrow)) {
        const auto start = previous();
        Statement statement;
        statement.kind = StatementKind::EventTrigger;
        if (match(TokenKind::Greater)) {
            statement.assignment_kind = AssignmentKind::NonBlocking;
            require_sv2005("a nonblocking named-event trigger", previous());
            if (language_ == Language::Verilog2005) {
                error(
                    previous(),
                    "FSIM-VERILOG-SEM-008",
                    "nonblocking named-event trigger '->>' requires "
                    "SystemVerilog");
            }
        }
        if (match(TokenKind::Hash)) {
            const auto delay_start = previous();
            statement.delay = parse_verilog_delay(delay_start);
            if (statement.assignment_kind
                != AssignmentKind::NonBlocking) {
                error(
                    delay_start,
                    "FSIM-SV-SEM-036",
                    "a delayed named-event trigger requires nonblocking "
                    "'->>' syntax");
            }
        }
        const auto implicit_reference_count = implicit_net_references_.size();
        statement.target = parse_lvalue();
        implicit_net_references_.resize(implicit_reference_count);
        expect(
            TokenKind::Semicolon,
            "';' after named-event trigger",
            "FSIM-SV-PARSE-118");
        statement.span = span_from(start, previous());
        return statement;
    }
    const auto is_case_qualifier = [&]() {
        return at(TokenKind::Identifier)
            && (current().text == "unique"
                || current().text == "unique0"
                || current().text == "priority");
    };
    if (is_case_qualifier()) {
        const auto qualifier_start = advance();
        (void)require_standard(
            "case qualifier '" + qualifier_start.text + "'",
            qualifier_start.text == "unique0"
                ? StandardRevision::SystemVerilog2009
                : StandardRevision::SystemVerilog2005,
            qualifier_start,
            "FSIM-SV-PARSE-347");
        CaseQualifier qualifier = CaseQualifier::Unique;
        if (qualifier_start.text == "unique0") {
            qualifier = CaseQualifier::Unique0;
        } else if (qualifier_start.text == "priority") {
            qualifier = CaseQualifier::Priority;
        }
        if (language_ != Language::SystemVerilog2017) {
            error(qualifier_start, "FSIM-SV-PARSE-185",
                "case qualifiers require SystemVerilog");
        }
        while (is_case_qualifier()) {
            error(current(), "FSIM-SV-PARSE-186",
                "a case statement accepts only one qualifier");
            advance();
        }
        if (match_keyword("case")) {
            return parse_case_statement(
                qualifier_start, CaseMatchKind::Exact, qualifier);
        }
        if (match_keyword("casez")) {
            return parse_case_statement(
                qualifier_start, CaseMatchKind::WildcardZ, qualifier);
        }
        if (match_keyword("casex")) {
            return parse_case_statement(
                qualifier_start, CaseMatchKind::WildcardXZ, qualifier);
        }
        if (keyword("if")) {
            // unique, unique0 and priority if select the same branch as a
            // plain if; the qualifier applies to the whole series of
            // if-else-if conditions and decides its violation reports (IEEE
            // 1800-2023 12.4.2).
            qualified_if_chain_ = true;
            auto statement = parse_statement();
            qualified_if_chain_ = false;
            if (statement && statement->kind == StatementKind::If) {
                statement->case_qualifier = qualifier;
            }
            return statement;
        }
        error(qualifier_start, "FSIM-SV-UNSUPPORTED-017",
            "bounded unique and priority qualifiers require a case statement");
        return parse_statement();
    }
    if (match_keyword("case")) {
        return parse_case_statement(previous(), CaseMatchKind::Exact);
    }
    if (match_keyword("casez")) {
        return parse_case_statement(previous(), CaseMatchKind::WildcardZ);
    }
    if (match_keyword("casex")) {
        return parse_case_statement(previous(), CaseMatchKind::WildcardXZ);
    }
    if (match_keyword("for")) {
        return parse_procedural_for_statement(previous());
    }
    if (language_ == Language::SystemVerilog2017
        && match_keyword("foreach")) {
        require_sv2005("a foreach loop", previous());
        return parse_procedural_foreach_statement(previous());
    }
    if (match_keyword("repeat")) {
        return parse_repeat_statement(previous());
    }
    if (match_keyword("while")) {
        return parse_while_statement(previous());
    }
    if (language_ == Language::SystemVerilog2017
        && match_keyword("do")) {
        require_sv2005("a do-while loop", previous());
        return parse_do_while_statement(previous());
    }
    if (match_keyword("forever")) {
        return parse_forever_statement(previous());
    }
    if (language_ == Language::SystemVerilog2017
        && (keyword("break") || keyword("continue"))) {
        const auto start = advance();
        require_sv2005("a " + start.text + " statement", start);
        const auto is_break = start.text == "break";
        if (current_loop_depth_ == 0) {
            error(
                start,
                "FSIM-SV-SEM-031",
                std::string { "a SystemVerilog " }
                    + (is_break ? "break" : "continue")
                    + " statement must be nested in a procedural loop");
        }
        expect(
            TokenKind::Semicolon,
            "';' after SystemVerilog break or continue statement",
            "FSIM-SV-PARSE-104");
        Statement statement;
        statement.kind = is_break ? StatementKind::Break : StatementKind::Continue;
        statement.span = span_from(start, previous());
        return statement;
    }
    if (language_ == Language::SystemVerilog2017
        && match_keyword("return")) {
        const auto start = previous();
        require_sv2005("a return statement", start);
        Statement statement;
        statement.kind = StatementKind::Return;
        if (!in_function_ && !in_task_) {
            error(start,
                "FSIM-SV-SEM-056",
                "a return statement must be nested in a function or task");
        }
        if (in_task_ && !at(TokenKind::Semicolon)) {
            error(start, "FSIM-SV-SEM-071",
                "a task return statement cannot return a value");
            statement.value = parse_expression();
        } else if (in_function_ && current_function_returns_void_
            && !at(TokenKind::Semicolon)) {
            // IEEE 1800-2017 13.4.1: a void function returns no value.
            error(start, "FSIM-SV-SEM-394",
                "a void function return statement cannot return a value");
            statement.value = parse_expression();
        } else if (!at(TokenKind::Semicolon)) {
            statement.value = parse_expression();
        }
        expect(
            TokenKind::Semicolon,
            "';' after return statement",
            "FSIM-SV-PARSE-139");
        statement.span = span_from(start, previous());
        return statement;
    }
    if (language_ == Language::SystemVerilog2017
        && match_keyword("wait_order")) {
        const auto start = previous();
        require_sv2005("a wait_order statement", start);
        Statement statement;
        statement.kind = StatementKind::WaitOrder;
        expect(
            TokenKind::LeftParen,
            "'(' after wait_order",
            "FSIM-SV-PARSE-364");
        if (at(TokenKind::RightParen)) {
            error(
                current(),
                "FSIM-SV-PARSE-365",
                "wait_order requires at least one named event");
        } else {
            do {
                auto event = parse_expression();
                Sensitivity sensitivity;
                sensitivity.span = event.span;
                if (event.kind == ExpressionKind::Identifier) {
                    sensitivity.signal = std::move(event.text);
                } else {
                    sensitivity.expression = std::move(event);
                    error(
                        current(),
                        "FSIM-SV-SEM-243",
                        "wait_order operands must be named-event identifiers");
                }
                statement.sensitivities.push_back(
                    std::move(sensitivity));
            } while (match(TokenKind::Comma));
        }
        expect(
            TokenKind::RightParen,
            "')' after wait_order event list",
            "FSIM-SV-PARSE-366");
        // action_block ::= statement_or_null | [statement] else
        // statement_or_null (IEEE 1800-2017 A.6.4).
        if (!keyword("else")) {
            if (auto success = parse_statement()) {
                statement.statements.push_back(std::move(*success));
            } else {
                error(
                    current(),
                    "FSIM-SV-PARSE-367",
                    "wait_order requires a success action statement");
            }
        }
        if (match_keyword("else")) {
            if (auto failure = parse_statement()) {
                statement.else_statements.push_back(
                    std::move(*failure));
            } else {
                error(
                    current(),
                    "FSIM-SV-PARSE-367",
                    "wait_order else requires an action statement");
            }
        }
        statement.span = span_from(start, previous());
        return statement;
    }
    if (match_keyword("wait")) {
        const auto start = previous();
        Statement statement;
        if (match_keyword("fork")) {
            statement.kind = StatementKind::WaitFork;
            require_sv2005("wait fork", start);
            if (language_ != Language::SystemVerilog2017) {
                error(
                    start, "FSIM-SV-SEM-107",
                    "wait fork requires SystemVerilog");
            }
            expect(
                TokenKind::Semicolon,
                "';' after wait fork",
                "FSIM-SV-PARSE-207");
            statement.span = span_from(start, previous());
            return statement;
        }
        statement.kind = StatementKind::WaitUntil;
        expect(
            TokenKind::LeftParen,
            "'(' after wait",
            "FSIM-SV-PARSE-109");
        statement.condition = parse_expression();
        expect(
            TokenKind::RightParen,
            "')' after wait condition",
            "FSIM-SV-PARSE-110");
        if (auto controlled = parse_statement()) {
            statement.statements.push_back(
                std::move(*controlled));
        }
        statement.span = span_from(start, previous());
        return statement;
    }
    if (match_keyword("fork")) {
        return parse_fork_statement(previous());
    }
    if (match_keyword("disable")) {
        const auto start = previous();
        Statement statement;
        if (match_keyword("fork")) {
            statement.kind = StatementKind::DisableFork;
            require_sv2005("disable fork", start);
            if (language_ != Language::SystemVerilog2017) {
                error(
                    start, "FSIM-SV-SEM-107",
                    "disable fork requires SystemVerilog");
            }
        } else {
            statement.kind = StatementKind::Disable;
            const auto target = expect_identifier("disable target");
            statement.task_name = target.text;
            // A generate block instance in the hierarchical name is named
            // by its constant index (`genblk[0].init`, IEEE 1800-2023
            // 23.6, 27.6).
            const auto generate_index = [&] {
                while (at(TokenKind::LeftBracket) && at(TokenKind::Number, 1U)
                    && at(TokenKind::RightBracket, 2U)) {
                    advance();
                    statement.task_name += "[" + std::string { advance().text } + "]";
                    advance();
                }
            };
            generate_index();
            while (match(TokenKind::Dot)) {
                statement.task_name += ".";
                statement.task_name += expect_identifier("disable target").text;
                generate_index();
            }
        }
        expect(
            TokenKind::Semicolon,
            "';' after disable statement",
            "FSIM-SV-PARSE-209");
        statement.span = span_from(start, previous());
        return statement;
    }
    if (keyword("void") && at(TokenKind::Apostrophe, 1)) {
        const auto start = current();
        Statement statement;
        statement.kind = StatementKind::ContainerMethod;
        statement.value = parse_expression();
        expect(
            TokenKind::Semicolon,
            "';' after void cast statement",
            "FSIM-SV-PARSE-329");
        statement.span = span_from(start, previous());
        return statement;
    }
    // `expect (property_spec) action_block` (IEEE 1800-2017 16.17).
    if (language_ == Language::SystemVerilog2017 && keyword("expect")
        && at(TokenKind::LeftParen, 1)) {
        const auto directive = advance();
        Statement statement;
        statement.kind = StatementKind::Null;
        statement.procedural_concurrent_assertion
            = std::make_shared<SystemVerilogConcurrentAssertion>(
                parse_concurrent_assertion(directive,
                    SystemVerilogConcurrentAssertionKind::Assert,
                    std::move(assertion_label), true));
        statement.span = span_from(directive, previous());
        return statement;
    }
    // A concurrent assertion statement in a procedure (IEEE 1800-2017
    // 16.14.6).
    if (language_ == Language::SystemVerilog2017
        && (keyword("assert") || keyword("assume") || keyword("cover")
            || keyword("restrict"))
        && (keyword("property", 1) || keyword("sequence", 1))) {
        const auto directive = advance();
        const auto kind = directive.text == "assert"
            ? SystemVerilogConcurrentAssertionKind::Assert
            : directive.text == "assume"
            ? SystemVerilogConcurrentAssertionKind::Assume
            : directive.text == "cover"
            ? SystemVerilogConcurrentAssertionKind::Cover
            : SystemVerilogConcurrentAssertionKind::Restrict;
        Statement statement;
        statement.kind = StatementKind::Null;
        statement.procedural_concurrent_assertion
            = std::make_shared<SystemVerilogConcurrentAssertion>(
                parse_concurrent_assertion(
                    directive, kind, std::move(assertion_label)));
        statement.span = span_from(directive, previous());
        return statement;
    }
    if ((language_ == Language::SystemVerilog2017
            && match_keyword("assert"))
        || (at(TokenKind::Identifier)
            && current().text == "assert" && (advance(), true))) {
        auto immediate = parse_immediate_assertion(previous());
        if (assertion_label) {
            immediate.immediate_label = std::string { assertion_label->text };
        }
        return immediate;
    }
    // Immediate assume behaves as assert in simulation; immediate cover
    // runs its pass statement when the expression holds (IEEE 1800-2017
    // 16.3).
    const auto immediate_directive = [&](const std::string_view word) {
        return language_ == Language::SystemVerilog2017 && keyword(word)
            && (at(TokenKind::LeftParen, 1) || keyword("final", 1)
                || at(TokenKind::Hash, 1));
    };
    if (immediate_directive("assume")) {
        auto immediate = parse_immediate_assertion(advance());
        if (assertion_label) {
            immediate.immediate_label = std::string { assertion_label->text };
        }
        return immediate;
    }
    if (immediate_directive("cover")) {
        const auto start = advance();
        bool deferred = false;
        bool final_cover = false;
        if (match(TokenKind::Hash)) {
            deferred = true;
            if (at(TokenKind::Number) && current().text == "0") {
                advance();
            } else {
                error(current(), "FSIM-SV-PARSE-371",
                    "an observed deferred immediate cover requires '#0'");
            }
        } else {
            final_cover = match_keyword("final");
        }
        Statement statement;
        statement.kind = StatementKind::If;
        statement.immediate_directive = Statement::ImmediateDirective::Cover;
        statement.immediate_deferred = deferred;
        statement.immediate_final = final_cover;
        if (assertion_label) {
            statement.immediate_label = std::string { assertion_label->text };
        }
        expect(TokenKind::LeftParen, "'(' after cover",
            "FSIM-SV-PARSE-137");
        statement.condition = parse_expression();
        expect(TokenKind::RightParen, "')' after cover expression",
            "FSIM-SV-PARSE-138");
        if (auto action = parse_statement()) {
            statement.statements.push_back(std::move(*action));
        }
        // 16.4: the action of a deferred cover is a single subroutine call.
        if ((deferred || final_cover) && !statement.statements.empty()
            && !valid_deferred_action(statement.statements.front(), final_cover)) {
            error(start, "FSIM-SV-SEM-250",
                final_cover
                    ? "a final deferred assertion action must be null or a single subroutine call that may be called in the Postponed region"
                    : "an observed deferred assertion action must be null or a single subroutine call");
        }
        statement.span = span_from(start, previous());
        return statement;
    }
    if (keyword("$fatal") || keyword("$error")
        || keyword("$warning") || keyword("$info")) {
        const auto start = advance();
        Statement statement;
        statement.kind = StatementKind::Report;
        if (language_ == Language::Verilog2005) {
            error(
                start,
                start.text == "$fatal"
                    ? "FSIM-VERILOG-SEM-007"
                    : "FSIM-VERILOG-SEM-009",
                start.text + " requires SystemVerilog");
        }
        if (start.text == "$fatal") {
            parse_fatal_arguments(statement);
        } else {
            if (start.text == "$info") {
                statement.assertion_severity = AssertionSeverity::Note;
            } else if (start.text == "$warning") {
                statement.assertion_severity = AssertionSeverity::Warning;
            } else {
                statement.assertion_severity = AssertionSeverity::Error;
            }
            parse_nonfatal_report_arguments(statement, start);
        }
        expect(
            TokenKind::Semicolon,
            "';' after " + start.text,
            start.text == "$fatal"
                ? "FSIM-SV-PARSE-116"
                : "FSIM-SV-PARSE-130");
        statement.span = span_from(start, previous());
        return statement;
    }
    if (match_keyword("begin")) {
        const auto start = previous();
        std::string opening_label = std::exchange(pending_block_label_, { });
        if (match(TokenKind::Colon)) {
            const auto name = expect_identifier("block name");
            if (!opening_label.empty()) {
                error(name, "FSIM-SV-SEM-109",
                    "a labeled block cannot also have a block name");
            }
            opening_label = name.text;
        }
        Statement block;
        block.kind = StatementKind::Block;
        block.label = opening_label;
        const SystemVerilogDeclaredNames::Scope block_names { declared_names_ };
        const auto prior_import_count = active_package_imports_.size();
        bool block_statement_started { };
        DesignUnit local_declarations;
        struct PriorBlockType {
            std::string name;
            std::optional<Type> type;
            std::optional<Type> typedef_type;
        };
        std::vector<PriorBlockType> prior_block_types;
        while (!at_end() && !keyword("end")) {
            const auto before = position();
            const bool package_import_keyword = match_keyword("import");
            const bool legacy_package_import
                = !package_import_keyword
                && at(TokenKind::Identifier)
                && current().text == "import"
                && current(1).kind == TokenKind::Identifier
                && current(2).kind == TokenKind::Scope;
            if (package_import_keyword || legacy_package_import) {
                const auto import_start = package_import_keyword
                    ? previous()
                    : advance();
                if (block_statement_started) {
                    error(import_start, "FSIM-SV-PARSE-001",
                        "a block import must precede procedural statements");
                }
                const bool supported = require_standard(
                    "a package import in a procedural block",
                    StandardRevision::SystemVerilog2005,
                    import_start,
                    "FSIM-SV-PARSE-348");
                std::vector<SystemVerilogImport> rejected_imports;
                auto& imports = supported
                    ? block.systemverilog_imports.mutable_storage()
                    : rejected_imports;
                const auto first_new_import = imports.size();
                parse_import_clause(imports, import_start);
                if (supported) {
                    active_package_imports_.insert(
                        active_package_imports_.end(),
                        imports.begin() + static_cast<std::ptrdiff_t>(
                            first_new_import),
                        imports.end());
                }
            } else if (match_keyword("typedef")) {
                const auto alias_count = local_declarations.type_aliases.size();
                parse_typedef(local_declarations, previous());
                if (local_declarations.type_aliases.size() > alias_count) {
                    const auto& alias = local_declarations.type_aliases.back();
                    const auto prior = current_procedural_types_.find(alias.name);
                    const auto prior_typedef = block_typedef_types_.find(alias.name);
                    prior_block_types.push_back({ alias.name,
                        prior == current_procedural_types_.end()
                            ? std::optional<Type> { }
                            : std::optional<Type> { prior->second },
                        prior_typedef == block_typedef_types_.end()
                            ? std::optional<Type> { }
                            : std::optional<Type> { prior_typedef->second } });
                    current_procedural_types_.insert_or_assign(alias.name, alias.type);
                    block_typedef_types_.insert_or_assign(alias.name, alias.type);
                    procedural_typedef_names_.insert(alias.name);
                    // The literals of an enumeration typedef are declared in
                    // this block (IEEE 1800-2017 6.19).
                    for (const auto& literal : alias.type.enumeration_literals) {
                        current_procedural_names_.insert(literal);
                    }
                }
            } else if (is_block_declaration_start() || keyword("parameter")
                || keyword("localparam")) {
              // Verilog declares block items only in named blocks
              // (IEEE 1364-2005 9.8.3).
              if (language_ != Language::SystemVerilog2017
                  && block.label.empty()) {
                  error(current(), "FSIM-SV-SEM-402",
                      "a declaration in an unnamed block requires "
                      "SystemVerilog");
              }
                parse_procedural_declaration(block);
            } else if (auto child = parse_statement()) {
                block.statements.push_back(std::move(*child));
                block_statement_started = true;
            }
            if (position() == before) {
                advance();
            }
        }
        block.type_aliases.insert(block.type_aliases.begin(),
            std::make_move_iterator(local_declarations.type_aliases.begin()),
            std::make_move_iterator(local_declarations.type_aliases.end()));
        expect_keyword("end", false, "FSIM-SV-PARSE-017");
        if (match(TokenKind::Colon)) {
            const auto closing_label = expect_identifier("block name");
            if (opening_label.empty()) {
                error(
                    closing_label,
                    "FSIM-SV-SEM-034",
                    "an end block label requires a matching opening label");
            } else if (closing_label.text != opening_label) {
                error(
                    closing_label,
                    "FSIM-SV-SEM-034",
                    "end block label '" + closing_label.text
                        + "' does not match opening label '"
                        + opening_label + "'");
            }
        }
        for (auto prior = prior_block_types.rbegin();
            prior != prior_block_types.rend(); ++prior) {
            if (prior->type) {
                current_procedural_types_.insert_or_assign(
                    prior->name, std::move(*prior->type));
            } else {
                current_procedural_types_.erase(prior->name);
            }
            if (prior->typedef_type) {
                block_typedef_types_.insert_or_assign(
                    prior->name, std::move(*prior->typedef_type));
            } else {
                block_typedef_types_.erase(prior->name);
            }
        }
        active_package_imports_.resize(prior_import_count);
        block.span = span_from(start, previous());
        return block;
    }

    if (match_keyword("if")) {
        const auto start = previous();
        return parse_if_statement(start);
    }

    if (match(TokenKind::At)) {
        const auto start = previous();
        Statement statement;
        statement.kind = StatementKind::WaitOn;
        statement.sensitivities = parse_sensitivity();
        auto guard = std::exchange(event_guard_, std::nullopt);
        if (!match(TokenKind::Semicolon)) {
            if (auto controlled = parse_statement()) {
                statement.statements.push_back(std::move(*controlled));
            }
        }
        statement.span = span_from(start, previous());
        if (guard) {
            // `@(e iff g) S` waits for an occurrence of e at which g holds:
            // `do @(e); while (!((|g) === 1'b1)); S`: only a true guard
            // lets the event trigger (IEEE 1800-2017 9.4.2.3).
            auto controlled = std::move(statement.statements);
            statement.statements.clear();
            Statement wait;
            wait.kind = StatementKind::Loop;
            wait.loop_runtime = true;
            wait.loop_post_test = true;
            const auto guard_span = guard->span;
            Expression holds { ExpressionKind::Binary, "===",
                { Expression { ExpressionKind::Unary, "|",
                      { std::move(*guard) }, guard_span },
                    Expression { ExpressionKind::LogicLiteral, "1'b1", { },
                        guard_span } },
                guard_span };
            wait.condition = Expression { ExpressionKind::Unary, "!",
                { std::move(holds) }, statement.span };
            wait.statements.push_back(std::move(statement));
            wait.span = span_from(start, previous());
            if (controlled.empty()) {
                return wait;
            }
            Statement block;
            block.kind = StatementKind::Block;
            block.statements.push_back(std::move(wait));
            for (auto& item : controlled) {
                block.statements.push_back(std::move(item));
            }
            block.span = span_from(start, previous());
            return block;
        }
        return statement;
    }

    if (at(TokenKind::Hash) && at(TokenKind::Hash, 1)) {
        const auto start = advance();
        advance();
        Statement statement;
        statement.kind = StatementKind::WaitOn;
        statement.clocking_cycle_delay = true;
        statement.clocking_cycle_count = parse_expression();
        if (language_ != Language::SystemVerilog2017) {
            error(
                start,
                "FSIM-SV-SEM-184",
                "a ## cycle delay requires SystemVerilog-2017");
        }
        if (!match(TokenKind::Semicolon)) {
            if (auto controlled = parse_statement()) {
                statement.statements.push_back(std::move(*controlled));
            }
        }
        statement.span = span_from(start, previous());
        return statement;
    }

    if (match(TokenKind::Hash)) {
        const auto start = previous();
        Statement statement;
        statement.kind = StatementKind::Delay;
        statement.delay = parse_verilog_delay(start);
        if (match(TokenKind::Semicolon)) {
            statement.span = span_from(start, previous());
            return statement;
        }
        if (auto delayed = parse_statement()) {
            statement.statements.push_back(std::move(*delayed));
        }
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$readmemb") || keyword("$readmemh")
        || keyword("$writememb") || keyword("$writememh")) {
        const bool hexadecimal = keyword("$readmemh") || keyword("$writememh");
        const bool write = keyword("$writememb") || keyword("$writememh");
        const auto start = advance();
        Statement statement;
        statement.kind = StatementKind::MemoryLoad;
        statement.memory_hex = hexadecimal;
        statement.memory_write = write;
        expect(
            TokenKind::LeftParen,
            "'(' after " + start.text,
            "FSIM-SV-PARSE-159");
        statement.value = parse_expression();
        expect(
            TokenKind::Comma,
            "',' after memory-file name",
            "FSIM-SV-PARSE-160");
        statement.target = parse_expression();
        if (match(TokenKind::Comma)) {
            statement.task_arguments.push_back(parse_expression());
            if (match(TokenKind::Comma)) {
                statement.task_arguments.push_back(parse_expression());
            }
        }
        expect(
            TokenKind::RightParen,
            "')' after read-memory arguments",
            "FSIM-SV-PARSE-161");
        expect(
            TokenKind::Semicolon,
            "';' after read-memory task",
            "FSIM-SV-PARSE-162");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$fflush")) {
        const auto start = advance();
        Statement statement;
        statement.kind = StatementKind::FileFlush;
        if (match(TokenKind::LeftParen)) {
            if (!at(TokenKind::RightParen)) {
                statement.file_handle = parse_expression();
                while (match(TokenKind::Comma)) {
                    error(
                        previous(),
                        "FSIM-SV-SEM-075",
                        "$fflush accepts at most one file handle");
                    (void)parse_expression();
                }
            }
            expect(
                TokenKind::RightParen,
                "')' after $fflush arguments",
                "FSIM-SV-PARSE-201");
        }
        expect(
            TokenKind::Semicolon,
            "';' after $fflush",
            "FSIM-SV-PARSE-202");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$fclose")) {
        const auto start = advance();
        Statement statement;
        statement.kind = StatementKind::FileClose;
        expect(
            TokenKind::LeftParen,
            "'(' after $fclose",
            "FSIM-SV-PARSE-148");
        statement.file_handle = parse_expression();
        expect(
            TokenKind::RightParen,
            "')' after $fclose handle",
            "FSIM-SV-PARSE-149");
        expect(
            TokenKind::Semicolon,
            "';' after $fclose",
            "FSIM-SV-PARSE-150");
        statement.span = span_from(start, previous());
        return statement;
    }

    // A string literal argument as the expression parse_expression makes of
    // it (VPI vpiArgument, IEEE 1800-2023 37.62).
    const auto output_string_argument = [&](const Token& token) {
        auto literal = Expression {
            ExpressionKind::StringLiteral, token.text, { }, token.span
        };
        literal.decoded_string = decoded_string_literal_text(token);
        literal.generated_text = token.generated_text;
        return literal;
    };
    // Whether the output argument list whose first argument starts `first`
    // tokens ahead has an empty argument, or a string literal after its
    // first argument: such a list is formatted left to right, an empty
    // argument printing a space and every string literal argument being a
    // format consuming the following arguments (IEEE 1364-2005 17.1.1; the
    // file forms take the same arguments after the descriptor, IEEE
    // 1800-2023 21.3.2).
    const auto general_output_arguments = [&](const std::size_t first) {
        std::size_t depth { };
        bool argument_start = true;
        bool first_argument = true;
        for (std::size_t offset = first;
            !at(TokenKind::EndOfFile, offset); ++offset) {
            const bool close = at(TokenKind::RightParen, offset);
            if (depth == 0U
                && (at(TokenKind::Comma, offset) || close)) {
                if (argument_start) {
                    return true;
                }
                if (close) {
                    return false;
                }
                argument_start = true;
                first_argument = false;
                continue;
            }
            if (depth == 0U && argument_start && !first_argument
                && at(TokenKind::StringLiteral, offset)
                && (at(TokenKind::Comma, offset + 1U)
                    || at(TokenKind::RightParen, offset + 1U))) {
                return true;
            }
            argument_start = false;
            if (at(TokenKind::LeftParen, offset)
                || at(TokenKind::LeftBrace, offset)
                || at(TokenKind::LeftBracket, offset)) {
                ++depth;
            } else if (close || at(TokenKind::RightBrace, offset)
                || at(TokenKind::RightBracket, offset)) {
                if (depth == 0U) {
                    return false;
                }
                --depth;
            }
        }
        return false;
    };
    // The arguments of such a list up to its closing parenthesis, each kept
    // as written (vpiArgument) and as the output items it formats.
    const auto parse_general_output_arguments
        = [&](Statement& statement, const std::string_view task_name,
              const OutputFormat default_format,
              const std::string& semantic_code, const char* const format_code,
              const bool unformatted_allowed) {
        std::string pending;
        const auto argument_end = [&] {
            return at(TokenKind::Comma) || at(TokenKind::RightParen);
        };
        for (;;) {
            if (argument_end()) {
                // An empty argument prints a space (21.2.1.1) and is kept
                // as written, an expression of no kind (37.42 detail 8).
                pending += ' ';
                statement.output_arguments.push_back(Expression { });
            } else if (at(TokenKind::StringLiteral)
                && (at(TokenKind::Comma, 1U)
                    || at(TokenKind::RightParen, 1U))) {
                const auto format_token = advance();
                statement.output_arguments.push_back(
                    output_string_argument(format_token));
                if (statement.output_source.size() == 1U
                    && statement.output_values.empty()
                    && pending.empty()
                    && format_token.generated_text
                        == GeneratedTextKind::none) {
                    statement.output_source.push_back(
                        decoded_string_literal_text(format_token));
                }
                auto parsed_format = parse_output_format(
                    decoded_string_literal_text(format_token));
                // %u and %z write raw data, as for $fwrite (IEEE 1800-2017
                // 21.2.1.7).
                if (!parsed_format.valid
                    || (!unformatted_allowed
                        && std::ranges::any_of(parsed_format.conversions,
                            [](const auto& conversion) {
                                return conversion.format
                                    == OutputFormat::Unformatted2
                                    || conversion.format
                                    == OutputFormat::Unformatted4;
                            }))) {
                    error(
                        format_token,
                        format_code,
                        "the current formatted-output slice supports "
                        "%b, %h/%x, %o, %d, %c, %s, %e/%f/%g, %m, or %t "
                        "conversion, field width, left/zero padding, "
                        "and %%");
                }
                for (auto& conversion : parsed_format.conversions) {
                    Expression value;
                    const bool takes_value
                        = conversion.format != OutputFormat::Hierarchy
                        && conversion.format != OutputFormat::Library;
                    if (takes_value && at(TokenKind::Comma)
                        && !at(TokenKind::Comma, 1U)
                        && !at(TokenKind::RightParen, 1U)) {
                        advance();
                        value = parse_expression();
                        statement.output_arguments.push_back(value);
                    } else if (takes_value
                        && conversion.format != OutputFormat::Time) {
                        error(
                            format_token,
                            semantic_code,
                            std::string { task_name }
                                + " format conversions require matching "
                                  "value arguments");
                    }
                    statement.output_values.push_back(OutputValue {
                        std::move(value),
                        conversion.format,
                        pending + conversion.prefix,
                        conversion.suppress_leading_zero,
                        conversion.minimum_width,
                        conversion.left_justify,
                        conversion.zero_pad,
                        conversion.precision });
                    pending.clear();
                }
                pending += parsed_format.trailing_text;
            } else {
                auto value = parse_expression();
                statement.output_arguments.push_back(value);
                statement.output_values.push_back(OutputValue {
                    std::move(value),
                    default_format,
                    std::exchange(pending, std::string { }) });
            }
            if (!match(TokenKind::Comma)) {
                break;
            }
        }
        if (statement.output_values.empty()) {
            statement.output_text = std::move(pending);
        } else {
            statement.output_trailing_text = std::move(pending);
        }
    };

    if (keyword("$fdisplay") || keyword("$fdisplayb")
        || keyword("$fdisplayh") || keyword("$fdisplayo")
        || keyword("$fwrite") || keyword("$fwriteb")
        || keyword("$fwriteh") || keyword("$fwriteo")
        || keyword("$fstrobe") || keyword("$fstrobeb")
        || keyword("$fstrobeh") || keyword("$fstrobeo")
        || keyword("$fmonitor") || keyword("$fmonitorb")
        || keyword("$fmonitorh") || keyword("$fmonitoro")) {
        const bool monitor = current().text.starts_with("$fmonitor");
        const bool postponed = current().text.starts_with("$fstrobe")
            || monitor;
        const bool newline = current().text.starts_with("$fdisplay")
            || postponed;
        const auto start = advance();
        const std::string task_name = start.text;
        const auto default_format = default_output_format(task_name);
        Statement statement;
        statement.kind = StatementKind::FileDisplay;
        statement.output_source.push_back(task_name);
        statement.output_newline = newline;
        statement.output_postponed = postponed;
        statement.output_monitor = monitor;
        expect(
            TokenKind::LeftParen,
            "'(' after " + task_name,
            "FSIM-SV-PARSE-151");
        statement.file_handle = parse_expression();
        // `$fdisplay(fd)` writes only the newline (IEEE 1800-2017 21.3.2).
        const bool has_arguments = !at(TokenKind::RightParen);
        if (has_arguments) {
            expect(
                TokenKind::Comma,
                "',' after " + task_name + " file handle",
                "FSIM-SV-PARSE-152");
        }
        if (!has_arguments) {
        } else if (general_output_arguments(0U)) {
            parse_general_output_arguments(statement, task_name,
                default_format, "FSIM-SV-SEM-076", "FSIM-SV-SEM-076",
                task_name == "$fwrite");
        } else if (!at(TokenKind::StringLiteral)) {
            do {
                auto value = parse_expression();
                statement.output_arguments.push_back(value);
                statement.output_values.push_back(
                    OutputValue { std::move(value), default_format, { } });
            } while (match(TokenKind::Comma));
        } else {
            const auto format_token = advance();
            // The arguments after the file descriptor as written, the format
            // string included (VPI vpiArgument, IEEE 1800-2023 37.42, 37.62).
            {
                auto literal = Expression {
                    ExpressionKind::StringLiteral, format_token.text, { },
                    format_token.span
                };
                literal.decoded_string
                    = decoded_string_literal_text(format_token);
                literal.generated_text = format_token.generated_text;
                statement.output_arguments.push_back(std::move(literal));
            }
            statement.output_generated_text = format_token.generated_text;
            // Generated text (`__FILE__`) is rebuilt where it is used.
            if (format_token.generated_text == GeneratedTextKind::none) {
                statement.output_source.push_back(
                    decoded_string_literal_text(format_token));
            }
            auto parsed_format = parse_output_format(
                decoded_string_literal_text(format_token));
            const bool has_unformatted = std::ranges::any_of(
                parsed_format.conversions,
                [](const auto& conversion) {
                    return conversion.format == OutputFormat::Unformatted2
                        || conversion.format == OutputFormat::Unformatted4;
                });
            std::vector<Expression> values;
            while (match(TokenKind::Comma)) {
                values.push_back(parse_expression());
                statement.output_arguments.push_back(values.back());
            }
            const auto consumes_value =
                [](const OutputFormat format) {
                    return format != OutputFormat::Hierarchy
                        && format != OutputFormat::Library;
                };
            const auto required_values = static_cast<std::size_t>(std::ranges::count_if(
                parsed_format.conversions,
                [&consumes_value](const auto& conversion) {
                    return consumes_value(conversion.format);
                }));
            if (!parsed_format.valid
                || (has_unformatted && task_name != "$fwrite")) {
                error(
                    format_token,
                    "FSIM-SV-SEM-076",
                    task_name
                        + " format contains an unsupported conversion");
            } else if (values.size() < required_values) {
                error(
                    format_token,
                    "FSIM-SV-SEM-076",
                    task_name
                        + " format conversions require matching value arguments");
            } else if (values.empty()
                && parsed_format.conversions.empty()) {
                statement.output_text = std::move(parsed_format.trailing_text);
            } else if (parsed_format.conversions.size() == 1
                && values.size() == 1
                && consumes_value(
                    parsed_format.conversions.front().format)) {
                auto& conversion = parsed_format.conversions.front();
                statement.output_format = conversion.format;
                statement.output_prefix = std::move(conversion.prefix);
                statement.output_suffix = std::move(parsed_format.trailing_text);
                statement.output_suppress_leading_zero = conversion.suppress_leading_zero;
                statement.output_minimum_width = conversion.minimum_width;
                statement.output_precision = conversion.precision;
                statement.output_left_justify = conversion.left_justify;
                statement.output_zero_pad = conversion.zero_pad;
                if (!values.empty()) {
                    statement.value = std::move(values.front());
                }
            } else {
                statement.output_values.reserve(
                    parsed_format.conversions.size()
                    + values.size() - required_values);
                std::size_t value_index { };
                for (auto& conversion : parsed_format.conversions) {
                    Expression value;
                    if (consumes_value(conversion.format)) {
                        value = std::move(values[value_index++]);
                    }
                    statement.output_values.push_back(
                        OutputValue {
                            std::move(value),
                            conversion.format,
                            std::move(conversion.prefix),
                            conversion.suppress_leading_zero,
                            conversion.minimum_width,
                            conversion.left_justify,
                            conversion.zero_pad,
                            conversion.precision });
                }
                for (std::size_t index = value_index;
                    index < values.size(); ++index) {
                    statement.output_values.push_back(
                        OutputValue {
                            std::move(values[index]),
                            default_format,
                            index == value_index
                                ? std::move(parsed_format.trailing_text)
                                : std::string { } });
                }
                if (value_index == values.size()) {
                    statement.output_trailing_text = std::move(parsed_format.trailing_text);
                }
            }
        }
        expect(
            TokenKind::RightParen,
            "')' after " + task_name + " arguments",
            "FSIM-SV-PARSE-153");
        expect(
            TokenKind::Semicolon,
            "';' after " + task_name,
            "FSIM-SV-PARSE-154");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$monitoron") || keyword("$monitoroff")) {
        const auto start = advance();
        const bool enabled = start.text == "$monitoron";
        if (match(TokenKind::LeftParen)) {
            expect(
                TokenKind::RightParen,
                "')' after " + start.text,
                "FSIM-SV-PARSE-127");
        }
        expect(
            TokenKind::Semicolon,
            "';' after " + start.text,
            "FSIM-SV-PARSE-128");
        Statement statement;
        statement.kind = StatementKind::MonitorControl;
        statement.monitor_enabled = enabled;
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$display") || keyword("$displayb")
        || keyword("$displayh") || keyword("$displayo")
        || keyword("$write") || keyword("$writeb")
        || keyword("$writeh") || keyword("$writeo")
        || keyword("$strobe") || keyword("$strobeb")
        || keyword("$strobeh") || keyword("$strobeo")
        || keyword("$monitor") || keyword("$monitorb")
        || keyword("$monitorh") || keyword("$monitoro")) {
        const auto task_name = std::string_view { current().text };
        const bool monitor = task_name.starts_with("$monitor");
        const bool postponed = task_name.starts_with("$strobe") || monitor;
        const bool newline = !task_name.starts_with("$write");
        const auto default_format = default_output_format(task_name);
        const std::string semantic_code = monitor ? "FSIM-SV-SEM-041"
            : postponed                           ? "FSIM-SV-SEM-039"
            : newline                             ? "FSIM-SV-SEM-037"
                                                  : "FSIM-SV-SEM-038";
        const std::string close_code = monitor ? "FSIM-SV-PARSE-125"
            : postponed                        ? "FSIM-SV-PARSE-123"
            : newline                          ? "FSIM-SV-PARSE-119"
                                               : "FSIM-SV-PARSE-121";
        const std::string semicolon_code = monitor ? "FSIM-SV-PARSE-126"
            : postponed                            ? "FSIM-SV-PARSE-124"
            : newline                              ? "FSIM-SV-PARSE-120"
                                                   : "FSIM-SV-PARSE-122";
        const auto start = advance();
        Statement statement;
        statement.kind = StatementKind::Display;
        statement.output_source.push_back(std::string { task_name });
        statement.output_newline = newline;
        statement.output_postponed = postponed;
        statement.output_monitor = monitor;
        if (at(TokenKind::LeftParen) && !at(TokenKind::RightParen, 1)
            && general_output_arguments(1U)) {
            expect(TokenKind::LeftParen, "'(' after " + std::string { task_name },
                close_code);
            parse_general_output_arguments(statement, task_name,
                default_format, semantic_code, "FSIM-SV-SEM-042", true);
            expect(
                TokenKind::RightParen,
                "')' after " + std::string { task_name } + " arguments",
                close_code);
        } else if (match(TokenKind::LeftParen)) {
            if (!at(TokenKind::RightParen)) {
                if (at(TokenKind::StringLiteral)) {
                    const auto format_token = advance();
                    statement.output_arguments.push_back(
                        output_string_argument(format_token));
                    statement.output_generated_text
                        = format_token.generated_text;
                    if (format_token.generated_text == GeneratedTextKind::none) {
                        statement.output_source.push_back(
                            decoded_string_literal_text(format_token));
                    }
                    auto parsed_format = parse_output_format(
                        decoded_string_literal_text(format_token));
                    std::vector<Expression> values;
                    while (match(TokenKind::Comma)) {
                        values.push_back(parse_expression());
                        statement.output_arguments.push_back(values.back());
                    }
                    const auto consumes_value =
                        [](const OutputFormat format) {
                            return format != OutputFormat::Hierarchy
                                && format != OutputFormat::Library
                                && format != OutputFormat::Time;
                        };
                    const auto required_values = static_cast<std::size_t>(std::ranges::count_if(
                        parsed_format.conversions,
                        [&consumes_value](const auto& conversion) {
                            return consumes_value(conversion.format);
                        }));
                    const auto time_conversions =
                        static_cast<std::size_t>(std::ranges::count_if(
                            parsed_format.conversions,
                            [](const auto& conversion) {
                                return conversion.format
                                    == OutputFormat::Time;
                            }));
                    auto explicit_time_values = values.size() > required_values
                        ? std::min(
                              time_conversions,
                              values.size() - required_values)
                        : std::size_t { 0 };
                    // %u and %z write raw data, as for $fwrite (IEEE 1800-2017
                    // 21.2.1.7).
                    if (!parsed_format.valid) {
                        error(
                            format_token,
                            "FSIM-SV-SEM-042",
                            "the current formatted-output slice supports "
                            "%b, %h/%x, %o, %d, %c, %s, %e/%f/%g, %m, or %t "
                            "conversion, field width, left/zero padding, "
                            "and %%");
                    } else if (values.size() < required_values) {
                        error(
                            format_token,
                            semantic_code,
                            std::string { task_name }
                                + " format conversions require matching value "
                                  "arguments");
                    } else if (values.empty()
                        && parsed_format.conversions.empty()) {
                        statement.output_text = std::move(parsed_format.trailing_text);
                    } else if (parsed_format.conversions.size() == 1
                        && values.size() == 1
                        && consumes_value(
                            parsed_format.conversions.front().format)) {
                        auto& conversion = parsed_format.conversions.front();
                        statement.output_format = conversion.format;
                        statement.output_prefix = std::move(conversion.prefix);
                        statement.output_suffix = std::move(parsed_format.trailing_text);
                        statement.output_suppress_leading_zero = conversion.suppress_leading_zero;
                        statement.output_minimum_width = conversion.minimum_width;
                statement.output_precision = conversion.precision;
                        statement.output_left_justify = conversion.left_justify;
                        statement.output_zero_pad = conversion.zero_pad;
                        statement.value = std::move(values.front());
                    } else {
                        statement.output_values.reserve(
                            parsed_format.conversions.size()
                            + values.size() - required_values);
                        std::size_t value_index { };
                        for (std::size_t index = 0;
                            index < parsed_format.conversions.size();
                            ++index) {
                            auto& conversion = parsed_format.conversions[index];
                            Expression value;
                            if (consumes_value(conversion.format)
                                || (conversion.format
                                        == OutputFormat::Time
                                    && explicit_time_values != 0U
                                    && explicit_time_values-- > 0U)) {
                                value = std::move(values[value_index++]);
                            }
                            statement.output_values.push_back(
                                OutputValue {
                                    std::move(value),
                                    conversion.format,
                                    std::move(conversion.prefix),
                                    conversion.suppress_leading_zero,
                                    conversion.minimum_width,
                                    conversion.left_justify,
                                    conversion.zero_pad,
                                    conversion.precision });
                        }
                        for (std::size_t index = value_index;
                            index < values.size(); ++index) {
                            statement.output_values.push_back(
                                OutputValue {
                                    std::move(values[index]),
                                    default_format,
                                    index == value_index
                                        ? std::move(parsed_format.trailing_text)
                                        : std::string { } });
                        }
                        if (value_index == values.size()) {
                            statement.output_trailing_text = std::move(parsed_format.trailing_text);
                        }
                    }
                } else {
                    std::vector<Expression> values;
                    do {
                        values.push_back(parse_expression());
                        statement.output_arguments.push_back(values.back());
                    } while (match(TokenKind::Comma));
                    if (default_format == OutputFormat::Decimal
                        && values.size() == 1
                        && (values.front().kind
                                == ExpressionKind::IntegerLiteral
                            || values.front().kind
                                == ExpressionKind::LogicLiteral)) {
                        const auto value = constant_display_number(values.front().text);
                        if (!value) {
                            error(
                                start,
                                semantic_code,
                                "the current " + std::string { task_name }
                                    + " slice requires a known numeric literal");
                        } else {
                            statement.output_text = *value;
                        }
                    } else {
                        statement.output_values.reserve(values.size());
                        for (auto& value : values) {
                            statement.output_values.push_back(
                                OutputValue {
                                    std::move(value),
                                    default_format,
                                    std::string { } });
                        }
                    }
                }
            }
            expect(
                TokenKind::RightParen,
                "')' after " + std::string { task_name } + " arguments",
                close_code);
        }
        expect(
            TokenKind::Semicolon,
            "';' after " + std::string { task_name },
            semicolon_code);
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("$exit")) {
        const auto start = advance();
        if (match(TokenKind::LeftParen)) {
            if (!at(TokenKind::RightParen)) {
                (void)parse_expression();
                error(
                    start,
                    "FSIM-SV-SEM-075",
                    "$exit does not accept arguments");
            }
            expect(
                TokenKind::RightParen,
                "')' after $exit",
                "FSIM-SV-PARSE-112");
        }
        expect(
            TokenKind::Semicolon,
            "';' after $exit",
            "FSIM-SV-PARSE-113");
        Statement statement;
        statement.kind = StatementKind::Exit;
        statement.span = span_from(start, previous());
        return statement;
    }
    if (keyword("$finish")) {
        const auto start = advance();
        if (match(TokenKind::LeftParen)) {
            if (!at(TokenKind::RightParen)) {
                (void)parse_expression();
            }
            expect(TokenKind::RightParen, "')' after $finish",
                "FSIM-SV-PARSE-020");
        }
        expect(TokenKind::Semicolon, "';' after $finish",
            "FSIM-SV-PARSE-021");
        Statement statement;
        statement.kind = StatementKind::Finish;
        statement.span = span_from(start, previous());
        return statement;
    }
    if (keyword("$stop")) {
        const auto start = advance();
        if (match(TokenKind::LeftParen)) {
            if (!at(TokenKind::RightParen)) {
                (void)parse_expression();
            }
            expect(
                TokenKind::RightParen,
                "')' after $stop",
                "FSIM-SV-PARSE-112");
        }
        expect(
            TokenKind::Semicolon,
            "';' after $stop",
            "FSIM-SV-PARSE-113");
        Statement statement;
        statement.kind = StatementKind::Pause;
        statement.span = span_from(start, previous());
        return statement;
    }

    if (match(TokenKind::Semicolon)) {
        Statement statement;
        statement.kind = StatementKind::Null;
        statement.span = previous().span;
        return statement;
    }

    if (keyword("assign")) {
        const auto start = advance();
        diagnose_systemverilog_2023_annex(
            SystemVerilogAnnexConstruct::procedural_assign_deassign,
            start);
        Statement statement;
        statement.kind = StatementKind::ProceduralAssign;
        statement.target = parse_lvalue();
        expect(
            TokenKind::Assign,
            "'=' in procedural continuous assignment",
            "FSIM-SV-PARSE-342");
        statement.value = parse_expression();
        expect(
            TokenKind::Semicolon,
            "';' after procedural continuous assignment",
            "FSIM-SV-PARSE-343");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("deassign")) {
        const auto start = advance();
        diagnose_systemverilog_2023_annex(
            SystemVerilogAnnexConstruct::procedural_assign_deassign,
            start);
        Statement statement;
        statement.kind = StatementKind::Deassign;
        statement.target = parse_lvalue();
        expect(
            TokenKind::Semicolon,
            "';' after procedural deassign",
            "FSIM-SV-PARSE-344");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (keyword("force") || keyword("release")) {
        const auto start = advance();
        const bool force = start.text == "force";
        Statement statement;
        statement.kind = force
            ? StatementKind::Force
            : StatementKind::Release;
        statement.target = parse_lvalue();
        if (force) {
            expect(
                TokenKind::Assign,
                "'=' in procedural force statement",
                "FSIM-SV-PARSE-195");
            statement.value = parse_expression();
        }
        expect(
            TokenKind::Semicolon,
            "';' after procedural force/release",
            "FSIM-SV-PARSE-196");
        statement.span = span_from(start, previous());
        return statement;
    }

    bool container_method_statement = false;
    if (at(TokenKind::Identifier)) {
        // `C #(4)::q.push_back(v);` selects a static container of a
        // specialization (IEEE 1800-2023 8.23, 8.25.1); its parameter
        // value assignment is not a call's argument list.
        std::size_t first = 1;
        if (at(TokenKind::Hash, first)
            && at(TokenKind::LeftParen, first + 1U)) {
            ++first;
            std::size_t depth { };
            do {
                if (at(TokenKind::LeftParen, first)) {
                    ++depth;
                } else if (at(TokenKind::RightParen, first)) {
                    --depth;
                }
                ++first;
            } while (depth != 0U && !at(TokenKind::EndOfFile, first));
        }
        std::size_t square_depth = 0;
        for (std::size_t lookahead = first;
            lookahead < 4096;
            ++lookahead) {
            const auto kind = current(lookahead).kind;
            if (kind == TokenKind::EndOfFile
                || (kind == TokenKind::Semicolon
                    && square_depth == 0)
                || ((kind == TokenKind::LessEqual
                        || is_blocking_assignment_operator(kind))
                    && square_depth == 0)
                || (kind == TokenKind::LeftParen
                    && square_depth == 0)) {
                break;
            }
            if (kind == TokenKind::LeftBracket) {
                ++square_depth;
            } else if (
                kind == TokenKind::RightBracket
                && square_depth != 0) {
                --square_depth;
            } else if (
                square_depth == 0
                && kind == TokenKind::Dot
                && current(lookahead + 1U).kind
                    == TokenKind::Identifier
                && (current(lookahead + 2U).kind
                        == TokenKind::LeftParen
                    // `a[i].delete;` without parentheses (7.5.3, 13.5.5).
                    || (current(lookahead + 2U).kind
                            == TokenKind::Semicolon
                        && current(lookahead + 1U).text == "delete"))
                && contains_word(
                    { "delete", "insert", "push_front", "push_back",
                        "pop_front", "pop_back", "exists",
                        "first", "last", "next", "prev",
                        "sum", "product", "and", "or", "xor",
                        "reverse", "sort", "rsort", "shuffle",
                        "min", "max", "unique", "unique_index",
                        "find", "find_index", "find_first",
                        "find_first_index", "find_last",
                        "find_last_index", "putc", "itoa",
                        "hextoa", "octtoa", "bintoa", "realtoa" },
                    current(lookahead + 1U).text)) {
                container_method_statement = true;
                break;
            }
        }
    }
    if (container_method_statement) {
        const auto start = current();
        Statement statement;
        statement.kind = StatementKind::ContainerMethod;
        statement.value = parse_expression();
        // `a[i].delete;` and `s.q.delete;` call the method with no
        // arguments, as `delete()` does (IEEE 1800-2023 7.5.3, 13.5.5).
        if (auto& value = statement.value;
            value.kind == ExpressionKind::Call
            && value.marker == support::ExpressionMarker::sv_select
            && value.marker_argument == "delete"
            && value.operands.size() == 1U) {
            value.marker = support::ExpressionMarker::none;
            value.marker_argument.clear();
            value.text = ".delete";
            value.builtin_method = support::BuiltinMethod::delete_entries;
        } else if (value.kind == ExpressionKind::Identifier
            && value.text.ends_with(".delete")
            && value.text.size() > 7U) {
            auto receiver = value;
            receiver.text.resize(receiver.text.size() - 7U);
            value = Expression {
                ExpressionKind::Call, ".delete", { std::move(receiver) },
                value.span };
            value.builtin_method = support::BuiltinMethod::delete_entries;
        }
        expect(
            TokenKind::Semicolon,
            "';' after container method call",
            "FSIM-SV-PARSE-156");
        statement.span = span_from(start, previous());
        return statement;
    }

    if (at(TokenKind::Identifier)) {
        std::size_t lookahead = 1;
        if (at(TokenKind::Hash, lookahead)
            && at(TokenKind::LeftParen, lookahead + 1U)) {
            ++lookahead;
            std::size_t depth { };
            do {
                if (at(TokenKind::LeftParen, lookahead)) {
                    ++depth;
                } else if (at(TokenKind::RightParen, lookahead)) {
                    --depth;
                }
                ++lookahead;
            } while (depth != 0U
                && !at(TokenKind::EndOfFile, lookahead));
        }
        // `blk[1].task;` names a task in an element of a generate block
        // array (IEEE 1800-2017 23.6, 27.4).
        // Only a constant generate index qualifies; an object element
        // (`this.items[i].print()`) is a method call.
        // A declared variable (an array of class handles) is an object
        // element, and a class has no generate blocks.
        const bool scope_root = current().text != "this"
            && current().text != "super" && class_parse_depth_ == 0U
            && !unit_foreach_types_.contains(current().text)
            && !current_procedural_names_.contains(current().text)
            && !current_procedural_types_.contains(current().text);
        const auto skip_scope_index = [&](std::size_t position)
            -> std::optional<std::size_t> {
            if (!scope_root || !at(TokenKind::LeftBracket, position)
                || !at(TokenKind::Number, position + 1U)
                || !at(TokenKind::RightBracket, position + 2U)) {
                return std::nullopt;
            }
            std::size_t depth { };
            do {
                if (at(TokenKind::LeftBracket, position)) {
                    ++depth;
                } else if (at(TokenKind::RightBracket, position)) {
                    --depth;
                } else if (at(TokenKind::Semicolon, position)
                    || at(TokenKind::EndOfFile, position)) {
                    return std::nullopt;
                }
                ++position;
            } while (depth != 0U);
            return at(TokenKind::Dot, position)
                    && at(TokenKind::Identifier, position + 1U)
                ? std::optional { position }
                : std::nullopt;
        };
        for (;;) {
            if ((at(TokenKind::Scope, lookahead)
                    || at(TokenKind::Dot, lookahead))
                && at(TokenKind::Identifier, lookahead + 1)) {
                lookahead += 2;
            } else if (const auto next = skip_scope_index(lookahead)) {
                lookahead = *next;
            } else {
                break;
            }
        }
        // A system function called as a statement discards its value
        // (IEEE 1800-2017 13.4.1), as `void'($fgets(s, fd));` does.
        static constexpr std::array discardable_system_functions {
            std::string_view { "$fgets" }, std::string_view { "$fgetc" },
            std::string_view { "$ungetc" }, std::string_view { "$fscanf" },
            std::string_view { "$sscanf" }, std::string_view { "$fread" },
            std::string_view { "$ftell" }, std::string_view { "$fseek" },
            std::string_view { "$rewind" }, std::string_view { "$feof" },
            std::string_view { "$ferror" },
            std::string_view { "$value$plusargs" },
            std::string_view { "$test$plusargs" },
            std::string_view { "$urandom" }, std::string_view { "$random" },
            std::string_view { "$urandom_range" },
        };
        // `$random;` and `$urandom;` need no argument list.
        const bool argumentless_random = at(TokenKind::Semicolon, lookahead)
            && (current().text == "$random" || current().text == "$urandom");
        if (language_ == Language::SystemVerilog2017
            && (at(TokenKind::LeftParen, lookahead) || argumentless_random)
            && std::ranges::find(discardable_system_functions,
                   std::string_view { current().text })
                != discardable_system_functions.end()) {
            const auto start = current();
            Statement statement;
            statement.kind = StatementKind::ContainerMethod;
            statement.value = parse_expression();
            expect(TokenKind::Semicolon,
                "';' after system function call statement",
                "FSIM-SV-PARSE-329");
            statement.span = span_from(start, previous());
            return statement;
        }
        const auto contains_top_level_assignment = [&](const std::size_t start_index) {
            const auto is_assignment_operator = [](const TokenKind kind) {
                return kind == TokenKind::LessEqual
                    || is_blocking_assignment_operator(kind);
            };

            std::size_t parenthesis_depth { };
            std::size_t square_depth { };
            std::size_t brace_depth { };
            for (auto token_index = start_index;
                token_index < tokens_.size();
                ++token_index) {
                const auto kind = tokens_[token_index].kind;
                if (kind == TokenKind::EndOfFile) {
                    return false;
                }
                if (parenthesis_depth == 0U && square_depth == 0U
                    && brace_depth == 0U) {
                    if (kind == TokenKind::Semicolon) {
                        return false;
                    }
                    if (is_assignment_operator(kind)) {
                        return true;
                    }
                }
                switch (kind) {
                case TokenKind::LeftParen:
                    ++parenthesis_depth;
                    break;
                case TokenKind::RightParen:
                    if (parenthesis_depth != 0U) {
                        --parenthesis_depth;
                    }
                    break;
                case TokenKind::LeftBracket:
                    ++square_depth;
                    break;
                case TokenKind::RightBracket:
                    if (square_depth != 0U) {
                        --square_depth;
                    }
                    break;
                case TokenKind::LeftBrace:
                    ++brace_depth;
                    break;
                case TokenKind::RightBrace:
                    if (brace_depth != 0U) {
                        --brace_depth;
                    }
                    break;
                default:
                    break;
                }
            }
            return false;
        };
        if ((at(TokenKind::LeftParen, lookahead)
                || at(TokenKind::Semicolon, lookahead))
            && !contains_top_level_assignment(index_)) {
            const auto task_start_index = index_;
            const auto start = advance();
            std::string name = start.text;
            std::shared_ptr<Type> class_selection;
            if (match(TokenKind::Hash)) {
                Instance actual_owner;
                parse_parameter_overrides(actual_owner, previous());
                class_selection = std::make_shared<Type>();
                class_selection->named_type = name;
                name += "#(";
                for (std::size_t index = 0;
                    index < actual_owner.parameter_overrides.size(); ++index) {
                    if (index != 0U)
                        name += ',';
                    auto& actual = actual_owner.parameter_overrides[index];
                    if (actual.name)
                        name += "." + *actual.name + "(";
                    if (actual.type_value) {
                        name += class_actual_type_spelling(
                            *actual.type_value);
                    } else {
                        name += actual.value.text;
                    }
                    if (actual.name)
                        name += ')';
                    SystemVerilogClassTypeActual retained;
                    retained.name = std::move(actual.name);
                    retained.value = std::move(actual.value);
                    if (actual.type_value) {
                        retained.type_actual = std::make_shared<Type>(
                            std::move(*actual.type_value));
                    }
                    retained.span = std::move(actual.span);
                    class_selection->systemverilog_class_parameter_actuals
                        .push_back(std::move(retained));
                }
                name += ')';
                class_selection->spelling = name;
            }
            // The name's identifiers, as analysis records a selected name
            // (gate BE H3), each with its literal index (`g[1].t`, an
            // element of a generate loop or instance array, 23.6; gate BE
            // H6). A specialization's actuals (`C#(4)::t`) are not
            // identifiers: the selection carries them (gate BE R5).
            support::RareVector<NameComponent> components;
            components.push_back({ std::string { start.text }, false });
            while (at(TokenKind::Scope) || at(TokenKind::Dot)
                || skip_scope_index(0U)) {
                if (at(TokenKind::LeftBracket)) {
                    // skip_scope_index admits only `[number]`.
                    name += advance().text;
                    const auto index = advance();
                    name += index.text;
                    components.back().indices.push_back(Expression {
                        ExpressionKind::IntegerLiteral, index.text, { },
                        index.span });
                    name += advance().text;
                    continue;
                }
                const auto separator = advance();
                const auto selected = keyword("new")
                    ? advance().text
                    : expect_identifier("selected task name").text;
                support::append_selected(name, selected,
                    separator.kind == TokenKind::Scope);
                components.push_back({ std::string { selected },
                    separator.kind == TokenKind::Scope });
            }
            Statement statement;
            statement.kind = StatementKind::TaskCall;
            if (components.size() >= 2U) {
                statement.task_name_components = std::move(components);
            }
            if (name == "$assertcontrol") {
                statement.assertion_control = SystemVerilogAssertionControlKind::Control;
            } else if (name == "$asserton") {
                statement.assertion_control = SystemVerilogAssertionControlKind::On;
            } else if (name == "$assertoff") {
                statement.assertion_control = SystemVerilogAssertionControlKind::Off;
            } else if (name == "$assertkill") {
                statement.assertion_control = SystemVerilogAssertionControlKind::Kill;
            } else if (name == "$assertpasson") {
                statement.assertion_control = SystemVerilogAssertionControlKind::PassOn;
            } else if (name == "$assertpassoff") {
                statement.assertion_control = SystemVerilogAssertionControlKind::PassOff;
            } else if (name == "$assertfailon") {
                statement.assertion_control = SystemVerilogAssertionControlKind::FailOn;
            } else if (name == "$assertfailoff") {
                statement.assertion_control = SystemVerilogAssertionControlKind::FailOff;
            } else if (name == "$assertnonvacuouson") {
                statement.assertion_control = SystemVerilogAssertionControlKind::NonvacuousOn;
            } else if (name == "$assertvacuousoff") {
                statement.assertion_control = SystemVerilogAssertionControlKind::VacuousOff;
            }
            if (start.marker != support::ExpressionMarker::none) {
                // A generated name token: the callee's kind is the token's.
                statement.task_marker = start.marker;
                statement.task_marker_argument = start.marker_argument;
                name.clear();
                statement.task_name_components.clear();
            }
            statement.task_name = std::move(name);
            statement.systemverilog_task_class_selection
                = std::move(class_selection);
            if (match(TokenKind::LeftParen)) {
                if (!at(TokenKind::RightParen)) {
                    do {
                        if (at(TokenKind::Comma)
                            || at(TokenKind::RightParen)) {
                            statement.task_argument_names.emplace_back();
                            statement.task_arguments.emplace_back();
                        } else if (match(TokenKind::Dot)) {
                            const auto formal = expect_identifier("named task argument");
                            expect(
                                TokenKind::LeftParen,
                                "'(' after named task argument",
                                "FSIM-SV-PARSE-201");
                            statement.task_argument_names.push_back(formal.text);
                            if (at(TokenKind::RightParen)) {
                                statement.task_arguments.emplace_back();
                            } else {
                                statement.task_arguments.push_back(parse_expression());
                            }
                            expect(
                                TokenKind::RightParen,
                                "')' after named task argument",
                                "FSIM-SV-PARSE-202");
                        } else {
                            statement.task_argument_names.emplace_back();
                            statement.task_arguments.push_back(parse_expression());
                        }
                    } while (match(TokenKind::Comma));
                }
                expect(TokenKind::RightParen, "')' after task call arguments",
                    "FSIM-SV-PARSE-146");
            }
            // `obj.randomize() with {...};` discards the result of a call
            // with inline constraints (IEEE 1800-2017 18.7); a method of a
            // call's result, `process::self().srandom(7);`, is a method
            // call statement (8.4).
            if ((keyword("with")
                    && (statement.task_name == "randomize"
                        || statement.task_name.ends_with(".randomize")))
                || (at(TokenKind::Dot) && at(TokenKind::Identifier, 1))) {
                index_ = task_start_index;
                Statement call;
                call.kind = StatementKind::ContainerMethod;
                call.value = parse_expression();
                expect(TokenKind::Semicolon, "';' after method call",
                    "FSIM-SV-PARSE-147");
                call.span = span_from(start, previous());
                return call;
            }
            expect(TokenKind::Semicolon, "';' after task call", "FSIM-SV-PARSE-147");
            statement.span = span_from(start, previous());
            return statement;
        }
    }

    const auto potential_complex_call = [&]() {
        // Parentheses inside an index (`a[(i)] <= #1 v`) are not a call.
        bool saw_call { };
        std::size_t parenthesis_depth { };
        std::size_t square_depth { };
        std::size_t brace_depth { };
        for (std::size_t lookahead = 1U;
            !at(TokenKind::EndOfFile, lookahead);
            ++lookahead) {
            const auto kind = current(lookahead).kind;
            if (parenthesis_depth == 0U && square_depth == 0U
                && brace_depth == 0U) {
                if (kind == TokenKind::Semicolon) {
                    return saw_call;
                }
                if (kind == TokenKind::LessEqual
                    || is_blocking_assignment_operator(kind)) {
                    return false;
                }
                if (kind == TokenKind::LeftParen) {
                    saw_call = true;
                }
            }
            switch (kind) {
            case TokenKind::LeftParen:
                ++parenthesis_depth;
                break;
            case TokenKind::RightParen:
                if (parenthesis_depth != 0U) {
                    --parenthesis_depth;
                }
                break;
            case TokenKind::LeftBracket:
                ++square_depth;
                break;
            case TokenKind::RightBracket:
                if (square_depth != 0U) {
                    --square_depth;
                }
                break;
            case TokenKind::LeftBrace:
                ++brace_depth;
                break;
            case TokenKind::RightBrace:
                if (brace_depth != 0U) {
                    --brace_depth;
                }
                break;
            default:
                break;
            }
        }
        return false;
    }();
    if ((at(TokenKind::Identifier)
            || keyword("this") || keyword("super"))
        && potential_complex_call) {
        const auto before = position();
        const auto start = current();
        auto call = parse_expression();
        if (call.kind == ExpressionKind::Call
            && match(TokenKind::Semicolon)) {
            Statement statement;
            statement.kind = StatementKind::ContainerMethod;
            statement.value = std::move(call);
            statement.span = span_from(start, previous());
            return statement;
        }
        rewind(before);
    }

    if (at(TokenKind::Identifier)
        || at(TokenKind::PlusPlus)
        || at(TokenKind::MinusMinus)
        || at(TokenKind::Apostrophe)
        || at(TokenKind::LeftBrace)) {
        const auto before = position();
        const auto start = current();
        std::optional<Token> prefix_update;
        if (match(TokenKind::PlusPlus)
            || match(TokenKind::MinusMinus)) {
            prefix_update = previous();
            require_sv2005(
                "an increment or decrement statement", *prefix_update);
        }
        // A concatenation target is a primary; parsing a whole expression
        // would read `{a, b} <= v` as a comparison.
        Expression target = at(TokenKind::LeftBrace)
            ? parse_primary()
            : at(TokenKind::Apostrophe)
            ? parse_expression()
            : parse_lvalue();
        if (target.kind == ExpressionKind::Call
            && (target.marker == support::ExpressionMarker::stream_left
                || target.marker == support::ExpressionMarker::stream_right)) {
            // Streaming concatenation as an assignment target unpacks the
            // source (IEEE 1800-2005 8.17; IEEE 1800-2017 11.4.14.3).
            require_sv2005(
                "a streaming concatenation assignment target", start);
        } else if (target.kind == ExpressionKind::Aggregate
            && target.text == "sv-pattern") {
            (void)require_standard(
                "an assignment-pattern target",
                StandardRevision::SystemVerilog2023,
                start,
                "FSIM-SV-PARSE-370");
        }
        AssignmentKind assignment_kind { AssignmentKind::Blocking };
        std::optional<std::string> update_operation;
        bool unit_update = prefix_update.has_value();
        ProceduralUpdateKind update_kind {
            ProceduralUpdateKind::None
        };
        if (prefix_update) {
            update_operation = prefix_update->kind == TokenKind::PlusPlus ? "+" : "-";
            update_kind = ProceduralUpdateKind::Prefix;
        } else if (match(TokenKind::PlusPlus)
            || match(TokenKind::MinusMinus)) {
            require_sv2005(
                "an increment or decrement statement", previous());
            update_operation = previous().kind == TokenKind::PlusPlus ? "+" : "-";
            unit_update = true;
            update_kind = ProceduralUpdateKind::Postfix;
        } else if (match(TokenKind::LessEqual)) {
            assignment_kind = AssignmentKind::NonBlocking;
            // A clocking drive with a cycle delay `cb.v <= ##n e` drives
            // at the n-th later clocking event without blocking the
            // process (IEEE 1800-2017 14.16).
            if (language_ == Language::SystemVerilog2017
                && at(TokenKind::Hash) && at(TokenKind::Hash, 1)) {
                const std::vector<Token> target_tokens(
                    tokens_.begin() + static_cast<std::ptrdiff_t>(before),
                    tokens_.begin() + static_cast<std::ptrdiff_t>(
                        position() - 1U));
                advance();
                advance();
                std::vector<Token> cycle_tokens;
                if (at(TokenKind::LeftParen)) {
                    std::size_t depth { };
                    do {
                        if (at(TokenKind::LeftParen)) {
                            ++depth;
                        } else if (at(TokenKind::RightParen)) {
                            --depth;
                        }
                        cycle_tokens.push_back(advance());
                    } while (depth != 0U && !at_end());
                } else {
                    cycle_tokens.push_back(advance());
                }
                std::vector<Token> value_tokens;
                while (!at_end() && !at(TokenKind::Semicolon)) {
                    value_tokens.push_back(advance());
                }
                expect(TokenKind::Semicolon, "';' after assignment",
                    "FSIM-SV-PARSE-022");
                // The clocking block is the drive target's prefix up to its
                // last member selection, which may select an element of an
                // interface or virtual interface array (`vifs[0].cb.w`,
                // IEEE 1800-2023 14.16).
                std::vector<Token> clocking_tokens;
                if (!target_tokens.empty()
                    && target_tokens.front().kind != TokenKind::LeftBrace) {
                    std::size_t depth { };
                    std::size_t last_member { target_tokens.size() };
                    bool simple_path = true;
                    for (std::size_t index { }; index < target_tokens.size();
                        ++index) {
                        const auto kind = target_tokens[index].kind;
                        if (kind == TokenKind::LeftBracket) {
                            ++depth;
                        } else if (kind == TokenKind::RightBracket) {
                            if (depth == 0U) {
                                simple_path = false;
                                break;
                            }
                            --depth;
                        } else if (depth == 0U) {
                            if (kind == TokenKind::Dot) {
                                last_member = index;
                            } else if (kind != TokenKind::Identifier) {
                                simple_path = false;
                                break;
                            }
                        }
                    }
                    if (simple_path && depth == 0U
                        && last_member < target_tokens.size()) {
                        clocking_tokens.assign(target_tokens.begin(),
                            target_tokens.begin()
                                + static_cast<std::ptrdiff_t>(last_member));
                    }
                }
                if (clocking_tokens.empty()) {
                    // A concatenation of clockvars names the first one's
                    // block; a bare name keeps its own spelling.
                    std::string clocking;
                    for (const auto& token : target_tokens) {
                        if (token.kind == TokenKind::LeftBrace) {
                            continue;
                        }
                        if (token.kind != TokenKind::Identifier
                            && token.kind != TokenKind::Dot) {
                            break;
                        }
                        clocking += token.text;
                    }
                    if (const auto dot = clocking.rfind('.');
                        dot != std::string::npos) {
                        clocking.resize(dot);
                    }
                    if (!clocking.empty()) {
                        clocking_tokens
                            = synthetic_tokens(clocking, start.span);
                    }
                }
                const bool immediate = cycle_tokens.size() == 1U
                    && cycle_tokens.front().text == "0";
                std::vector<Token> out;
                const auto emit = [&](const std::string_view text) {
                    auto tokens = synthetic_tokens(text, start.span);
                    out.insert(out.end(), tokens.begin(), tokens.end());
                };
                const auto append = [&](const std::vector<Token>& tokens) {
                    out.insert(out.end(), tokens.begin(), tokens.end());
                };
                if (immediate || clocking_tokens.empty()) {
                    emit("begin");
                } else {
                    emit("begin fork begin repeat (");
                    append(cycle_tokens);
                    emit(") @(");
                    append(clocking_tokens);
                    emit(");");
                }
                append(target_tokens);
                emit("<=");
                append(value_tokens);
                emit(";");
                emit(immediate || clocking_tokens.empty()
                        ? "end" : "end join_none end");
                auto generated = parse_generated_statement(
                    std::move(out), span_from(start, previous()));
                // The drive's fork is a pending update, not a subprocess
                // (IEEE 1800-2017 9.6.1, 9.6.3).
                if (generated && !immediate && !clocking_tokens.empty()) {
                    for (auto& item : generated->statements) {
                        if (item.kind == StatementKind::Fork) {
                            item.fork_detached = true;
                        }
                    }
                }
                return generated;
            }
        } else if (match(TokenKind::Assign)) {
            assignment_kind = AssignmentKind::Blocking;
        } else {
            const auto compound_text
                = compound_assignment_operator(current().kind);
            const auto compound_operation = compound_text.empty()
                ? std::optional<std::string_view> { }
                : std::optional { compound_text };
            if (compound_operation) {
                require_sv2005("a compound assignment", current());
                update_operation = *compound_operation;
                update_kind = ProceduralUpdateKind::Compound;
                advance();
            } else {
                rewind(before);
                const auto unsupported = advance();
                error(unsupported, "FSIM-SV-UNSUPPORTED-008",
                    "unsupported procedural statement starting with '" + unsupported.text + "'");
                skip_to_semicolon();
                return std::nullopt;
            }
        }
        if (update_operation
            && language_ == Language::Verilog2005) {
            error(
                start,
                "FSIM-VERILOG-SEM-005",
                "compound assignments and standalone increment/decrement "
                "require SystemVerilog");
        }

        std::optional<Delay> delay;
        std::vector<Sensitivity> assignment_sensitivities;
        Expression assignment_repeat_count;
        bool assignment_repeat = false;
        ProceduralAssignmentControl assignment_control {
            ProceduralAssignmentControl::None
        };
        if (!unit_update) {
            if (match_keyword("repeat")) {
                assignment_repeat = true;
                expect(
                    TokenKind::LeftParen,
                    "'(' after repeated assignment control",
                    "FSIM-SV-PARSE-203");
                assignment_repeat_count = parse_expression();
                expect(
                    TokenKind::RightParen,
                    "')' after repeated assignment count",
                    "FSIM-SV-PARSE-204");
                expect(
                    TokenKind::At,
                    "'@' after repeated assignment count",
                    "FSIM-SV-PARSE-205");
                assignment_control = ProceduralAssignmentControl::Event;
                assignment_sensitivities = parse_sensitivity();
            } else if (match(TokenKind::Hash)) {
                assignment_control = ProceduralAssignmentControl::Delay;
                delay = parse_verilog_delay(previous());
            } else if (match(TokenKind::At)) {
                assignment_control = ProceduralAssignmentControl::Event;
                assignment_sensitivities = parse_sensitivity();
            }
            while (at(TokenKind::Hash) || at(TokenKind::At)) {
                const auto duplicate = advance();
                error(
                    duplicate,
                    "FSIM-SV-SEM-054",
                    "a procedural assignment accepts only one delay or event "
                    "control");
                if (duplicate.kind == TokenKind::Hash) {
                    (void)parse_verilog_delay(duplicate);
                } else {
                    (void)parse_sensitivity();
                }
            }
        }
        Expression value;
        bool recovered_through_semicolon = false;
        if (unit_update) {
            value = Expression {
                ExpressionKind::Binary,
                *update_operation,
                { target,
                    Expression {
                        ExpressionKind::IntegerLiteral,
                        "1",
                        { },
                        previous().span } },
                cover(target.span, previous().span)
            };
        } else {
            value = parse_expression();
            if (update_operation) {
                const auto value_span = value.span;
                value = Expression {
                    ExpressionKind::Binary,
                    *update_operation,
                    { target, std::move(value) },
                    cover(target.span, value_span)
                };
            }
        }
        if (!recovered_through_semicolon) {
            expect(TokenKind::Semicolon, "';' after assignment",
                "FSIM-SV-PARSE-022");
        }
        Statement statement;
        statement.kind = StatementKind::Assignment;
        statement.assignment_kind = assignment_kind;
        statement.target = std::move(target);
        statement.value = std::move(value);
        statement.delay = std::move(delay);
        statement.sensitivities = std::move(assignment_sensitivities);
        statement.procedural_assignment_control = assignment_control;
        statement.procedural_assignment_repeat = assignment_repeat;
        statement.loop_limit = std::move(assignment_repeat_count);
        statement.procedural_update_kind = update_kind;
        statement.procedural_update_operator = update_operation.value_or(std::string { });
        statement.span = span_from(start, previous());
        return statement;
    }

    const auto unexpected = advance();
    error(unexpected, "FSIM-SV-UNSUPPORTED-009",
        "unsupported statement starting with '" + unexpected.text + "'");
    skip_to_semicolon();
    return std::nullopt;
}

std::optional<VerilogParser::DecimalRatio> VerilogParser::decimal_ratio(
    const std::string_view spelling)
{
    std::string compact;
    compact.reserve(spelling.size());
    for (const char character : spelling) {
        if (character != '_') {
            compact.push_back(character);
        }
    }
    const auto exponent_position = compact.find_first_of("eE");
    if (exponent_position != std::string::npos
        && compact.find_first_of("eE", exponent_position + 1)
            != std::string::npos) {
        return std::nullopt;
    }
    const auto mantissa = std::string_view { compact }.substr(0, exponent_position);
    std::int64_t exponent { };
    if (exponent_position != std::string::npos) {
        auto exponent_text = std::string_view { compact }.substr(exponent_position + 1);
        bool negative = false;
        if (!exponent_text.empty()
            && (exponent_text.front() == '+'
                || exponent_text.front() == '-')) {
            negative = exponent_text.front() == '-';
            exponent_text.remove_prefix(1);
        }
        const auto parsed_exponent = decimal_i64(exponent_text, negative);
        if (!parsed_exponent) {
            return std::nullopt;
        }
        exponent = *parsed_exponent;
    }

    std::string digits;
    digits.reserve(mantissa.size());
    bool saw_decimal = false;
    std::size_t fractional_digits { };
    for (const char character : mantissa) {
        if (character == '.') {
            if (saw_decimal) {
                return std::nullopt;
            }
            saw_decimal = true;
            continue;
        }
        if (character < '0' || character > '9') {
            return std::nullopt;
        }
        digits.push_back(character);
        if (saw_decimal) {
            ++fractional_digits;
        }
    }
    if (digits.empty()) {
        return std::nullopt;
    }
    auto numerator = decimal_u64(digits);
    if (!numerator) {
        return std::nullopt;
    }
    if (*numerator == 0) {
        return DecimalRatio { };
    }
    if (fractional_digits
        > static_cast<std::size_t>(
            std::numeric_limits<std::int64_t>::max())) {
        return std::nullopt;
    }
    auto scale = static_cast<std::int64_t>(fractional_digits);
    if ((exponent > 0
            && scale < std::numeric_limits<std::int64_t>::min() + exponent)
        || (exponent < 0
            && scale > std::numeric_limits<std::int64_t>::max() + exponent)) {
        return std::nullopt;
    }
    scale -= exponent;
    while (scale > 0 && *numerator % 10 == 0) {
        *numerator /= 10;
        --scale;
    }
    std::uint64_t denominator = 1;
    while (scale > 0) {
        if (denominator
            > std::numeric_limits<std::uint64_t>::max() / 10) {
            return std::nullopt;
        }
        denominator *= 10;
        --scale;
    }
    while (scale < 0) {
        if (*numerator
            > std::numeric_limits<std::uint64_t>::max() / 10) {
            return std::nullopt;
        }
        *numerator *= 10;
        ++scale;
    }
    const auto divisor = std::gcd(*numerator, denominator);
    return DecimalRatio {
        *numerator / divisor,
        denominator / divisor
    };
}

} // namespace fsim::frontend
