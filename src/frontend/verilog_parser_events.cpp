// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/token.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fsim::frontend {

std::vector<Sensitivity> VerilogParser::parse_sensitivity() {
  event_guard_.reset();
  // `event_expression iff expression` (IEEE 1800-2023 9.4.2.3): the guard
  // belongs to the one event it follows.
  const auto parse_guard = [&]() -> std::optional<Expression> {
    if (language_ == Language::SystemVerilog2017 && match_keyword("iff")) {
      return parse_expression();
    }
    return std::nullopt;
  };
  std::vector<Sensitivity> sensitivities;
  if (match(TokenKind::Star)) {
    (void)require_standard(
        "an implicit event expression '@*'",
        StandardRevision::Verilog2001,
        previous(),
        "FSIM-SV-PARSE-347");
    sensitivities.push_back(
        Sensitivity{EdgeKind::Any, "*", previous().span, {}});
    return sensitivities;
  }
  if (at(TokenKind::Identifier) && !at(TokenKind::LeftParen, 1)) {
    const auto source_order = systemverilog_source_order();
    const auto signal = advance();
    std::string signal_name = signal.text;
    // Its components, so analysis records a hierarchical name
    // (`@top.e`, IEEE 1800-2023 9.4.2, 23.6; gate BE H6).
    support::RareVector<NameComponent> components;
    components.push_back({signal.text, false});
    while (match(TokenKind::Dot)) {
      const auto component
          = expect_identifier("selected sensitivity signal");
      signal_name += '.';
      signal_name += component.text;
      components.push_back({component.text, false});
    }
    if (signal_name.find('.') == std::string::npos) {
      // An event control may name a sequence (`@seq`), resolved later.
      const auto saved_context = std::exchange(implicit_net_context_, true);
      note_implicit_net_reference(signal);
      implicit_net_context_ = saved_context;
    }
    Sensitivity sensitivity{
        EdgeKind::Any, std::move(signal_name), signal.span, {}, source_order};
    if (components.size() > 1U) {
      sensitivity.signal_components = std::move(components);
    }
    sensitivities.push_back(std::move(sensitivity));
    return sensitivities;
  }
  expect(TokenKind::LeftParen, "'(' after '@'", "FSIM-SV-PARSE-014");
  if (match(TokenKind::Star)) {
    (void)require_standard(
        "an implicit event expression '@(*)'",
        StandardRevision::Verilog2001,
        previous(),
        "FSIM-SV-PARSE-347");
    sensitivities.push_back(
        Sensitivity{EdgeKind::Any, "*", previous().span, {}});
    expect(TokenKind::RightParen, "')' after '@*'",
           "FSIM-SV-PARSE-015");
    return sensitivities;
  }
  // `( event_expression )` (IEEE 1800-2023 A.6.5): a parenthesized
  // operand is an event expression, not an expression, when it starts
  // with an edge or holds a top-level `or`, `,` or `iff`.
  const auto parenthesized_event = [&](std::size_t lookahead) {
    if (!at(TokenKind::LeftParen, lookahead)) {
      return false;
    }
    std::size_t depth { };
    for (auto index = lookahead + 1U;; ++index) {
      const auto& token = current(index);
      if (token.kind == TokenKind::EndOfFile) {
        return false;
      }
      if (depth == 0U && index == lookahead + 1U
          && (keyword("posedge", index) || keyword("negedge", index)
              || keyword("edge", index))) {
        return true;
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
          return false;
        }
        --depth;
        continue;
      }
      if (depth == 0U
          && (token.kind == TokenKind::Comma || keyword("or", index)
              || keyword("iff", index))) {
        return true;
      }
    }
  };
  std::size_t terms { };
  std::size_t nesting { };
  while (!at_end() && !at(TokenKind::RightParen)) {
    while (parenthesized_event(0U)) {
      advance();
      ++nesting;
    }
    EdgeKind edge = EdgeKind::Any;
    // `edge e` is `posedge e or negedge e` (IEEE 1800-2017 9.4.2).
    bool both_edges = false;
    if (match_keyword("posedge")) {
      edge = EdgeKind::Positive;
    } else if (match_keyword("negedge")) {
      edge = EdgeKind::Negative;
    } else if (language_ == Language::SystemVerilog2017
        && match_keyword("edge")) {
      edge = EdgeKind::Positive;
      both_edges = true;
    }
    // `@(s(actuals))` waits for an end point of a sequence instance (IEEE
    // 1800-2023 9.4.2.4); its actuals may be event expressions or
    // sequences (16.8), which no function call takes. Keep the instance's
    // tokens for the end-point resolution; a term whose actuals are not
    // expressions is a sequence instance, the others parse as calls first.
    if (const auto order = systemverilog_source_order();
        order != 0U && edge == EdgeKind::Any
        && at(TokenKind::Identifier) && at(TokenKind::LeftParen, 1)) {
      std::size_t depth { };
      std::size_t close { 1U };
      bool sequence_only { };
      for (;; ++close) {
        const auto& token = current(close);
        if (token.kind == TokenKind::EndOfFile) {
          break;
        }
        if (token.kind == TokenKind::LeftParen) {
          ++depth;
        } else if (token.kind == TokenKind::RightParen && --depth == 0U) {
          break;
        } else if (keyword("posedge", close) || keyword("negedge", close)
            || keyword("edge", close) || keyword("iff", close)
            || keyword("or", close) || keyword("and", close)
            || keyword("intersect", close) || keyword("within", close)
            || keyword("throughout", close) || keyword("first_match", close)
            || token.kind == TokenKind::Hash) {
          sequence_only = true;
        }
      }
      if (current(close).kind == TokenKind::RightParen) {
        std::vector<Token> instance;
        for (std::size_t index = 0; index <= close; ++index) {
          instance.push_back(current(index));
        }
        if (sequence_only) {
          Sensitivity sensitivity;
          sensitivity.span = instance.front().span;
          sensitivity.span.end = instance.back().span.end;
          sensitivity.signal = instance.front().text;
          sensitivity.systemverilog_source_order = order;
          for (std::size_t index = 0; index <= close; ++index) {
            advance();
          }
          sensitivity.guard = parse_guard();
          ++terms;
          sva_event_instances_[order] = { std::move(instance), true };
          sensitivities.push_back(std::move(sensitivity));
          while (nesting > 0U && match(TokenKind::RightParen)) {
            --nesting;
          }
          if (match(TokenKind::Comma) || match_keyword("or")) {
            continue;
          }
          break;
        }
        sva_event_instances_[order] = { std::move(instance), false };
      }
    }
    auto expression = parse_expression();
    auto guard = parse_guard();
    ++terms;
    if (both_edges) {
      Sensitivity rising;
      rising.edge = EdgeKind::Positive;
      rising.span = expression.span;
      rising.systemverilog_source_order
          = expression.systemverilog_source_order;
      rising.guard = guard;
      Sensitivity falling = rising;
      falling.edge = EdgeKind::Negative;
      if (expression.kind == ExpressionKind::Identifier) {
        rising.signal = expression.text;
        falling.signal = expression.text;
        rising.signal_components = expression.name_components;
        falling.signal_components = expression.name_components;
      } else {
        rising.expression = expression;
        falling.expression = std::move(expression);
      }
      sensitivities.push_back(std::move(rising));
      sensitivities.push_back(std::move(falling));
      while (nesting > 0U && match(TokenKind::RightParen)) {
        --nesting;
      }
      if (match(TokenKind::Comma) || match_keyword("or")) {
        continue;
      }
      break;
    }
    Sensitivity sensitivity;
    sensitivity.edge = edge;
    sensitivity.span = expression.span;
    sensitivity.systemverilog_source_order
        = expression.systemverilog_source_order;
    sensitivity.guard = std::move(guard);
    if (expression.kind == ExpressionKind::Identifier) {
      sensitivity.signal = expression.text;
      sensitivity.signal_components = expression.name_components;
      // A package-scoped event is not an implicit module net. Keep escaped
      // identifiers opaque even if their spelling contains a double colon.
      const bool has_package_scope =
          sensitivity.signal.find("::") != std::string::npos
          && (sensitivity.signal.empty()
              || sensitivity.signal.front() != '\\');
      if (sensitivity.signal.find('.') == std::string::npos
          && !has_package_scope) {
        const auto saved_context = std::exchange(implicit_net_context_, true);
        note_implicit_net_reference(Token{
            TokenKind::Identifier,
            sensitivity.signal,
            sensitivity.span,
            {}});
        implicit_net_context_ = saved_context;
      }
    } else {
      sensitivity.expression = std::move(expression);
    }
    sensitivities.push_back(std::move(sensitivity));
    while (nesting > 0U && match(TokenKind::RightParen)) {
      --nesting;
    }
    if (match(TokenKind::Comma) || match_keyword("or")) {
      continue;
    }
    break;
  }
  for (; nesting > 0U; --nesting) {
    expect(TokenKind::RightParen, "')' after a parenthesized event expression",
           "FSIM-SV-PARSE-016");
  }
  expect(TokenKind::RightParen, "')' after sensitivity list",
         "FSIM-SV-PARSE-016");
  // A control of one event keeps its guard on the statement or process
  // (`@(e iff g) S` waits for an e at which g holds); with several events,
  // each event carries its own guard and the wake tests the one that fired
  // (the lowerer's general event wait, IEEE 1800-2023 9.4.2.3).
  if (terms == 1U && !sensitivities.empty() && sensitivities.front().guard) {
    event_guard_ = sensitivities.front().guard;
    for (auto& each : sensitivities) {
      each.guard.reset();
    }
  }
  if (sensitivities.empty()) {
    error(
        previous(), "FSIM-SV-PARSE-136",
        "an event control requires at least one event expression");
  }
  return sensitivities;
}

