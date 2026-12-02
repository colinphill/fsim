// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <unordered_map>

namespace fsim::frontend {

GenerateRegion VhdlParser::parse_vhdl_conditional_generate(
  const Token& label,
  const Token& start) {
  GenerateRegion result;
  result.then_scope = vhdl_name(label.text);
  result.vhdl_label_spelling = vhdl_written_spelling(label);
  result.else_scope = result.then_scope;
  // `[alternative_label :] condition generate ... [end [alternative_label];]`
  // (IEEE 1076-2008 11.8): each branch may have its own label and end.
  const auto alternative_label = [&]() {
    if (at(TokenKind::Identifier) && at(TokenKind::Colon, 1)) {
      (void)require_vhdl_standard(
          current(),
          VhdlStandard::Vhdl2008,
          "if-generate alternative labels",
          "remove the alternative label");
      advance();
      advance();
    }
  };
  const auto parse_branch = [&](GenerateBody& body) {
    const ExternalAliasRegion external_alias_region{*this};
    const bool declarations = parse_vhdl_generate_declarations(
        body, VhdlComponentDeclarationRegion::Generate);
    if (declarations) {
      expect_keyword("begin", true, "FSIM-VHDL-PARSE-234");
    } else {
      (void)match_keyword("begin", true);
    }
    parse_vhdl_generate_branch(body);
    // A branch body may close with `end [alternative_label];`.
    if (keyword("end", 0, true) && !keyword("generate", 1, true)) {
      advance();
      if (at(TokenKind::Identifier)) {
        advance();
      }
      expect(TokenKind::Semicolon, "';' after generate alternative",
          "FSIM-VHDL-PARSE-061");
    }
  };
  alternative_label();
  result.condition = parse_expression();
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-056");
  parse_branch(result.then_body);
  // `elsif` continues as a conditional region in the else branch.
  GenerateRegion* tail = &result;
  while (match_keyword("elsif", true)) {
    (void)require_vhdl_standard(
        previous(),
        VhdlStandard::Vhdl2008,
        "if-generate alternatives",
        "use separate VHDL-93 if-generate statements");
    GenerateRegion alternative;
    alternative.then_scope = result.then_scope;
    alternative.vhdl_label_spelling = result.vhdl_label_spelling;
    alternative.else_scope = result.then_scope;
    alternative_label();
    alternative.condition = parse_expression();
    expect_keyword("generate", true, "FSIM-VHDL-PARSE-057");
    parse_branch(alternative.then_body);
    alternative.span = span_from(start, previous());
    tail->else_body.generate_regions.push_back(std::move(alternative));
    tail = &tail->else_body.generate_regions.back();
  }
  if (match_keyword("else", true)) {
    (void)require_vhdl_standard(
        previous(),
        VhdlStandard::Vhdl2008,
        "if-generate alternatives",
        "use separate VHDL-93 if-generate statements");
    alternative_label();
    expect_keyword("generate", true, "FSIM-VHDL-PARSE-057");
    parse_branch(tail->else_body);
  }
  expect_keyword("end", true, "FSIM-VHDL-PARSE-058");
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-059");
  if (at(TokenKind::Identifier)) {
    const auto end_label = advance();
    if (vhdl_name(end_label.text) != result.then_scope) {
      error(
          end_label,
          "FSIM-VHDL-PARSE-060",
          "generate end label does not match '"
              + result.then_scope + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after conditional generate",
      "FSIM-VHDL-PARSE-061");
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VhdlParser::parse_vhdl_iterative_generate(
  const Token& label,
  const Token& start) {
  GenerateRegion result;
  const ExternalAliasRegion external_alias_region{*this};
  result.kind = GenerateKind::Iterative;
  result.then_scope = vhdl_name(label.text);
  result.vhdl_label_spelling = vhdl_written_spelling(label);
  const auto variable = expect_identifier("generate loop variable");
  result.variable = vhdl_name(variable.text);
  result.vhdl_variable_spelling = vhdl_written_spelling(variable);
  expect_keyword("in", true, "FSIM-VHDL-PARSE-062");
  result.initial = parse_expression();
  if (result.initial.kind == ExpressionKind::Identifier
      && keyword("range", 0, true)) {
    advance();
    result.initial = parse_expression();
  }
  bool descending = false;
  Expression limit;
  const bool attribute_range = result.initial.kind == ExpressionKind::Call
      && (result.initial.text == "'range"
          || result.initial.text == "'reverse_range")
      && !result.initial.operands.empty();
  if ((result.initial.kind == ExpressionKind::Identifier || attribute_range)
      && keyword("generate", 0, true)) {
    // A discrete type mark or an array range attribute: every value of the
    // range is generated once, so iterate from its low to its high bound.
    const auto prefix = attribute_range ? result.initial.operands.front()
                                        : result.initial;
    const auto span = result.initial.span;
    result.initial = Expression{ExpressionKind::Call, "'low", {prefix}, span};
    limit = Expression{ExpressionKind::Call, "'high", {prefix}, span};
  } else {
    if (match_keyword("to", true)) {
      descending = false;
    } else if (match_keyword("downto", true)) {
      descending = true;
    } else {
      error(
          current(),
          "FSIM-VHDL-PARSE-063",
          "expected 'to' or 'downto' in generate iteration range");
    }
    limit = parse_expression();
  }
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-064");
  const auto expression_span = span_from(variable, previous());
  Expression loop_variable{
      ExpressionKind::Identifier,
      result.variable,
      {},
      variable.span};
  result.condition = vhdl_operator_node(
      ExpressionKind::Binary,
      descending ? support::VhdlOperator::ge : support::VhdlOperator::le,
      {loop_variable, std::move(limit)},
      expression_span);
  result.iteration = vhdl_operator_node(
      ExpressionKind::Binary,
      descending ? support::VhdlOperator::minus : support::VhdlOperator::plus,
      {
          std::move(loop_variable),
          Expression{
              ExpressionKind::IntegerLiteral,
              "1",
              {},
              expression_span}},
      expression_span);
  const bool has_declarations = parse_vhdl_generate_declarations(
      result.then_body,
      VhdlComponentDeclarationRegion::Generate);
  if (has_declarations) {
    expect_keyword("begin", true, "FSIM-VHDL-PARSE-234");
  } else {
    (void)match_keyword("begin", true);
  }
  parse_vhdl_generate_branch(result.then_body);
  expect_keyword("end", true, "FSIM-VHDL-PARSE-065");
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-066");
  if (at(TokenKind::Identifier)) {
    const auto end_label = advance();
    if (vhdl_name(end_label.text) != result.then_scope) {
      error(
          end_label,
          "FSIM-VHDL-PARSE-067",
          "generate end label does not match '"
              + result.then_scope + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after iterative generate",
      "FSIM-VHDL-PARSE-068");
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VhdlParser::parse_vhdl_selection_generate(
  const Token& label,
  const Token& start) {
  GenerateRegion result;
  result.kind = GenerateKind::Selection;
  // The statement's label names it, as for the other generate statements
  // (IEEE 1076-2008 11.8; a block configuration names it, 3.4.2).
  result.then_scope = vhdl_name(label.text);
  result.vhdl_label_spelling = vhdl_written_spelling(label);
  result.condition = parse_expression();
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-069");
  bool saw_default = false;
  while (!at_end() && !keyword("end", 0, true)) {
    GenerateAlternative alternative;
    const auto alternative_start = current();
    if (saw_default) {
      error(
          current(),
          "FSIM-VHDL-SEM-018",
          "an others case-generate alternative must be last");
    }
    // `when [alternative_label :] choices =>` (IEEE 1076-2008 11.8); the
    // `alternative_label : when` order is also accepted. Without a label
    // the alternative is named by the generate label.
    if (match_keyword("when", true)) {
      if (at(TokenKind::Identifier) && at(TokenKind::Colon, 1)) {
        const auto written_label = advance();
        alternative.scope = vhdl_name(written_label.text);
        alternative.vhdl_scope_spelling = vhdl_written_spelling(written_label);
        advance();
      } else {
        alternative.scope = vhdl_name(label.text);
        alternative.vhdl_scope_spelling = vhdl_written_spelling(label);
      }
    } else {
      if (!(at(TokenKind::Identifier)
            && at(TokenKind::Colon, 1)
            && keyword("when", 2, true))) {
        error(
            current(),
            "FSIM-VHDL-PARSE-070",
            "a case-generate alternative must start with 'when'");
      }
      const auto alternative_label =
          expect_identifier("case-generate alternative label");
      alternative.scope = vhdl_name(alternative_label.text);
      alternative.vhdl_scope_spelling =
          vhdl_written_spelling(alternative_label);
      expect(
          TokenKind::Colon,
          "':' after case-generate alternative label",
          "FSIM-VHDL-PARSE-071");
      expect_keyword("when", true, "FSIM-VHDL-PARSE-071");
    }
    if (match_keyword("others", true)) {
      alternative.is_default = true;
      if (saw_default) {
        error(
            previous(),
            "FSIM-VHDL-SEM-017",
            "case generate contains more than one others "
            "alternative");
      }
      saw_default = true;
    } else {
      do {
        GenerateChoice choice;
        choice.left = parse_expression();
        choice.span = choice.left.span;
        if (match_keyword("to", true)
            || match_keyword("downto", true)) {
          choice.descending =
              vhdl_name(previous().text) == "downto";
          choice.right = parse_expression();
          choice.span =
              cover(choice.left.span, choice.right->span);
        }
        alternative.choices.push_back(
            std::move(choice));
      } while (match(TokenKind::Pipe));
      if (alternative.choices.empty()) {
        error(
            current(),
            "FSIM-VHDL-PARSE-072",
            "case-generate alternative requires a choice");
      }
    }
    expect(
        TokenKind::Arrow,
        "'=>' after case-generate choices",
        "FSIM-VHDL-PARSE-073");
    const ExternalAliasRegion external_alias_region{*this};
    const bool has_declarations = parse_vhdl_generate_declarations(
        alternative.body,
        VhdlComponentDeclarationRegion::Generate);
    if (has_declarations) {
      expect_keyword("begin", true, "FSIM-VHDL-PARSE-234");
    } else {
      (void)match_keyword("begin", true);
    }
    parse_vhdl_generate_branch(
        alternative.body,
        true);
    // An alternative body may close with `end [alternative_label];`.
    if (keyword("end", 0, true) && !keyword("generate", 1, true)) {
      advance();
      if (at(TokenKind::Identifier)) {
        advance();
      }
      expect(TokenKind::Semicolon, "';' after case-generate alternative",
          "FSIM-VHDL-PARSE-073");
    }
    alternative.span =
        span_from(alternative_start, previous());
    result.alternatives.push_back(std::move(alternative));
  }
  expect_keyword("end", true, "FSIM-VHDL-PARSE-074");
  expect_keyword("generate", true, "FSIM-VHDL-PARSE-075");
  if (at(TokenKind::Identifier)) {
    const auto end_label = advance();
    if (vhdl_name(end_label.text) != vhdl_name(label.text)) {
      error(
          end_label,
          "FSIM-VHDL-PARSE-076",
          "generate end label does not match '"
              + vhdl_name(label.text) + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after case generate",
      "FSIM-VHDL-PARSE-077");
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VhdlParser::parse_vhdl_static_block(
  const Token& label,
  const Token& start) {
  GenerateRegion result;
  const ExternalAliasRegion external_alias_region{*this};
  result.kind = GenerateKind::StaticBlock;
  result.then_scope = vhdl_name(label.text);
  result.vhdl_label_spelling = vhdl_written_spelling(label);
  if (match(TokenKind::LeftParen)) {
    const auto guard_start = current();
    result.condition = parse_expression();
    // A guard expression is BOOLEAN (IEEE 1076-1993 9.1); an arithmetic
    // expression of integer literals is not.
    const auto integer_expression = [](const auto& self,
                                       const Expression& expression) -> bool {
      if (expression.kind == ExpressionKind::IntegerLiteral) {
        return true;
      }
      if ((expression.kind == ExpressionKind::Binary
              && (expression.text == "+" || expression.text == "-"
                  || expression.text == "*" || expression.text == "/"))
          || (expression.kind == ExpressionKind::Unary
              && (expression.text == "+" || expression.text == "-"))) {
        return !expression.operands.empty()
            && std::ranges::all_of(expression.operands,
                [&](const Expression& operand) {
                  return self(self, operand);
                });
      }
      return false;
    };
    if (integer_expression(integer_expression, result.condition)) {
      error(guard_start, "FSIM-VHDL-SEM-128",
          "a VHDL block guard expression must be BOOLEAN");
    }
    expect(
        TokenKind::RightParen,
        "')' after a VHDL block guard expression",
        "FSIM-VHDL-PARSE-231");
  }
  (void)match_keyword("is", true);
  DesignUnit interface;
  const VhdlDeclarationIndexes::Frame interface_declarations{
      declaration_indexes_, interface};
  Instance associations;
  if (match_keyword("generic", true)) {
    parse_vhdl_generics(interface, previous());
    if (match_keyword("generic", true)) {
      parse_vhdl_generic_map(associations, previous());
      expect(
          TokenKind::Semicolon,
          "';' after a block generic map aspect",
          "FSIM-VHDL-PARSE-232");
    }
  }
  if (match_keyword("port", true)) {
    parse_vhdl_ports(interface);
    if (match_keyword("port", true)) {
      parse_vhdl_port_map(associations.connections, previous());
      expect(
          TokenKind::Semicolon,
          "';' after a block port map aspect",
          "FSIM-VHDL-PARSE-233");
    }
  }
  result.block_generics = std::move(interface.parameters);
  result.block_generic_map =
      std::move(associations.parameter_overrides);
  result.block_ports = std::move(interface.ports);
  result.block_port_map = std::move(associations.connections);
  // `f(o) => x` converts an output port's value for its actual (IEEE
  // 1076-2008 6.5.7.1): the port stays unassociated and the block drives
  // `x` with `f(o)`. An inout port also takes its effective value from the
  // actual, through the actual part's function in `f(o) => g(x)`. The
  // parser grouped such associations under `f`.
  {
    std::vector<PortConnection> kept;
    for (auto& connection : result.block_port_map) {
      const auto& group = connection.value;
      const auto port_named = [&](const std::string_view name) {
        return std::ranges::find_if(result.block_ports,
            [&](const SignalDeclaration& port) { return port.name == name; });
      };
      const bool convertible = connection.port
          && port_named(*connection.port) == result.block_ports.end()
          && group.kind == ExpressionKind::Aggregate
          && group.marker == support::ExpressionMarker::vhdl_formal_subelements
          && !group.operands.empty()
          && group.aggregate_choice_expressions.size()
              == group.operands.size()
          && std::ranges::all_of(group.aggregate_choice_expressions,
              [&](const std::vector<Expression>& choices) {
                if (choices.size() != 1U
                    || choices.front().kind != ExpressionKind::Identifier) {
                  return false;
                }
                const auto port = port_named(choices.front().text);
                return port != result.block_ports.end()
                    && (port->direction == PortDirection::Output
                        || port->direction == PortDirection::Inout
                        || port->direction == PortDirection::Buffer);
              });
      if (!convertible) {
        kept.push_back(std::move(connection));
        continue;
      }
      for (std::size_t index{}; index < group.operands.size(); ++index) {
        const auto& formal = group.aggregate_choice_expressions[index].front();
        const auto& actual = group.operands[index];
        // The block itself reads the port to convert it.
        if (const auto port = port_named(formal.text);
            port != result.block_ports.end()) {
          if (port->direction == PortDirection::Inout) {
            Expression actual_name = actual;
            if (actual.kind == ExpressionKind::Call
                && actual.operands.size() == 1U
                && actual.operands.front().kind == ExpressionKind::Identifier
                && actual.marker == support::ExpressionMarker::none) {
              actual_name = actual.operands.front();
            }
            Statement in;
            in.kind = StatementKind::Assignment;
            in.assignment_kind = AssignmentKind::Continuous;
            in.target = formal;
            in.value = actual;
            in.span = connection.span;
            in.label = "fsim__formal_effective_" + formal.text;
            in.formal_conversion = support::VhdlFormalConversion::effective;
            result.then_body.concurrent_statements.push_back(std::move(in));
            Statement out;
            out.kind = StatementKind::Assignment;
            out.assignment_kind = AssignmentKind::Continuous;
            out.target = std::move(actual_name);
            out.value = Expression { ExpressionKind::Call, *connection.port,
                { formal }, actual.span };
            out.span = connection.span;
            out.label = "fsim__formal_conversion_" + formal.text;
            out.formal_conversion = support::VhdlFormalConversion::driving;
            result.then_body.concurrent_statements.push_back(std::move(out));
            continue;
          }
          port->direction = PortDirection::Buffer;
        }
        Statement out;
        out.kind = StatementKind::Assignment;
        out.assignment_kind = AssignmentKind::Continuous;
        out.target = group.operands[index];
        out.value = Expression { ExpressionKind::Call, *connection.port,
            { formal }, group.operands[index].span };
        out.span = connection.span;
        out.label = "fsim__formal_conversion_" + formal.text;
        out.formal_conversion = support::VhdlFormalConversion::driving;
        result.then_body.concurrent_statements.push_back(std::move(out));
      }
    }
    result.block_port_map = std::move(kept);
  }
  (void)parse_vhdl_generate_declarations(
      result.then_body,
      VhdlComponentDeclarationRegion::Block);
  expect_keyword("begin", true, "FSIM-VHDL-PARSE-078");
  parse_vhdl_generate_branch(result.then_body);
  // The implicit GUARD signal of a guarded block has no sources (IEEE
  // 1076-1993 9.1).
  if (result.condition.valid()
      && std::ranges::none_of(result.then_body.signals,
          [](const SignalDeclaration& signal) {
            return vhdl_name(signal.name) == "guard";
          })) {
    for (const auto& statement : result.then_body.concurrent_statements) {
      if (statement.kind == StatementKind::Assignment
          && statement.target.kind == ExpressionKind::Identifier
          && vhdl_name(statement.target.text) == "guard") {
        diagnostics_.push_back(Diagnostic {
            DiagnosticSeverity::Error,
            "FSIM-VHDL-SEM-127",
            "the implicit GUARD signal of a guarded block cannot be "
            "assigned",
            statement.span,
            { } });
      }
    }
  }
  expect_keyword("end", true, "FSIM-VHDL-PARSE-079");
  expect_keyword("block", true, "FSIM-VHDL-PARSE-080");
  if (at(TokenKind::Identifier)) {
    const auto end_label = advance();
    if (vhdl_name(end_label.text) != result.then_scope) {
      error(
          end_label,
          "FSIM-VHDL-PARSE-081",
          "block end label does not match '"
              + result.then_scope + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after block statement",
      "FSIM-VHDL-PARSE-082");
  result.span = span_from(start, previous());
  return result;
}

bool VhdlParser::parse_vhdl_generate_declarations(
    GenerateBody& body,
    const VhdlComponentDeclarationRegion region) {
  const VhdlDeclarationIndexes::Frame body_declarations{
      declaration_indexes_, body};
  struct GeneratedDeclarationName {
    std::string name;
    std::string family;
    SourceSpan span;
    bool callable{};
  };
  const auto validate_cross_family_names = [&]() {
    std::vector<GeneratedDeclarationName> names;
    const auto append = [&](const auto& declarations,
                            const std::string_view family,
                            const bool callable = false) {
      for (const auto& declaration : declarations) {
        names.push_back({
            declaration.name,
            std::string{family},
            declaration.span,
            callable});
      }
    };
    append(body.constants, "constant");
    append(body.type_aliases, "type");
    append(body.signals, "signal");
    append(body.signal_aliases, "signal alias");
    append(body.variables, "file");
    append(body.functions, "function", true);
    append(body.tasks, "task", true);
    append(body.procedures, "procedure", true);
    for (const auto& declaration :
         body.generic_function_templates) {
      names.push_back({
          declaration.function.name,
          "generic function",
          declaration.span,
          true});
    }
    for (const auto& declaration :
         body.generic_procedure_templates) {
      names.push_back({
          declaration.procedure.name,
          "generic procedure",
          declaration.span,
          true});
    }
    append(body.generic_function_instances, "function", true);
    append(body.generic_procedure_instances, "procedure", true);
    append(body.package_instances, "package");
    append(body.vhdl_component_declarations, "component");
    std::ranges::stable_sort(
        names, {}, [](const auto& declaration) {
          return declaration.span.begin.offset;
        });
    std::unordered_map<std::string, GeneratedDeclarationName> prior;
    for (const auto& declaration : names) {
      const auto found = prior.find(declaration.name);
      if (found == prior.end()) {
        prior.emplace(declaration.name, declaration);
        continue;
      }
      if (found->second.family == declaration.family
          || (found->second.callable && declaration.callable)) {
        continue;
      }
      error(
          Token{
              TokenKind::Identifier,
              declaration.name,
              declaration.span,
              {}},
          "FSIM-VHDL-SEM-081",
          "generated " + declaration.family + " declaration '"
              + declaration.name + "' conflicts with prior "
              + found->second.family + " declaration");
    }
  };
  bool parsed = false;
  for (;;) {
    if (match_keyword("signal", true)) {
      parsed = true;
      parse_signal_declaration(
          body.signals, &body.constants);
      continue;
    }
    if (match_keyword("constant", true)) {
      parsed = true;
      parse_vhdl_generate_constant(
          body, previous());
      continue;
    }
    if (match_keyword("file", true)) {
      parsed = true;
      parse_vhdl_file_declaration(
          body.variables, previous());
      continue;
    }
    if (match_keyword("view", true)) {
      parsed = true;
      parse_vhdl_mode_view_declaration(
          body.type_aliases, previous(), true);
      continue;
    }
    if (match_keyword("type", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.type_aliases =
          std::move(body.type_aliases);
      parse_type_declaration(
          declarations, previous(), true);
      body.type_aliases =
          std::move(declarations.type_aliases);
      continue;
    }
    if (match_keyword("subtype", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.type_aliases =
          std::move(body.type_aliases);
      parse_subtype_declaration(
          declarations, previous(), true);
      body.type_aliases =
          std::move(declarations.type_aliases);
      continue;
    }
    if (match_keyword("alias", true)) {
      parsed = true;
      parse_vhdl_object_alias(
          body.type_aliases, body.signal_aliases, previous());
      continue;
    }
    if (keyword("pure", 0, true)
        || keyword("impure", 0, true)) {
      parsed = true;
      const auto pure = keyword("pure", 0, true);
      (void)advance();
      expect_keyword("function", true, "FSIM-VHDL-PARSE-235");
      body.functions.push_back(
          parse_vhdl_function(previous(), pure, true));
      continue;
    }
    if (match_keyword("generic", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.generic_function_templates =
          std::move(body.generic_function_templates);
      declarations.generic_procedure_templates =
          std::move(body.generic_procedure_templates);
      parse_vhdl_generic_subprogram(
          declarations, previous(), true);
      body.generic_function_templates =
          std::move(declarations.generic_function_templates);
      body.generic_procedure_templates =
          std::move(declarations.generic_procedure_templates);
      continue;
    }
    if (match_keyword("function", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.functions = std::move(body.functions);
      declarations.procedures = std::move(body.procedures);
      declarations.generic_function_instances =
          std::move(body.generic_function_instances);
      declarations.generic_procedure_instances =
          std::move(body.generic_procedure_instances);
      parse_vhdl_function_item(
          declarations, previous(), true, true);
      body.functions = std::move(declarations.functions);
      body.procedures = std::move(declarations.procedures);
      body.generic_function_instances =
          std::move(declarations.generic_function_instances);
      body.generic_procedure_instances =
          std::move(declarations.generic_procedure_instances);
      continue;
    }
    if (match_keyword("procedure", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.functions = std::move(body.functions);
      declarations.procedures = std::move(body.procedures);
      declarations.generic_function_instances =
          std::move(body.generic_function_instances);
      declarations.generic_procedure_instances =
          std::move(body.generic_procedure_instances);
      parse_vhdl_procedure_item(
          declarations, previous(), true);
      body.functions = std::move(declarations.functions);
      body.procedures = std::move(declarations.procedures);
      body.generic_function_instances =
          std::move(declarations.generic_function_instances);
      body.generic_procedure_instances =
          std::move(declarations.generic_procedure_instances);
      continue;
    }
    if (keyword("package", 0, true)
        && at(TokenKind::Identifier, 1)
        && keyword("is", 2, true)
        && keyword("new", 3, true)) {
      parsed = true;
      const auto package_start = advance();
      parse_local_vhdl_package_instantiation(
          body.package_instances, package_start);
      continue;
    }
    if (keyword("package", 0, true)
        && (keyword("body", 1, true)
            || (at(TokenKind::Identifier, 1) && keyword("is", 2, true)))) {
      // A package declaration or body in a block or generate declarative
      // part (IEEE 1076-2008 3.3.2, 11.2, 11.8): a declarative item of this
      // region with its own nested region (4.7, 4.8).
      parsed = true;
      const auto package_start = advance();
      const bool package_body = match_keyword("body", true);
      (void)require_vhdl_standard(
          package_start,
          VhdlStandard::Vhdl2008,
          package_body ? "a package body in a block or generate statement"
                       : "a package declaration in a block or generate statement",
          "select VHDL-2008 or declare the package in a design unit");
      body.vhdl_local_packages.push_back(
          parse_local_vhdl_package(package_start, package_body));
      continue;
    }
    if (match_keyword("component", true)) {
      parsed = true;
      const auto component_start = previous();
      auto declaration =
          parse_vhdl_component_declaration(
              component_start,
              body.vhdl_component_declarations.size());
      declaration.region = region;
      add_vhdl_component_declaration(
          body.vhdl_component_declarations,
          std::move(declaration),
          component_start);
      continue;
    }
    if (match_keyword("attribute", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.vhdl_attributes = std::move(body.vhdl_attributes);
      declarations.vhdl_groups = std::move(body.vhdl_groups);
      parse_vhdl_attribute_declaration(declarations, previous());
      body.vhdl_attributes = std::move(declarations.vhdl_attributes);
      body.vhdl_groups = std::move(declarations.vhdl_groups);
      continue;
    }
    if (match_keyword("group", true)) {
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.vhdl_attributes = std::move(body.vhdl_attributes);
      declarations.vhdl_groups = std::move(body.vhdl_groups);
      parse_vhdl_group_declaration(declarations, previous());
      body.vhdl_attributes = std::move(declarations.vhdl_attributes);
      body.vhdl_groups = std::move(declarations.vhdl_groups);
      continue;
    }
    if (match_keyword("disconnect", true)) {
      parsed = true;
      parse_vhdl_disconnection_specification(
          body.vhdl_disconnections, previous());
      continue;
    }
    if (match_keyword("for", true)) {
      parsed = true;
      block_configuration_specifications_.push_back(
          parse_vhdl_component_configuration(previous(), false));
      continue;
    }
    if (keyword("use", 0, true)) {
      // A use clause in a generate or block declarative part (IEEE
      // 1076-2008 12.4) is treated as part of the unit's context clause.
      parsed = true;
      if (auto item = parse_context_item()) {
        deferred_context_items_.push_back(std::move(*item));
      }
      continue;
    }
    if (match_keyword("shared", true)) {
      // A shared variable of a block or generate declarative part (IEEE
      // 1076-2008 3.3.2, 11.2, 11.8).
      parsed = true;
      DesignUnit declarations;
      const VhdlDeclarationIndexes::Frame declarations_declarations{
          declaration_indexes_, declarations};
      declarations.variables = std::move(body.variables);
      declarations.signals = std::move(body.signals);
      declarations.parameters = std::move(body.constants);
      parse_vhdl_shared_variable(declarations, previous());
      body.variables = std::move(declarations.variables);
      body.signals = std::move(declarations.signals);
      body.constants = std::move(declarations.parameters);
      continue;
    }
    if (keyword("variable", 0, true)
        || keyword("package", 0, true)) {
      parsed = true;
      const auto unsupported = advance();
      error(
          unsupported,
          "FSIM-VHDL-UNSUPPORTED-053",
          "unsupported generated declarative item '"
              + vhdl_name(unsupported.text) + "'");
      skip_to_semicolon();
      continue;
    }
    validate_cross_family_names();
    return parsed;
  }
}

void VhdlParser::parse_vhdl_generate_constant(
  GenerateBody& body, const Token& start) {
  std::vector<Token> names;
  names.push_back(expect_identifier("constant name"));
  while (match(TokenKind::Comma)) {
    names.push_back(expect_identifier("constant name"));
  }
  expect(
      TokenKind::Colon,
      "':' after constant names",
      "FSIM-VHDL-PARSE-083");
  const auto type = parse_vhdl_resolved_subtype();
  Expression value;
  if (match(TokenKind::ColonEqual)) {
    value = parse_expression();
  } else {
    error(
        current(),
        "FSIM-VHDL-PARSE-084",
        "a generated constant requires a default expression");
  }
  expect(
      TokenKind::Semicolon,
      "';' after constant declaration",
      "FSIM-VHDL-PARSE-085");
  for (const auto& name : names) {
    const auto canonical = vhdl_name(name.text);
    vhdl_object_classes_.insert_or_assign(vhdl_identity_key(name), "constant");
    // The same identifier (15.4: \s\ and s differ) declared twice.
    const auto identity = vhdl_identity_key(name);
    const bool duplicate = vhdl_declares(
            "vhdl-generate-constant-duplicate", body.constants, identity)
        || vhdl_declares("vhdl-generate-constant-signal-conflict",
            body.signals, identity);
    if (duplicate) {
      error(
          name,
          "FSIM-VHDL-SEM-019",
          "duplicate or conflicting generated constant declaration '"
              + canonical + "'");
      continue;
    }
    body.constants.push_back(ParameterDeclaration{
        canonical,
        type,
        value,
        true,
        span_from(start, previous()),
        ParameterKind::Value,
        std::nullopt});
    body.constants.back().vhdl_spelling = vhdl_written_spelling(name);
  }
}

void VhdlParser::parse_vhdl_generate_branch(
    GenerateBody& body,
    const bool stop_at_case_alternative) {
  while (!at_end() && !keyword("else", 0, true)
         && !keyword("elsif", 0, true)
         && !keyword("end", 0, true)
         && !(stop_at_case_alternative
              && (keyword("when", 0, true)
                  || (at(TokenKind::Identifier)
                      && at(TokenKind::Colon, 1)
                      && keyword("when", 2, true))))) {
    std::optional<Token> label;
    if (at(TokenKind::Identifier)
        && at(TokenKind::Colon, 1)) {
      label = advance();
      advance();
    }
    const auto postponed_token = match_keyword("postponed", true)
        ? std::optional<Token>{previous()} : std::nullopt;
    if (keyword("process", 0, true)) {
      body.processes.push_back(
          parse_process(label, postponed_token.has_value()));
      continue;
    }
    if (match_keyword("assert", true)) {
      auto statement = parse_vhdl_assertion(previous());
      statement.vhdl_postponed = postponed_token.has_value();
      if (postponed_token) {
        statement.span = cover(postponed_token->span, statement.span);
      }
      if (label) {
        statement.label = vhdl_name(label->text);
      }
      body.concurrent_statements.push_back(std::move(statement));
      continue;
    }
    if (postponed_token) {
      if (auto procedure = parse_vhdl_procedure_call()) {
        procedure->vhdl_postponed = true;
        procedure->span = cover(postponed_token->span, procedure->span);
        if (label) {
          procedure->label = vhdl_name(label->text);
          procedure->span = cover(label->span, procedure->span);
        }
        body.concurrent_statements.push_back(std::move(*procedure));
        continue;
      }
      error(
          *postponed_token,
          "FSIM-VHDL-SEM-104",
          "postponed is permitted only on a process, concurrent assertion, "
          "or concurrent procedure call");
      skip_to_semicolon();
      continue;
    }
    if (match_keyword("with", true)) {
      auto statement =
          parse_vhdl_selected_assignment(previous(), true);
      if (label) {
        statement.label = vhdl_name(label->text);
        statement.span = cover(label->span, statement.span);
      }
      body.concurrent_statements.push_back(std::move(statement));
      continue;
    }
    if (label && match_keyword("if", true)) {
      body.generate_regions.push_back(
          parse_vhdl_conditional_generate(
              *label, previous()));
      continue;
    }
    if (label && match_keyword("for", true)) {
      body.generate_regions.push_back(
          parse_vhdl_iterative_generate(
              *label, previous()));
      continue;
    }
    if (label && match_keyword("case", true)) {
      body.generate_regions.push_back(
          parse_vhdl_selection_generate(
              *label, previous()));
      continue;
    }
    if (label && match_keyword("block", true)) {
      body.generate_regions.push_back(
          parse_vhdl_static_block(
              *label, previous()));
      continue;
    }
    const bool component_without_maps = label
        && at(TokenKind::Identifier) && at(TokenKind::Semicolon, 1)
        && vhdl_component_names_.contains(vhdl_name(current().text));
    if (label && (
        keyword("entity", 0, true)
        || keyword("configuration", 0, true)
        || keyword("component", 0, true)
        || component_without_maps
        || (at(TokenKind::Identifier)
            && (keyword("port", 1, true)
                || keyword("generic", 1, true))))) {
      body.instances.push_back(parse_vhdl_instance(*label));
      continue;
    }
    const auto before = position();
    auto assignment = parse_assignment(true);
    if (assignment) {
      if (label) {
        assignment->label = vhdl_name(label->text);
        assignment->span = cover(label->span, assignment->span);
      }
      body.concurrent_statements.push_back(
          std::move(*assignment));
      continue;
    }
    rewind(before);
    if (auto procedure = parse_vhdl_procedure_call()) {
      if (label) {
        procedure->label = vhdl_name(label->text);
        procedure->span = cover(label->span, procedure->span);
      }
      body.concurrent_statements.push_back(std::move(*procedure));
      continue;
    }
    const auto unsupported = advance();
    error(
        unsupported,
        "FSIM-VHDL-UNSUPPORTED-020",
        "unsupported concurrent item in generate branch");
    skip_to_semicolon();
  }
  apply_vhdl_disconnection_specifications(
      body.signals,
      body.vhdl_disconnections,
      body.concurrent_statements);
}

Instance VhdlParser::parse_vhdl_instance(const Token& label) {
  Instance instance;
  instance.name = vhdl_name(label.text);
  instance.vhdl_name_spelling = vhdl_written_spelling(label);

  if (match_keyword("entity", true)) {
      (void)require_vhdl_standard(
          previous(),
          VhdlStandard::Vhdl1993,
          "direct entity instantiation",
          "declare and instantiate a component in VHDL-87");
      const auto first = expect_identifier("entity name");
      instance.unit_name = vhdl_name(first.text);
      instance.vhdl_unit_name_spelling = first.text;
      instance.vhdl_extended_unit_name
          = support::is_extended_vhdl_identifier(first.text);
      if (match(TokenKind::Dot)) {
          const auto unit = expect_identifier("entity name after library");
          instance.unit_name += '.';
          instance.unit_name += vhdl_name(unit.text);
          instance.vhdl_unit_name_spelling += '.';
          instance.vhdl_unit_name_spelling += unit.text;
          instance.vhdl_extended_unit_name
              = support::is_extended_vhdl_identifier(unit.text);
      }
    if (match(TokenKind::LeftParen)) {
      const auto architecture =
          expect_identifier("architecture name in entity aspect");
      instance.unit_name += '(';
      instance.unit_name += vhdl_name(architecture.text);
      instance.unit_name += ')';
      instance.vhdl_architecture_name_spelling = architecture.text;
      instance.vhdl_extended_architecture_name
          = support::is_extended_vhdl_identifier(architecture.text);
      expect(TokenKind::RightParen, "')' after architecture name",
             "FSIM-VHDL-PARSE-036");
    }
  } else if (match_keyword("configuration", true)) {
      (void)require_vhdl_standard(
          previous(),
          VhdlStandard::Vhdl1993,
          "direct configuration instantiation",
          "declare and instantiate a component in VHDL-87");
      const auto first = expect_identifier("configuration name");
      instance.unit_name = vhdl_name(first.text);
      instance.vhdl_unit_name_spelling = first.text;
      instance.vhdl_extended_unit_name
          = support::is_extended_vhdl_identifier(first.text);
      if (match(TokenKind::Dot)) {
          const auto unit = expect_identifier("configuration name after library");
          instance.unit_name += '.';
          instance.unit_name += vhdl_name(unit.text);
          instance.vhdl_unit_name_spelling += '.';
          instance.vhdl_unit_name_spelling += unit.text;
          instance.vhdl_extended_unit_name
              = support::is_extended_vhdl_identifier(unit.text);
      }
    instance.vhdl_configuration_instance = true;
  } else {
    // The reserved word COMPONENT is optional (IEEE 1076-2008 11.7.1).
    if (match_keyword("component", true)) {
      (void)require_vhdl_standard(
          previous(),
          VhdlStandard::Vhdl1993,
          "the reserved word component in a component instantiation",
          "omit the reserved word in VHDL-87");
    }
    const auto component = expect_identifier("component name");
    instance.unit_name = vhdl_name(component.text);
    instance.vhdl_unit_name_spelling = component.text;
    instance.vhdl_extended_unit_name
        = support::is_extended_vhdl_identifier(component.text);
    while (match(TokenKind::Dot)) {
      const auto selected = expect_identifier(
          "selected component name after package");
      instance.unit_name += '.';
      instance.unit_name += vhdl_name(selected.text);
      instance.vhdl_unit_name_spelling += '.';
      instance.vhdl_unit_name_spelling += selected.text;
      instance.vhdl_extended_unit_name
          = support::is_extended_vhdl_identifier(selected.text);
    }
    instance.vhdl_component_instance = true;
  }

  if (match_keyword("generic", true)) {
    parse_vhdl_generic_map(instance, previous());
  }

  if (!match_keyword("port", true)) {
    expect(TokenKind::Semicolon, "';' after VHDL instance",
           "FSIM-VHDL-PARSE-043");
    instance.span = span_from(label, previous());
    return instance;
  }
  parse_vhdl_port_map(instance.connections, previous());
  expect(TokenKind::Semicolon, "';' after VHDL instance",
         "FSIM-VHDL-PARSE-043");
  instance.span = span_from(label, previous());
  return instance;
}

void VhdlParser::parse_vhdl_port_map(
    std::vector<PortConnection>& connections,
    const Token& start) {
  expect_keyword("map", true, "FSIM-VHDL-PARSE-040");
  expect(
      TokenKind::LeftParen,
      "'(' after port map",
      "FSIM-VHDL-PARSE-041");
  parse_vhdl_port_associations(connections);
  expect(TokenKind::RightParen, "')' after port map",
         "FSIM-VHDL-PARSE-042");
  (void)start;
}

// The association list of a port map, up to its closing parenthesis, also
// for the port map of a binding indication (IEEE 1076-2019 7.3.2.3, 6.5.7.1).
void VhdlParser::parse_vhdl_port_associations(
    std::vector<PortConnection>& connections) {
  const VhdlDeclarationIndexes::Frame connection_frame{
      declaration_indexes_, connections};
  const auto port_key = [](const PortConnection& existing) {
    return existing.port.value_or(std::string{});
  };
  const auto named = [](const PortConnection& existing) {
    return existing.port.has_value();
  };
  bool saw_named_port = false;
  // Individual association of formal subelements (IEEE 1076-2008 6.5.7.1):
  // `d(7) => x, d(6 downto 0) => y` or `p.field => z`. The parts of one
  // formal are combined into a single association whose actual is an
  // aggregate with the subelements as choices.
  struct SubelementGroup {
    std::size_t connection { };
    std::string port;
  };
  std::vector<SubelementGroup> subelement_groups;
  const VhdlDeclarationIndexes::Frame subelement_group_frame{
      declaration_indexes_, subelement_groups};
  // A formal part that selects subelements: a port name followed by a chain
  // of record elements `.f` and parenthesized indexes or slices `(1)`,
  // `(7 downto 0)`, then `=>` (IEEE 1076-2019 6.5.7.1, 6.5.7.3), as in
  // `p.b.x =>`, `d(7) =>`, `m(0)(1) =>` or `r.f(1) =>`. A parenthesized group
  // with a top-level comma is a call, not an index.
  const auto subelement_formal = [&]() -> std::optional<std::size_t> {
    if (!at(TokenKind::Identifier)) {
      return std::nullopt;
    }
    std::size_t offset = 1U;
    while (!at(TokenKind::EndOfFile, offset)) {
      if (at(TokenKind::Dot, offset)
          && at(TokenKind::Identifier, offset + 1U)) {
        offset += 2U;
      } else if (at(TokenKind::LeftParen, offset)) {
        std::size_t depth { };
        for (;; ++offset) {
          if (at(TokenKind::EndOfFile, offset)) {
            return std::nullopt;
          }
          if (at(TokenKind::LeftParen, offset)) {
            ++depth;
          } else if (at(TokenKind::RightParen, offset) && --depth == 0U) {
            ++offset;
            break;
          } else if (depth == 1U && at(TokenKind::Comma, offset)) {
            return std::nullopt;
          }
        }
      } else {
        break;
      }
    }
    if (offset > 1U && at(TokenKind::Arrow, offset)) {
      return offset;
    }
    return std::nullopt;
  };
  while (!at_end() && !at(TokenKind::RightParen)) {
    const auto actual_start = current();
    if (subelement_formal()) {
      saw_named_port = true;
      const auto port = vhdl_name(advance().text);
      // The selectors after the port name, in order: a record element
      // (`element`) or an index or slice (`choice`).
      struct Selector {
        bool element { };
        Token token;
        Expression choice;
      };
      std::vector<Selector> path;
      while (!at(TokenKind::Arrow)) {
        if (match(TokenKind::Dot)) {
          auto element = advance();
          path.push_back({ true, element,
              // The element's lexical form (IEEE 1076-2019 15.4.3).
              Expression { ExpressionKind::Identifier,
                  support::canonical_vhdl_spelling(element.text),
                  { }, element.span } });
        } else if (match(TokenKind::LeftParen)) {
          auto left = parse_expression();
          Expression choice;
          if (match_keyword("to", true) || match_keyword("downto", true)) {
            const auto direction = detail::ascii_lower(previous().text);
            auto right = parse_expression();
            const auto span = cover(left.span, right.span);
            choice = Expression { ExpressionKind::Binary, direction,
                { std::move(left), std::move(right) }, span };
          } else {
            choice = std::move(left);
          }
          expect(TokenKind::RightParen, "')' after formal subelement",
              "FSIM-VHDL-PARSE-042");
          path.push_back({ false, Token { }, std::move(choice) });
        } else {
          break;
        }
      }
      expect(TokenKind::Arrow, "'=>' after formal subelement",
          "FSIM-VHDL-PARSE-042");
      auto actual = [&] {
        if (!match_keyword("inertial", true)) {
          return parse_expression();
        }
        const auto keyword = previous();
        (void)require_vhdl_standard(keyword, VhdlStandard::Vhdl2008,
            "an inertial port actual", "associate the signal directly");
        auto value = parse_expression();
        return marked_expression(support::ExpressionMarker::vhdl_inertial, { },
            { std::move(value) }, cover(keyword.span, previous().span));
      }();
      const auto* const found_group = declaration_indexes_.find(
          "vhdl-port-subelement-group", subelement_groups,
          VhdlDeclarationIndexes::Key::name, port,
          [](const SubelementGroup& existing) -> const std::string& {
            return existing.port;
          },
          [](const SubelementGroup&) { return true; });
      auto group = found_group == nullptr
          ? subelement_groups.end()
          : subelement_groups.begin()
              + static_cast<std::ptrdiff_t>(
                  found_group - subelement_groups.data());
      if (group == subelement_groups.end()) {
        if (declaration_indexes_.find("vhdl-port-association-duplicate",
                connections, VhdlDeclarationIndexes::Key::name, port,
                port_key, named) != nullptr) {
          error(actual_start, "FSIM-VHDL-SEM-078",
              "duplicate named port actual '" + port + "'");
        }
        PortConnection connection;
        connection.port = port;
        connection.value.kind = ExpressionKind::Aggregate;
        connection.value.marker
            = support::ExpressionMarker::vhdl_formal_subelements;
        connection.value.span = cover(actual_start.span, previous().span);
        connection.span = connection.value.span;
        subelement_groups.push_back({ connections.size(), port });
        connections.push_back(std::move(connection));
        group = std::prev(subelement_groups.end());
      }
      auto* nested = &connections[group->connection].value;
      // Every selector but the last is a choice of the aggregate for the
      // element or slice it selects (IEEE 1076-2008 6.5.7.1); the parts of
      // one formal that share a selector share its aggregate.
      const std::function<bool(const Expression&, const Expression&)>
          same_choice = [&](const Expression& left, const Expression& right) {
            if (left.kind != right.kind || left.text != right.text
                || left.marker != right.marker
                || left.marker_argument != right.marker_argument
                || left.operands.size() != right.operands.size()) {
              return false;
            }
            for (std::size_t index { }; index < left.operands.size(); ++index) {
              if (!same_choice(left.operands[index], right.operands[index])) {
                return false;
              }
            }
            return true;
          };
      for (std::size_t step { }; step + 1U < path.size(); ++step) {
        const auto& outer = path[step];
        const auto name = outer.element
            ? support::canonical_vhdl_spelling(outer.token.text)
            : std::string { };
        const auto name_marker = outer.element
            ? support::ExpressionMarker::none
            : support::ExpressionMarker::vhdl_array_choice;
        std::optional<std::size_t> existing;
        for (std::size_t index { }; index < nested->operands.size();
             ++index) {
          if (index < nested->aggregate_choices.size()
              && nested->aggregate_choices[index] == name
              && aggregate_choice_marker(*nested, index) == name_marker
              && nested->operands[index].kind == ExpressionKind::Aggregate
              && nested->operands[index].marker
                  == support::ExpressionMarker::vhdl_formal_subelements
              && index < nested->aggregate_choice_expressions.size()
              && !nested->aggregate_choice_expressions[index].empty()
              && same_choice(nested->aggregate_choice_expressions[index].front(),
                  outer.choice)) {
            existing = index;
          }
        }
        if (!existing) {
          Expression inner { ExpressionKind::Aggregate, { }, { },
              outer.choice.span };
          inner.marker = support::ExpressionMarker::vhdl_formal_subelements;
          push_aggregate_choice(*nested, name, name_marker);
          nested->aggregate_choice_expressions.push_back({ outer.choice });
          nested->operands.push_back(std::move(inner));
          existing = nested->operands.size() - 1U;
        }
        nested = &nested->operands[*existing];
        nested->span = cover(nested->span, previous().span);
      }
      auto& aggregate = *nested;
      auto choice = std::move(path.back().choice);
      const bool element_choice = path.back().element;
      push_aggregate_choice(aggregate,
          element_choice ? choice.text : std::string { },
          element_choice ? support::ExpressionMarker::none
                         : support::ExpressionMarker::vhdl_array_choice);
      aggregate.aggregate_choice_expressions.push_back({ std::move(choice) });
      aggregate.operands.push_back(std::move(actual));
      aggregate.span = cover(aggregate.span, previous().span);
      auto& whole = connections[group->connection];
      whole.value.span = cover(whole.value.span, previous().span);
      whole.span = whole.value.span;
      if (!match(TokenKind::Comma)) {
        break;
      }
      continue;
    }
    auto connection = parse_vhdl_port_connection();
    if (connection.port) {
      saw_named_port = true;
      if (declaration_indexes_.find("vhdl-port-association-duplicate",
              connections, VhdlDeclarationIndexes::Key::name,
              *connection.port, port_key, named) != nullptr) {
        error(
            actual_start,
            "FSIM-VHDL-SEM-078",
            "duplicate named port actual '"
                + *connection.port + "'");
      }
    } else if (saw_named_port) {
      error(
          actual_start,
          "FSIM-VHDL-SEM-079",
          "a positional port actual cannot follow a named actual");
    }
    connections.push_back(std::move(connection));
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
}

void VhdlParser::parse_vhdl_generic_map(
  Instance& instance,
  const Token& start) {
  expect_keyword("map", true, "FSIM-VHDL-PARSE-037");
  expect(
      TokenKind::LeftParen,
      "'(' after generic map",
      "FSIM-VHDL-PARSE-038");
  parse_vhdl_generic_associations(instance.parameter_overrides, {
      "FSIM-VHDL-SEM-015", "duplicate named generic actual",
      "FSIM-VHDL-SEM-016",
      "a positional generic actual cannot follow a named actual",
      "'>' in default generic association '<>'",
      "FSIM-VHDL-PARSE-230", true });
  expect(
      TokenKind::RightParen,
      "')' after generic map",
      "FSIM-VHDL-PARSE-055");
  (void)start;
}

void VhdlParser::rewrite_vhdl_formal_conversions(DesignUnit& unit,
    const std::vector<DesignUnit>* const entities) {
  // The value of an output formal reaches its actual through the
  // conversion function; an inout formal also receives the actual's value,
  // converted by the actual part's function when there is one. The parser
  // grouped `f(a) => x, f(b) => y` as subelements of a port `f`.
  std::size_t counter{};
  const auto same_vhdl_name = [](const std::string_view left,
                                 const std::string_view right) {
    return std::ranges::equal(left, right, [](const char a, const char b) {
      return std::tolower(static_cast<unsigned char>(a))
          == std::tolower(static_cast<unsigned char>(b));
    });
  };
  for (auto& instance : unit.instances) {
    // The formal ports of a component instance come from its component
    // declaration; those of an entity instance, after every unit is parsed,
    // from an entity of the same design file.
    std::vector<VhdlComponentPort> ports;
    std::vector<std::pair<std::string, Expression>> generic_actuals;
    if (instance.vhdl_component_instance && entities == nullptr) {
      const auto component = std::ranges::find_if(
          unit.vhdl_component_declarations,
          [&](const VhdlComponentDeclaration& declaration) {
            const auto separator = instance.unit_name.find_last_of('.');
            const auto simple_name = std::string_view { instance.unit_name }
                                         .substr(separator == std::string::npos
                                                     ? 0U
                                                     : separator + 1U);
            return declaration.name == simple_name;
          });
      if (component == unit.vhdl_component_declarations.end()) {
        continue;
      }
      ports = component->ports;
    } else if (!instance.vhdl_component_instance && entities != nullptr) {
      auto entity_name = instance.unit_name.substr(
          0U, instance.unit_name.find('('));
      if (const auto dot = entity_name.rfind('.');
          dot != std::string::npos) {
        entity_name = entity_name.substr(dot + 1U);
      }
      const auto entity = std::ranges::find_if(*entities,
          [&](const DesignUnit& candidate) {
            return candidate.kind == UnitKind::VhdlEntity
                && candidate.name == entity_name;
          });
      if (entity == entities->end()) {
        continue;
      }
      for (const auto& port : entity->ports) {
        VhdlComponentPort view;
        view.name = port.name;
        view.type = port.type;
        view.direction = port.direction;
        view.default_value = port.default_value;
        ports.push_back(std::move(view));
      }
      // The formal's index constraints may name the entity's generics,
      // which denote this instance's generic actuals (IEEE 1076-2008
      // 6.5.6.3); the implicit signal below is declared in the instantiating
      // scope, where only those actuals are visible.
      std::size_t positional{};
      for (const auto& generic : entity->parameters) {
        if (generic.kind != ParameterKind::Value) {
          ++positional;
          continue;
        }
        const ParameterOverride* actual = nullptr;
        for (const auto& candidate : instance.parameter_overrides) {
          if (candidate.name && same_vhdl_name(*candidate.name, generic.name)) {
            actual = &candidate;
          }
        }
        if (actual == nullptr && positional < instance.parameter_overrides.size()
            && !instance.parameter_overrides[positional].name) {
          actual = &instance.parameter_overrides[positional];
        }
        ++positional;
        if (actual != nullptr && !actual->default_box && !actual->type_value
            && actual->value.kind != ExpressionKind::Invalid) {
          generic_actuals.emplace_back(generic.name, actual->value);
        } else if (generic.default_value.kind != ExpressionKind::Invalid) {
          generic_actuals.emplace_back(generic.name, generic.default_value);
        }
      }
    } else {
      continue;
    }
    const auto port_named = [&](const std::string_view name) {
      return std::ranges::find_if(ports,
          [&](const VhdlComponentPort& port) { return port.name == name; });
    };
    std::vector<PortConnection> rewritten;
    for (auto& connection : instance.connections) {
      const auto& group = connection.value;
      const auto convertible = connection.port
          && port_named(*connection.port) == ports.end()
          && group.kind == ExpressionKind::Aggregate
          && group.marker == support::ExpressionMarker::vhdl_formal_subelements
          && !group.operands.empty()
          && group.aggregate_choice_expressions.size() == group.operands.size()
          && std::ranges::all_of(group.aggregate_choice_expressions,
              [&](const std::vector<Expression>& choices) {
                if (choices.size() != 1U
                    || choices.front().kind != ExpressionKind::Identifier) {
                  return false;
                }
                const auto port = port_named(choices.front().text);
                return port != ports.end()
                    && (port->direction == PortDirection::Output
                        || port->direction == PortDirection::Inout
                        || port->direction == PortDirection::Buffer);
              });
      if (!convertible) {
        rewritten.push_back(std::move(connection));
        continue;
      }
      const auto conversion = *connection.port;
      for (std::size_t index{}; index < group.operands.size(); ++index) {
        const auto port = port_named(group.aggregate_choice_expressions[index].front().text);
        const auto& actual = group.operands[index];
        const auto span = actual.span;
        Expression actual_name = actual;
        std::optional<std::string> actual_conversion;
        if (actual.kind == ExpressionKind::Call && actual.operands.size() == 1U
            && actual.operands.front().kind == ExpressionKind::Identifier
            && actual.marker == support::ExpressionMarker::none) {
          actual_conversion = actual.text;
          actual_name = actual.operands.front();
        }
        const auto implicit_suffix = instance.name + "_"
            + std::to_string(counter++);
        const auto implicit = "fsim__formal_conversion_" + implicit_suffix;
        SignalDeclaration signal;
        signal.name = implicit;
        signal.vhdl_formal_conversion_signal = true;
        signal.type = port->type;
        // The port's subtype is copied from the entity, where its type mark
        // was written and is resolved; it is not a name of this unit.
        signal.type.vhdl_written_type_mark.clear();
        // The instance statement declares the implicit signal (IEEE
        // 1076-1993 4.3.2): it is visible from the start of the statement,
        // before the port map that names it.
        signal.span = instance.span;
        signal.span.end = instance.span.begin;
        // The converted port's driving value starts at its default (IEEE
        // 1076-1993 4.3.2, 12.6.1).
        signal.default_value = port->default_value;
        // Its default is written for the instance: names in it are visible
        // where the instance statement declares the signal.
        const auto at_instance = [&](const auto& self, Expression& node) -> void {
          node.span = signal.span;
          for (auto& operand : node.operands) {
            self(self, operand);
          }
        };
        if (signal.default_value) {
          at_instance(at_instance, *signal.default_value);
        }
        if (!generic_actuals.empty()) {
          const auto substitute = [&](const auto& self, Expression& node) -> void {
            if (node.kind == ExpressionKind::Identifier) {
              for (const auto& [name, value] : generic_actuals) {
                if (same_vhdl_name(node.text, name)) {
                  node = value;
                  return;
                }
              }
            }
            for (auto& operand : node.operands) {
              self(self, operand);
            }
          };
          for (auto& constraint : signal.type.vhdl_array_constraints) {
            substitute(substitute, constraint.left);
            substitute(substitute, constraint.right);
          }
          if (signal.default_value) {
            substitute(substitute, *signal.default_value);
          }
        }
        unit.signals.push_back(std::move(signal));
        const Expression implicit_name { ExpressionKind::Identifier, implicit, { }, span };
        PortConnection formal;
        formal.port = port->name;
        formal.value = implicit_name;
        formal.span = connection.span;
        rewritten.push_back(std::move(formal));
        // An inout formal's effective value is its actual, converted by
        // the actual part's function; its driving value reaches the actual
        // through the formal part's function (IEEE 1076-2008 6.5.7.1,
        // 14.7.3.2, 14.7.3.3). Elaboration lowers both to same-cycle
        // conversion programs, the effective one first.
        if (port->direction == PortDirection::Inout) {
          Statement in;
          in.kind = StatementKind::Assignment;
          in.assignment_kind = AssignmentKind::Continuous;
          in.target = implicit_name;
          in.value = actual_conversion
              ? Expression { ExpressionKind::Call, *actual_conversion, { actual_name }, span }
              : actual_name;
          in.span = span;
          in.label = "fsim__formal_effective_" + implicit_suffix;
          in.formal_conversion = support::VhdlFormalConversion::effective;
          unit.concurrent_statements.push_back(std::move(in));
        }
        Statement out;
        out.kind = StatementKind::Assignment;
        out.assignment_kind = AssignmentKind::Continuous;
        out.target = actual_name;
        out.value = Expression { ExpressionKind::Call, conversion, { implicit_name }, span };
        out.span = span;
        out.label = implicit;
        out.formal_conversion = support::VhdlFormalConversion::driving;
        unit.concurrent_statements.push_back(std::move(out));
      }
    }
    instance.connections = std::move(rewritten);
  }
}

PortConnection VhdlParser::parse_vhdl_port_connection() {
  const auto start = current();
  PortConnection connection;
  if (at(TokenKind::Identifier) && at(TokenKind::Arrow, 1)) {
    connection.port = vhdl_name(advance().text);
    advance();
  }

  if (match_keyword("open", true)) {
    connection.kind = PortActualKind::Open;
    connection.span = cover(start.span, previous().span);
    return connection;
  }

  // `inertial e` drives the formal through an implicit signal updated by
  // an inertial assignment of `e` (IEEE 1076-2008 6.5.6.3, 6.5.7.3), as an
  // expression actual is.
  if (match_keyword("inertial", true)) {
    const auto keyword = previous();
    (void)require_vhdl_standard(keyword, VhdlStandard::Vhdl2008,
        "an inertial port actual", "associate the signal directly");
    auto value = parse_expression();
    connection.value = marked_expression(
        support::ExpressionMarker::vhdl_inertial, { },
        { std::move(value) }, cover(keyword.span, previous().span));
    connection.span = cover(start.span, previous().span);
    return connection;
  }
  connection.value = parse_expression();
  connection.span = cover(start.span, previous().span);
  return connection;
}

void VhdlParser::skip_vhdl_connection_actual() {
  std::size_t parenthesis_depth = 0;
  std::size_t bracket_depth = 0;
  std::size_t brace_depth = 0;
  while (!at_end()) {
    if (at(TokenKind::Comma) && parenthesis_depth == 0 &&
        bracket_depth == 0 && brace_depth == 0) {
      return;
    }
    if (at(TokenKind::RightParen) && parenthesis_depth == 0 &&
        bracket_depth == 0 && brace_depth == 0) {
      return;
    }
    if (match(TokenKind::LeftParen)) {
      ++parenthesis_depth;
    } else if (at(TokenKind::RightParen)) {
      advance();
      if (parenthesis_depth != 0) {
        --parenthesis_depth;
      }
    } else if (match(TokenKind::LeftBracket)) {
      ++bracket_depth;
    } else if (at(TokenKind::RightBracket)) {
      advance();
      if (bracket_depth != 0) {
        --bracket_depth;
      }
    } else if (match(TokenKind::LeftBrace)) {
      ++brace_depth;
    } else if (at(TokenKind::RightBrace)) {
      advance();
      if (brace_depth != 0) {
        --brace_depth;
      }
    } else {
      advance();
    }
  }
}

Process VhdlParser::parse_process(
    std::optional<Token> label,
    const bool postponed) {
  const auto start =
      expect_keyword("process", true, "FSIM-VHDL-PARSE-019");
  Process process;
  const VhdlDeclarationIndexes::Frame process_declarations{
      declaration_indexes_, process};
  const ExternalAliasRegion external_alias_region{*this};
  process.kind = ProcessKind::VhdlProcess;
  process.vhdl_postponed = postponed;
  process.name = label ? vhdl_name(label->text) : std::string{};
  process.vhdl_label_spelling =
      label ? vhdl_written_spelling(*label) : std::string{};
  // Implicit instances made by calls inside this process belong to it
  // (IEEE 1076-2019 9.3.4).
  auto enclosing_function_instances =
      std::move(pending_call_function_instances_);
  auto enclosing_procedure_instances =
      std::move(pending_call_procedure_instances_);
  pending_call_function_instances_.clear();
  pending_call_procedure_instances_.clear();
  const auto enclosing_call_instance_anchor = vhdl_call_instance_anchor_;

  if (match(TokenKind::LeftParen)) {
    if (at(TokenKind::RightParen)) {
      // A sensitivity list names at least one signal (IEEE 1076-2008 11.3).
      error(current(), "FSIM-VHDL-PARSE-302",
          "a VHDL process sensitivity list cannot be empty");
    }
    while (!at_end() && !at(TokenKind::RightParen)) {
      auto expression = parse_expression();
      const bool identifier =
          expression.kind == ExpressionKind::Identifier;
      const bool wildcard = identifier
          && detail::iequals(expression.text, "all");
      if (wildcard) {
          (void)require_vhdl_standard(
              previous(),
              VhdlStandard::Vhdl2008,
              "process(all) sensitivity lists",
              "list every sensitivity signal explicitly");
      }
      process.sensitivities.push_back(Sensitivity{
          EdgeKind::Any,
          identifier
              ? (wildcard ? "*" : vhdl_name(expression.text))
              : std::string{},
          expression.span,
          Expression{}});
      if (identifier && !wildcard) {
        process.sensitivities.back().vhdl_name_text = expression.text;
        if (expression.vhdl_selected_name_spelling) {
          process.sensitivities.back().vhdl_spelling
              = *expression.vhdl_selected_name_spelling;
        }
        // A selected name (`p.e`: a record element, or an expanded name)
        // keeps its expression, as a wait statement's sensitivity clause
        // does: the list is the sensitivity of the equivalent wait (IEEE
        // 1076-2019 11.3), and typing gives the name the object it denotes
        // (8.3), which its folded text does not (15.4.3: `p.\F\` is not
        // `p.f`).
        if (expression.text.find('.') != std::string::npos) {
          process.sensitivities.back().expression = std::move(expression);
        }
      } else if (!identifier) {
        process.sensitivities.back().expression = std::move(expression);
      }
      if (!match(TokenKind::Comma)) {
        break;
      }
    }
    if (process.sensitivities.size() > 1
        && std::ranges::any_of(
            process.sensitivities,
            [](const Sensitivity& sensitivity) {
              return sensitivity.signal == "*";
            })) {
      error(
          start,
          "FSIM-VHDL-SEM-085",
          "process(all) cannot combine all with another sensitivity "
          "name");
    }
    expect(TokenKind::RightParen, "')' after sensitivity list",
           "FSIM-VHDL-PARSE-020");
  }
  match_keyword("is", true);
  while (!at_end() && !keyword("begin", 0, true)) {
    vhdl_call_instance_anchor_ = current().span;
    if (match_keyword("file", true)) {
      parse_vhdl_file_declaration(
          process.variables, previous());
      continue;
    }
    if (keyword("use", 0, true)) {
      // A use clause in a process declarative part (IEEE 1076-2008 12.4)
      // is treated as part of the enclosing unit's context clause.
      if (auto item = parse_context_item()) {
        deferred_context_items_.push_back(std::move(*item));
      }
      continue;
    }
    // A subprogram instantiation declaration in a process declarative part
    // (IEEE 1076-2008 4.4, 11.3) is kept with the process like the implicit
    // instances of call generic maps.
    if ((keyword("function", 0, true) || keyword("procedure", 0, true))
        && (at(TokenKind::Identifier, 1) || at(TokenKind::StringLiteral, 1))
        && keyword("is", 2, true) && keyword("new", 3, true)) {
      const bool procedure = keyword("procedure", 0, true);
      const auto subprogram = advance();
      (procedure ? pending_call_procedure_instances_
                 : pending_call_function_instances_)
          .push_back(parse_vhdl_subprogram_instantiation(
              subprogram, procedure ? "procedure" : "function"));
      continue;
    }
    if (parse_vhdl_local_nonobject_declaration(
            process.constants,
            process.type_aliases,
            process.signal_aliases,
            process.variables,
            process.package_instances,
            process.functions,
            process.procedures,
            process.vhdl_attributes,
            process.vhdl_groups,
            &process.vhdl_local_packages)) {
      continue;
    }
    if (!match_keyword("variable", true)) {
      const auto declaration = current();
      error(
          declaration,
          "FSIM-VHDL-UNSUPPORTED-007",
          "unsupported process declarative item");
      while (!at_end() && !keyword("begin", 0, true)
             && !at(TokenKind::Semicolon)) {
        advance();
      }
      match(TokenKind::Semicolon);
      continue;
    }
    std::vector<Token> names;
    names.push_back(expect_identifier("variable name"));
    while (match(TokenKind::Comma)) {
      names.push_back(expect_identifier("variable name"));
    }
    expect(
        TokenKind::Colon,
        "':' after variable names",
        "FSIM-VHDL-PARSE-047");
    const auto type = parse_vhdl_resolved_subtype();
    std::optional<Expression> initializer;
    if (match(TokenKind::ColonEqual)) {
      initializer = parse_expression();
    }
    expect(
        TokenKind::Semicolon,
        "';' after variable declaration",
        "FSIM-VHDL-PARSE-048");
    for (const auto& name : names) {
      process.variables.push_back(VariableDeclaration{
          vhdl_name(name.text),
          type,
          initializer,
          span_from(name, previous())});
      process.variables.back().vhdl_spelling = vhdl_written_spelling(name);
      note_vhdl_access_object(vhdl_name(name.text), vhdl_identity_key(name), type);
    }
  }
  validate_vhdl_local_declaration_names(
      process.constants,
      process.type_aliases,
      process.signal_aliases,
      process.variables,
      process.package_instances,
      process.functions,
      process.procedures);
  expect_keyword("begin", true, "FSIM-VHDL-PARSE-021");
  vhdl_call_instance_anchor_ = previous().span;
  sequential_loop_labels_seen_.clear();
  process.statements = parse_statement_list({"end"});
  sequential_loop_labels_seen_.clear();
  const auto contains_explicit_wait =
      [&](const auto& self,
          const std::vector<Statement>& statements) -> bool {
        for (const auto& statement : statements) {
          if (statement.kind == StatementKind::Delay
              || statement.kind == StatementKind::WaitOn
              || statement.kind == StatementKind::WaitUntil
              || self(self, statement.statements)
              || self(self, statement.else_statements)) {
            return true;
          }
        }
        return false;
      };
  if (!process.sensitivities.empty()
      && contains_explicit_wait(
          contains_explicit_wait, process.statements)) {
    error(
        start,
        "FSIM-VHDL-SEM-012",
        "a process sensitivity list cannot be combined with an explicit "
        "wait statement");
  }
  expect_keyword("end", true, "FSIM-VHDL-PARSE-022");
  const bool closing_postponed = match_keyword("postponed", true);
  if (closing_postponed && !postponed) {
    error(
        previous(),
        "FSIM-VHDL-SEM-103",
        "an ordinary process cannot use postponed in its closing clause");
  }
  expect_keyword("process", true, "FSIM-VHDL-PARSE-023");
  parse_statement_end_label(process.name, "process");
  expect(TokenKind::Semicolon, "';' after process",
         "FSIM-VHDL-PARSE-023");
  process.span = label ? span_from(*label, previous())
                       : span_from(start, previous());
  process.generic_function_instances =
      std::move(pending_call_function_instances_);
  process.generic_procedure_instances =
      std::move(pending_call_procedure_instances_);
  pending_call_function_instances_ = std::move(enclosing_function_instances);
  pending_call_procedure_instances_ =
      std::move(enclosing_procedure_instances);
  vhdl_call_instance_anchor_ = enclosing_call_instance_anchor;
  infer_process_edge(process);
  return process;
}

}  // namespace fsim::frontend
