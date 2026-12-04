// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

namespace fsim::frontend {

std::string vhdl_lexical_elements(const std::vector<Token>& tokens,
    const std::size_t begin, const std::size_t end)
{
  std::string result;
  for (auto index = begin; index < end && index < tokens.size(); ++index) {
    if (index != begin) {
      result.push_back('\x1f');
    }
    const auto& token = tokens[index];
    result += token.kind == TokenKind::Identifier
            || (token.kind == TokenKind::StringLiteral && index == begin)
        ? support::canonical_vhdl_spelling(token.text)
        : token.text;
  }
  return result;
}

namespace {

// A subprogram body whose earlier declaration in the same region has the
// same designator and formal type marks must repeat its specification's
// lexical elements before VHDL-2008 (IEEE 1076-1993 2.7).
template <typename Callable>
[[nodiscard]] bool vhdl_body_conforms(
    const std::vector<Callable>& region, const Callable& body)
{
  if (!body.defined || body.vhdl_specification_lexemes.empty()) {
    return true;
  }
  const auto same_marks = [&](const Callable& declaration) {
    if (declaration.arguments.size() != body.arguments.size()) {
      return false;
    }
    for (std::size_t index = 0; index < body.arguments.size(); ++index) {
      const auto& left = declaration.arguments[index].type;
      const auto& right = body.arguments[index].type;
      if (detail::ascii_lower(left.spelling)
              != detail::ascii_lower(right.spelling)
          || detail::ascii_lower(left.named_type)
              != detail::ascii_lower(right.named_type)) {
        return false;
      }
    }
    return true;
  };
  return std::ranges::none_of(region, [&](const Callable& declaration) {
    return !declaration.defined && declaration.name == body.name
        && !declaration.vhdl_specification_lexemes.empty()
        && same_marks(declaration)
        && declaration.vhdl_specification_lexemes
            != body.vhdl_specification_lexemes;
  });
}

// The case-folded parameter and result type marks of a subprogram, which
// distinguish overloaded homographs (IEEE 1076-2008 4.5.1).
template <typename Argument>
[[nodiscard]] std::string vhdl_subprogram_type_profile(
    const std::vector<Argument>& arguments, const Type* result)
{
  std::string profile;
  for (const auto& argument : arguments) {
    profile += detail::ascii_lower(argument.type.spelling);
    profile.push_back('\x1f');
  }
  if (result != nullptr) {
    profile += "return\x1f" + detail::ascii_lower(result->spelling);
  }
  return profile;
}

} // namespace


bool VhdlParser::vhdl_generic_clause_precedes_subprogram() const {
  const std::size_t first =
      keyword("generic", 0, true) ? 1 : 0;
  if (!at(TokenKind::LeftParen, first)) {
    return false;
  }
  std::size_t depth = 0;
  for (std::size_t lookahead = first;
       current(lookahead).kind != TokenKind::EndOfFile;
       ++lookahead) {
    if (current(lookahead).kind == TokenKind::LeftParen) {
      ++depth;
      continue;
    }
    if (current(lookahead).kind != TokenKind::RightParen) {
      continue;
    }
    if (depth == 0) {
      return false;
    }
    --depth;
    if (depth != 0) {
      continue;
    }
    const auto next = lookahead + 1;
    return keyword("function", next, true)
        || keyword("procedure", next, true)
        || ((keyword("pure", next, true)
             || keyword("impure", next, true))
            && keyword("function", next + 1, true));
  }
  return false;
}

void VhdlParser::parse_vhdl_subprogram_generic_map(
    std::vector<ParameterOverride>& associations,
    bool& box,
    const Token& start) {
  expect_keyword("map", true, "FSIM-VHDL-PARSE-196");
  expect(
      TokenKind::LeftParen,
      "'(' after subprogram generic map",
      "FSIM-VHDL-PARSE-197");
  if (match(TokenKind::Less)) {
    expect(
        TokenKind::Greater,
        "'>' in subprogram generic box",
        "FSIM-VHDL-PARSE-198");
    box = true;
    expect(
        TokenKind::RightParen,
        "')' after subprogram generic box",
        "FSIM-VHDL-PARSE-199");
    return;
  }

  parse_vhdl_generic_associations(associations, {
      "FSIM-VHDL-SEM-060", "duplicate generic subprogram association",
      "FSIM-VHDL-SEM-061",
      "a positional generic subprogram association cannot follow a named "
      "association",
      "'>' in default generic subprogram association",
      "FSIM-VHDL-PARSE-200", true });  // `open` actual: the formal's default (6.5.7.2)
  expect(
      TokenKind::RightParen,
      "')' after generic subprogram associations",
      "FSIM-VHDL-PARSE-201");
  (void)start;
}

GenericSubprogramInstantiation
VhdlParser::parse_vhdl_subprogram_instantiation(
    const Token& start,
    const std::string_view kind) {
  GenericSubprogramInstantiation result;
  const auto name =
      expect_identifier(
          std::string{kind} + " instance name");
  result.name = vhdl_name(name.text);
  result.vhdl_spelling = vhdl_written_spelling(name);
  expect_keyword("is", true, "FSIM-VHDL-PARSE-194");
  expect_keyword("new", true, "FSIM-VHDL-PARSE-195");
  result.template_name =
      parse_vhdl_selected_name(
          "generic subprogram template name");
  if (match(TokenKind::LeftBracket)) {
    result.template_signature = parse_vhdl_alias_signature();
  }
  if (match_keyword("generic", true)) {
    parse_vhdl_subprogram_generic_map(
        result.generic_map,
        result.generic_map_box,
        previous());
  }
  expect(
      TokenKind::Semicolon,
      "';' after generic subprogram instantiation",
      "FSIM-VHDL-PARSE-202");
  result.span = span_from(start, previous());
  return result;
}

std::string VhdlParser::parse_vhdl_call_generic_map(
    const Token& name,
    std::string canonical,
    const bool procedure) {
  if (vhdl_standard_ < VhdlStandard::Vhdl2019 || !keyword("generic", 0, true)
      || !keyword("map", 1, true)) {
    return canonical;
  }
  const auto generic = advance();
  // The call stands for a call of an implicit instance of the template
  // (IEEE 1076-2019 9.3.4).
  GenericSubprogramInstantiation instance;
  instance.name = "gm_" + std::to_string(vhdl_call_instance_count_++) + "_"
      + canonical;
  instance.template_name = canonical;
  parse_vhdl_subprogram_generic_map(
      instance.generic_map, instance.generic_map_box, generic);
  instance.span = span_from(name, previous());
  if (vhdl_call_instance_anchor_
      && vhdl_call_instance_anchor_->source_name == instance.span.source_name
      && vhdl_call_instance_anchor_->begin.offset
          < instance.span.begin.offset) {
    instance.span.begin = vhdl_call_instance_anchor_->begin;
  }
  // The implicit instance (9.3.4) takes effect where the statement or
  // declaration holding the call begins: an empty span there, so that the
  // call, which lies inside the old span, sees it (12.3: a declaration is in
  // force from its end).
  instance.span.end = instance.span.begin;
  auto result = instance.name;
  (procedure ? pending_call_procedure_instances_
             : pending_call_function_instances_)
      .push_back(std::move(instance));
  return result;
}

void VhdlParser::flush_pending_call_instances(DesignUnit& unit) {
  for (auto& instance : pending_call_function_instances_) {
    unit.generic_function_instances.push_back(std::move(instance));
  }
  for (auto& instance : pending_call_procedure_instances_) {
    unit.generic_procedure_instances.push_back(std::move(instance));
  }
  pending_call_function_instances_.clear();
  pending_call_procedure_instances_.clear();
}

void VhdlParser::parse_vhdl_function_item(
    DesignUnit& unit,
    const Token& start,
    const bool pure,
    const bool allow_declaration) {
  const bool instance =
      (at(TokenKind::Identifier)
       || at(TokenKind::StringLiteral))
      && keyword("is", 1, true)
      && keyword("new", 2, true);
  if (!instance) {
    auto function = parse_vhdl_function(start, pure, allow_declaration);
    if (vhdl_standard_ < VhdlStandard::Vhdl2008
        && !vhdl_body_conforms(unit.functions, function)) {
      error(start, "FSIM-VHDL-SEM-125",
          "the body of function '" + function.name
              + "' does not conform to its declaration");
    }
    unit.functions.push_back(std::move(function));
    return;
  }
  if (!pure) {
    error(
        start,
        "FSIM-VHDL-UNSUPPORTED-046",
        "a generic function instantiation has no pure or impure prefix");
  }
  // Subprogram instances are overloadable (IEEE 1076-2008 4.4); a
  // homograph is only known once the generic map fixes the profile.
  unit.generic_function_instances.push_back(
      parse_vhdl_subprogram_instantiation(start, "function"));
}

void VhdlParser::parse_vhdl_procedure_item(
    DesignUnit& unit,
    const Token& start,
    const bool allow_declaration) {
  const bool instance =
      (at(TokenKind::Identifier)
       || at(TokenKind::StringLiteral))
      && keyword("is", 1, true)
      && keyword("new", 2, true);
  if (!instance) {
    auto procedure = parse_vhdl_procedure(start, allow_declaration);
    if (vhdl_standard_ < VhdlStandard::Vhdl2008
        && !vhdl_body_conforms(unit.procedures, procedure)) {
      error(start, "FSIM-VHDL-SEM-125",
          "the body of procedure '" + procedure.name
              + "' does not conform to its declaration");
    }
    unit.procedures.push_back(std::move(procedure));
    return;
  }
  // Subprogram instances are overloadable (IEEE 1076-2008 4.4); a
  // homograph is only known once the generic map fixes the profile.
  unit.generic_procedure_instances.push_back(
      parse_vhdl_subprogram_instantiation(start, "procedure"));
}

void VhdlParser::parse_vhdl_generic_subprogram(
    DesignUnit& unit,
    const Token& start,
    const bool allow_declaration) {
  DesignUnit generic_interface;
  const VhdlDeclarationIndexes::Frame generic_interface_declarations{
      declaration_indexes_, generic_interface};
  generic_interface.language = Language::Vhdl2008;
  // The generic clause belongs to the subprogram specification (IEEE
  // 1076-2019 4.2.1), so it takes part in conformance (4.10).
  const auto generic_start = position() - 1U;
  parse_vhdl_generics(
      generic_interface, start, false);
  const auto generic_lexemes = vhdl_lexical_elements(
      tokens_, generic_start, position());
  const auto with_generic_clause = [&](std::string& lexemes) {
    lexemes = generic_lexemes + '\x1f' + lexemes;
  };
  if (generic_interface.parameters.empty()) {
    error(
        start,
        "FSIM-VHDL-SEM-063",
        "a generic subprogram requires at least one generic formal");
  }
  for (const auto& formal :
       generic_interface.parameters) {
    if (formal.kind == ParameterKind::Package) {
      error(
          Token{
              TokenKind::Identifier,
              formal.name,
              formal.span,
              {}},
          "FSIM-VHDL-UNSUPPORTED-045",
          "nested interface package formals are outside the bounded "
          "generic subprogram subset");
    }
  }

  bool pure = true;
  if (match_keyword("pure", true)) {
    pure = true;
  } else if (match_keyword("impure", true)) {
    pure = false;
    error(
        previous(),
        "FSIM-VHDL-UNSUPPORTED-047",
        "bounded generic functions must be pure");
  }
  if (match_keyword("function", true)) {
    const auto function_start = previous();
    auto function = parse_vhdl_function(
        function_start, pure, allow_declaration);
    with_generic_clause(function.vhdl_specification_lexemes);
    // Generic functions overload by parameter and result type profile
    // (IEEE 1076-2008 4.5.1).
    const auto profile = vhdl_subprogram_type_profile(
        function.arguments, &function.return_type);
    const auto duplicate = declaration_indexes_.find(
        "vhdl-generic-function-template-duplicate",
        unit.generic_function_templates,
        VhdlDeclarationIndexes::Key::name, function.name,
        [](const GenericFunctionTemplate& existing) -> const std::string& {
          return existing.function.name;
        },
        [&](const GenericFunctionTemplate& existing) {
          return existing.function.defined == function.defined
              && vhdl_subprogram_type_profile(existing.function.arguments,
                     &existing.function.return_type)
                  == profile;
        }) != nullptr;
    if (duplicate) {
      error(
          function_start,
          "FSIM-VHDL-SEM-064",
          "duplicate generic function template '"
              + function.name + "'");
      return;
    }
    unit.generic_function_templates.push_back(
        GenericFunctionTemplate{
            std::move(generic_interface.parameters),
            std::move(function),
            span_from(start, previous())});
    return;
  }
  if (match_keyword("procedure", true)) {
    const auto procedure_start = previous();
    auto procedure = parse_vhdl_procedure(
        procedure_start, allow_declaration);
    with_generic_clause(procedure.vhdl_specification_lexemes);
    const auto profile = vhdl_subprogram_type_profile(
        procedure.arguments, nullptr);
    const auto duplicate = declaration_indexes_.find(
        "vhdl-generic-procedure-template-duplicate",
        unit.generic_procedure_templates,
        VhdlDeclarationIndexes::Key::name, procedure.name,
        [](const GenericProcedureTemplate& existing) -> const std::string& {
          return existing.procedure.name;
        },
        [&](const GenericProcedureTemplate& existing) {
          return existing.procedure.defined == procedure.defined
              && vhdl_subprogram_type_profile(existing.procedure.arguments,
                     nullptr)
                  == profile;
        }) != nullptr;
    if (duplicate) {
      error(
          procedure_start,
          "FSIM-VHDL-SEM-064",
          "duplicate generic procedure template '"
              + procedure.name + "'");
      return;
    }
    unit.generic_procedure_templates.push_back(
        GenericProcedureTemplate{
            std::move(generic_interface.parameters),
            std::move(procedure),
            span_from(start, previous())});
    return;
  }
  error(
      current(),
      "FSIM-VHDL-PARSE-203",
      "expected function or procedure after generic subprogram clause");
  skip_to_semicolon();
}

std::vector<FunctionArgument>
VhdlParser::parse_vhdl_function_parameters(const bool pure) {
  // An impure function may have variable-class parameters and parameters
  // of mode inout or out (IEEE 1076-2019 4.2.2.1).
  const bool impure_parameters
      = !pure && vhdl_standard_ >= VhdlStandard::Vhdl2019;
  std::vector<FunctionArgument> arguments;
  const VhdlDeclarationIndexes::Frame argument_declarations{
      declaration_indexes_, arguments};
  (void)match_keyword("parameter", true);
  if (!match(TokenKind::LeftParen)) {
    return arguments;
  }

  while (!at_end() && !at(TokenKind::RightParen)) {
    const auto declaration_start = current();
    bool supported_class = true;
    bool file_class = false;
    bool signal_class = false;
    bool variable_class = false;
    if (match_keyword("constant", true)) {
      // Constant is the default class for function parameters.
    } else if (match_keyword("file", true)) {
      file_class = true;
    } else if (match_keyword("signal", true)) {
      // A signal parameter of a function is read-only (IEEE 1076-1993
      // 2.1.1.2); its value is passed like a constant's.
      signal_class = true;
    } else if (match_keyword("variable", true)) {
      if (impure_parameters) {
        variable_class = true;
      } else {
        supported_class = false;
        error(
            previous(),
            "FSIM-VHDL-UNSUPPORTED-029",
            "bounded VHDL functions require constant-class parameters");
      }
    }

    std::vector<Token> names;
    names.push_back(expect_identifier("function parameter name"));
    while (match(TokenKind::Comma)) {
      names.push_back(
          expect_identifier("function parameter name"));
    }
    expect(
        TokenKind::Colon,
        "':' after function parameter names",
        "FSIM-VHDL-PARSE-152");

    bool input_mode = true;
    bool explicit_mode = false;
    auto direction = PortDirection::Input;
    if (match_keyword("in", true)) {
      explicit_mode = true;
      // In is the default mode for function parameters.
    } else if (
        match_keyword("out", true)
        || match_keyword("inout", true)
        || match_keyword("buffer", true)
        || match_keyword("linkage", true)) {
      explicit_mode = true;
      const auto mode = vhdl_name(previous().text);
      if (impure_parameters && (mode == "inout" || mode == "out")) {
        direction = mode == "out" ? PortDirection::Output
                                  : PortDirection::Inout;
        variable_class = true;
      } else {
        input_mode = false;
        error(
            previous(),
            "FSIM-VHDL-UNSUPPORTED-030",
            "bounded VHDL functions require input parameters");
      }
    }
    if (file_class && explicit_mode) {
      supported_class = false;
      error(
          previous(),
          "FSIM-VHDL-SEM-095",
          "a VHDL file interface declaration does not have a mode");
    }

    const auto type = parse_vhdl_type(true, true);
    std::optional<Expression> default_value;
    if (match(TokenKind::ColonEqual)) {
      default_value = parse_expression();
      if (file_class) {
        supported_class = false;
        error(
            previous(),
            "FSIM-VHDL-SEM-096",
            "a VHDL file interface declaration cannot have a default");
      }
    }

    for (const auto& name : names) {
      const auto canonical = vhdl_name(name.text);
      if (vhdl_declares("vhdl-function-parameter-duplicate", arguments,
              vhdl_identity_key(name))) {
        error(
            name,
            "FSIM-VHDL-SEM-042",
            "duplicate VHDL function parameter '" + canonical + "'");
        continue;
      }
      if (supported_class && input_mode) {
        arguments.push_back(FunctionArgument{
            canonical,
            vhdl_interface_object_type(type, name),
            direction,
            span_from(name, previous()),
            variable_class,
            default_value,
            file_class});
        arguments.back().vhdl_signal = signal_class;
        arguments.back().vhdl_spelling = vhdl_written_spelling(name);
      }
    }

    if (!match(TokenKind::Semicolon)
        && !at(TokenKind::RightParen)) {
      error(
          current(),
          "FSIM-VHDL-PARSE-153",
          "expected ';' between function parameter declarations");
      skip_to_semicolon();
    }
    (void)declaration_start;
  }
  expect(
      TokenKind::RightParen,
      "')' after function parameter declarations",
      "FSIM-VHDL-PARSE-154");
  return arguments;
}

std::vector<ProcedureArgument>
VhdlParser::parse_vhdl_procedure_parameters() {
  std::vector<ProcedureArgument> arguments;
  const VhdlDeclarationIndexes::Frame argument_declarations{
      declaration_indexes_, arguments};
  (void)match_keyword("parameter", true);
  if (!match(TokenKind::LeftParen)) {
    return arguments;
  }

  while (!at_end() && !at(TokenKind::RightParen)) {
    std::optional<InterfaceObjectClass> explicit_class;
    bool supported_class = true;
    if (match_keyword("constant", true)) {
      explicit_class = InterfaceObjectClass::Constant;
    } else if (match_keyword("variable", true)) {
      explicit_class = InterfaceObjectClass::Variable;
    } else if (match_keyword("file", true)) {
      explicit_class = InterfaceObjectClass::File;
    } else if (match_keyword("signal", true)) {
      explicit_class = InterfaceObjectClass::Signal;
    }

    std::vector<Token> names;
    names.push_back(
        expect_identifier("procedure parameter name"));
    while (match(TokenKind::Comma)) {
      names.push_back(
          expect_identifier("procedure parameter name"));
    }
    expect(
        TokenKind::Colon,
        "':' after procedure parameter names",
        "FSIM-VHDL-PARSE-168");

    auto direction = PortDirection::Input;
    bool explicit_mode = false;
    std::optional<VhdlModeViewIndication> mode_view;
    Type type;
    if (match_keyword("view", true)) {
      // A mode view formal is a signal of a composite type whose
      // elements carry the view's modes (IEEE 1076-2019 6.5.2).
      explicit_mode = true;
      direction = PortDirection::Inout;
      auto parsed = parse_vhdl_mode_view_indication(previous());
      type = std::move(parsed.type);
      mode_view = std::move(parsed.indication);
      if (explicit_class.value_or(InterfaceObjectClass::Signal)
          != InterfaceObjectClass::Signal) {
        supported_class = false;
        error(
            previous(),
            "FSIM-VHDL-SEM-049",
            "a VHDL mode view parameter must be of class signal");
      }
    } else if (match_keyword("in", true)) {
      explicit_mode = true;
      direction = PortDirection::Input;
    } else if (match_keyword("out", true)) {
      explicit_mode = true;
      direction = PortDirection::Output;
    } else if (match_keyword("inout", true)) {
      explicit_mode = true;
      direction = PortDirection::Inout;
    } else if (
        match_keyword("buffer", true)
        || match_keyword("linkage", true)) {
      explicit_mode = true;
      supported_class = false;
      error(
          previous(),
          "FSIM-VHDL-UNSUPPORTED-039",
          "bounded VHDL procedures support only in, out, and inout "
          "parameter modes");
    }
    const auto object_class = mode_view
        ? InterfaceObjectClass::Signal
        : explicit_class.value_or(
              direction == PortDirection::Input
                  ? InterfaceObjectClass::Constant
                  : InterfaceObjectClass::Variable);
    if (object_class == InterfaceObjectClass::File
        && explicit_mode) {
      supported_class = false;
      error(
          previous(),
          "FSIM-VHDL-SEM-095",
          "a VHDL file interface declaration does not have a mode");
    }
    if (object_class == InterfaceObjectClass::Constant
        && direction != PortDirection::Input) {
      supported_class = false;
      error(
          names.front(),
          "FSIM-VHDL-SEM-049",
          "a constant-class VHDL procedure parameter must have mode in");
    }

    if (!mode_view) {
      type = parse_vhdl_type(true, true);
    }
    // A signal formal may be of kind bus (IEEE 1076-2008 6.5.2).
    if (object_class == InterfaceObjectClass::Signal) {
      (void)match_keyword("bus", true);
    }
    std::optional<Expression> default_value;
    if (match(TokenKind::ColonEqual)) {
      const auto default_start = previous();
      default_value = parse_expression();
      if (direction != PortDirection::Input) {
        error(
            default_start,
            "FSIM-VHDL-SEM-074",
            "a VHDL procedure parameter default requires mode in");
      }
      if (object_class == InterfaceObjectClass::File) {
        supported_class = false;
        error(
            default_start,
            "FSIM-VHDL-SEM-096",
            "a VHDL file interface declaration cannot have a default");
      }
    }

    for (const auto& name : names) {
      const auto canonical = vhdl_name(name.text);
      if (vhdl_declares("vhdl-procedure-parameter-duplicate", arguments,
              vhdl_identity_key(name))) {
        error(
            name,
            "FSIM-VHDL-SEM-050",
            "duplicate VHDL procedure parameter '" + canonical + "'");
        continue;
      }
      if (supported_class) {
        arguments.push_back(ProcedureArgument{
            canonical,
            vhdl_interface_object_type(type, name),
            direction,
            object_class,
            span_from(name, previous()),
            default_value,
            mode_view});
        arguments.back().vhdl_spelling = vhdl_written_spelling(name);
      }
    }

    if (!match(TokenKind::Semicolon)
        && !at(TokenKind::RightParen)) {
      error(
          current(),
          "FSIM-VHDL-PARSE-169",
          "expected ';' between procedure parameter declarations");
      skip_to_semicolon();
    }
  }
  expect(
      TokenKind::RightParen,
      "')' after procedure parameter declarations",
      "FSIM-VHDL-PARSE-170");
  return arguments;
}

ParameterDeclaration VhdlParser::parse_vhdl_interface_function(
  const Token& start,
  const bool pure) {
  ParameterDeclaration generic;
  generic.kind = ParameterKind::Function;

  Token name;
  if (at(TokenKind::StringLiteral)) {
    // An operator symbol designates an interface function that overloads
    // that operator (IEEE 1076-2008 6.5.4).
    name = advance();
    generic.name = string_literal_text(name);
  } else {
    name = expect_identifier("interface function name");
    generic.name = vhdl_name(name.text);
    generic.vhdl_spelling = vhdl_written_spelling(name);
  }

  InterfaceFunctionProfile profile;
  profile.pure = pure;
  profile.arguments = parse_vhdl_function_parameters(pure);
  expect_keyword(
      "return", true, "FSIM-VHDL-PARSE-155");
  const auto result_start = current();
  profile.return_type = parse_vhdl_type(true, true);
  if (profile.return_type.named_type.empty()
      && ((profile.return_type.domain != ValueDomain::Integer
              && profile.return_type.domain != ValueDomain::Boolean
              && profile.return_type.domain != ValueDomain::Bit2
              && profile.return_type.domain != ValueDomain::Logic9
              && profile.return_type.domain != ValueDomain::String))) {
    error(
        result_start,
        "FSIM-VHDL-UNSUPPORTED-034",
        "bounded VHDL interface functions require scalar integer, "
        "Boolean, bit, std_logic, string, or visible subtype results");
  }

  if (match_keyword("is", true)) {
    if (match(TokenKind::Less)) {
      const auto box_start = previous();
      expect(
          TokenKind::Greater,
          "'>' in interface function default '<>'",
          "FSIM-VHDL-PARSE-156");
      profile.default_box = true;
      profile.span = span_from(start, previous());
      (void)box_start;
    } else if (at(TokenKind::Identifier)) {
      const auto default_start = advance();
      std::string default_name =
          vhdl_selected_part(default_start.text);
      while (match(TokenKind::Dot)) {
        const auto selected =
            expect_identifier("selected default function name");
        default_name += '.';
        default_name += vhdl_selected_part(selected.text);
      }
      profile.default_name = std::move(default_name);
      profile.span = span_from(start, previous());
    } else {
      error(
          current(),
          "FSIM-VHDL-PARSE-157",
          "expected a function name or '<>' after interface function "
          "'is'");
    }
  }
  if (profile.span.source_name.empty()) {
    profile.span = span_from(start, previous());
  }
  generic.span = profile.span;
  generic.function_profile = std::move(profile);
  return generic;
}

ParameterDeclaration VhdlParser::parse_vhdl_interface_procedure(
  const Token& start) {
  ParameterDeclaration generic;
  generic.kind = ParameterKind::Procedure;

  Token name;
  if (at(TokenKind::StringLiteral)) {
    name = advance();
    error(
        name,
        "FSIM-VHDL-UNSUPPORTED-042",
        "operator-symbol interface procedure designators are not "
        "implemented");
    generic.name = string_literal_text(name);
  } else {
    name = expect_identifier("interface procedure name");
    generic.name = vhdl_name(name.text);
    generic.vhdl_spelling = vhdl_written_spelling(name);
  }

  InterfaceProcedureProfile profile;
  profile.arguments = parse_vhdl_procedure_parameters();
  if (match_keyword("is", true)) {
    if (match(TokenKind::Less)) {
      expect(
          TokenKind::Greater,
          "'>' in interface procedure default '<>'",
          "FSIM-VHDL-PARSE-171");
      profile.default_box = true;
    } else if (at(TokenKind::Identifier)) {
      const auto default_start = advance();
      std::string default_name =
          vhdl_selected_part(default_start.text);
      while (match(TokenKind::Dot)) {
        default_name += '.';
        default_name += vhdl_selected_part(
            expect_identifier(
                "selected default procedure name").text);
      }
      profile.default_name = std::move(default_name);
    } else {
      error(
          current(),
          "FSIM-VHDL-PARSE-172",
          "expected a procedure name or '<>' after interface procedure "
          "'is'");
    }
  }
  profile.span = span_from(start, previous());
  generic.span = profile.span;
  generic.procedure_profile = std::move(profile);
  return generic;
}

FunctionDeclaration VhdlParser::parse_vhdl_function(
  const Token& start,
  const bool pure,
  const bool allow_declaration) {
  FunctionDeclaration function;
  const VhdlDeclarationIndexes::Frame function_declarations{
      declaration_indexes_, function};
  const ExternalAliasRegion external_alias_region{*this};
  function.language = Language::Vhdl2008;
  function.pure = pure;
  function.automatic = true;
  const auto specification_start = position();

  Token name;
  if (at(TokenKind::StringLiteral)) {
    name = advance();
    function.name = string_literal_text(name);
  } else {
    name = expect_identifier("function name");
    function.name = vhdl_name(name.text);
    function.vhdl_spelling = vhdl_written_spelling(name);
  }
  function.arguments = parse_vhdl_function_parameters(pure);
  // A function callable without parameters may prefix a selected name
  // (`f.element`, IEEE 1076-2008 8.3).
  if (name.kind == TokenKind::Identifier
      && std::ranges::all_of(function.arguments,
          [](const FunctionArgument& argument) {
              return argument.default_value.has_value();
          })) {
    vhdl_parameterless_function_names_.insert(vhdl_identity_key(name));
  }
  if (name.kind == TokenKind::StringLiteral) {
    // IEEE 1076-2008 4.5.2: an operator symbol names an operator, and an
    // operator function has one parameter for a unary and two for a binary
    // operator.
    const auto symbol = detail::ascii_lower(function.name);
    static constexpr std::array<std::string_view, 25> binary_only {
        "and", "or", "nand", "nor", "xor", "xnor", "=", "/=", "<", "<=",
        ">", ">=", "sll", "srl", "sla", "sra", "rol", "ror", "&", "*",
        "/", "mod", "rem", "**", "?="
    };
    static constexpr std::array<std::string_view, 2> unary_only {
        "not", "abs"
    };
    const bool binary = std::ranges::find(binary_only, symbol) != binary_only.end();
    const bool unary = std::ranges::find(unary_only, symbol) != unary_only.end();
    const bool sign = symbol == "+" || symbol == "-";
    const bool matching = symbol == "?/=" || symbol == "?<" || symbol == "?<="
        || symbol == "?>" || symbol == "?>=" || symbol == "??";
    const auto count = function.arguments.size();
    if (!binary && !unary && !sign && !matching) {
      error(name, "FSIM-VHDL-SEM-124",
          "'" + function.name + "' is not a VHDL operator symbol");
    } else if ((unary && count != 1U)
        || ((binary || (matching && symbol != "??")) && count != 2U
            && !(vhdl_standard_ >= VhdlStandard::Vhdl2008
                && count == 1U
                && (symbol == "and" || symbol == "or" || symbol == "nand"
                    || symbol == "nor" || symbol == "xor" || symbol == "xnor")))
        || (sign && count != 1U && count != 2U)) {
      error(name, "FSIM-VHDL-SEM-124",
          "operator function \"" + function.name
              + "\" has the wrong number of parameters");
    }
  }
  expect_keyword(
      "return", true, "FSIM-VHDL-PARSE-155");
  std::optional<Token> result_identifier;
  if (at(TokenKind::Identifier) && keyword("of", 1, true)) {
    result_identifier = advance();
    function.vhdl_return_identifier = vhdl_name(result_identifier->text);
    function.vhdl_return_identifier_span = result_identifier->span;
    (void)advance();
    (void)require_vhdl_standard(
        *result_identifier, VhdlStandard::Vhdl2019,
        "a function result subtype identifier",
        "select VHDL-2019 or remove the identifier and 'of'");
  }
  const auto result_start = current();
  function.return_type = parse_vhdl_type(true, true);
  // `return p'subtype` of a formal `p` denotes the subtype of that formal
  // (IEEE 1076-2019 16.2.2); a call fixes any index ranges, so the
  // formal's own subtype indication stands for it in the profile.
  if (!function.return_type.vhdl_object_subtype.empty()
      && function.return_type.vhdl_predefined_subtype_attribute
          == VhdlPredefinedSubtypeAttribute::None) {
    const auto formal = std::ranges::find(
        function.arguments, function.return_type.vhdl_object_subtype,
        &FunctionArgument::name);
    if (formal != function.arguments.end()
        && formal->type.vhdl_object_subtype.empty()) {
      function.return_type = formal->type;
    }
  }
  if (result_identifier) {
    auto result_subtype = function.return_type;
    result_subtype.vhdl_type_declaration =
        vhdl_declaration_identity(
            *result_identifier, function.vhdl_return_identifier);
    result_subtype.builtin_declaration = false;
    function.type_aliases.push_back(TypeAliasDeclaration {
        function.vhdl_return_identifier,
        std::move(result_subtype),
        result_identifier->span,
        { },
        TypeDeclarationKind::VhdlSubtype,
        { },
        { },
        { },
        false });
    function.type_aliases.back().vhdl_spelling =
        vhdl_written_spelling(*result_identifier);
    const bool conflicts_with_profile =
        function.vhdl_return_identifier == function.name
        || std::ranges::any_of(
            function.arguments,
            [&](const FunctionArgument& argument) {
              return argument.name == function.vhdl_return_identifier;
            });
    if (conflicts_with_profile) {
      error(
          *result_identifier,
          "FSIM-VHDL-SEM-112",
          "function result subtype identifier '"
              + function.vhdl_return_identifier
              + "' conflicts with the function profile");
    }
  }
  if (function.return_type.named_type.empty()
      && ((function.return_type.domain != ValueDomain::Integer
              && function.return_type.domain != ValueDomain::Boolean
              && function.return_type.domain != ValueDomain::Bit2
              && function.return_type.domain != ValueDomain::Logic9
              && function.return_type.domain != ValueDomain::String))) {
    error(
        result_start,
        "FSIM-VHDL-UNSUPPORTED-034",
        "bounded VHDL functions require scalar integer, Boolean, bit, "
        "std_logic, string, or visible subtype results");
  }

  function.vhdl_specification_lexemes = vhdl_lexical_elements(
      tokens_, specification_start, position());
  if (match(TokenKind::Semicolon)) {
    function.defined = false;
    function.span = span_from(start, previous());
    if (!allow_declaration) {
      error(
          name,
          "FSIM-VHDL-SEM-043",
          "a VHDL function declaration in this region requires a body");
    }
    return function;
  }

  std::vector<std::pair<std::string, bool>> saved_access_formals;
  for (const auto& argument : function.arguments) {
    saved_access_formals.emplace_back(
        argument.name,
        vhdl_access_object_names_.contains(argument.name));
    note_vhdl_access_object(argument.name,
        vhdl_declared_identity_key(argument), argument.type);
  }

  expect_keyword(
      "is", true, "FSIM-VHDL-PARSE-158");
  // Inside F, `F.name` is an expanded name of F's declarations (8.3).
  vhdl_enclosing_function_names_.push_back(function.name);
  while (!at_end() && !keyword("begin", 0, true)) {
    if (match_keyword("file", true)) {
      parse_vhdl_file_declaration(
          function.variables, previous());
      continue;
    }
    if (keyword("use", 0, true)) {
      // A use clause in a subprogram declarative part (IEEE 1076-2008
      // 12.4) is treated as part of the enclosing unit's context clause.
      if (auto item = parse_context_item()) {
        deferred_context_items_.push_back(std::move(*item));
      }
      continue;
    }
    if (parse_vhdl_local_nonobject_declaration(
            function.constants,
            function.type_aliases,
            function.signal_aliases,
            function.variables,
            function.package_instances,
            function.functions,
            function.procedures,
            function.vhdl_attributes,
            function.vhdl_groups,
            &function.vhdl_local_packages)) {
      continue;
    }
    if (!match_keyword("variable", true)) {
      const auto declaration = advance();
      error(
          declaration,
          "FSIM-VHDL-UNSUPPORTED-035",
          "unsupported VHDL function declarative item");
      skip_to_semicolon();
      continue;
    }

    std::vector<Token> names;
    names.push_back(
        expect_identifier("function local variable name"));
    while (match(TokenKind::Comma)) {
      names.push_back(
          expect_identifier("function local variable name"));
    }
    expect(
        TokenKind::Colon,
        "':' after function local variable names",
        "FSIM-VHDL-PARSE-159");
    const auto type = parse_vhdl_type(true, true);
    std::optional<Expression> initializer;
    if (match(TokenKind::ColonEqual)) {
      initializer = parse_expression();
    }
    expect(
        TokenKind::Semicolon,
        "';' after function local variable declaration",
        "FSIM-VHDL-PARSE-160");
    for (const auto& local_name : names) {
      const auto canonical =
          vhdl_name(local_name.text);
      // The same identifier (15.4: \v\ and v differ) declared twice. The
      // function's designator is declared in the enclosing region, not in
      // the function's own declarative region (IEEE 1076-2008 12.1), so a
      // local of that name is legal and hides the function in the body
      // (12.3).
      const auto identity = vhdl_identity_key(local_name);
      const bool conflict =
          canonical == function.vhdl_return_identifier
          || vhdl_declares("vhdl-function-local-parameter-conflict",
              function.arguments, identity)
          || vhdl_declares("vhdl-function-local-duplicate",
              function.variables, identity);
      if (conflict) {
        error(
            local_name,
            "FSIM-VHDL-SEM-044",
            "duplicate VHDL function-local declaration '"
                + canonical + "'");
        continue;
      }
      function.variables.push_back(VariableDeclaration{
          canonical,
          type,
          initializer,
          span_from(local_name, previous())});
      function.variables.back().vhdl_spelling =
          vhdl_written_spelling(local_name);
      note_vhdl_access_object(canonical, vhdl_identity_key(local_name), type);
    }
  }

  validate_vhdl_local_declaration_names(
      function.constants,
      function.type_aliases,
      function.signal_aliases,
      function.variables,
      function.package_instances,
      function.functions,
      function.procedures);
  if (!function.vhdl_return_identifier.empty()) {
    const auto conflicts_with_result = [&](const auto& declarations) {
      return std::ranges::any_of(
          declarations,
          [&](const auto& declaration) {
            return declaration.name == function.vhdl_return_identifier
                && declaration.span.begin.offset
                    != function.vhdl_return_identifier_span.begin.offset;
          });
    };
    if (conflicts_with_result(function.constants)
        || conflicts_with_result(function.type_aliases)
        || conflicts_with_result(function.signal_aliases)
        || conflicts_with_result(function.variables)
        || conflicts_with_result(function.package_instances)
        || conflicts_with_result(function.functions)
        || conflicts_with_result(function.procedures)) {
      error(
          *result_identifier,
          "FSIM-VHDL-SEM-112",
          "function result subtype identifier '"
              + function.vhdl_return_identifier
              + "' conflicts with a function-local declaration");
    }
  }

  expect_keyword(
      "begin", true, "FSIM-VHDL-PARSE-161");
  const auto previous_function_state = in_vhdl_function_;
  in_vhdl_function_ = true;
  sequential_loop_labels_seen_.clear();
  function.statements = parse_statement_list({"end"});
  sequential_loop_labels_seen_.clear();
  in_vhdl_function_ = previous_function_state;
  vhdl_enclosing_function_names_.pop_back();

  expect_keyword(
      "end", true, "FSIM-VHDL-PARSE-162");
  if (keyword("function", 0, true)) {
    (void)require_vhdl_standard(
        current(), VhdlStandard::Vhdl1993,
        "the 'function' keyword after 'end'",
        "select VHDL-1993 or omit the keyword");
    (void)advance();
  }
  if (at(TokenKind::Identifier)
      || at(TokenKind::StringLiteral)) {
    const auto end_name = advance();
    const auto canonical =
        end_name.kind == TokenKind::Identifier
            ? vhdl_name(end_name.text)
            : string_literal_text(end_name);
    if (canonical != function.name) {
      error(
          end_name,
          "FSIM-VHDL-SEM-045",
          "function end name '" + canonical
              + "' does not match '" + function.name + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after function body",
      "FSIM-VHDL-PARSE-163");
  function.defined = true;
  function.span = span_from(start, previous());

  bool saw_return = false;
  const auto validate_statements =
      [&](const auto& self,
          const std::vector<Statement>& statements) -> void {
        for (const auto& statement : statements) {
          bool supported = true;
          if (statement.kind == StatementKind::Return) {
            saw_return = true;
          } else if (
              statement.kind == StatementKind::Assignment) {
            supported =
                statement.assignment_kind
                == AssignmentKind::Blocking;
          } else {
            // IEEE 1076-2008 4.3: a function body is any sequence of
            // sequential statements except wait and signal assignment.
            supported =
                statement.kind == StatementKind::If
                || statement.kind == StatementKind::Case
                || statement.kind == StatementKind::Loop
                || statement.kind == StatementKind::Break
                || statement.kind == StatementKind::Continue
                || statement.kind == StatementKind::Null
                || statement.kind == StatementKind::Block
                || statement.kind == StatementKind::ProcedureCall
                || statement.kind == StatementKind::Assert
                || statement.kind == StatementKind::Report;
          }
          if (!supported) {
            error(
                Token{
                    TokenKind::Identifier,
                    {},
                    statement.span,
                    {}},
                "FSIM-VHDL-UNSUPPORTED-037",
                "a VHDL function body cannot wait, assign a signal, or "
                "contain this statement");
          }
          self(self, statement.statements);
          self(self, statement.else_statements);
          for (const auto& alternative :
               statement.case_alternatives) {
            self(self, alternative.statements);
          }
        }
      };
  validate_statements(
      validate_statements, function.statements);
  // A function that completes without a return statement is an error only
  // when a call reaches its end (IEEE 1076-2008 4.2.1, 10.13); the body
  // then ends with a failure report.
  if (!saw_return) {
    const auto message = "function " + function.name
        + " completed without a return statement";
    Statement failure;
    failure.kind = StatementKind::Report;
    failure.assertion_severity = AssertionSeverity::Failure;
    failure.vhdl_report_expression = Expression{
        ExpressionKind::StringLiteral, "\"" + message + "\"", {},
        name.span, {}, {}, {}, message};
    failure.output_text = message;
    failure.vhdl_severity_expression = Expression{
        ExpressionKind::Identifier, "failure", {}, name.span};
    failure.span = name.span;
    function.statements.push_back(std::move(failure));
  }
  for (const auto& [formal, was_access_object] : saved_access_formals) {
    if (was_access_object) {
      vhdl_access_object_names_.insert(formal);
    } else {
      vhdl_access_object_names_.erase(formal);
    }
  }
  return function;
}

ProcedureDeclaration VhdlParser::parse_vhdl_procedure(
  const Token& start,
  const bool allow_declaration) {
  ProcedureDeclaration procedure;
  const VhdlDeclarationIndexes::Frame procedure_declarations{
      declaration_indexes_, procedure};
  const ExternalAliasRegion external_alias_region{*this};
  procedure.language = Language::Vhdl2008;
  const auto specification_start = position();

  Token name;
  if (at(TokenKind::StringLiteral)) {
    name = advance();
    error(
        name,
        "FSIM-VHDL-UNSUPPORTED-042",
        "operator-symbol VHDL procedure designators are not implemented");
    procedure.name = string_literal_text(name);
  } else {
    name = expect_identifier("procedure name");
    procedure.name = vhdl_name(name.text);
    procedure.vhdl_spelling = vhdl_written_spelling(name);
  }
  procedure.arguments = parse_vhdl_procedure_parameters();
  procedure.vhdl_specification_lexemes = vhdl_lexical_elements(
      tokens_, specification_start, position());

  if (match(TokenKind::Semicolon)) {
    procedure.defined = false;
    procedure.span = span_from(start, previous());
    if (!allow_declaration) {
      error(
          name,
          "FSIM-VHDL-SEM-051",
          "a VHDL procedure declaration in this region requires a body");
    }
    return procedure;
  }

  std::vector<std::pair<std::string, bool>> saved_access_formals;
  for (const auto& argument : procedure.arguments) {
    saved_access_formals.emplace_back(
        argument.name,
        vhdl_access_object_names_.contains(argument.name));
    note_vhdl_access_object(argument.name,
        vhdl_declared_identity_key(argument), argument.type);
  }

  expect_keyword(
      "is", true, "FSIM-VHDL-PARSE-173");
  while (!at_end() && !keyword("begin", 0, true)) {
    if (match_keyword("file", true)) {
      parse_vhdl_file_declaration(
          procedure.variables, previous());
      continue;
    }
    if (keyword("use", 0, true)) {
      // A use clause in a subprogram declarative part (IEEE 1076-2008
      // 12.4) is treated as part of the enclosing unit's context clause.
      if (auto item = parse_context_item()) {
        deferred_context_items_.push_back(std::move(*item));
      }
      continue;
    }
    if (parse_vhdl_local_nonobject_declaration(
            procedure.constants,
            procedure.type_aliases,
            procedure.signal_aliases,
            procedure.variables,
            procedure.package_instances,
            procedure.functions,
            procedure.procedures,
            procedure.vhdl_attributes,
            procedure.vhdl_groups,
            &procedure.vhdl_local_packages)) {
      continue;
    }
    if (!match_keyword("variable", true)) {
      const auto declaration = advance();
      error(
          declaration,
          "FSIM-VHDL-UNSUPPORTED-043",
          "unsupported VHDL procedure declarative item");
      skip_to_semicolon();
      continue;
    }

    std::vector<Token> names;
    names.push_back(
        expect_identifier("procedure local variable name"));
    while (match(TokenKind::Comma)) {
      names.push_back(
          expect_identifier("procedure local variable name"));
    }
    expect(
        TokenKind::Colon,
        "':' after procedure local variable names",
        "FSIM-VHDL-PARSE-174");
    const auto type = parse_vhdl_type(true, true);
    std::optional<Expression> initializer;
    if (match(TokenKind::ColonEqual)) {
      initializer = parse_expression();
    }
    expect(
        TokenKind::Semicolon,
        "';' after procedure local variable declaration",
        "FSIM-VHDL-PARSE-175");
    for (const auto& local_name : names) {
      const auto canonical = vhdl_name(local_name.text);
      // The same identifier (15.4: \v\ and v differ) declared twice.
      const auto identity = vhdl_identity_key(local_name);
      const bool conflict = vhdl_declares(
              "vhdl-procedure-local-parameter-conflict", procedure.arguments,
              identity)
          || vhdl_declares("vhdl-procedure-local-duplicate",
              procedure.variables, identity);
      if (conflict) {
        error(
            local_name,
            "FSIM-VHDL-SEM-052",
            "duplicate VHDL procedure-local declaration '"
                + canonical + "'");
        continue;
      }
      procedure.variables.push_back(VariableDeclaration{
          canonical,
          type,
          initializer,
          span_from(local_name, previous())});
      procedure.variables.back().vhdl_spelling =
          vhdl_written_spelling(local_name);
      note_vhdl_access_object(canonical, vhdl_identity_key(local_name), type);
    }
  }

  validate_vhdl_local_declaration_names(
      procedure.constants,
      procedure.type_aliases,
      procedure.signal_aliases,
      procedure.variables,
      procedure.package_instances,
      procedure.functions,
      procedure.procedures);

  expect_keyword(
      "begin", true, "FSIM-VHDL-PARSE-176");
  const auto previous_procedure_state = in_vhdl_procedure_;
  in_vhdl_procedure_ = true;
  sequential_loop_labels_seen_.clear();
  procedure.statements = parse_statement_list({"end"});
  sequential_loop_labels_seen_.clear();
  in_vhdl_procedure_ = previous_procedure_state;

  expect_keyword(
      "end", true, "FSIM-VHDL-PARSE-177");
  if (keyword("procedure", 0, true)) {
    (void)require_vhdl_standard(
        current(), VhdlStandard::Vhdl1993,
        "the 'procedure' keyword after 'end'",
        "select VHDL-1993 or omit the keyword");
    (void)advance();
  }
  if (at(TokenKind::Identifier)
      || at(TokenKind::StringLiteral)) {
    const auto end_name = advance();
    const auto canonical =
        end_name.kind == TokenKind::Identifier
            ? vhdl_name(end_name.text)
            : string_literal_text(end_name);
    if (canonical != procedure.name) {
      error(
          end_name,
          "FSIM-VHDL-SEM-053",
          "procedure end name '" + canonical
              + "' does not match '" + procedure.name + "'");
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after procedure body",
      "FSIM-VHDL-PARSE-178");
  procedure.defined = true;
  procedure.span = span_from(start, previous());

  const auto validate_statements =
      [&](const auto& self,
          const std::vector<Statement>& statements) -> void {
        for (const auto& statement : statements) {
          bool supported = true;
          if (statement.kind == StatementKind::Assignment) {
            // Variable and signal assignments are both sequential
            // statements of a procedure body (IEEE 1076-2008 10.5, 10.6).
            const Expression* target = &statement.target;
            while ((target->kind == ExpressionKind::Index
                    || target->kind == ExpressionKind::Slice)
                   && !target->operands.empty()) {
              target = &target->operands.front();
            }
            if (target->kind == ExpressionKind::Identifier
                && std::ranges::any_of(
                    procedure.arguments,
                    [&](const ProcedureArgument& argument) {
                      return argument.name == target->text
                          && argument.object_class
                              == InterfaceObjectClass::Constant;
                    })) {
              error(
                  Token{
                      TokenKind::Identifier,
                      target->text,
                      statement.target.span,
                      {}},
                  "FSIM-VHDL-SEM-056",
                  "constant-class VHDL procedure parameter '"
                      + target->text + "' is not writable");
            }
          } else {
            supported =
                statement.kind == StatementKind::ProcedureCall
                || statement.kind == StatementKind::If
                || statement.kind == StatementKind::Case
                || statement.kind == StatementKind::Loop
                || statement.kind == StatementKind::Break
                || statement.kind == StatementKind::Continue
                || statement.kind == StatementKind::Return
                || statement.kind == StatementKind::Delay
                || statement.kind == StatementKind::WaitOn
                || statement.kind == StatementKind::WaitUntil
                || statement.kind == StatementKind::Null
                || statement.kind == StatementKind::Block
                || statement.kind == StatementKind::Assert
                || statement.kind == StatementKind::Report
                // Force and release are sequential statements (IEEE
                // 1076-2008 10.5.2.1).
                || statement.kind == StatementKind::Force
                || statement.kind == StatementKind::Release;
          }
          if (!supported) {
            error(
                Token{
                    TokenKind::Identifier,
                    {},
                    statement.span,
                    {}},
                "FSIM-VHDL-UNSUPPORTED-044",
                "this statement is not supported in a VHDL procedure "
                "body");
          }
          self(self, statement.statements);
          self(self, statement.else_statements);
          for (const auto& alternative :
               statement.case_alternatives) {
            self(self, alternative.statements);
          }
        }
      };
  validate_statements(
      validate_statements, procedure.statements);
  for (const auto& [formal, was_access_object] : saved_access_formals) {
    if (was_access_object) {
      vhdl_access_object_names_.insert(formal);
    } else {
      vhdl_access_object_names_.erase(formal);
    }
  }
  return procedure;
}

}  // namespace fsim::frontend