SystemVerilogClockingSkew VerilogParser::parse_clocking_skew() {
  const auto start = current();
  SystemVerilogClockingSkew skew;
  if (match_keyword("posedge")) {
    skew.edge = EdgeKind::Positive;
  } else if (match_keyword("negedge")) {
    skew.edge = EdgeKind::Negative;
  }
  if (match(TokenKind::Hash)) {
    const auto hash = previous();
    if (at(TokenKind::Number)
        && current().text == "1"
        && at(TokenKind::Identifier, 1)
        && current(1).text == "step") {
      advance();
      advance();
      skew.one_step = true;
    } else {
      skew.delay = parse_verilog_delay(hash);
    }
  }
  skew.span = span_from(start, previous());
  return skew;
}

void VerilogParser::parse_default_clocking(
    DesignUnit& unit,
    const Token& start) {
  // `default clocking [name] @(event); ... endclocking` declares the
  // default clocking block in place (IEEE 1800-2017 14.12).
  if (at(TokenKind::At)
      || (at(TokenKind::Identifier) && at(TokenKind::At, 1))) {
    const bool unnamed = at(TokenKind::At);
    const auto blocks = unit.systemverilog_clocking_blocks.size();
    parse_clocking_block(unit, start, unnamed);
    if (unit.systemverilog_clocking_blocks.size() == blocks) {
      return;
    }
    auto& block = unit.systemverilog_clocking_blocks.back();
    // The unnamed form reuses the global parse path only to omit the name.
    block.global = false;
    if (unnamed) {
      block.name = "$default_clock";
    }
    if (unit.systemverilog_default_clocking_block) {
      error(
          start,
          "FSIM-SV-SEM-185",
          "a design unit can declare only one default clocking block");
      return;
    }
    unit.systemverilog_default_clocking_block = block.name;
    unit.systemverilog_default_clocking_span = span_from(start, previous());
    return;
  }
  const auto name =
      expect_identifier("default clocking block name");
  expect(
      TokenKind::Semicolon,
      "';' after a default clocking declaration",
      "FSIM-SV-PARSE-288");
  if (unit.systemverilog_default_clocking_block) {
    error(
        start,
        "FSIM-SV-SEM-185",
        "a design unit can declare only one default clocking block");
    return;
  }
  if (!std::ranges::any_of(
          unit.systemverilog_clocking_blocks,
          [&](const SystemVerilogClockingBlock& block) {
            return block.name == name.text;
          })) {
    error(
        name,
        "FSIM-SV-SEM-186",
        "default clocking block '" + name.text
            + "' has not been declared");
    return;
  }
  unit.systemverilog_default_clocking_block = name.text;
  unit.systemverilog_default_clocking_span =
      span_from(start, previous());
}

