// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"

#include <functional>
#include <set>

#include <algorithm>
#include <iterator>
#include <utility>

namespace fsim::frontend {

namespace {

// The class's enclosing scope and identity, as identifiers and spelled.
void set_class_identity(SystemVerilogClassDeclaration& declaration,
    support::ScopedName enclosing_scope) {
  declaration.enclosing_path = std::move(enclosing_scope);
  declaration.enclosing_scope = support::spelled(declaration.enclosing_path);
  declaration.identity_path =
      declaration.enclosing_path.child(declaration.name);
  declaration.canonical_identity = support::spelled(declaration.identity_path);
}

}  // namespace

void VerilogParser::add_class_declaration(
    std::vector<SystemVerilogClassDeclaration>& declarations,
    SystemVerilogClassDeclaration declaration,
    const Token& location) {
  known_class_names_.insert(declaration.name);
  if (declaration.enclosing_path == support::scoped_name("$unit")) {
    declaration.compilation_unit_imports = compilation_unit_imports_;
    std::tie(declaration.time_unit, declaration.time_precision)
        = compilation_unit_time_scale();
  }
  const auto existing = std::ranges::find(
      declarations, declaration.name,
      &SystemVerilogClassDeclaration::name);
  if (existing == declarations.end()) {
    declarations.push_back(std::move(declaration));
    return;
  }
  if (existing->is_forward_declaration
      && !declaration.is_forward_declaration) {
    *existing = std::move(declaration);
    return;
  }
  if (!existing->is_forward_declaration
      && declaration.is_forward_declaration) {
    return;
  }
  if (existing->is_forward_declaration) {
    return;
  }
  error(
      location,
      "FSIM-SV-SEM-167",
      "duplicate SystemVerilog class declaration '"
          + declaration.name + "'");
}

SystemVerilogClassDeclaration
VerilogParser::parse_class_forward_declaration(
    const Token& start,
    support::ScopedName enclosing_scope) {
  SystemVerilogClassDeclaration declaration;
  declaration.standard_revision = standard_revision_;
  declaration.verilog_compatibility_profile = compatibility_profile_;
  declaration.is_forward_declaration = true;
  expect_keyword("class", false, "FSIM-SV-PARSE-256");
  const auto name = expect_identifier("forward-declared class name");
  declaration.name = name.text;
  set_class_identity(declaration, std::move(enclosing_scope));
  expect(
      TokenKind::Semicolon,
      "';' after forward class declaration",
      "FSIM-SV-PARSE-257");
  declaration.span = span_from(start, previous());
  return declaration;
}

namespace {

// Class enum constants are static properties whose initializers are
// evaluated without other class names in scope, so an implicit value
// (`previous + 1`) is rewritten over the previous literal's value.
void inline_implicit_enum_values(std::vector<Expression>& values,
    const std::vector<std::string>& names)
{
  for (std::size_t index = 1; index < values.size(); ++index) {
    auto& value = values[index];
    if (value.kind == ExpressionKind::Binary && value.text == "+"
        && value.operands.size() == 2U
        && value.operands.front().kind == ExpressionKind::Identifier
        && value.operands.front().text == names[index - 1U]) {
      value.operands.front() = values[index - 1U];
    }
  }
}

}  // namespace

bool VerilogParser::parse_class_property(
    SystemVerilogClassDeclaration& declaration,
    const Token& start) {
  auto visibility = SystemVerilogClassVisibility::Public;
  bool is_static = false;
  bool is_const = false;
  bool is_rand = false;
  bool is_randc = false;
  bool saw_qualifier = false;
  bool virtual_interface = false;
  for (;;) {
    if (match_keyword("local")) {
      visibility = SystemVerilogClassVisibility::Local;
      saw_qualifier = true;
    } else if (match_keyword("protected")) {
      visibility = SystemVerilogClassVisibility::Protected;
      saw_qualifier = true;
    } else if (match_keyword("static")) {
      is_static = true;
      saw_qualifier = true;
    } else if (match_keyword("const")) {
      is_const = true;
      saw_qualifier = true;
    } else if (match_keyword("rand")) {
      is_rand = true;
      saw_qualifier = true;
    } else if (match_keyword("randc")) {
      is_randc = true;
      saw_qualifier = true;
    } else {
      break;
    }
  }
  if (match_keyword("virtual")) {
    virtual_interface = true;
    saw_qualifier = true;
  }
  const bool declared_var = match_keyword("var");
  if (is_rand && is_randc) {
    error(
        start,
        "FSIM-SV-SEM-169",
        "a class property cannot be both rand and randc");
  }

  const bool built_in =
      keyword("string") || keyword("byte") || keyword("shortint")
      || keyword("shortreal") || keyword("real")
      || keyword("realtime") || keyword("chandle") || keyword("event")
      || keyword("enum") || keyword("struct") || keyword("union")
      || keyword("longint") || keyword("time") || keyword("integer")
      || keyword("int") || keyword("logic") || keyword("reg")
      || keyword("bit") || keyword("signed") || keyword("unsigned")
      || at(TokenKind::LeftBracket);
  // `var type(e) p;`: a property declared through a type reference (IEEE
  // 1800-2023 6.23, 8.3).
  const bool type_reference = language_ == Language::SystemVerilog2017
      && keyword("type") && at(TokenKind::LeftParen, 1);
  if (!virtual_interface && !type_reference
      && !built_in && !is_named_type_reference_start()) {
    if (saw_qualifier) {
      error(
          current(),
          "FSIM-SV-PARSE-260",
          "expected a data type after class property qualifiers");
    }
    return false;
  }

  Type common_type;
  if (type_reference) {
    const auto type_start = current();
    common_type = *parse_type_operator_type();
    if (!declared_var) {
      report_type_reference_without_var(type_start);
    }
  } else {
    common_type = virtual_interface
        ? parse_virtual_interface_type(start)
        : parse_parameter_type();
  }
  // An anonymous enumeration's literals are class constants (8.23).
  if (common_type.named_type.empty()
      && common_type.enumeration_literals.size()
          == common_type.systemverilog_enumeration_values.size()) {
    auto values = common_type.systemverilog_enumeration_values;
    inline_implicit_enum_values(values, common_type.enumeration_literals);
    for (std::size_t index = 0;
         index < common_type.enumeration_literals.size(); ++index) {
      SystemVerilogClassProperty literal;
      literal.declaration = VariableDeclaration{
          common_type.enumeration_literals[index],
          common_type,
          std::optional<Expression>{values[index]},
          common_type.systemverilog_enumeration_values[index].span};
      literal.is_static = true;
      literal.is_const = true;
      literal.is_parameter = true;
      literal.span = literal.declaration.span;
      declaration.properties.push_back(std::move(literal));
    }
    // Its hidden typedef defines the properties' type, as a module's does.
    std::vector<EnumLiteralDeclaration> literals;
    for (std::size_t index = 0;
         index < common_type.enumeration_literals.size(); ++index) {
      const auto& value = common_type.systemverilog_enumeration_values[index];
      literals.push_back(
          {common_type.enumeration_literals[index], value, value.span});
    }
    if (!literals.empty()) {
      declaration.type_aliases.push_back(
          {anonymous_enumeration_type_name(literals.front().name),
              common_type, span_from(start, previous()), std::move(literals),
              TypeDeclarationKind::SystemVerilogTypedef, {}, {}, {}, false});
    }
  }
  for (;;) {
    const auto name = expect_identifier("class property name");
    auto type = common_type;
    (void)parse_optional_container_dimension(type);
    std::optional<Expression> initializer;
    if (match(TokenKind::Assign)) {
      initializer = parse_expression();
    }
    const bool duplicate = std::ranges::any_of(
        declaration.properties,
        [&](const SystemVerilogClassProperty& property) {
          return property.declaration.name == name.text;
        });
    if (duplicate) {
      error(
          name,
          "FSIM-SV-SEM-170",
          "duplicate class property declaration '" + name.text + "'");
    } else {
      const auto span = cover(start.span, previous().span);
      // `arr.size` in a method calls the property's method (IEEE
      // 1800-2017 13.4.5).
      if (type.systemverilog_container) {
        unit_container_names_.insert(name.text);
      }
      SystemVerilogClassProperty property;
      property.declaration = VariableDeclaration{
          name.text,
          std::move(type),
          std::move(initializer),
          span};
      property.declaration.systemverilog_declared_order
          = systemverilog_source_order();
      property.visibility = visibility;
      property.is_static = is_static;
      property.is_const = is_const;
      property.is_rand = is_rand;
      property.is_randc = is_randc;
      property.span = span;
      declaration.properties.push_back(std::move(property));
    }
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after class property declaration",
      "FSIM-SV-PARSE-261");
  return true;
}

SystemVerilogClassMethod VerilogParser::parse_class_method(
    const Token& start,
    const SystemVerilogClassMethodKind kind,
    const SystemVerilogClassVisibility visibility,
    const bool is_static,
    const bool is_virtual,
    const bool is_pure,
    const bool is_final,
    const bool is_extern,
    const support::ScopedName& owner_identity) {
  SystemVerilogClassMethod method;
  method.standard_revision = standard_revision_;
  method.verilog_compatibility_profile = compatibility_profile_;
  method.kind = kind;
  method.visibility = visibility;
  method.is_static = is_static;
  method.is_virtual = is_virtual || is_pure;
  method.is_pure = is_pure;
  method.is_final = is_final;
  method.is_extern = is_extern;
  const bool prototype = is_extern || is_pure;
  if (kind == SystemVerilogClassMethodKind::Task) {
    auto task = parse_task(start, prototype, true);
    method.name = std::move(task.name);
    method.name_path = std::move(task.name_path);
    method.type_aliases = std::move(task.type_aliases);
    method.variables = std::move(task.variables);
    method.statements = std::move(task.statements);
    method.lifetime = task.lifetime_explicit
        ? task.automatic
            ? SystemVerilogClassLifetime::Automatic
            : SystemVerilogClassLifetime::Static
        : SystemVerilogClassLifetime::Inherited;
    for (auto& argument : task.arguments) {
      FunctionArgument retained{
          std::move(argument.name),
          std::move(argument.type),
          argument.direction,
          std::move(argument.span),
          argument.reference,
          std::move(argument.default_value),
          false,
          argument.const_reference,
          argument.static_reference};
      method.arguments.push_back(std::move(retained));
    }
    method.span = std::move(task.span);
  } else {
    // A constructor declares its formals only in a parenthesized list
    // (IEEE 1800-2017 A.1.9 class_constructor_declaration).
    bool header_without_ports = false;
    for (std::size_t offset = 0; offset < 8U; ++offset) {
      if (keyword("new", offset)) {
        header_without_ports = at(TokenKind::Semicolon, offset + 1U);
        break;
      }
      if (at(TokenKind::Semicolon, offset)) {
        break;
      }
    }
    auto function = parse_function(start, prototype, true);
    if (header_without_ports && !function.arguments.empty()) {
      error(
          start,
          "FSIM-SV-PARSE-001",
          "a class constructor declares its arguments in a parenthesized "
          "port list");
    }
    method.name = std::move(function.name);
    method.name_path = std::move(function.name_path);
    // `new`, or `C::new` defined out of block (its own identifier, 8.24).
    method.kind = callable_own_name(method) == "new"
        ? SystemVerilogClassMethodKind::Constructor
        : SystemVerilogClassMethodKind::Function;
    method.return_type = std::move(function.return_type);
    method.arguments = std::move(function.arguments);
    method.type_aliases = std::move(function.type_aliases);
    method.variables = std::move(function.variables);
    method.statements = std::move(function.statements);
    method.lifetime = function.lifetime_explicit
        ? function.automatic
            ? SystemVerilogClassLifetime::Automatic
            : SystemVerilogClassLifetime::Static
        : SystemVerilogClassLifetime::Inherited;
    method.span = std::move(function.span);
  }
  method.defined = !prototype;
  method.identity_path = owner_identity.child(method.name);
  method.canonical_identity = support::spelled(method.identity_path);
  if (is_pure && !is_virtual) {
    error(
        start,
        "FSIM-SV-SEM-171",
        "a pure class method must also be virtual");
  }
  return method;
}

SystemVerilogClassMethod VerilogParser::parse_class_out_of_block_method(
    const Token& start,
    const SystemVerilogClassMethodKind kind) {
  auto method = parse_class_method(
      start,
      kind,
      SystemVerilogClassVisibility::Public,
      false,
      false,
      false,
      false,
      false,
      {});
  method.out_of_block_definition = true;
  method.identity_path = method.name_path;
  method.canonical_identity = method.name;
  if (!method.name_path.scoped()) {
    error(
        start,
        "FSIM-SV-SEM-172",
        "an out-of-block class method definition requires a "
        "class-qualified name");
  }
  return method;
}

Expression VerilogParser::parse_dist_list(Expression subject)
{
    const auto dist = advance();
    expect(
        TokenKind::LeftBrace,
        "'{' after dist",
        "FSIM-SV-PARSE-268");
    std::vector<Expression> operands;
    operands.push_back(std::move(subject));
    while (!at_end() && !at(TokenKind::RightBrace)) {
        Expression choice;
        if (match(TokenKind::LeftBracket)) {
            const auto range_start = previous();
            auto low = parse_expression();
            expect(
                TokenKind::Colon,
                "':' in dist range",
                "FSIM-SV-PARSE-269");
            auto high = parse_expression();
            expect(
                TokenKind::RightBracket,
                "']' after dist range",
                "FSIM-SV-PARSE-270");
            choice = marked_expression(
                support::ExpressionMarker::inside_range, { },
                { std::move(low), std::move(high) },
                cover(range_start.span, previous().span));
        } else {
            choice = parse_expression();
        }
        auto weight_kind = support::ExpressionMarker::constraint_dist_equal;
        std::optional<Expression> weight;
        if (match(TokenKind::ColonEqual)) {
            weight_kind = support::ExpressionMarker::constraint_dist_equal;
        } else if (match(TokenKind::Colon)) {
            expect(
                TokenKind::Slash,
                "'/' after ':' in dist weight",
                "FSIM-SV-PARSE-271");
            weight_kind = support::ExpressionMarker::constraint_dist_divide;
        } else if (at(TokenKind::Comma)
            || at(TokenKind::RightBrace)) {
            // An item without a weight has weight `:= 1` (IEEE
            // 1800-2017 18.5.4).
            weight_kind = support::ExpressionMarker::constraint_dist_equal;
            weight = Expression {
                ExpressionKind::IntegerLiteral, "1", { },
                choice.span };
        } else {
            error(
                current(),
                "FSIM-SV-PARSE-272",
                "a dist item requires ':=' or ':/' weight syntax");
            weight_kind = support::ExpressionMarker::constraint_dist_equal;
        }
        if (!weight) {
            weight = parse_expression();
        }
        const auto item_span = cover(dist.span, weight->span);
        operands.push_back(marked_expression(
            weight_kind, { },
            { std::move(choice), std::move(*weight) },
            item_span));
        if (!match(TokenKind::Comma))
            break;
    }
    expect(
        TokenKind::RightBrace,
        "'}' after dist list",
        "FSIM-SV-PARSE-273");
    return Expression {
        ExpressionKind::Call,
        "dist",
        std::move(operands),
        cover(dist.span, previous().span)
    };
}

std::vector<Expression> VerilogParser::parse_constraint_block_expressions(
    const std::string_view close_message,
    std::string close_code)
{
    ++constraint_parse_depth_;
    struct ConstraintDepth {
        std::size_t& depth;
        ~ConstraintDepth() { --depth; }
    } constraint_depth { constraint_parse_depth_ };
    std::function<Expression()> parse_constraint_item;
    std::function<Expression()> parse_constraint_set;
    const auto parse_plain_constraint = [&]() {
        // `disable soft v;` (IEEE 1800-2017 18.5.14.2).
        if (keyword("disable") && current(1).text == "soft") {
            const auto disable_token = advance();
            (void)advance();
            auto target = parse_expression();
            expect(TokenKind::Semicolon, "';' after disable soft",
                "FSIM-SV-PARSE-265");
            const auto span = cover(disable_token.span, previous().span);
            return marked_expression(
                support::ExpressionMarker::constraint_disable_soft, { },
                { std::move(target) }, span);
        }
        const auto soft = keyword("soft")
            || (at(TokenKind::Identifier)
                && current().text == "soft"
                && at(TokenKind::Identifier, 1));
        std::optional<Token> soft_token;
        if (soft) {
            soft_token = advance();
            (void)require_standard(
                "a soft constraint",
                StandardRevision::SystemVerilog2012,
                *soft_token,
                "FSIM-SV-PARSE-349");
        }
        auto expression = parse_expression();
        if (keyword("dist")) {
            expression = parse_dist_list(std::move(expression));
        }
        if (soft_token) {
            const auto soft_span = cover(soft_token->span, expression.span);
            expression = Expression {
                ExpressionKind::Call,
                "soft",
                { std::move(expression) },
                soft_span
            };
        }
        if (match(TokenKind::ThinArrow)) {
            auto consequent = parse_constraint_set();
            const auto implication_span = cover(expression.span, consequent.span);
            return marked_expression(
                support::ExpressionMarker::constraint_implies, { },
                { std::move(expression), std::move(consequent) },
                implication_span);
        }
        expect(
            TokenKind::Semicolon,
            "';' after class constraint expression",
            "FSIM-SV-PARSE-265");
        return expression;
    };
    parse_constraint_set = [&]() {
        if (!match(TokenKind::LeftBrace))
            return parse_constraint_item();
        const auto block_start = previous();
        std::vector<Expression> items;
        while (!at_end() && !at(TokenKind::RightBrace)) {
            items.push_back(parse_constraint_item());
        }
        expect(
            TokenKind::RightBrace,
            "'}' after structured constraint set",
            "FSIM-SV-PARSE-274");
        return marked_expression(
            support::ExpressionMarker::constraint_block, { },
            std::move(items),
            cover(block_start.span, previous().span));
    };
    parse_constraint_item = [&]() {
        if (match_keyword("unique")) {
            const auto unique_token = previous();
            (void)require_standard(
                "a unique constraint",
                StandardRevision::SystemVerilog2012,
                unique_token,
                "FSIM-SV-PARSE-349");
            expect(
                TokenKind::LeftBrace,
                "'{' after unique",
                "FSIM-SV-PARSE-377");
            std::vector<Expression> operands;
            if (at(TokenKind::RightBrace)) {
                error(
                    current(),
                    "FSIM-SV-PARSE-378",
                    "a unique constraint requires at least one item");
            } else {
                do {
                    operands.push_back(parse_expression());
                } while (match(TokenKind::Comma));
            }
            expect(
                TokenKind::RightBrace,
                "'}' after unique constraint items",
                "FSIM-SV-PARSE-379");
            expect(
                TokenKind::Semicolon,
                "';' after unique constraint",
                "FSIM-SV-PARSE-380");
            return marked_expression(
                support::ExpressionMarker::constraint_unique, { },
                std::move(operands),
                cover(unique_token.span, previous().span));
        }
        if (match_keyword("solve")) {
            const auto solve_token = previous();
            std::vector<Expression> earlier;
            do {
                earlier.push_back(parse_expression());
            } while (match(TokenKind::Comma));
            if (!match_keyword("before")) {
                error(
                    current(),
                    "FSIM-SV-PARSE-279",
                    "a solve-order constraint requires 'before'");
            }
            std::vector<Expression> later;
            do {
                later.push_back(parse_expression());
            } while (match(TokenKind::Comma));
            expect(
                TokenKind::Semicolon,
                "';' after solve-before constraint",
                "FSIM-SV-PARSE-280");
            auto earlier_list = marked_expression(
                support::ExpressionMarker::constraint_solve_list, { },
                std::move(earlier), solve_token.span);
            auto later_list = marked_expression(
                support::ExpressionMarker::constraint_solve_list, { },
                std::move(later), previous().span);
            return marked_expression(
                support::ExpressionMarker::constraint_solve_before, { },
                { std::move(earlier_list), std::move(later_list) },
                cover(solve_token.span, previous().span));
        }
        if (match_keyword("if")) {
            const auto if_token = previous();
            expect(
                TokenKind::LeftParen,
                "'(' after constraint if",
                "FSIM-SV-PARSE-275");
            auto condition = parse_expression();
            expect(
                TokenKind::RightParen,
                "')' after constraint if condition",
                "FSIM-SV-PARSE-276");
            auto when_true = parse_constraint_set();
            std::vector<Expression> operands;
            operands.push_back(std::move(condition));
            operands.push_back(std::move(when_true));
            if (match_keyword("else")) {
                operands.push_back(parse_constraint_set());
            }
            const auto item_span = cover(if_token.span, operands.back().span);
            return marked_expression(
                support::ExpressionMarker::constraint_if, { },
                std::move(operands), item_span);
        }
        if (match_keyword("foreach")) {
            const auto foreach_token = previous();
            expect(
                TokenKind::LeftParen,
                "'(' after constraint foreach",
                "FSIM-SV-PARSE-277");
            // `foreach (a[i, j])` iterates `a[i]` and, within it, `a[i][j]`
            // (IEEE 1800-2017 18.5.8.1, 12.7.3). The loop-variable list is
            // read as `a[i][j]` and the loops nest.
            std::size_t loop_variables = 1;
            {
                std::size_t depth { };
                std::optional<std::size_t> list_open;
                for (auto at_index = index_; at_index < tokens_.size();
                     ++at_index) {
                    const auto kind = tokens_[at_index].kind;
                    if (kind == TokenKind::LeftParen
                        || kind == TokenKind::LeftBracket
                        || kind == TokenKind::LeftBrace) {
                        if (kind == TokenKind::LeftBracket && depth == 0U) {
                            list_open = at_index;
                        }
                        ++depth;
                    } else if (kind == TokenKind::RightParen
                        || kind == TokenKind::RightBracket
                        || kind == TokenKind::RightBrace) {
                        if (depth == 0U) {
                            break;
                        }
                        --depth;
                    } else if (kind == TokenKind::Comma && depth == 1U
                        && list_open
                        && tokens_[at_index - 1U].kind
                            == TokenKind::Identifier
                        && at_index + 1U < tokens_.size()
                        && tokens_[at_index + 1U].kind
                            == TokenKind::Identifier) {
                        auto close = tokens_[at_index];
                        close.kind = TokenKind::RightBracket;
                        close.text = "]";
                        auto open = close;
                        open.kind = TokenKind::LeftBracket;
                        open.text = "[";
                        tokens_[at_index] = close;
                        tokens_.insert(tokens_.begin()
                                + static_cast<std::ptrdiff_t>(at_index) + 1,
                            open);
                        // The `][` pair keeps the list at depth one, so a
                        // third and later loop variable splits the same way.
                        ++at_index;
                        ++loop_variables;
                    }
                }
            }
            auto selection = parse_expression();
            expect(
                TokenKind::RightParen,
                "')' after constraint foreach selection",
                "FSIM-SV-PARSE-278");
            auto body = parse_constraint_set();
            const auto item_span = cover(foreach_token.span, body.span);
            auto result = marked_expression(
                support::ExpressionMarker::constraint_foreach, { },
                { selection, std::move(body) }, item_span);
            // Wrap each outer dimension around the loop over its elements.
            const auto* outer = &selection;
            for (std::size_t level = 1; level < loop_variables; ++level) {
                if (outer->kind != ExpressionKind::Index
                    || outer->operands.empty()) {
                    break;
                }
                outer = &outer->operands.front();
                result = marked_expression(
                    support::ExpressionMarker::constraint_foreach, { },
                    { *outer, std::move(result) }, item_span);
            }
            return result;
        }
        return parse_plain_constraint();
    };
    std::vector<Expression> expressions;
    while (!at_end() && !at(TokenKind::RightBrace)) {
        expressions.push_back(parse_constraint_item());
    }
    expect(
        TokenKind::RightBrace,
        close_message,
        std::move(close_code));
    return expressions;
}

SystemVerilogClassConstraint VerilogParser::parse_class_constraint(
    const Token& start,
    const support::ScopedName& owner_identity,
    const SystemVerilogClassVisibility visibility,
    const bool is_static,
    const bool is_pure,
    const bool is_extern)
{
    SystemVerilogClassConstraint constraint;
    constraint.visibility = visibility;
    constraint.is_static = is_static;
    constraint.is_pure = is_pure;
    constraint.is_extern = is_extern;
    const auto name = expect_identifier("class constraint name");
    constraint.name = name.text;
    constraint.identity_path = owner_identity.child(constraint.name);
    constraint.canonical_identity = support::spelled(constraint.identity_path);
    // `constraint c;` is an implicit external prototype (18.5.1).
    if (is_extern || is_pure || at(TokenKind::Semicolon)) {
        expect(
            TokenKind::Semicolon,
            "';' after class constraint prototype",
            "FSIM-SV-PARSE-263");
        constraint.defined = false;
        constraint.span = span_from(start, previous());
        return constraint;
    }
    expect(
        TokenKind::LeftBrace,
        "'{' before class constraint block",
        "FSIM-SV-PARSE-264");
    constraint.expressions = parse_constraint_block_expressions(
        "'}' after constraint block", "FSIM-SV-PARSE-266");
    constraint.span = span_from(start, previous());
    return constraint;
}

SystemVerilogClassDeclaration VerilogParser::parse_class(
    const Token& start,
    support::ScopedName enclosing_scope,
    const bool virtual_class,
    const bool interface_class) {
  SystemVerilogClassDeclaration declaration;
  // Class method typedefs stay named; class resolution specializes them.
  struct ClassDepth {
    std::size_t& depth;
    explicit ClassDepth(std::size_t& target) : depth(target) { ++depth; }
    ClassDepth(const ClassDepth&) = delete;
    ClassDepth& operator=(const ClassDepth&) = delete;
    ~ClassDepth() { --depth; }
  } class_depth { class_parse_depth_ };
  // Names in a class body resolve to class members, never to implicit nets
  // of the enclosing module (IEEE 1800-2017 6.10).
  struct ImplicitNetScope {
    std::vector<ImplicitNetReference>& references;
    std::size_t count;
    ~ImplicitNetScope() { references.resize(count); }
  } implicit_net_scope { implicit_net_references_,
      implicit_net_references_.size() };
  declaration.standard_revision = standard_revision_;
  declaration.verilog_compatibility_profile = compatibility_profile_;
  declaration.is_virtual = virtual_class || interface_class;
  declaration.is_interface = interface_class;
  if (match_keyword("automatic")) {
    declaration.lifetime = SystemVerilogClassLifetime::Automatic;
  } else if (match_keyword("static")) {
    declaration.lifetime = SystemVerilogClassLifetime::Static;
  }
  // A final specifier forbids derived classes (IEEE 1800-2023 8.20); no
  // other construct of this design names it.
  if (at(TokenKind::Colon) && keyword("final", 1)) {
    advance();
    advance();
  }

  const auto name = expect_identifier("class name");
  declaration.name = name.text;
  set_class_identity(declaration, std::move(enclosing_scope));
  std::optional<SystemVerilogDeclaredNames::Scope> body_names {
      std::in_place, declared_names_ };

  if (match(TokenKind::Hash)) {
    DesignUnit parameter_owner;
    parse_parameter_port_list(parameter_owner, previous(), true);
    declaration.parameters = std::move(parameter_owner.parameters);
  }

  const auto parse_selected_name = [&]() {
    const auto first = expect_identifier("class type name");
    auto selected = support::scoped_name(first.text);
    auto span = first.span;
    while (match(TokenKind::Scope)) {
      const auto suffix = expect_identifier("selected class type name");
      selected.components.push_back(suffix.text);
      span = cover(span, suffix.span);
    }
    return std::pair{std::move(selected), std::move(span)};
  };
  const auto parse_base = [&]() {
    auto [selected, span] = parse_selected_name();
    SystemVerilogClassBase base;
    base.name = support::spelled(selected);
    base.name_path = std::move(selected);
    base.span = std::move(span);
    if (match(TokenKind::Hash)) {
      const auto hash = previous();
      Instance actual_owner;
      parse_parameter_overrides(actual_owner, hash);
      for (auto& actual : actual_owner.parameter_overrides) {
        SystemVerilogClassParameterActual retained;
        retained.name = actual.name.value_or(std::string{});
        retained.value = std::move(actual.value);
        retained.type_actual = std::move(actual.type_value);
        retained.span = std::move(actual.span);
        base.parameter_actuals.push_back(std::move(retained));
      }
      base.span = cover(base.span, previous().span);
    }
    return base;
  };

  // Arguments after the base class name are passed to the base
  // constructor, as by `super.new(...)` (IEEE 1800-2017 8.17).
  std::vector<Token> base_constructor_arguments;
  if (match_keyword("extends")) {
    declaration.base = parse_base();
    declared_names_.inherit(
        named_class_identity(declaration.base->name_path), &*body_names);
    if (!interface_class && at(TokenKind::LeftParen)) {
      std::size_t depth {};
      do {
        if (at(TokenKind::LeftParen)) {
          ++depth;
        } else if (at(TokenKind::RightParen)) {
          --depth;
        }
        base_constructor_arguments.push_back(advance());
      } while (depth != 0U && !at_end());
      // The same tokens, parsed once more for the class relation (VPI): the
      // arguments between the parentheses, positional or `.name(expr)`.
      // The synthesized `super.new(...)` parses them again and reports
      // their errors, so this pass drops the diagnostics it adds.
      if (base_constructor_arguments.size() > 2U && declaration.base) {
        const auto saved_diagnostics = diagnostics_.size();
        auto source = base_constructor_arguments;
        Token end;
        end.kind = TokenKind::EndOfFile;
        end.span = base_constructor_arguments.back().span;
        source.push_back(std::move(end));
        const SavedTokenReading reading { *this, std::move(source) };
        index_ = 1U;
        while (!at(TokenKind::RightParen) && !at_end()) {
          std::string argument_name;
          if (match(TokenKind::Dot)) {
            if (!at(TokenKind::Identifier)) {
              break;
            }
            argument_name = advance().text;
            if (!match(TokenKind::LeftParen)) {
              break;
            }
            declaration.base->constructor_arguments.push_back(
                parse_expression());
            declaration.base->constructor_argument_names.push_back(
                std::move(argument_name));
            if (!match(TokenKind::RightParen)) {
              break;
            }
          } else {
            declaration.base->constructor_arguments.push_back(
                parse_expression());
            declaration.base->constructor_argument_names.emplace_back();
          }
          if (!match(TokenKind::Comma)) {
            break;
          }
        }
        diagnostics_.erase(
            diagnostics_.begin()
                + static_cast<std::ptrdiff_t>(saved_diagnostics),
            diagnostics_.end());
      }
    }
    if (interface_class) {
      while (match(TokenKind::Comma)) {
        // IEEE 1800-2012 8.26.3 lets an interface class extend several.
        (void)require_standard(
            "multiple interface-class inheritance",
            StandardRevision::SystemVerilog2012,
            previous(),
            "FSIM-SV-PARSE-369");
        declaration.extended_interfaces.push_back(parse_base());
        declared_names_.inherit(named_class_identity(
            declaration.extended_interfaces.back().name_path), &*body_names);
      }
    }
  }
  if (match_keyword("implements")
      || (at(TokenKind::Identifier)
          && current().text == "implements" && (advance(), true))) {
    (void)require_standard(
        "an implements clause",
        StandardRevision::SystemVerilog2012,
        previous(),
        "FSIM-SV-PARSE-348");
    do {
      declaration.implemented_interfaces.push_back(parse_base());
    } while (match(TokenKind::Comma));
  }
  expect(
      TokenKind::Semicolon,
      "';' after class header",
      "FSIM-SV-PARSE-258");

  while (!at_end() && !keyword("endclass")) {
    // An empty class item (IEEE 1800-2017 8.3).
    if (match(TokenKind::Semicolon)) {
      continue;
    }
    if (keyword("localparam") || keyword("parameter")) {
      const auto parameter_start = advance();
      DesignUnit parameter_owner;
      parse_parameter_group(
          parameter_owner, true, false, parameter_start, false);
      for (auto& parameter : parameter_owner.parameters) {
        const bool duplicate = std::ranges::any_of(
            declaration.properties,
            [&](const SystemVerilogClassProperty& property) {
              return property.declaration.name == parameter.name;
            });
        if (duplicate) {
          error(
              parameter_start,
              "FSIM-SV-SEM-170",
              "duplicate class property declaration '"
                  + parameter.name + "'");
          continue;
        }
        // A type parameter of the class body is a type, not a property
        // (IEEE 1800-2017 8.25).
        if (parameter.kind == ParameterKind::Type && parameter.default_type) {
          TypeAliasDeclaration alias;
          alias.name = std::move(parameter.name);
          alias.type = std::move(*parameter.default_type);
          alias.span = parameter.span;
          declaration.type_aliases.push_back(std::move(alias));
          continue;
        }
        SystemVerilogClassProperty property;
        property.declaration = VariableDeclaration{
            std::move(parameter.name),
            std::move(parameter.type),
            std::optional<Expression>{
                std::move(parameter.default_value)},
            parameter.span};
        property.is_static = true;
        property.is_const = true;
        property.is_parameter = true;
        property.span = parameter.span;
        declaration.properties.push_back(std::move(property));
      }
      continue;
    }
    if (match_keyword("typedef")) {
      const auto nested_start = previous();
      if (keyword("class")) {
        add_class_declaration(
            declaration.nested_classes,
            parse_class_forward_declaration(
                nested_start, declaration.identity_path),
            nested_start);
      } else {
        DesignUnit type_owner;
        parse_typedef(type_owner, nested_start);
        // A class scope declares each name once (IEEE 1800-2017 8.3).
        for (const auto& alias : type_owner.type_aliases) {
          if (std::ranges::any_of(declaration.properties,
                  [&](const SystemVerilogClassProperty& property) {
                    return property.declaration.name == alias.name;
                  })) {
            error(nested_start, "FSIM-SV-SEM-170",
                "class type '" + alias.name + "' has the name of a class property");
          }
        }
        declaration.type_aliases.insert(
            declaration.type_aliases.end(),
            std::make_move_iterator(type_owner.type_aliases.begin()),
            std::make_move_iterator(type_owner.type_aliases.end()));
        // The literals of a class-scope enum are class constants, visible
        // in methods and through `obj.A` or `C::A` (IEEE 1800-2017 8.23).
        std::vector<Expression> literal_values;
        std::vector<std::string> literal_names;
        for (const auto& literal : type_owner.parameters) {
          literal_values.push_back(literal.default_value);
          literal_names.push_back(literal.name);
        }
        inline_implicit_enum_values(literal_values, literal_names);
        for (std::size_t index = 0; index < type_owner.parameters.size();
             ++index) {
          auto& literal = type_owner.parameters[index];
          literal.default_value = std::move(literal_values[index]);
          SystemVerilogClassProperty property;
          property.declaration = VariableDeclaration{
              literal.name,
              std::move(literal.type),
              std::optional<Expression>{std::move(literal.default_value)},
              literal.span};
          property.is_static = true;
          property.is_const = true;
          property.is_parameter = true;
          property.span = literal.span;
          declaration.properties.push_back(std::move(property));
        }
      }
      continue;
    }
    if (keyword("virtual") && keyword("class", 1)) {
      const auto qualifier = advance();
      if (match_keyword("class")) {
        add_class_declaration(
            declaration.nested_classes,
            parse_class(
                previous(), declaration.identity_path, true),
            qualifier);
      } else {
        error(
            qualifier,
            "FSIM-SV-PARSE-254",
            "class-member 'virtual' must introduce a nested class or "
            "qualify a method");
        skip_to_semicolon();
      }
      continue;
    }
    if (match_keyword("interface")) {
      const auto qualifier = previous();
      if (match_keyword("class")) {
        error(
            qualifier,
            "FSIM-SV-SEM-245",
            "an interface class cannot be nested in another class");
        add_class_declaration(
            declaration.nested_classes,
            parse_class(
                previous(), declaration.identity_path, false, true),
            qualifier);
      } else {
        error(
            qualifier,
            "FSIM-SV-PARSE-255",
            "class-member 'interface' must introduce an interface class");
        skip_to_semicolon();
      }
      continue;
    }
    if (match_keyword("class")) {
      const auto nested_start = previous();
      add_class_declaration(
          declaration.nested_classes,
          parse_class(nested_start, declaration.identity_path),
          nested_start);
      continue;
    }
    if (at(TokenKind::Identifier)
        && current().text == "covergroup") {
      const auto covergroup_start = advance();
      add_covergroup_declaration(
          declaration.covergroups,
          parse_covergroup_declaration(
              covergroup_start,
              SystemVerilogCovergroupOwnerKind::Class),
          covergroup_start);
      continue;
    }

    const auto method_prefix = [&]() {
      std::size_t lookahead = 0;
      while (contains_word(
          {"local", "protected", "static", "virtual", "pure", "final",
           "extern"},
          current(lookahead).text)) {
        ++lookahead;
      }
      return keyword("function", lookahead)
          || keyword("task", lookahead);
    };
    if (method_prefix()) {
      const auto method_start = current();
      auto visibility = SystemVerilogClassVisibility::Public;
      bool is_static = false;
      bool is_virtual = false;
      bool is_pure = false;
      bool is_final = false;
      bool is_extern = false;
      for (;;) {
        if (match_keyword("local")) {
          visibility = SystemVerilogClassVisibility::Local;
        } else if (match_keyword("protected")) {
          visibility = SystemVerilogClassVisibility::Protected;
        } else if (match_keyword("static")) {
          is_static = true;
        } else if (match_keyword("virtual")) {
          is_virtual = true;
        } else if (match_keyword("pure")) {
          is_pure = true;
        } else if (match_keyword("final")) {
          is_final = true;
        } else if (match_keyword("extern")) {
          is_extern = true;
        } else {
          break;
        }
      }
      const auto kind = match_keyword("task")
          ? SystemVerilogClassMethodKind::Task
          : (expect_keyword(
                 "function", false, "FSIM-SV-PARSE-262"),
             SystemVerilogClassMethodKind::Function);
      // Dynamic override specifiers `:initial`, `:extends` and `:final`
      // (IEEE 1800-2023 8.20) only restrict which declarations are legal;
      // they do not change the method's behavior.
      while (at(TokenKind::Colon)
          && (keyword("initial", 1) || keyword("extends", 1)
              || keyword("final", 1))) {
        advance();
        advance();
      }
      declaration.methods.push_back(parse_class_method(
          method_start,
          kind,
          visibility,
          is_static,
          is_virtual,
          is_pure,
          is_final,
          is_extern,
          declaration.identity_path));
      continue;
    }

    const auto constraint_prefix = [&]() {
      std::size_t lookahead = 0;
      while (contains_word(
          {"local", "protected", "static", "pure", "extern"},
          current(lookahead).text)) {
        ++lookahead;
      }
      return keyword("constraint", lookahead);
    };
    if (constraint_prefix()) {
      const auto constraint_start = current();
      auto visibility = SystemVerilogClassVisibility::Public;
      bool is_static = false;
      bool is_pure = false;
      bool is_extern = false;
      for (;;) {
        if (match_keyword("local")) {
          visibility = SystemVerilogClassVisibility::Local;
        } else if (match_keyword("protected")) {
          visibility = SystemVerilogClassVisibility::Protected;
        } else if (match_keyword("static")) {
          is_static = true;
        } else if (match_keyword("pure")) {
          is_pure = true;
        } else if (match_keyword("extern")) {
          is_extern = true;
        } else {
          break;
        }
      }
      expect_keyword("constraint", false, "FSIM-SV-PARSE-267");
      auto constraint = parse_class_constraint(
          constraint_start,
          declaration.identity_path,
          visibility,
          is_static,
          is_pure,
          is_extern);
      const bool duplicate = std::ranges::any_of(
          declaration.constraints,
          [&](const SystemVerilogClassConstraint& existing) {
            return existing.name == constraint.name;
          });
      if (duplicate) {
        error(
            constraint_start,
            "FSIM-SV-SEM-173",
            "duplicate class constraint declaration '"
                + constraint.name + "'");
      } else {
        declaration.constraints.push_back(std::move(constraint));
      }
      continue;
    }

    const auto member_start = current();
    if (parse_class_property(declaration, member_start)) {
      continue;
    }

    const auto unsupported = advance();
    error(
        unsupported,
        "FSIM-SV-UNSUPPORTED-045",
        "class members are implemented after the class declaration "
        "foundation");
    skip_to_semicolon();
  }

  if (!base_constructor_arguments.empty()) {
    const auto& anchor = base_constructor_arguments.front();
    const auto synthetic = [&](const TokenKind kind, std::string text) {
      Token token;
      token.kind = kind;
      token.text = std::move(text);
      token.span = anchor.span;
      return token;
    };
    auto constructor = std::ranges::find_if(
        declaration.methods,
        [](const SystemVerilogClassMethod& method) {
          return method.kind == SystemVerilogClassMethodKind::Constructor;
        });
    std::vector<Token> tokens;
    if (constructor == declaration.methods.end()) {
      tokens = {synthetic(TokenKind::Identifier, "function"),
          synthetic(TokenKind::Identifier, "new"),
          synthetic(TokenKind::LeftParen, "("),
          synthetic(TokenKind::RightParen, ")"),
          synthetic(TokenKind::Semicolon, ";")};
    }
    tokens.push_back(synthetic(TokenKind::Identifier, "super"));
    tokens.push_back(synthetic(TokenKind::Dot, "."));
    tokens.push_back(synthetic(TokenKind::Identifier, "new"));
    tokens.insert(tokens.end(), base_constructor_arguments.begin(),
        base_constructor_arguments.end());
    tokens.push_back(synthetic(TokenKind::Semicolon, ";"));
    if (constructor == declaration.methods.end()) {
      tokens.push_back(synthetic(TokenKind::Identifier, "endfunction"));
    }
    tokens.push_back(synthetic(TokenKind::EndOfFile, ""));
    const SavedTokenReading reading { *this, std::move(tokens) };
    if (constructor == declaration.methods.end()) {
      const auto method_start = advance();
      declaration.methods.push_back(parse_class_method(
          method_start,
          SystemVerilogClassMethodKind::Function,
          SystemVerilogClassVisibility::Public,
          false, false, false, false, false,
          declaration.identity_path));
    } else if (auto call = parse_statement()) {
      constructor->statements.insert(
          constructor->statements.begin(), std::move(*call));
    }
  }

  expect_keyword("endclass", false, "FSIM-SV-PARSE-259");
  if (match(TokenKind::Colon)) {
    const auto end_name = expect_identifier("class name after endclass");
    declaration.end_name = end_name.text;
    if (end_name.text != declaration.name) {
      error(
          end_name,
          "FSIM-SV-SEM-168",
          "class end name does not match '" + declaration.name + "'");
    }
  }
  declaration.span = span_from(start, previous());
  check_class_randomization_rules(declaration);
  declared_names_.retain_class(declaration.canonical_identity, *body_names);
  body_names.reset();
  declared_names_.declare_class(
      declaration.name, declaration.canonical_identity);
  return declaration;
}

// IEEE 1800-2017 18.6.3, 18.8, 18.9 and 18.13: the randomization methods
// are built in and cannot be overridden; 18.5.4, 18.5.10 and 18.5.14.1: a
// randc variable takes no distribution, solve-order, or soft constraint.
void VerilogParser::check_class_randomization_rules(
    const SystemVerilogClassDeclaration& declaration) {
  const auto report = [&](const SourceSpan& span, std::string code,
                          std::string message) {
    Token anchor;
    anchor.span = span;
    error(anchor, std::move(code), std::move(message));
  };
  for (const auto& method : declaration.methods) {
    const std::string_view name = callable_own_name(method);
    if (name == "randomize" || name == "rand_mode"
        || name == "constraint_mode" || name == "srandom"
        || name == "get_randstate" || name == "set_randstate") {
      report(method.span, "FSIM-SV-CLASS-029",
          "the built-in method '" + std::string{name}
              + "' cannot be overridden");
    }
  }
  std::set<std::string, std::less<>> cyclic;
  for (const auto& property : declaration.properties) {
    if (property.is_randc) {
      cyclic.insert(property.declaration.name);
    }
  }
  if (cyclic.empty()) {
    return;
  }
  const std::function<bool(const Expression&)> names_cyclic =
      [&](const Expression& expression) {
        if (expression.kind == ExpressionKind::Identifier
            && cyclic.contains(expression.text)) {
          return true;
        }
        return std::ranges::any_of(expression.operands, names_cyclic);
      };
  const std::function<void(const Expression&)> check =
      [&](const Expression& expression) {
        if (expression.kind == ExpressionKind::Call) {
          const auto form = expression.text == "dist"
                  && !expression.operands.empty()
                  && names_cyclic(expression.operands.front())
              ? "a distribution constraint"
              : expression.text == "soft" && names_cyclic(expression)
              ? "a soft constraint"
              : expression.marker
                      == support::ExpressionMarker::constraint_solve_before
                  && names_cyclic(expression)
              ? "a solve-before constraint"
              : nullptr;
          if (form != nullptr) {
            report(expression.span, "FSIM-SV-CLASS-030",
                std::string{"a randc variable cannot appear in "} + form);
            return;
          }
        }
        for (const auto& operand : expression.operands) {
          check(operand);
        }
      };
  for (const auto& constraint : declaration.constraints) {
    for (const auto& expression : constraint.expressions) {
      check(expression);
    }
  }
}


// Out-of-block constraint definitions (IEEE 1800-2017 18.5.1) complete the
// prototype of the named class; an explicit `extern constraint` requires one.
void VerilogParser::link_out_of_block_constraints(ParsedDesign& design) {
  const auto report = [&](const SourceSpan& span, std::string code,
                          std::string message) {
    Token anchor;
    anchor.span = span;
    error(anchor, std::move(code), std::move(message));
  };
  std::vector<SystemVerilogClassDeclaration*> classes;
  const std::function<void(std::vector<SystemVerilogClassDeclaration>&)>
      collect = [&](std::vector<SystemVerilogClassDeclaration>& list) {
        for (auto& declaration : list) {
          classes.push_back(&declaration);
          collect(declaration.nested_classes);
        }
      };
  collect(design.systemverilog_classes);
  for (auto& unit : design.units) {
    collect(unit.systemverilog_classes);
  }
  if (compilation_unit_package_) {
    collect(compilation_unit_package_->systemverilog_classes);
  }
  for (auto& [owner, definition] : out_of_block_constraints_) {
    // A class may be recorded in more than one container (its unit and the
    // compilation-unit scope); each copy receives the definition.
    std::vector<SystemVerilogClassConstraint*> prototypes;
    for (auto* declaration : classes) {
      if (declaration->name != owner) {
        continue;
      }
      for (auto& constraint : declaration->constraints) {
        if (constraint.name == definition.name && !constraint.defined) {
          prototypes.push_back(&constraint);
        }
      }
    }
    if (prototypes.empty()) {
      report(definition.span, "FSIM-SV-CLASS-031",
          "out-of-block constraint '"
              + support::spelled(
                  support::scoped_name(owner).child(definition.name))
              + "' has no matching constraint prototype");
      continue;
    }
    for (auto* prototype : prototypes) {
      prototype->expressions = definition.expressions;
      prototype->defined = true;
      prototype->is_extern = false;
    }
  }
  out_of_block_constraints_.clear();
  for (const auto* declaration : classes) {
    for (const auto& constraint : declaration->constraints) {
      if (constraint.is_extern && !constraint.defined) {
        report(constraint.span, "FSIM-SV-CLASS-032",
            "extern constraint '"
                + support::spelled(support::scoped_name(declaration->name)
                      .child(constraint.name))
                + "' has no definition");
      }
    }
  }
}

}  // namespace fsim::frontend