void VerilogParser::parse_default_disable(
    std::vector<Token>& condition,
    const Token& start)
{
  advance();
  expect_keyword("iff", false, "FSIM-SV-PARSE-288");
  std::vector<Token> tokens;
  int depth {};
  while (!at(TokenKind::EndOfFile)
      && !(depth == 0 && at(TokenKind::Semicolon))) {
    const auto kind = current().kind;
    if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket
        || kind == TokenKind::LeftBrace) {
      ++depth;
    } else if (kind == TokenKind::RightParen
        || kind == TokenKind::RightBracket
        || kind == TokenKind::RightBrace) {
      --depth;
    }
    tokens.push_back(advance());
  }
  expect(
      TokenKind::Semicolon,
      "';' after a default disable iff declaration",
      "FSIM-SV-PARSE-288");
  if (tokens.empty()) {
    error(start, "FSIM-SV-PARSE-288",
        "default disable iff requires a condition");
    return;
  }
  check_explicitly_clocked_samples(tokens, true);
  if (!condition.empty()) {
    error(
        start,
        "FSIM-SV-SEM-423",
        "a scope can declare only one default disable iff");
    return;
  }
  condition = std::move(tokens);
}

void VerilogParser::parse_clocking_block(
    DesignUnit& unit,
    const Token& start,
    const bool global,
    GenerateBody* const generated_body) {
  auto& blocks = generated_body != nullptr
      ? generated_body->systemverilog_clocking_blocks
      : unit.systemverilog_clocking_blocks;
  // A global clocking block may be unnamed (IEEE 1800-2017 14.14).
  const bool unnamed = global && at(TokenKind::At);
  auto name = unnamed ? start : expect_identifier("clocking block name");
  if (unnamed) {
    name.text = "$global_clock";
  }
  SystemVerilogClockingBlock block;
  block.name = name.text;
  block.global = global;
  expect(
      TokenKind::At,
      "'@' before a clocking event",
      "FSIM-SV-PARSE-283");
  const auto event_begin = index_;
  block.event = parse_sensitivity();
  block.event_tokens.assign(
      tokens_.begin() + static_cast<std::ptrdiff_t>(event_begin),
      tokens_.begin() + static_cast<std::ptrdiff_t>(index_));
  // `@(e iff g)`: the clocking event occurs at the occurrences of e at which
  // g holds (IEEE 1800-2023 14.3, 9.4.2.3). A hidden variable toggles at
  // each such occurrence, `always @(e) if ((|g) === 1'b1) tick = !tick;`,
  // and the block's event is a change of it.
  if (auto guard = std::exchange(event_guard_, std::nullopt)) {
    const auto tick_name = "$clocking$" + block.name + "$tick";
    const auto guard_span = guard->span;
    Type tick_type;
    tick_type.domain = ValueDomain::Bit2;
    set_systemverilog_builtin_type(tick_type, support::SystemVerilogBuiltinType::bit);
    auto& signals = generated_body != nullptr
        ? generated_body->signals
        : unit.signals;
    signals.push_back(SignalDeclaration{
        tick_name, std::move(tick_type), PortDirection::Unknown, false,
        guard_span});
    const Expression tick{
        ExpressionKind::Identifier, tick_name, {}, guard_span};
    Statement toggle;
    toggle.kind = StatementKind::Assignment;
    toggle.assignment_kind = AssignmentKind::Blocking;
    toggle.target = tick;
    toggle.value = Expression{ExpressionKind::Unary, "!", {tick}, guard_span};
    toggle.span = guard_span;
    Statement qualified;
    qualified.kind = StatementKind::If;
    qualified.condition = Expression{ExpressionKind::Binary, "===",
        {Expression{ExpressionKind::Unary, "|", {std::move(*guard)},
             guard_span},
            Expression{ExpressionKind::LogicLiteral, "1'b1", {},
                guard_span}},
        guard_span};
    qualified.statements.push_back(std::move(toggle));
    qualified.span = guard_span;
    Process process;
    process.kind = ProcessKind::VerilogAlways;
    process.name = tick_name;
    process.sensitivities = std::move(block.event);
    process.statements.push_back(std::move(qualified));
    process.span = guard_span;
    auto& processes = generated_body != nullptr
        ? generated_body->processes
        : unit.processes;
    processes.push_back(std::move(process));
    Sensitivity qualified_event{EdgeKind::Any, tick_name, guard_span, {}};
    qualified_event.systemverilog_source_order = systemverilog_source_order();
    block.event = {std::move(qualified_event)};
  }
  expect(
      TokenKind::Semicolon,
      "';' after a clocking event",
      "FSIM-SV-PARSE-284");

  while (!at_end() && !keyword("endclocking")) {
    if (match_keyword("default")) {
      const auto default_start = previous();
      bool parsed_skew = false;
      while (keyword("input") || keyword("output")) {
        const auto direction = parse_direction();
        parsed_skew = true;
        if (!(keyword("posedge") || keyword("negedge")
              || at(TokenKind::Hash))) {
          error(
              current(),
              "FSIM-SV-SEM-181",
              "a default clocking direction requires an edge or delay skew");
          break;
        }
        auto skew = parse_clocking_skew();
        auto& destination =
            direction == PortDirection::Input
            ? block.default_input_skew
            : block.default_output_skew;
        if (destination) {
          error(
              default_start,
              "FSIM-SV-SEM-182",
              "a clocking block repeats its default "
                  + std::string{
                      direction == PortDirection::Input
                      ? "input" : "output"}
                  + " skew");
        } else {
          destination = std::move(skew);
        }
      }
      if (!parsed_skew) {
        error(
            default_start,
            "FSIM-SV-SEM-181",
            "a default clocking declaration requires an input "
            "or output skew");
      }
      expect(
          TokenKind::Semicolon,
          "';' after default clocking skews",
          "FSIM-SV-PARSE-287");
      continue;
    }
    // A sequence or property declared in a clocking block (IEEE 1800-2017
    // 14.3) is declared for the enclosing unit.
    if (at(TokenKind::Identifier)
        && (current().text == "sequence" || current().text == "property")) {
      const auto declaration_start = advance();
      auto declaration = parse_assertion_declaration(declaration_start,
          declaration_start.text == "sequence"
              ? SystemVerilogAssertionDeclarationKind::Sequence
              : SystemVerilogAssertionDeclarationKind::Property);
      if (std::ranges::any_of(unit.systemverilog_assertion_declarations,
              [&](const SystemVerilogAssertionDeclaration& existing) {
                return !declaration.name.empty()
                    && existing.name == declaration.name;
              })) {
        error(
            declaration_start,
            "FSIM-SV-SEM-192",
            "duplicate assertion declaration '" + declaration.name + "'");
      } else {
        unit.systemverilog_assertion_declarations.push_back(
            std::move(declaration));
      }
      continue;
    }
    if (!is_direction_keyword()) {
      const auto invalid = advance();
      error(
          invalid,
          "FSIM-SV-SEM-176",
          "a clocking signal declaration requires an input, output, "
          "or inout direction");
      skip_to_semicolon();
      continue;
    }
    auto direction = parse_direction();
    std::optional<SystemVerilogClockingSkew> skew;
    if (keyword("posedge") || keyword("negedge")
        || at(TokenKind::Hash)) {
      skew = parse_clocking_skew();
      if (direction == PortDirection::Inout) {
        error(
            previous(),
            "FSIM-SV-SEM-183",
            "an inout clocking signal cannot specify a skew");
      }
    }
    // `input [skew] output [skew]` declares an inout clockvar with its own
    // input and output skews (IEEE 1800-2017 14.3).
    std::optional<SystemVerilogClockingSkew> output_skew;
    if (direction == PortDirection::Input && match_keyword("output")) {
      direction = PortDirection::Inout;
      if (keyword("posedge") || keyword("negedge")
          || at(TokenKind::Hash)) {
        output_skew = parse_clocking_skew();
      }
    }
    do {
      const auto signal = expect_identifier("clocking signal name");
      SystemVerilogClockingSignal declaration;
      declaration.name = signal.text;
      declaration.direction = direction;
      declaration.skew = skew;
      declaration.output_skew = output_skew;
      if (match(TokenKind::Assign)) {
        const auto expression_begin = index_;
        declaration.expression = parse_expression();
        // A clockvar names an expression (14.3): an input samples it and an
        // output drives it as an lvalue. A hidden variable of the
        // expression's type stands for it, continuously assigned from the
        // expression or to the lvalue.
        if (declaration.expression->kind != ExpressionKind::Identifier
            && direction != PortDirection::Inout
            && generated_body != nullptr) {
          error(
              signal,
              "FSIM-SV-UNSUPPORTED-021",
              "a clockvar expression in a generated clocking block is "
              "unsupported");
        } else if (declaration.expression->kind != ExpressionKind::Identifier
            && direction != PortDirection::Inout) {
          const std::vector<Token> expression_tokens(
              tokens_.begin() + static_cast<std::ptrdiff_t>(expression_begin),
              tokens_.begin() + static_cast<std::ptrdiff_t>(index_));
          const auto hidden
              = "__fsim_clockvar$" + block.name + "$" + signal.text;
          const auto expression_span = declaration.expression->span;
          std::vector<Token> items = synthetic_tokens("var type(",
              expression_span);
          items.insert(items.end(), expression_tokens.begin(),
              expression_tokens.end());
          auto lexed = synthetic_tokens(") " + hidden + "; assign ",
              expression_span);
          items.insert(items.end(), lexed.begin(), lexed.end());
          if (direction == PortDirection::Input) {
            lexed = synthetic_tokens(hidden + " = ", expression_span);
            items.insert(items.end(), lexed.begin(), lexed.end());
            items.insert(items.end(), expression_tokens.begin(),
                expression_tokens.end());
            lexed = synthetic_tokens(";", expression_span);
          } else {
            items.insert(items.end(), expression_tokens.begin(),
                expression_tokens.end());
            lexed = synthetic_tokens(" = " + hidden + ";", expression_span);
          }
          items.insert(items.end(), lexed.begin(), lexed.end());
          parse_generated_items(std::move(items), expression_span, unit);
          Expression reference;
          reference.kind = ExpressionKind::Identifier;
          reference.text = hidden;
          reference.span = expression_span;
          declaration.expression = std::move(reference);
        }
      }
      declaration.span = span_from(signal, previous());

      const bool duplicate = std::ranges::any_of(
          block.signals,
          [&](const SystemVerilogClockingSignal& existing) {
            return existing.name == declaration.name;
          });
      if (duplicate) {
        error(
            signal,
            "FSIM-SV-SEM-177",
            "duplicate clocking signal declaration '"
                + signal.text + "'");
      } else {
        // A generated scope's clockvar names a signal of that scope or an
        // enclosing one; elaboration resolves it (IEEE 1800-2023 14.3).
        const bool signal_declared =
            declaration.expression.has_value()
            || generated_body != nullptr
            || std::ranges::any_of(
                unit.signals,
                [&](const SignalDeclaration& candidate) {
                  return candidate.name == signal.text;
                })
            || std::ranges::any_of(
                unit.ports,
                [&](const SignalDeclaration& candidate) {
                  return candidate.name == signal.text;
                })
            // An unpacked array is held as a variable (14.3).
            || std::ranges::any_of(
                unit.variables,
                [&](const VariableDeclaration& candidate) {
                  return candidate.name == signal.text;
                });
        if (!signal_declared) {
          error(
              signal,
              "FSIM-SV-SEM-178",
              "clocking signal '" + signal.text
                  + "' is not declared by its design unit");
        } else {
          block.signals.push_back(std::move(declaration));
        }
      }
    } while (match(TokenKind::Comma));
    expect(
        TokenKind::Semicolon,
        "';' after a clocking signal declaration",
        "FSIM-SV-PARSE-285");
  }

  expect_keyword(
      "endclocking",
      false,
      "FSIM-SV-PARSE-286");
  if (match(TokenKind::Colon)) {
    const auto end_name =
        expect_identifier("clocking block name after endclocking");
    if (end_name.text != block.name) {
      error(
          end_name,
          "FSIM-SV-SEM-179",
          "clocking block end name does not match '"
              + block.name + "'");
    }
  }
  block.span = span_from(start, previous());
  if (std::ranges::any_of(
          blocks,
          [&](const SystemVerilogClockingBlock& existing) {
            return existing.name == block.name;
          })) {
    error(
        name,
        "FSIM-SV-SEM-180",
        "duplicate clocking block declaration '"
            + block.name + "'");
  } else {
    blocks.push_back(std::move(block));
  }
}

bool VerilogParser::cycle_paths_are_safe(
    const std::vector<Statement>& statements) const {
  constexpr std::uint8_t fallthrough = 1;
  constexpr std::uint8_t safe_terminal = 2;
  constexpr std::uint8_t unsafe_cycle = 4;
  const auto analyze_paths =
      [&](const auto& self,
          const std::vector<Statement>& children) -> std::uint8_t {
    std::uint8_t result = fallthrough;
    for (const auto& child : children) {
      if ((result & fallthrough) == 0) {
        break;
      }
      std::uint8_t next = fallthrough;
      if (child.kind == StatementKind::Delay
          || child.kind == StatementKind::WaitOn
          || child.kind == StatementKind::Pause
          || child.kind == StatementKind::Finish
          || child.kind == StatementKind::Return
          || child.kind == StatementKind::Break
          // A nonblocking intra-assignment control does not suspend
          // the process (IEEE 1800-2017 9.4.5).
          || (child.kind == StatementKind::Assignment
              && child.assignment_kind != AssignmentKind::NonBlocking
              && child.procedural_assignment_control
                  != ProceduralAssignmentControl::None)) {
        next = safe_terminal;
      } else if (child.kind == StatementKind::Continue) {
        next = unsafe_cycle;
      } else if (child.kind == StatementKind::Block) {
        next = self(self, child.statements);
      } else if (child.kind == StatementKind::If) {
        next = self(self, child.statements)
            | (child.else_statements.empty()
                   ? fallthrough
                   : self(self, child.else_statements));
      } else if (child.kind == StatementKind::Case) {
        next = std::ranges::any_of(
                   child.case_alternatives,
                   [](const CaseAlternative& alternative) {
                     return alternative.is_default;
                   })
            ? std::uint8_t{0}
            : fallthrough;
        for (const auto& alternative : child.case_alternatives) {
          next |= self(self, alternative.statements);
        }
      }
      result = (result & ~fallthrough) | next;
    }
    return result;
  };
  const auto paths = analyze_paths(analyze_paths, statements);
  if ((paths & (fallthrough | unsafe_cycle)) == 0) {
    return true;
  }
  // A path that does not suspend is legal and only loops at run time when
  // taken (IEEE 1800-2017 9.2.2.1); report only a body that cannot suspend
  // at all.
  const auto may_suspend = [](const auto& self,
                              const std::vector<Statement>& children)
      -> bool {
    return std::ranges::any_of(children, [&](const Statement& child) {
      if (child.kind == StatementKind::Delay
          || child.kind == StatementKind::WaitOn
          || child.kind == StatementKind::WaitUntil
          || child.kind == StatementKind::WaitFork
          || child.kind == StatementKind::WaitOrder
          || child.kind == StatementKind::Fork
          || child.kind == StatementKind::TaskCall
          || child.kind == StatementKind::Pause
          || child.kind == StatementKind::Finish
          // A nonblocking intra-assignment control does not suspend
          // the process (IEEE 1800-2017 9.4.5).
          || (child.kind == StatementKind::Assignment
              && child.assignment_kind != AssignmentKind::NonBlocking
              && child.procedural_assignment_control
                  != ProceduralAssignmentControl::None)) {
        return true;
      }
      if (self(self, child.statements)
          || self(self, child.else_statements)) {
        return true;
      }
      return std::ranges::any_of(child.case_alternatives,
          [&](const CaseAlternative& alternative) {
            return self(self, alternative.statements);
          });
    });
  };
  return may_suspend(may_suspend, statements);
}

Statement VerilogParser::parse_forever_statement(const Token& start) {
  Statement statement;
  statement.kind = StatementKind::Loop;
  statement.loop_runtime = true;
  statement.condition = Expression{
      ExpressionKind::LogicLiteral, "1'b1", {}, start.span};
  parse_procedural_loop_body(start, statement);
  statement.span = span_from(start, previous());
  return statement;
}

}  // namespace fsim::frontend
