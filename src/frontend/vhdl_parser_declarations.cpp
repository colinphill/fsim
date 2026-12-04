// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace fsim::frontend {

std::shared_ptr<VhdlProtectedInfo> VhdlParser::parse_vhdl_protected_type(
    const Token &start, const std::string_view canonical_name,
    const bool body) {
  DesignUnit protected_region;
  const VhdlDeclarationIndexes::Frame protected_region_declarations{
      declaration_indexes_, protected_region};
  const ExternalAliasRegion external_alias_region{*this};
  protected_region.language = Language::Vhdl2008;

  if (!body && match_keyword("generic", true)) {
    require_vhdl_standard(
        previous(), VhdlStandard::Vhdl2019,
        "a generic interface on a protected type",
        "select VHDL-2019 or move the generic interface outside the protected "
        "type");
    parse_vhdl_generics(protected_region, previous(), true);
  }

  auto argument_requires_vhdl_2019 = [&](const Type &type) {
    const auto separator = type.spelling.find_last_of('.');
    const auto simple_name = type.spelling.substr(
        separator == std::string::npos ? 0 : separator + 1);
    const auto found = vhdl_named_type_kinds_.find(simple_name);
    return found != vhdl_named_type_kinds_.end() &&
           (found->second == TypeDeclarationKind::VhdlAccess ||
            found->second == TypeDeclarationKind::VhdlFile ||
            found->second == TypeDeclarationKind::VhdlProtected);
  };
  auto require_extended_method_parameters = [&](const auto &arguments) {
    for (const auto &argument : arguments) {
      bool extended = argument_requires_vhdl_2019(argument.type);
      if constexpr (std::same_as<std::remove_cvref_t<decltype(argument)>,
                                 FunctionArgument>) {
        extended = extended || argument.vhdl_file;
      } else {
        extended = extended ||
                   argument.object_class == InterfaceObjectClass::File;
      }
      if (!extended) {
        continue;
      }
      Token parameter;
      parameter.kind = TokenKind::Identifier;
      parameter.text = argument.name;
      parameter.span = argument.span;
      require_vhdl_standard(
          parameter, VhdlStandard::Vhdl2019,
          "an access, file, or protected parameter on a protected method",
          "select VHDL-2019 or use a scalar or composite value parameter");
    }
  };

  std::vector<VariableDeclaration> variables;
  std::vector<SignalAliasDeclaration> method_aliases;
  const VhdlDeclarationIndexes::Frame variable_declarations{
      declaration_indexes_, variables};
  const VhdlDeclarationIndexes::Frame method_alias_declarations{
      declaration_indexes_, method_aliases};
  std::vector<ParameterDeclaration> body_constants;
  while (!at_end() &&
         !(keyword("end", 0, true) && keyword("protected", 1, true))) {
    if ((keyword("pure", 0, true) || keyword("impure", 0, true)) &&
        keyword("function", 1, true)) {
      const bool pure = match_keyword("pure", true);
      if (!pure) {
        (void)match_keyword("impure", true);
      }
      const auto function_start = expect_keyword("function", true);
      const auto prior_size = protected_region.functions.size();
      parse_vhdl_function_item(protected_region, function_start, pure, !body);
      for (auto index = prior_size; index < protected_region.functions.size();
           ++index) {
        require_extended_method_parameters(
            protected_region.functions[index].arguments);
      }
      continue;
    }
    if (match_keyword("function", true)) {
      const auto prior_size = protected_region.functions.size();
      parse_vhdl_function_item(protected_region, previous(), true, !body);
      for (auto index = prior_size; index < protected_region.functions.size();
           ++index) {
        require_extended_method_parameters(
            protected_region.functions[index].arguments);
      }
      continue;
    }
    if (match_keyword("procedure", true)) {
      const auto prior_size = protected_region.procedures.size();
      parse_vhdl_procedure_item(protected_region, previous(), !body);
      for (auto index = prior_size; index < protected_region.procedures.size();
           ++index) {
        require_extended_method_parameters(
            protected_region.procedures[index].arguments);
      }
      continue;
    }
    if (match_keyword("alias", true)) {
      const auto alias_start = previous();
      require_vhdl_standard(
          alias_start, VhdlStandard::Vhdl2019,
          "a protected method alias",
          "select VHDL-2019 or call the protected method by its declared name");
      const auto alias_name = expect_identifier("protected method alias name");
      expect_keyword("is", true, "FSIM-VHDL-PARSE-277");
      auto target = parse_vhdl_selected_name("protected method alias target");
      std::optional<VhdlAliasSignature> signature;
      if (match(TokenKind::LeftBracket)) {
        signature = parse_vhdl_alias_signature();
      }
      expect(TokenKind::Semicolon, "';' after protected method alias",
             "FSIM-VHDL-PARSE-277");
      const auto canonical_alias = vhdl_name(alias_name.text);
      if (vhdl_declares("vhdl-protected-alias-duplicate", method_aliases,
                        vhdl_identity_key(alias_name))) {
        error(alias_name, "FSIM-VHDL-SEM-094",
              "duplicate protected method alias '" + canonical_alias + "'");
      } else {
        method_aliases.push_back(SignalAliasDeclaration{
            canonical_alias, std::move(target), {}, PortDirection::Unknown,
            span_from(alias_start, previous()), std::nullopt,
            std::move(signature)});
        method_aliases.back().vhdl_spelling = vhdl_written_spelling(alias_name);
      }
      continue;
    }

    const bool explicit_private = match_keyword("private", true);
    if (explicit_private) {
      require_vhdl_standard(
          previous(), VhdlStandard::Vhdl2019,
          "an explicitly private protected member",
          "select VHDL-2019 or place private state in the protected body");
    }
    const bool shared = match_keyword("shared", true);
    if (match_keyword("variable", true)) {
      const auto variable_start = previous();
      if (!body) {
        require_vhdl_standard(
            variable_start, VhdlStandard::Vhdl2019,
            "a protected variable declaration",
            "select VHDL-2019 or place private state in the protected body");
      }
      std::vector<Token> names{expect_identifier("protected variable name")};
      while (match(TokenKind::Comma)) {
        names.push_back(expect_identifier("protected variable name"));
      }
      expect(TokenKind::Colon, "':' after protected variable names",
             "FSIM-VHDL-PARSE-245");
      const auto variable_type = parse_vhdl_type(true, true);
      std::optional<Expression> initializer;
      if (match(TokenKind::ColonEqual)) {
        initializer = parse_expression();
      }
      expect(TokenKind::Semicolon,
             "';' after protected variable declaration",
             "FSIM-VHDL-PARSE-246");
      for (const auto &variable_name : names) {
        const auto canonical_variable = vhdl_name(variable_name.text);
        if (vhdl_declares("vhdl-protected-variable-duplicate", variables,
                          vhdl_identity_key(variable_name))) {
          error(variable_name, "FSIM-VHDL-SEM-091",
                "duplicate protected variable '" + canonical_variable + "'");
          continue;
        }
        variables.push_back(VariableDeclaration{
            canonical_variable, variable_type, initializer,
            span_from(variable_start, previous()), shared, false, std::nullopt,
            body || explicit_private});
        variables.back().vhdl_spelling = vhdl_written_spelling(variable_name);
        note_vhdl_access_object(canonical_variable,
                                vhdl_identity_key(variable_name), variable_type);
      }
      continue;
    }
    if (explicit_private || shared) {
      error(current(), "FSIM-VHDL-PARSE-245",
            "expected 'variable' after protected object qualifier");
      skip_to_semicolon();
      continue;
    }

    // A protected body may declare types, subtypes, constants, files,
    // aliases, attributes and use clauses (IEEE 1076-2008 5.6.3).
    if (body && match_keyword("file", true)) {
      parse_vhdl_file_declaration(variables, previous());
      continue;
    }
    if (keyword("use", 0, true)) {
      if (auto use_item = parse_context_item()) {
        deferred_context_items_.push_back(std::move(*use_item));
      }
      continue;
    }
    if (body &&
        parse_vhdl_local_nonobject_declaration(
            body_constants, protected_region.type_aliases,
            protected_region.signal_aliases, variables,
            protected_region.package_instances, protected_region.functions,
            protected_region.procedures, protected_region.vhdl_attributes,
            protected_region.vhdl_groups,
            &protected_region.vhdl_local_packages)) {
      continue;
    }

    const auto item = advance();
    error(item, "FSIM-VHDL-UNSUPPORTED-055",
          "unsupported protected type declarative item '" + item.text + "'");
    skip_to_semicolon();
  }

  expect_keyword("end", true, "FSIM-VHDL-PARSE-247");
  expect_keyword("protected", true, "FSIM-VHDL-PARSE-248");
  if (body) {
    expect_keyword("body", true, "FSIM-VHDL-PARSE-249");
  }
  if (at(TokenKind::Identifier)) {
    const auto end_name = advance();
    if (vhdl_name(end_name.text) != canonical_name) {
      error(end_name, "FSIM-VHDL-SEM-092",
            "protected type end name '" + vhdl_name(end_name.text) +
                "' does not match '" + std::string(canonical_name) + "'");
    }
  }
  expect(TokenKind::Semicolon, "';' after protected type declaration",
         "FSIM-VHDL-PARSE-250");

  auto protected_info = std::make_shared<VhdlProtectedInfo>();
  protected_info->body = body;
  protected_info->generic_parameters = std::move(protected_region.parameters);
  protected_info->variables = std::move(variables);
  protected_info->functions = std::move(protected_region.functions);
  protected_info->procedures = std::move(protected_region.procedures);
  protected_info->method_aliases = std::move(method_aliases);
  protected_info->constants = std::move(body_constants);
  protected_info->type_aliases = std::move(protected_region.type_aliases);
  protected_info->object_aliases = std::move(protected_region.signal_aliases);
  protected_info->vhdl_attributes = std::move(protected_region.vhdl_attributes);
  protected_info->vhdl_groups = std::move(protected_region.vhdl_groups);
  protected_info->vhdl_local_packages =
      std::move(protected_region.vhdl_local_packages);
  protected_info->span = span_from(start, previous());
  return protected_info;
}

void VhdlParser::parse_vhdl_mode_view_declaration(
    std::vector<TypeAliasDeclaration> &declarations, const Token &start,
    const bool nested_scope) {
  (void)nested_scope;
  require_vhdl_standard(
      start, VhdlStandard::Vhdl2019, "a mode view declaration",
      "select VHDL-2019 or declare ordinary scalar interface modes");

  const auto name = expect_identifier("mode view name");
  const auto canonical_name = vhdl_name(name.text);
  const VhdlWrittenSpellingScope written_spelling(declarations, name);
  const bool duplicate =
      vhdl_named("vhdl-mode-view-duplicate", declarations, canonical_name,
                 [](const TypeAliasDeclaration &) { return true; }) != nullptr;
  if (duplicate) {
    error(name, "FSIM-VHDL-SEM-107",
          "duplicate mode view declaration '" + canonical_name + "'");
  }

  expect_keyword("of", true, "FSIM-VHDL-PARSE-287");
  auto record_subtype = parse_vhdl_type(true, true);
  expect_keyword("is", true, "FSIM-VHDL-PARSE-287");

  std::vector<VhdlModeViewElement> elements;
  std::unordered_set<std::string> element_names;
  while (!at_end() &&
         !(keyword("end", 0, true) && keyword("view", 1, true))) {
    std::vector<Token> names{expect_identifier("mode view element name")};
    while (match(TokenKind::Comma)) {
      names.push_back(expect_identifier("mode view element name"));
    }
    expect(TokenKind::Colon, "':' after mode view element names",
           "FSIM-VHDL-PARSE-287");

    VhdlModeViewElementKind kind = VhdlModeViewElementKind::direction;
    PortDirection direction = PortDirection::Unknown;
    std::string referenced_view;
    if (match_keyword("in", true)) {
      direction = PortDirection::Input;
    } else if (match_keyword("out", true)) {
      direction = PortDirection::Output;
    } else if (match_keyword("inout", true)) {
      direction = PortDirection::Inout;
    } else if (match_keyword("buffer", true)) {
      direction = PortDirection::Buffer;
    } else if (match_keyword("linkage", true)) {
      error(previous(), "FSIM-VHDL-SEM-108",
            "a mode view element cannot have linkage mode");
    } else if (match_keyword("view", true)) {
      if (match(TokenKind::LeftParen)) {
        kind = VhdlModeViewElementKind::array_view;
        referenced_view = parse_vhdl_selected_name(
            "array element mode view name");
        expect(TokenKind::RightParen, "')' after array element mode view",
               "FSIM-VHDL-PARSE-287");
      } else {
        kind = VhdlModeViewElementKind::record_view;
        referenced_view = parse_vhdl_selected_name(
            "record element mode view name");
      }
    } else {
      error(current(), "FSIM-VHDL-PARSE-287",
            "expected an element mode or nested mode view indication");
      if (!at(TokenKind::Semicolon)) {
        advance();
      }
    }
    expect(TokenKind::Semicolon, "';' after mode view element definition",
           "FSIM-VHDL-PARSE-287");

    for (const auto &element_name : names) {
      // The element's lexical identity (IEEE 1076-2019 15.4.3): a basic
      // identifier folded, an extended one exactly as written, so `f` and
      // `\f\` are different elements (6.5.2) and the HIR name of an
      // extended one keeps it.
      const auto canonical_element =
          support::canonical_vhdl_spelling(element_name.text);
      if (!element_names.insert(canonical_element).second) {
        error(element_name, "FSIM-VHDL-SEM-107",
              "duplicate mode view element '" + canonical_element + "'");
        continue;
      }
      elements.push_back(VhdlModeViewElement{
          canonical_element, kind, direction, referenced_view,
          span_from(element_name, previous())});
    }
  }

  expect_keyword("end", true, "FSIM-VHDL-PARSE-287");
  expect_keyword("view", true, "FSIM-VHDL-PARSE-287");
  if (at(TokenKind::Identifier)) {
    const auto end_name = advance();
    if (vhdl_name(end_name.text) != canonical_name) {
      error(end_name, "FSIM-VHDL-SEM-107",
            "mode view end name '" + vhdl_name(end_name.text) +
                "' does not match declaration name '" + canonical_name +
                "'");
    }
  }
  expect(TokenKind::Semicolon, "';' after mode view declaration",
         "FSIM-VHDL-PARSE-287");

  if (!duplicate) {
    declarations.push_back(TypeAliasDeclaration{
        canonical_name, std::move(record_subtype), span_from(start, previous()),
        { }, TypeDeclarationKind::VhdlModeView, { }, std::move(elements),
        { }, false});
  }
}

void VhdlParser::parse_type_declaration(DesignUnit &unit, const Token &start,
                                        const bool nested_scope) {
  const auto name = expect_identifier("type name");
  const auto canonical_name = vhdl_name(name.text);
  const VhdlWrittenSpellingScope written_spelling(unit.type_aliases, name);
  vhdl_subtype_type_marks_.insert_or_assign(canonical_name, canonical_name);
  const auto *const prior =
      vhdl_named("vhdl-type-prior-declaration", unit.type_aliases,
                 canonical_name, [](const TypeAliasDeclaration &) { return true; });
  auto prior_declaration =
      prior == nullptr
          ? unit.type_aliases.end()
          : unit.type_aliases.begin() +
                static_cast<std::ptrdiff_t>(prior - unit.type_aliases.data());
  const bool incomplete_declaration = at(TokenKind::Semicolon);
  const bool completing_incomplete =
      !incomplete_declaration && prior_declaration != unit.type_aliases.end() &&
      prior_declaration->declaration_kind ==
          TypeDeclarationKind::VhdlIncomplete;
  // A protected type body completes the protected type declared earlier in
  // the same declarative region (IEEE 1076-2008 5.6.3).
  const bool completing_protected =
      keyword("is", 0, true) && keyword("protected", 1, true) &&
      keyword("body", 2, true) &&
      (prior_declaration == unit.type_aliases.end() ||
       prior_declaration->declaration_kind ==
           TypeDeclarationKind::VhdlProtected);
  const bool duplicate =
      (!nested_scope && vhdl_named_types_.contains(canonical_name) &&
       !completing_incomplete && !completing_protected) ||
      (prior_declaration != unit.type_aliases.end() &&
       !completing_incomplete && !completing_protected) ||
      vhdl_named("vhdl-type-generic-conflict", unit.parameters, canonical_name,
                 [](const ParameterDeclaration &parameter) {
                   return parameter.kind == ParameterKind::Type;
                 }) != nullptr;
  if (duplicate) {
    error(name, "FSIM-VHDL-SEM-036",
          "duplicate bounded type declaration '" + canonical_name + "'");
  }
  if (incomplete_declaration) {
    advance();
    if (!duplicate) {
      Type type;
      type.spelling = canonical_name;
      type.nominal_type = vhdl_declaration_identity(start, canonical_name);
      type.vhdl_type_declaration = type.nominal_type;
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              TypeDeclarationKind::VhdlIncomplete,
              { },
              { },
              { },
              false });
    }
    return;
  }
  // The full declaration completing an incomplete one records where the
  // type was first declared (IEEE 1076-2019 5.4.2), however it is stored.
  struct CompletedIncomplete {
    DesignUnit& unit;
    const std::string& name;
    std::optional<SourceSpan> span;
    ~CompletedIncomplete() {
      if (!span) {
        return;
      }
      const auto full = std::find_if(unit.type_aliases.rbegin(),
          unit.type_aliases.rend(),
          [&](const TypeAliasDeclaration &declaration) {
            return declaration.name == name;
          });
      if (full != unit.type_aliases.rend()) {
        full->vhdl_incomplete_span = span;
      }
    }
  } completed_incomplete { unit, canonical_name, std::nullopt };
  if (completing_incomplete) {
    completed_incomplete.span = prior_declaration->span;
    declaration_indexes_.erase(unit.type_aliases, prior_declaration);
  }
  expect_keyword("is", true, "FSIM-VHDL-PARSE-127");
  if (match_keyword("file", true)) {
    expect_keyword("of", true, "FSIM-VHDL-PARSE-254");
    const auto element_start = current();
    auto element_type = parse_vhdl_type(true, true);
    const auto element_span = cover(element_start.span, previous().span);
    expect(TokenKind::Semicolon, "';' after file type declaration",
           "FSIM-VHDL-PARSE-255");

    Type type;
    type.spelling = canonical_name;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    VhdlFileInfo file;
    file.element_span = element_span;
    file.element_types.push_back(std::move(element_type));
    type.vhdl_file = std::move(file);
    if (!duplicate) {
      vhdl_named_type_kinds_.insert_or_assign(
          canonical_name, TypeDeclarationKind::VhdlFile);
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              TypeDeclarationKind::VhdlFile,
              { },
              { },
              { },
              false });
    }
    return;
  }
  if (match_keyword("access", true)) {
    vhdl_access_type_names_.insert(canonical_name);
    const auto designated_start = current();
    auto designated_type = parse_vhdl_type(true, true);
    const auto designated_span = cover(designated_start.span, previous().span);
    {
      auto designated_mark = std::string_view { designated_type.spelling };
      if (const auto dot = designated_mark.find_last_of('.');
          dot != std::string_view::npos) {
        designated_mark.remove_prefix(dot + 1U);
      }
      const auto kind = vhdl_named_type_kinds_.find(
          vhdl_name(std::string { designated_mark }));
      if (kind != vhdl_named_type_kinds_.end()
          && kind->second == TypeDeclarationKind::VhdlProtected) {
        vhdl_access_type_names_.erase(canonical_name);
        vhdl_protected_access_type_names_.insert(canonical_name);
      }
    }
    expect(TokenKind::Semicolon, "';' after access type declaration",
           "FSIM-VHDL-PARSE-237");

    Type type;
    type.spelling = canonical_name;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    VhdlAccessInfo access;
    access.designated_span = designated_span;
    access.designated_types.push_back(std::move(designated_type));
    if (vhdl_standard_ >= VhdlStandard::Vhdl2019) {
      access.deallocate_releases_storage = false;
      access.reclaim_when_unreachable = true;
      access.simulation_lifetime = false;
    }
    type.vhdl_access = std::move(access);
    if (!duplicate) {
      vhdl_named_type_kinds_.insert_or_assign(
          canonical_name, TypeDeclarationKind::VhdlAccess);
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              TypeDeclarationKind::VhdlAccess,
              { },
              { },
              { },
              false });
    }
    return;
  }
  if (match_keyword("range", true)) {
    const auto range_start = previous();
    // A range or a range attribute (`type t is range a'range(1)`).
    auto parsed_range = parse_vhdl_discrete_range(false);
    if (!parsed_range) {
      error(current(), "FSIM-VHDL-PARSE-238",
            "expected 'to' or 'downto' in physical type range");
      parsed_range.emplace();
    }
    auto left_expression = std::move(parsed_range->left);
    auto right_expression = std::move(parsed_range->right);
    const bool descending = parsed_range->descending
        && !parsed_range->direction_from_bounds;
    const auto range_span = cover(range_start.span, previous().span);
    if (!keyword("units", 0, true)) {
      // IEEE 1076-2019 5.2.3.1 and 5.2.5.1: a range constraint without
      // units declares an integer type, or a floating type when its bounds
      // are of a floating type. Their types are known only once analysis has
      // typed them (a bound may be a constant of another package): the
      // declaration is kept here as a subtype of INTEGER with its range, and
      // analysis gives a floating type its REAL representation
      // (Typing::decide_scalar_definition_class). No spelling decides it.
      Type type = vhdl_predefined_integer_type(vhdl_standard_, "integer");
      {
        type.integer_base_range = type.integer_range;
        type.integer_base_range_expression = type.integer_range_expression;
        const auto left = simple_vhdl_integer_constant(left_expression);
        const auto right = simple_vhdl_integer_constant(right_expression);
        if (left && right) {
          type.integer_range = IntegerRange{*left, *right, descending};
        } else {
          type.integer_range.reset();
        }
        type.integer_range_expression =
            IntegerRangeExpression{std::move(left_expression),
                                   std::move(right_expression), range_span,
                                   descending,
                                   parsed_range->direction_from_bounds};
      }
      // The declaration is retained like a subtype of its predefined base
      // so ranges, attributes, and arithmetic follow INTEGER (or REAL once
      // analysis has decided the class).
      type.spelling = "integer";
      type.vhdl_type_declaration = vhdl_declaration_identity(start, canonical_name);
      type.builtin_declaration = false;
      expect(TokenKind::Semicolon, "';' after scalar type declaration",
             "FSIM-VHDL-PARSE-244");
      if (!duplicate) {
        if (!nested_scope) {
          vhdl_named_types_.insert(canonical_name);
        }
        unit.type_aliases.push_back(
            TypeAliasDeclaration { canonical_name,
                std::move(type),
                span_from(start, previous()),
                { },
                TypeDeclarationKind::VhdlSubtype,
                { },
                { },
                { },
                false,
                true });
      }
      return;
    }
    expect_keyword("units", true, "FSIM-VHDL-PARSE-239");

    VhdlPhysicalInfo physical;
    physical.range = DiscreteRangeExpression{std::move(left_expression),
                                             std::move(right_expression),
                                             range_span, descending};
    std::unordered_set<std::string> unit_names;
    while (!at_end() &&
           !(keyword("end", 0, true) && keyword("units", 1, true))) {
      const auto unit_start = current();
      if (!at(TokenKind::Identifier)) {
        // Recover from a malformed unit without looping on the same token.
        error(unit_start, "FSIM-VHDL-PARSE-240",
              "expected a physical unit declaration");
        skip_to_semicolon();
        if (unit_start.span.begin.offset == current().span.begin.offset) {
          break;
        }
        continue;
      }
      const auto unit_name = expect_identifier("physical unit name");
      const auto canonical_unit = vhdl_name(unit_name.text);
      // Units are distinct identifiers (15.4: `u` and `\u\` differ).
      if (!unit_names.insert(vhdl_identity_key(unit_name)).second) {
        error(unit_name, "FSIM-VHDL-SEM-088",
              "duplicate physical unit '" + canonical_unit + "'");
      }
      std::optional<Expression> scale;
      if (match(TokenKind::Assign)) {
        scale = parse_expression();
      } else if (!physical.units.empty()) {
        error(current(), "FSIM-VHDL-PARSE-240",
              "a secondary physical unit requires '= physical_literal'");
      }
      expect(TokenKind::Semicolon, "';' after physical unit declaration",
             "FSIM-VHDL-PARSE-241");
      vhdl_physical_unit_names_.insert(vhdl_identity_key(unit_name));
      physical.units.push_back(
          VhdlPhysicalUnit{vhdl_identity_key(unit_name), std::move(scale),
                           std::nullopt,
                           span_from(unit_start, previous())});
      physical.units.back().vhdl_spelling = vhdl_written_spelling(unit_name);
    }
    if (physical.units.empty()) {
      error(current(), "FSIM-VHDL-SEM-089",
            "a physical type requires a primary unit");
    }
    expect_keyword("end", true, "FSIM-VHDL-PARSE-242");
    expect_keyword("units", true, "FSIM-VHDL-PARSE-243");
    if (at(TokenKind::Identifier)) {
      const auto end_name = advance();
      if (vhdl_name(end_name.text) != canonical_name) {
        error(end_name, "FSIM-VHDL-SEM-090",
              "physical type end name '" + vhdl_name(end_name.text) +
                  "' does not match '" + canonical_name + "'");
      }
    }
    expect(TokenKind::Semicolon, "';' after physical type declaration",
           "FSIM-VHDL-PARSE-244");

    Type type;
    type.spelling = canonical_name;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    type.vhdl_physical = std::move(physical);
    if (!duplicate) {
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              TypeDeclarationKind::VhdlPhysical,
              { },
              { },
              { },
              false });
    }
    return;
  }
  if (match_keyword("protected", true)) {
    require_vhdl_standard(
        previous(), VhdlStandard::Vhdl2000, "a protected type declaration",
        "select VHDL-2000 or replace the protected object with an ordinary "
        "package-managed declaration");
    const bool body = match_keyword("body", true);
    if (!duplicate && !body) {
      vhdl_named_type_kinds_.insert_or_assign(
          canonical_name, TypeDeclarationKind::VhdlProtected);
    }

    Type type;
    type.spelling = canonical_name;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    type.vhdl_protected =
        parse_vhdl_protected_type(start, canonical_name, body);
    if (!duplicate) {
      if (!nested_scope && !body) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              body ? TypeDeclarationKind::VhdlProtectedBody
                   : TypeDeclarationKind::VhdlProtected,
              { },
              { },
              { },
              false });
    }
    return;
  }
  if (match_keyword("array", true)) {
    Type type;
    type.spelling = canonical_name;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    VhdlArrayInfo array;

    expect(TokenKind::LeftParen, "'(' after array", "FSIM-VHDL-PARSE-143");
    do {
      VhdlArrayDimension dimension;
      const auto index_start = current();
      // A type mark (possibly selected) heads an index subtype definition
      // `T range <>`, a constrained `T range L to R`, or a bare discrete
      // subtype `T` (IEEE 1076-2008 5.3.2.1).
      std::size_t mark_end = 0;
      if (at(TokenKind::Identifier)) {
        mark_end = 1;
        while (at(TokenKind::Dot, mark_end) &&
               at(TokenKind::Identifier, mark_end + 1)) {
          mark_end += 2;
        }
      }
      const bool ranged_mark = mark_end != 0 && keyword("range", mark_end, true);
      const bool bare_mark =
          mark_end != 0 && (at(TokenKind::RightParen, mark_end) ||
                            at(TokenKind::Comma, mark_end));
      bool full_index_range = false;
      if (ranged_mark || bare_mark) {
        const auto mark_start = current();
        std::string mark;
        for (std::size_t part = 0; part < mark_end; ++part) {
          const auto token = advance();
          mark += token.kind == TokenKind::Dot ? std::string{"."}
                                               : vhdl_name(token.text);
        }
        dimension.index_subtype = mark;
        dimension.index_span = cover(mark_start.span, previous().span);
        if (ranged_mark) {
          match_keyword("range", true);
          if (match(TokenKind::Less)) {
            dimension.unconstrained = true;
            expect(TokenKind::Greater,
                   "'>' in unconstrained array index '<>'",
                   "FSIM-VHDL-PARSE-144");
          }
        } else {
          full_index_range = true;
        }
      } else {
        dimension.index_subtype = "integer";
        dimension.index_subtype_implied = true;
        dimension.index_span = index_start.span;
      }

      const auto simple_index = dimension.index_subtype.substr(
          dimension.index_subtype.find_last_of('.') == std::string::npos
              ? 0
              : dimension.index_subtype.find_last_of('.') + 1);
      if (simple_index == "integer" || simple_index == "natural" ||
          simple_index == "positive") {
        dimension.index_base_range =
            vhdl_predefined_integer_range(vhdl_standard_, simple_index);
      }

      if (full_index_range) {
        // The bare discrete subtype contributes its own complete range.
        // Preserve the subtype's direction as well as its endpoints;
        // endpoint order alone loses descending singleton and null ranges.
        const auto bound = [&](const std::string_view attribute) {
          return Expression{
              ExpressionKind::Call, std::string{"'"} + std::string{attribute},
              {Expression{ExpressionKind::Identifier, dimension.index_subtype,
                          {}, dimension.index_span}},
              dimension.index_span};
        };
        dimension.constraint = DiscreteRangeExpression{
            bound("left"), bound("right"), dimension.index_span, false,
            true};
      } else if (!dimension.unconstrained) {
        // A range or a range attribute (`T range x'range`).
        auto range = parse_vhdl_discrete_range(false);
        if (!range) {
          error(current(), "FSIM-VHDL-PARSE-145",
                "expected 'to' or 'downto' in array index range");
          range.emplace();
        }
        range->span = cover(index_start.span, previous().span);
        dimension.constraint = std::move(*range);
      }
      array.dimensions.push_back(std::move(dimension));
    } while (match(TokenKind::Comma));
    // An array type definition is either unbounded (every index `<>`) or
    // constrained (IEEE 1076-2008 5.3.2.1).
    if (std::ranges::any_of(array.dimensions,
            [](const VhdlArrayDimension& dimension) { return dimension.unconstrained; })
        && !std::ranges::all_of(array.dimensions,
            [](const VhdlArrayDimension& dimension) { return dimension.unconstrained; })) {
      error(current(), "FSIM-VHDL-SEM-119",
            "an array type definition cannot mix unbounded '<>' and "
            "constrained index ranges");
    }
    expect(TokenKind::RightParen, "')' after array index definition",
           "FSIM-VHDL-PARSE-146");
    expect_keyword("of", true, "FSIM-VHDL-PARSE-147");
    const auto element_start = current();
    const auto element_type = parse_vhdl_type(true, true);
    const auto element_simple_name = element_type.spelling.substr(
        element_type.spelling.find_last_of('.') == std::string::npos
            ? 0
            : element_type.spelling.find_last_of('.') + 1);
    const bool unconstrained_builtin_element = !element_type.packed_range && !element_type.packed_range_expression && element_type.vhdl_array_constraints.empty() && (element_simple_name == "bit_vector" || element_simple_name == "std_logic_vector" || element_simple_name == "std_ulogic_vector" || element_simple_name == "signed" || element_simple_name == "unsigned" || element_simple_name == "string");
    if (unconstrained_builtin_element) {
        require_vhdl_standard(
            element_start, VhdlStandard::Vhdl2008,
            "an unconstrained array element subtype",
            "select VHDL-2008 or constrain the element subtype in the array "
            "declaration");
    }
    const bool unresolved_element = !element_type.named_type.empty();
    const auto element_width = element_type.width();
    const bool scalar_element =
        unresolved_element || (element_width && *element_width == 1 &&
                               element_type.packed_members.empty() &&
                               element_type.enumeration_literals.empty() &&
                               element_type.domain != ValueDomain::Integer &&
                               element_type.domain != ValueDomain::Unknown);
    expect(TokenKind::Semicolon, "';' after array type declaration",
           "FSIM-VHDL-PARSE-148");

    const auto &first_dimension = array.dimensions.front();
    array.index_subtype = first_dimension.index_subtype;
    array.index_span = first_dimension.index_span;
    array.index_base_range = first_dimension.index_base_range;
    array.element_spelling = element_type.spelling;
    array.element_named_type = element_type.named_type;
    array.element_span = element_type.named_type_span.source_name.empty()
                             ? element_start.span
                             : element_type.named_type_span;
    array.element_domain = element_type.domain;
    array.unconstrained = std::ranges::any_of(
        array.dimensions, [](const VhdlArrayDimension &dimension) {
          return dimension.unconstrained;
        });
    array.element_types.push_back(element_type);
    const bool legacy_scalar_array =
        array.dimensions.size() == 1 && scalar_element;
    type.domain =
        legacy_scalar_array ? element_type.domain : ValueDomain::Unknown;
    if (legacy_scalar_array && first_dimension.constraint) {
      const auto &constraint = *first_dimension.constraint;
      const auto left = simple_vhdl_integer_constant(constraint.left);
      const auto right = simple_vhdl_integer_constant(constraint.right);
      if (left && right) {
        type.packed_range = PackedRange{*left, *right, constraint.descending};
      }
      type.packed_range_expression =
          PackedRangeExpression{constraint.left, constraint.right,
                                constraint.span, constraint.descending};
    }
    type.vhdl_array = std::move(array);
    if (!duplicate) {
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(
          TypeAliasDeclaration { canonical_name,
              std::move(type),
              span_from(start, previous()),
              { },
              TypeDeclarationKind::VhdlArray,
              { },
              { },
              { },
              false });
    }
    return;
  }
  if (match(TokenKind::LeftParen)) {
    Type type;
    type.spelling = canonical_name;
    type.domain = ValueDomain::Bit2;
    type.nominal_type = vhdl_declaration_identity(start, canonical_name);
    type.vhdl_type_declaration = type.nominal_type;
    std::vector<EnumLiteralDeclaration> literals;
    std::unordered_set<std::string> literal_names;
    while (!at_end() && !at(TokenKind::RightParen) &&
           !at(TokenKind::Semicolon)) {
      if (!at(TokenKind::Identifier) && !at(TokenKind::CharacterLiteral)) {
        error(current(), "FSIM-VHDL-PARSE-136",
              "an enumeration literal must be an identifier or character "
              "literal");
        advance();
      } else {
        const auto literal = advance();
        const auto literal_name = literal.kind == TokenKind::Identifier
                                      ? vhdl_name(literal.text)
                                      : literal.text;
        // An extended literal is a different identifier from the basic one
        // with its decoded name (15.4.3).
        const bool extended_literal =
            literal.kind == TokenKind::Identifier &&
            support::is_extended_vhdl_identifier(literal.text);
        if (!literal_names
                 .insert(extended_literal ? literal.text : literal_name)
                 .second) {
          error(literal, "FSIM-VHDL-SEM-040",
                "duplicate enumeration literal '" + literal_name + "'");
        } else {
          type.enumeration_literals.push_back(literal_name);
          literals.push_back(
              EnumLiteralDeclaration{literal_name,
                                     Expression{ExpressionKind::IntegerLiteral,
                                                std::to_string(literals.size()),
                                                {},
                                                literal.span},
                                     literal.span});
          if (literal.kind == TokenKind::Identifier) {
            literals.back().vhdl_spelling = vhdl_written_spelling(literal);
          }
        }
      }
      if (at(TokenKind::RightParen)) {
        break;
      }
      if (!match(TokenKind::Comma)) {
        error(current(), "FSIM-VHDL-PARSE-137",
              "expected ',' between enumeration literals");
        while (!at_end() && !at(TokenKind::Comma) &&
               !at(TokenKind::RightParen) && !at(TokenKind::Semicolon)) {
          advance();
        }
        (void)match(TokenKind::Comma);
      } else if (at(TokenKind::RightParen)) {
        error(previous(), "FSIM-VHDL-PARSE-138",
              "an enumeration declaration cannot end with ','");
      }
    }
    if (type.enumeration_literals.empty()) {
      error(name, "FSIM-VHDL-PARSE-139",
            "an enumeration type requires at least one literal");
    }
    expect(TokenKind::RightParen, "')' after enumeration literals",
           "FSIM-VHDL-PARSE-140");
    expect(TokenKind::Semicolon, "';' after enumeration type declaration",
           "FSIM-VHDL-PARSE-141");

    std::uint64_t maximum_ordinal = type.enumeration_literals.empty()
                                        ? 0
                                        : type.enumeration_literals.size() - 1U;
    std::uint64_t width = 1;
    while (maximum_ordinal > 1U) {
      ++width;
      maximum_ordinal >>= 1U;
    }
    type.packed_range =
        PackedRange{static_cast<std::int64_t>(width - 1U), 0, true};
    if (!type.enumeration_literals.empty()) {
      type.enumeration_range = EnumerationRange{
          0, static_cast<std::int64_t>(type.enumeration_literals.size() - 1U),
          false};
    }
    if (!duplicate && !type.enumeration_literals.empty()) {
      if (!nested_scope) {
        vhdl_named_types_.insert(canonical_name);
      }
      unit.type_aliases.push_back(TypeAliasDeclaration {
          canonical_name, std::move(type), span_from(start, previous()),
          std::move(literals), TypeDeclarationKind::VhdlEnumeration, { },
          { }, { }, false });
    }
    return;
  }
  if (!match_keyword("record", true)) {
    error(current(), "FSIM-VHDL-UNSUPPORTED-026",
          "bounded VHDL type declarations require a record definition");
    skip_to_semicolon();
    return;
  }

  Type type;
  type.spelling = canonical_name;
  type.domain = ValueDomain::Bit2;
  type.packed_aggregate = PackedAggregateKind::Struct;
  type.nominal_type = vhdl_declaration_identity(start, canonical_name);
  type.vhdl_type_declaration = type.nominal_type;
  std::unordered_set<std::string> member_names;
  // VHDL-2019 allows a record type without elements (LCS-2016-082).
  const bool empty_record = keyword("end", 0, true)
      && keyword("record", 1, true)
      && vhdl_standard_ >= VhdlStandard::Vhdl2019;
  while (!at_end() &&
         !(keyword("end", 0, true) && keyword("record", 1, true))) {
    const auto member_start = current();
    const auto member_index = index_;
    std::vector<Token> names;
    names.push_back(expect_identifier("record element name"));
    while (match(TokenKind::Comma)) {
      names.push_back(expect_identifier("record element name"));
    }
    expect(TokenKind::Colon, "':' after record element names",
           "FSIM-VHDL-PARSE-128");
    // An element subtype indication may name a resolution function
    // (IEEE 1076-2008 6.3).
    auto resolution_function = parse_vhdl_resolution_indication(false);
    auto member_type = parse_vhdl_type(true, true);
    if (!resolution_function.empty()) {
      member_type.vhdl_resolution_function = std::move(resolution_function);
    }
    const bool supported = !member_type.named_type.empty() ||
                           member_type.domain != ValueDomain::Unknown;
    if (!supported) {
      error(member_start, "FSIM-VHDL-UNSUPPORTED-026",
            "a VHDL record element requires a scalar, integer, statically "
            "ranged vector, or named complete or incomplete subtype");
    }
    expect(TokenKind::Semicolon, "';' after record element declaration",
           "FSIM-VHDL-PARSE-129");
    for (const auto &member_name : names) {
      const auto canonical_member = vhdl_name(member_name.text);
      // Two element declarations declare the same element when their
      // identifiers have one lexical identity (IEEE 1076-2019 15.4.3,
      // 5.3.3): `f` and `F` do, `f` and `\f\` do not.
      if (!member_names
               .insert(support::canonical_vhdl_spelling(member_name.text))
               .second) {
        error(member_name, "FSIM-VHDL-SEM-035",
              "duplicate record element '" + canonical_member + "'");
        continue;
      }
      if (!supported) {
        continue;
      }
      type.packed_members.push_back(PackedMember{
          canonical_member, member_type.domain, member_type.spelling,
          member_type.packed_range, member_type.is_signed,
          member_type.packed_range_expression, 0,
          cover(member_start.span, previous().span),
          // An integer element keeps its subtype (its storage width; its
          // range is the resolved mark's, 6.4.2.3); so do a REAL element
          // and one of a STANDARD enumeration type (SEVERITY_LEVEL, ...):
          // their packed width is a representation, not an index range
          // (5.2.5, 5.2.2, 6.3).
          member_type.named_type.empty() && !member_type.integer_range
                  && member_type.domain != ValueDomain::Integer
                  && member_type.systemverilog_scalar
                      != SystemVerilogScalarKind::Real
                  && member_type.enumeration_literals.empty()
                  && member_type.vhdl_resolution_function.empty()
                  && !member_type.integer_range_expression
                  && !member_type.discrete_range_expression
                  && !member_type.enumeration_range_expression
              ? std::vector<Type>{}
              : std::vector<Type>{member_type},
          std::nullopt, false, support::SystemVerilogBuiltinType::none,
          member_type.vhdl_written_type_mark,
          member_type.vhdl_written_type_mark_span});
      if (member_name.text.starts_with('\\')) {
        type.packed_members.back().vhdl_extended_identifier = member_name.text;
      }
      if (member_type.domain == ValueDomain::Logic9) {
        type.domain = ValueDomain::Logic9;
      } else if (member_type.domain == ValueDomain::Logic4 &&
                 type.domain != ValueDomain::Logic9) {
        type.domain = ValueDomain::Logic4;
      }
    }
    // An element declaration that consumed nothing (a missing `end record`
    // before `end;`) has been reported; stop instead of reporting it again.
    if (index_ == member_index) {
      break;
    }
  }
  if (type.packed_members.empty() && !empty_record) {
    error(name, "FSIM-VHDL-PARSE-130",
          "a bounded VHDL record type requires at least one supported "
          "element");
  }
  expect_keyword("end", true, "FSIM-VHDL-PARSE-131");
  expect_keyword("record", true, "FSIM-VHDL-PARSE-131");
  if (at(TokenKind::Identifier)) {
    const auto end_name = advance();
    if (vhdl_name(end_name.text) != canonical_name) {
      error(end_name, "FSIM-VHDL-SEM-037",
            "record end name '" + vhdl_name(end_name.text) +
                "' does not match type name '" + canonical_name + "'");
    }
  }
  expect(TokenKind::Semicolon, "';' after record type declaration",
         "FSIM-VHDL-PARSE-131");

  std::uint64_t total_width = 0;
  bool concrete = !type.packed_members.empty();
  for (const auto &member : type.packed_members) {
    const auto width = member.width();
    if (!width || *width == 0 ||
        *width > std::numeric_limits<std::uint64_t>::max() - total_width) {
      concrete = false;
      break;
    }
    total_width += *width;
  }
  if (concrete && total_width != 0 &&
      total_width - 1U <= static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max())) {
    auto offset = total_width;
    for (auto &member : type.packed_members) {
      offset -= *member.width();
      member.lsb_offset = offset;
    }
    type.packed_range =
        PackedRange{static_cast<std::int64_t>(total_width - 1U), 0, true};
  }

  if (!duplicate) {
    if (!nested_scope) {
      vhdl_named_types_.insert(canonical_name);
    }
    unit.type_aliases.push_back(
        TypeAliasDeclaration { canonical_name,
            std::move(type),
            span_from(start, previous()),
            { },
            TypeDeclarationKind::VhdlRecord,
            { },
            { },
            { },
            false });
  }
}

void VhdlParser::parse_vhdl_shared_variable(DesignUnit &unit,
                                            const Token &start,
                                            const bool shared) {
  if (shared) {
    require_vhdl_standard(
        start, VhdlStandard::Vhdl1993, "a shared variable declaration",
        "select VHDL-1993 or use a process-local ordinary variable");
    expect_keyword("variable", true, "FSIM-VHDL-PARSE-251");
  }
    std::vector<Token> names { expect_identifier("shared variable name") };
    while (match(TokenKind::Comma)) {
        names.push_back(expect_identifier("shared variable name"));
    }
  expect(TokenKind::Colon, "':' after shared variable names",
         "FSIM-VHDL-PARSE-252");
  const auto type = parse_vhdl_resolved_subtype();
  std::optional<Expression> initializer;
  if (match(TokenKind::ColonEqual)) {
    initializer = parse_expression();
  }
  expect(TokenKind::Semicolon, "';' after shared variable declaration",
         "FSIM-VHDL-PARSE-253");
  for (const auto &name : names) {
    const auto canonical = vhdl_name(name.text);
    // The same identifier (15.4: \s\ and s differ) declared twice.
    const auto identity = vhdl_identity_key(name);
    const bool duplicate =
        vhdl_declares("vhdl-shared-variable-duplicate", unit.variables, identity) ||
        vhdl_declares("vhdl-shared-variable-signal-conflict", unit.signals, identity) ||
        vhdl_declares("vhdl-shared-variable-generic-conflict", unit.parameters, identity);
    if (duplicate) {
      error(name, "FSIM-VHDL-SEM-093",
            "duplicate shared variable declaration '" + canonical + "'");
      continue;
    }
    unit.variables.push_back(VariableDeclaration{
        canonical, type, initializer, span_from(start, previous()), shared});
    unit.variables.back().vhdl_spelling = vhdl_written_spelling(name);
    note_vhdl_access_object(canonical, vhdl_identity_key(name), type);
  }
}

void VhdlParser::parse_vhdl_file_declaration(
    std::vector<VariableDeclaration> &files, const Token &start) {
  std::vector<Token> names{expect_identifier("file object name")};
  while (match(TokenKind::Comma)) {
    names.push_back(expect_identifier("file object name"));
  }
  expect(TokenKind::Colon, "':' after file object names",
         "FSIM-VHDL-PARSE-256");
  const auto type = parse_vhdl_type(true, true);

  std::optional<Expression> open_kind;
  std::optional<Expression> logical_name;
  const bool has_open = match_keyword("open", true);
  if (has_open) {
      require_vhdl_standard(
          previous(), VhdlStandard::Vhdl1993,
          "an explicit file open-kind expression",
          "select VHDL-1993 or use the VHDL-1987 'is in'/'is out' file mode "
          "form");
      if (keyword("is", 0, true) || at(TokenKind::Semicolon)) {
          error(current(), "FSIM-VHDL-PARSE-257",
              "expected a file open-kind expression after 'open'");
      } else {
          open_kind = parse_expression();
      }
  }
  if (match_keyword("is", true)) {
      if (keyword("in", 0, true) || keyword("out", 0, true)) {
          const auto legacy_mode = advance();
          if (vhdl_standard_ != VhdlStandard::Vhdl1987) {
              error(legacy_mode, "FSIM-FE-VHSTD-003",
                  "the VHDL-1987 file mode '" + vhdl_name(legacy_mode.text) + "' is unavailable in VHDL-" + std::string(to_string(vhdl_standard_)) + "; replace it with 'open " + (detail::iequals(legacy_mode.text, "in") ? "read_mode" : "write_mode") + " is'");
          }
          open_kind = Expression {
              ExpressionKind::Identifier,
              detail::iequals(legacy_mode.text, "in") ? "read_mode"
                                                      : "write_mode",
              { }, legacy_mode.span
          };
      }
    if (at(TokenKind::Semicolon)) {
      error(current(), "FSIM-VHDL-PARSE-258",
            "expected a file logical-name expression after 'is'");
    } else {
      logical_name = parse_expression();
    }
  } else if (has_open) {
    error(current(), "FSIM-VHDL-PARSE-259",
          "a file open-kind expression requires 'is' and a logical name");
  }
  expect(TokenKind::Semicolon, "';' after file object declaration",
         "FSIM-VHDL-PARSE-260");

  for (const auto &name : names) {
    const auto canonical = vhdl_name(name.text);
    const auto identity = vhdl_identity_key(name);
    if (vhdl_declares("vhdl-file-object-duplicate", files, identity)) {
      error(name, "FSIM-VHDL-SEM-094",
            "duplicate file object declaration '" + canonical + "'");
      continue;
    }
    VariableDeclaration file{canonical, type, logical_name,
                             span_from(start, previous())};
    file.vhdl_file = true;
    file.vhdl_file_open_kind = open_kind;
    file.vhdl_spelling = vhdl_written_spelling(name);
    files.push_back(std::move(file));
  }
}

void VhdlParser::parse_vhdl_attribute_declaration(DesignUnit &unit,
                                                  const Token &start) {
  const auto name_token = expect_identifier("attribute name");
  const auto name = vhdl_name(name_token.text);
  const VhdlWrittenSpellingScope written_spelling(unit.vhdl_attributes,
                                                  name_token);
  if (match(TokenKind::Colon)) {
    auto type = parse_vhdl_type(true, true);
    expect(TokenKind::Semicolon, "';' after attribute declaration",
           "FSIM-VHDL-PARSE-265");
    // Two attribute declarations of one designator in a region are
    // homographs (IEEE 1076-2019 12.3): FSIM-VHDL-NAME-004 at analysis.
    unit.vhdl_attributes.push_back(
        VhdlAttributeDeclaration{name,
                                 std::move(type),
                                 false,
                                 {},
                                 {},
                                 {},
                                 span_from(start, previous()),
                                 support::VhdlEntityClass::none,
                                 support::VhdlEntityNameList::designators});
    return;
  }
  if (!match_keyword("of", true)) {
    error(current(), "FSIM-VHDL-PARSE-265",
          "a VHDL attribute declaration requires ':' and a subtype, or 'of' "
          "and an entity specification");
    skip_to_semicolon();
    return;
  }

  std::vector<std::string> entity_names;
  std::vector<std::optional<VhdlAliasSignature>> entity_signatures;
  std::string entity_name;
  std::optional<VhdlAliasSignature> entity_signature;
  // `all` and `others` are reserved words that stand for the whole entity
  // name list (IEEE 1076-2019 7.2).
  auto name_list = support::VhdlEntityNameList::designators;
  if ((keyword("all", 0, true) || keyword("others", 0, true))
      && at(TokenKind::Colon, 1)) {
    name_list = keyword("all", 0, true) ? support::VhdlEntityNameList::all
                                        : support::VhdlEntityNameList::others;
    advance();
  }
  while (!at_end() && !at(TokenKind::Colon) && !at(TokenKind::Semicolon)) {
    if (keyword("all", 0, true) || keyword("others", 0, true)) {
      error(current(), "FSIM-VHDL-PARSE-266",
            "'all' and 'others' stand alone as an attribute entity name list");
    }
    if (match(TokenKind::Comma)) {
      if (entity_name.empty()) {
        error(previous(), "FSIM-VHDL-PARSE-266",
              "an attribute entity-name list cannot contain an empty item");
      } else {
        entity_names.push_back(std::move(entity_name));
        entity_signatures.push_back(std::move(entity_signature));
        entity_name.clear();
        entity_signature.reset();
      }
      continue;
    }
    // An entity designator's signature selects one of the overloaded
    // subprograms or enumeration literals its tag names (IEEE 1076-2019
    // 7.2, 4.5.3); analysis matches it.
    if (match(TokenKind::LeftBracket)) {
      entity_signature = parse_vhdl_alias_signature();
      continue;
    }
    // An extended identifier keeps its backslashes (15.4.3): `\others\`
    // is an entity designator distinct from the reserved word, and from a
    // basic identifier of the same letters.
    const auto token = advance();
    entity_name += token.kind == TokenKind::Identifier
                       && !support::is_extended_vhdl_identifier(token.text)
                   ? vhdl_name(token.text)
                   : token.text;
  }
  if (!entity_name.empty()) {
    entity_names.push_back(std::move(entity_name));
    entity_signatures.push_back(std::move(entity_signature));
  }
  if (entity_names.empty()
      && name_list == support::VhdlEntityNameList::designators) {
    error(current(), "FSIM-VHDL-PARSE-266",
          "an attribute specification requires at least one entity name");
  }
  expect(TokenKind::Colon, "':' before attribute entity class",
         "FSIM-VHDL-PARSE-266");
  const auto entity_class = expect_identifier("attribute entity class");
  expect_keyword("is", true, "FSIM-VHDL-PARSE-267");
  auto value = parse_expression();
  expect(TokenKind::Semicolon, "';' after attribute specification",
         "FSIM-VHDL-PARSE-265");
  unit.vhdl_attributes.push_back(
      VhdlAttributeDeclaration{name,
                               {},
                               true,
                               std::move(entity_names),
                               vhdl_name(entity_class.text),
                               std::move(value),
                               span_from(start, previous()),
                               support::vhdl_entity_class(
                                   vhdl_name(entity_class.text)),
                               name_list,
                               std::move(entity_signatures)});
}

void VhdlParser::parse_vhdl_group_declaration(DesignUnit &unit,
                                               const Token &start) {
    require_vhdl_standard(
        start, VhdlStandard::Vhdl1993, "a group declaration",
        "select VHDL-1993 or remove the group template or instance");
    const auto name_token = expect_identifier("group name");
    const auto name = vhdl_name(name_token.text);
    const VhdlWrittenSpellingScope written_spelling(unit.vhdl_groups,
                                                    name_token);
    const bool template_declaration = match_keyword("is", true);
    std::string template_name;
    if (!template_declaration) {
        if (!match(TokenKind::Colon)) {
            error(current(), "FSIM-VHDL-PARSE-268",
                "a VHDL group requires 'is' for a template or ':' for an "
                "instance");
            skip_to_semicolon();
            return;
        }
        template_name = parse_vhdl_selected_name("group template name");
    }

  expect(TokenKind::LeftParen, "'(' before VHDL group entries",
         "FSIM-VHDL-PARSE-269");
  std::vector<std::string> entries;
  std::string entry;
  std::size_t nested = 0;
  while (!at_end() && !(at(TokenKind::RightParen) && nested == 0)) {
    if (at(TokenKind::Comma) && nested == 0) {
      advance();
      if (entry.empty()) {
        error(previous(), "FSIM-VHDL-PARSE-269",
              "a VHDL group entry list cannot contain an empty item");
      } else {
        entries.push_back(std::move(entry));
        entry.clear();
      }
      continue;
    }
    const auto token = advance();
    if (token.kind == TokenKind::LeftParen) {
      ++nested;
    } else if (token.kind == TokenKind::RightParen && nested != 0) {
      --nested;
    }
    entry += token.kind == TokenKind::Identifier ? vhdl_name(token.text)
                                                 : token.text;
  }
  if (!entry.empty()) {
    entries.push_back(std::move(entry));
  }
  if (entries.empty()) {
    error(current(), "FSIM-VHDL-PARSE-269",
          "a VHDL group requires at least one entry");
  }
  expect(TokenKind::RightParen, "')' after VHDL group entries",
         "FSIM-VHDL-PARSE-269");
  expect(TokenKind::Semicolon, "';' after VHDL group declaration",
         "FSIM-VHDL-PARSE-268");
  if (vhdl_declares("vhdl-group-duplicate", unit.vhdl_groups,
                    vhdl_identity_key(name_token))) {
    error(name_token, "FSIM-VHDL-SEM-100",
          "duplicate VHDL group declaration '" + name + "'");
    return;
  }
  // A template may also come from a package declared earlier, through a
  // use clause (IEEE 1076-2008 6.9, 6.10, 12.4).
  if (template_declaration) {
    vhdl_group_templates_.insert(name);
  }
  if (!template_declaration &&
      vhdl_named("vhdl-group-template", unit.vhdl_groups, template_name,
                 [](const auto &group) { return group.template_declaration; }) ==
          nullptr &&
      !vhdl_group_templates_.contains(template_name)) {
    error(name_token, "FSIM-VHDL-SEM-101",
          "VHDL group instance references undeclared template '" +
              template_name + "'");
  }
  unit.vhdl_groups.push_back(
      VhdlGroupDeclaration{name, template_declaration, std::move(template_name),
                           std::move(entries), span_from(start, previous())});
}

void VhdlParser::parse_vhdl_disconnection_specification(
    std::vector<VhdlDisconnectionSpecification> &specifications,
    const Token &start) {
  VhdlDisconnectionSpecification specification;
  if (match_keyword("all", true)) {
    specification.all = true;
  } else if (match_keyword("others", true)) {
    specification.others = true;
  } else {
    const auto first = expect_identifier("guarded signal name");
    specification.signals.push_back(vhdl_name(first.text));
    std::unordered_set<std::string> listed{specification.signals.back()};
    while (match(TokenKind::Comma)) {
      const auto name = expect_identifier("guarded signal name");
      const auto canonical = vhdl_name(name.text);
      if (!listed.insert(canonical).second) {
        error(
            name,
            "FSIM-VHDL-SEM-106",
            "duplicate guarded signal in a disconnection specification");
      } else {
        specification.signals.push_back(canonical);
      }
    }
  }
  expect(
      TokenKind::Colon,
      "':' after guarded signal list",
      "FSIM-VHDL-PARSE-283");
  const auto type = expect_identifier("disconnection type mark");
  specification.type_mark = vhdl_name(type.text);
  while (match(TokenKind::Dot)) {
    const auto part = expect_identifier("selected disconnection type mark");
    specification.type_mark += '.';
    specification.type_mark += vhdl_name(part.text);
  }
  const auto after = expect_keyword(
      "after", true, "FSIM-VHDL-PARSE-284");
  specification.delay = parse_vhdl_delay(after);
  expect(
      TokenKind::Semicolon,
      "';' after disconnection specification",
      "FSIM-VHDL-PARSE-285");
  specification.span = span_from(start, previous());
  specifications.push_back(std::move(specification));
}

void VhdlParser::apply_vhdl_disconnection_specifications(
    const std::vector<SignalDeclaration> &signals,
    const std::vector<VhdlDisconnectionSpecification> &specifications,
    std::vector<Statement> &statements) {
  const auto assignment_target = [](const auto &self, const Statement &node)
      -> const Expression * {
    if (node.kind == StatementKind::Assignment) {
      return &node.target;
    }
    for (const auto &child : node.statements) {
      if (const auto *target = self(self, child)) {
        return target;
      }
    }
    for (const auto &child : node.else_statements) {
      if (const auto *target = self(self, child)) {
        return target;
      }
    }
    for (const auto &alternative : node.case_alternatives) {
      for (const auto &child : alternative.statements) {
        if (const auto *target = self(self, child)) {
          return target;
        }
      }
    }
    return nullptr;
  };
  const auto base_name = [&](const Expression &expression) {
    const auto *base = &expression;
    while ((base->kind == ExpressionKind::Index
            || base->kind == ExpressionKind::Slice)
           && !base->operands.empty()) {
      base = &base->operands.front();
    }
    return base->kind == ExpressionKind::Identifier
        ? vhdl_name(base->text) : std::string{};
  };
  const auto simple_name = [](const std::string_view name) {
    const auto separator = name.rfind('.');
    return std::string{
        separator == std::string_view::npos
            ? name : name.substr(separator + 1)};
  };
  const auto type_matches = [&](const SignalDeclaration &signal,
                                const std::string_view mark) {
    const auto expected = simple_name(mark);
    return vhdl_name(signal.type.spelling) == expected
        || simple_name(signal.type.nominal_type) == expected
        || simple_name(signal.type.vhdl_type_declaration) == expected;
  };

  for (auto &statement : statements) {
    if (!statement.vhdl_guarded_assignment) {
      continue;
    }
    const auto *target = assignment_target(assignment_target, statement);
    const auto target_name = target == nullptr
        ? std::string{} : base_name(*target);
    if (target_name.empty()) {
      continue;
    }
    const auto declaration = std::ranges::find(
        signals, target_name, &SignalDeclaration::name);
    const bool explicitly_selected_elsewhere = std::ranges::any_of(
        specifications,
        [&](const VhdlDisconnectionSpecification &specification) {
          return std::ranges::find(
                     specification.signals, target_name)
              != specification.signals.end();
        });
    const VhdlDisconnectionSpecification *selected{};
    for (const auto &specification : specifications) {
      const bool explicitly_selected = std::ranges::find(
          specification.signals, target_name)
          != specification.signals.end();
      const bool type_selected = declaration != signals.end()
          && type_matches(*declaration, specification.type_mark);
      if (explicitly_selected && declaration != signals.end()
          && !type_selected) {
        error(
            Token{
                TokenKind::Identifier,
                target_name,
                specification.span,
                {}},
            "FSIM-VHDL-SEM-105",
            "disconnection specification type mark does not match signal '"
                + target_name + "'");
        continue;
      }
      if (!explicitly_selected
          && !(specification.all && type_selected)
          && !(specification.others && type_selected
               && !explicitly_selected_elsewhere)) {
        continue;
      }
      if (selected != nullptr) {
        error(
            Token{
                TokenKind::Identifier,
                target_name,
                specification.span,
                {}},
            "FSIM-VHDL-SEM-106",
            "overlapping disconnection specifications select signal '"
                + target_name + "'");
        continue;
      }
      selected = &specification;
    }
    if (selected != nullptr) {
      statement.vhdl_disconnection_delay = selected->delay;
    }
  }
}

std::optional<std::string> VhdlParser::vhdl_base_type_mark(
    std::string name) const {
  std::vector<std::string> followed;
  for (;;) {
    if (const auto found = vhdl_subtype_type_marks_.find(name);
        found != vhdl_subtype_type_marks_.end()) {
      if (found->second == name) {
        return name;
      }
      // A chain of subtypes that returns to a name already followed has no
      // base type mark.
      if (std::ranges::find(followed, name) != followed.end()) {
        return std::nullopt;
      }
      followed.push_back(name);
      name = found->second;
      continue;
    }
    if (name == "natural" || name == "positive") {
      return "integer";
    }
    if (name == "delay_length") {
      return "time";
    }
    static constexpr std::array<std::string_view, 7> predefined {
      "integer", "real", "time", "boolean", "bit", "character", "std_ulogic"
    };
    if (std::ranges::find(predefined, name) != predefined.end()
        || support::find_vhdl_standard_enumeration(name) != nullptr) {
      return name;
    }
    return std::nullopt;
  }
}

void VhdlParser::parse_subtype_declaration(DesignUnit &unit, const Token &start,
                                           const bool nested_scope) {
  // `R'RECORD` of a range attribute R is the range record of R's type, an
  // implicit record type with elements LEFT, RIGHT and DIRECTION (IEEE
  // 1076-2019 5.3.3.2, 16.2.6). Each prefix's range record is declared once
  // per region as a hidden record type that the subtype then names.
  if (vhdl_standard_ >= VhdlStandard::Vhdl2019 && at(TokenKind::Identifier)
      && keyword("is", 1, true) && at(TokenKind::Identifier, 2)) {
    std::size_t offset = 3U;
    while (at(TokenKind::Dot, offset) && at(TokenKind::Identifier, offset + 1U)) {
      offset += 2U;
    }
    const auto prefix_end = offset;
    const bool reverse = keyword("reverse_range", offset + 1U, true);
    if (at(TokenKind::Apostrophe, offset)
        && (reverse || keyword("range", offset + 1U, true))) {
      offset += 2U;
      std::size_t dimension_begin = offset;
      if (at(TokenKind::LeftParen, offset)) {
        std::size_t depth { };
        for (; index_ + offset < tokens_.size(); ++offset) {
          if (at(TokenKind::LeftParen, offset)) {
            ++depth;
          } else if (at(TokenKind::RightParen, offset) && --depth == 0U) {
            ++offset;
            break;
          }
        }
      }
      const auto dimension_end = offset;
      if (at(TokenKind::Apostrophe, offset)
          && keyword("record", offset + 1U, true)
          && at(TokenKind::Semicolon, offset + 2U)) {
        const auto make = [&](const TokenKind kind, std::string text) {
          Token token;
          token.kind = kind;
          token.text = std::move(text);
          token.span = start.span;
          return token;
        };
        std::string prefix_text;
        std::vector<Token> prefix;
        for (auto index = 2U; index < prefix_end; ++index) {
          prefix.push_back(current(index));
          prefix_text += current(index).kind == TokenKind::Dot
              ? std::string { "_" }
              : vhdl_name(current(index).text);
        }
        std::vector<Token> dimension;
        for (auto index = dimension_begin; index < dimension_end; ++index) {
          dimension.push_back(current(index));
        }
        // A basic identifier that no source can write (15.3: a basic
        // identifier starts with a letter), so it clashes with no user
        // name. An extended identifier here (\range_record_of_X\) would
        // be stored decoded in the written type mark of the subtype (the
        // parser's type mark text drops the backslashes), and the name
        // would then not denote the extended identifier it is declared as.
        const auto hidden = "_range_record_of_" + prefix_text;
        const auto prefix_simple = vhdl_name(prefix.back().text);
        // A type mark prefix has its own range record; an array object's
        // range is of its index subtype (16.2.3).
        const bool type_prefix = vhdl_base_type_mark(prefix_simple).has_value()
            || vhdl_source_declares_type(prefix_simple);
        std::vector<Token> replacement;
        const bool declared = std::any_of(unit.type_aliases.begin(),
            unit.type_aliases.end(), [&](const TypeAliasDeclaration &type) {
              return type.name == vhdl_name(hidden);
            });
        if (!declared) {
          replacement.push_back(make(TokenKind::Identifier, hidden));
          for (const auto *word : { "is", "record", "left" }) {
            replacement.push_back(make(TokenKind::Identifier, word));
          }
          replacement.push_back(make(TokenKind::Comma, ","));
          replacement.push_back(make(TokenKind::Identifier, "right"));
          replacement.push_back(make(TokenKind::Colon, ":"));
          replacement.insert(replacement.end(), prefix.begin(), prefix.end());
          if (!type_prefix) {
            replacement.push_back(make(TokenKind::Apostrophe, "'"));
            replacement.push_back(make(TokenKind::Identifier, "index"));
            replacement.insert(
                replacement.end(), dimension.begin(), dimension.end());
          }
          replacement.push_back(make(TokenKind::Semicolon, ";"));
          replacement.push_back(make(TokenKind::Identifier, "direction"));
          replacement.push_back(make(TokenKind::Colon, ":"));
          replacement.push_back(make(TokenKind::Identifier, "range_direction"));
          replacement.push_back(make(TokenKind::Semicolon, ";"));
          replacement.push_back(make(TokenKind::Identifier, "end"));
          replacement.push_back(make(TokenKind::Identifier, "record"));
          replacement.push_back(make(TokenKind::Semicolon, ";"));
          replacement.push_back(make(TokenKind::Identifier, "subtype"));
        }
        replacement.push_back(current());
        replacement.push_back(current(1U));
        replacement.push_back(make(TokenKind::Identifier, hidden));
        const auto first = tokens_.begin() + static_cast<std::ptrdiff_t>(index_);
        tokens_.erase(first, first + static_cast<std::ptrdiff_t>(offset + 2U));
        tokens_.insert(tokens_.begin() + static_cast<std::ptrdiff_t>(index_),
            replacement.begin(), replacement.end());
        if (!declared) {
          const auto declared_before = unit.type_aliases.size();
          parse_type_declaration(unit, start, nested_scope);
          // The range record is implicit (5.3.3.2): it takes effect where
          // the subtype declaration begins, so its span is empty at that
          // point. Its end must not follow the begin of the hidden type
          // mark of the subtype, which carries the start token's span
          // (12.3: a declaration is in force from its end). The record is
          // the declaration parse_type_declaration just added.
          for (auto index = declared_before; index < unit.type_aliases.size();
               ++index) {
            auto &alias = unit.type_aliases[index];
            alias.span.end = alias.span.begin;
            alias.vhdl_range_record = true;
          }
          expect_keyword("subtype", true, "FSIM-VHDL-PARSE-134");
        }
      }
    }
  }
  const auto name = expect_identifier("subtype name");
  const auto canonical_name = vhdl_name(name.text);
  const VhdlWrittenSpellingScope written_spelling(unit.type_aliases, name);
  const bool duplicate =
      (!nested_scope && vhdl_named_types_.contains(canonical_name)) ||
      vhdl_named("vhdl-subtype-duplicate", unit.type_aliases, canonical_name,
                 [](const TypeAliasDeclaration &) { return true; }) != nullptr ||
      vhdl_named("vhdl-type-generic-conflict", unit.parameters, canonical_name,
                 [](const ParameterDeclaration &parameter) {
                   return parameter.kind == ParameterKind::Type;
                 }) != nullptr;
  if (duplicate) {
    error(name, "FSIM-VHDL-SEM-036",
          "duplicate bounded type declaration '" + canonical_name + "'");
  }
  expect_keyword("is", true, "FSIM-VHDL-PARSE-134");
  auto resolution_function = parse_vhdl_resolution_indication(false);
  auto type = parse_vhdl_type(true, true);
  type.vhdl_resolution_function = std::move(resolution_function);
  type.vhdl_type_declaration = vhdl_declaration_identity(start, canonical_name);
  type.builtin_declaration = false;
  expect(TokenKind::Semicolon, "';' after subtype declaration",
         "FSIM-VHDL-PARSE-135");
  if (duplicate) {
    return;
  }
  if (!nested_scope) {
    vhdl_named_types_.insert(canonical_name);
  }
  if (const auto separator = type.spelling.find_last_of('.');
      !type.spelling.empty()) {
    vhdl_subtype_type_marks_.insert_or_assign(canonical_name,
        vhdl_name(separator == std::string::npos
                ? type.spelling
                : type.spelling.substr(separator + 1U)));
  }
  unit.type_aliases.push_back(
      TypeAliasDeclaration { canonical_name,
          std::move(type),
          span_from(start, previous()),
          { },
          TypeDeclarationKind::VhdlSubtype,
          { },
          { },
          { },
          false });
}

void VhdlParser::parse_signal_declaration(
    std::vector<SignalDeclaration> &signals,
    const std::vector<ParameterDeclaration> *constants) {
  const auto start = previous();
  std::vector<Token> names;
  names.push_back(expect_identifier("signal name"));
  while (match(TokenKind::Comma)) {
    names.push_back(expect_identifier("signal name"));
  }
  expect(TokenKind::Colon, "':' after signal name", "FSIM-VHDL-PARSE-017");
  // A resolved subtype indication names its resolution function before the
  // type mark (IEEE 1076-2008 6.3).
  auto resolution_function = parse_vhdl_resolution_indication(true);
  Type type = parse_vhdl_type(true, true);
  if (!resolution_function.empty()) {
    type.vhdl_resolution_function = std::move(resolution_function);
  }
  // A guarded signal's kind (6.4.2.3); it matters only when every driver is
  // disconnected.
  const std::uint8_t guarded_kind = match_keyword("bus", true) ? 1U
      : match_keyword("register", true) ? 2U
      : 0U;
  std::optional<Expression> default_value;
  if (match(TokenKind::ColonEqual)) {
    default_value = parse_expression();
  }
  expect(TokenKind::Semicolon, "';' after signal declaration",
         "FSIM-VHDL-PARSE-018");
  for (const auto &name : names) {
    const auto canonical = vhdl_name(name.text);
    // The same identifier (15.4: \s\ and s differ) declared twice.
    const auto identity = vhdl_identity_key(name);
    const bool duplicate =
        vhdl_declares("vhdl-signal-duplicate", signals, identity);
    const bool constant_conflict =
        constants != nullptr &&
        vhdl_declares("vhdl-signal-constant-conflict", *constants,
                      identity);
    if (constant_conflict) {
      error(name, "FSIM-VHDL-SEM-019",
            "generated object '" + canonical +
                "' is declared as both a signal and a constant");
    } else if (duplicate) {
      error(name, "FSIM-VHDL-SEM-003",
            "duplicate signal declaration '" + canonical + "'");
    } else {
      auto declaration = SignalDeclaration{
          canonical, type, PortDirection::Unknown, false,
          span_from(start, previous())};
      declaration.default_value = default_value;
      declaration.vhdl_guarded_kind = guarded_kind;
      declaration.vhdl_spelling = vhdl_written_spelling(name);
      vhdl_object_classes_.insert_or_assign(identity, "signal");
      if (guarded_kind != 0U) {
        vhdl_guarded_signal_names_.insert(canonical);
      } else {
        vhdl_guarded_signal_names_.erase(canonical);
      }
      signals.push_back(std::move(declaration));
    }
  }
}

// A subprogram alias signature (IEEE 1076-2008 4.5.3, 6.6.3); an empty
// signature `[]` names a subprogram without parameters or a result.
std::optional<VhdlAliasSignature> VhdlParser::parse_vhdl_alias_signature() {
  const auto signature_start = previous();
  require_vhdl_standard(
      signature_start, VhdlStandard::Vhdl1993, "an alias signature",
      "select VHDL-1993 or remove the overload-disambiguating signature");
  VhdlAliasSignature parsed;
  bool well_formed = true;
  if (!at(TokenKind::RightBracket) && !keyword("return", 0, true)) {
    parsed.parameters.push_back(parse_vhdl_type(true, true));
    while (match(TokenKind::Comma)) {
      parsed.parameters.push_back(parse_vhdl_type(true, true));
    }
  }
  if (match_keyword("return", true)) {
    parsed.result = parse_vhdl_type(true, true);
  }
  while (!at_end() && !at(TokenKind::RightBracket)
      && !at(TokenKind::Semicolon)) {
    well_formed = false;
    advance();
  }
  expect(TokenKind::RightBracket, "']' after alias signature",
      "FSIM-VHDL-PARSE-236");
  return well_formed ? std::optional { std::move(parsed) } : std::nullopt;
}

void VhdlParser::parse_vhdl_object_alias(
    std::vector<TypeAliasDeclaration> &type_aliases,
    std::vector<SignalAliasDeclaration> &aliases, const Token &start) {
  // An alias of an operator or enumeration literal is a nonobject alias
  // designated by an operator symbol or character literal (IEEE 1076-2008
  // 6.6.3). Its target and signature are read here; calls through it are
  // resolved with the overloads of its target.
  const auto parse_alias_signature = [&] {
    return parse_vhdl_alias_signature();
  };
  // An alias designated by an operator symbol denotes the subprogram its
  // target and signature select (`alias "+" is work.p."+" [bit_vector,
  // bit_vector return bit_vector];`, IEEE 1076-2008 6.6.3).
  if (at(TokenKind::StringLiteral)) {
    std::size_t lookahead = 2;
    while (at(TokenKind::Identifier, lookahead)
        && at(TokenKind::Dot, lookahead + 1)) {
      lookahead += 2;
    }
    if (keyword("is", 1, true)
        && (at(TokenKind::StringLiteral, lookahead)
            || at(TokenKind::Identifier, lookahead))
        && at(TokenKind::LeftBracket, lookahead + 1)) {
      const auto designator = advance();
      expect_keyword("is", true, "FSIM-VHDL-PARSE-236");
      std::string target;
      while (at(TokenKind::Identifier) && at(TokenKind::Dot, 1)) {
        target += vhdl_selected_part(advance().text);
        target += '.';
        advance();
      }
      const auto member = advance();
      target += member.kind == TokenKind::StringLiteral
          ? detail::ascii_lower(string_literal_text(member))
          : vhdl_name(member.text);
      expect(TokenKind::LeftBracket, "'[' before alias signature",
          "FSIM-VHDL-PARSE-236");
      auto signature = parse_alias_signature();
      expect(TokenKind::Semicolon, "';' after alias declaration",
          "FSIM-VHDL-PARSE-236");
      if (!signature) {
        return;
      }
      aliases.push_back(SignalAliasDeclaration {
          detail::ascii_lower(string_literal_text(designator)),
          std::move(target), Type { },
          PortDirection::Unknown, span_from(start, previous()),
          std::nullopt, std::move(signature) });
      return;
    }
  }
  if (at(TokenKind::StringLiteral) || at(TokenKind::CharacterLiteral)) {
    advance();
    expect_keyword("is", true, "FSIM-VHDL-PARSE-236");
    std::size_t depth { };
    while (!at_end() && !(depth == 0U && at(TokenKind::Semicolon))) {
      if (at(TokenKind::LeftBracket)) {
        ++depth;
      } else if (at(TokenKind::RightBracket) && depth != 0U) {
        --depth;
      }
      advance();
    }
    expect(TokenKind::Semicolon, "';' after alias declaration",
           "FSIM-VHDL-PARSE-236");
    return;
  }
  const auto name = expect_identifier("alias name");
  const VhdlWrittenSpellingScope written_spelling(aliases, name);
  // An identifier-designated alias of an operator symbol (`alias plus is
  // "+" [integer, integer return integer];`, IEEE 1076-2019 6.6.3): a
  // nonobject alias whose signature selects the operation, as the one
  // designated by an operator symbol above.
  {
    std::size_t lookahead = 1;
    while (at(TokenKind::Identifier, lookahead)
        && at(TokenKind::Dot, lookahead + 1)) {
      lookahead += 2;
    }
    if (keyword("is", 0, true) && at(TokenKind::StringLiteral, lookahead)
        && at(TokenKind::LeftBracket, lookahead + 1)) {
      expect_keyword("is", true, "FSIM-VHDL-PARSE-236");
      std::string target;
      while (at(TokenKind::Identifier) && at(TokenKind::Dot, 1)) {
        target += vhdl_selected_part(advance().text);
        target += '.';
        advance();
      }
      const auto member = advance();
      target += detail::ascii_lower(string_literal_text(member));
      expect(TokenKind::LeftBracket, "'[' before alias signature",
          "FSIM-VHDL-PARSE-236");
      auto signature = parse_alias_signature();
      expect(TokenKind::Semicolon, "';' after alias declaration",
          "FSIM-VHDL-PARSE-236");
      if (!signature) {
        return;
      }
      aliases.push_back(SignalAliasDeclaration {
          vhdl_name(name.text), std::move(target), Type { },
          PortDirection::Unknown, span_from(start, previous()),
          std::nullopt, std::move(signature) });
      return;
    }
  }
  const auto is_converse_alias = [&]() {
    if (!keyword("is", 0, true) || !at(TokenKind::Identifier, 1)) {
      return false;
    }
    std::size_t lookahead = 2;
    while (at(TokenKind::Dot, lookahead)
           && at(TokenKind::Identifier, lookahead + 1)) {
      lookahead += 2;
    }
    return at(TokenKind::Apostrophe, lookahead)
        && at(TokenKind::Identifier, lookahead + 1)
        && keyword("converse", lookahead + 1, true);
  };
  // An alias of a subtype-valued attribute (`alias index_t is
  // arr_t'index;`) denotes that subtype (IEEE 1076-2019 6.6.3, 16.2.3).
  const auto is_subtype_attribute_alias = [&]() {
    if (!keyword("is", 0, true) || !at(TokenKind::Identifier, 1)) {
      return false;
    }
    std::size_t lookahead = 2;
    while (at(TokenKind::Dot, lookahead)
           && at(TokenKind::Identifier, lookahead + 1)) {
      lookahead += 2;
    }
    return at(TokenKind::Apostrophe, lookahead)
        && at(TokenKind::Identifier, lookahead + 1)
        && (keyword("index", lookahead + 1, true)
            || keyword("element", lookahead + 1, true)
            || keyword("designated_subtype", lookahead + 1, true));
  };
  // An alias without a subtype indication whose name denotes a type is a
  // nonobject alias of that type (IEEE 1076-2008 6.6.3).
  const auto is_type_name_alias = [&]() {
    if (!keyword("is", 0, true) || !at(TokenKind::Identifier, 1)) {
      return false;
    }
    std::size_t lookahead = 2;
    while (at(TokenKind::Dot, lookahead)
           && at(TokenKind::Identifier, lookahead + 1)) {
      lookahead += 2;
    }
    if (!at(TokenKind::Semicolon, lookahead)) {
      return false;
    }
    static constexpr std::array predefined_types {
      "boolean", "bit", "character", "severity_level", "integer", "natural",
      "positive", "real", "time", "delay_length", "string", "boolean_vector",
      "bit_vector", "integer_vector", "real_vector", "time_vector",
      "std_ulogic", "std_logic", "std_ulogic_vector", "std_logic_vector",
      "signed", "unsigned", "unresolved_signed", "unresolved_unsigned",
      "u_signed", "u_unsigned", "line", "text"
    };
    const auto target = vhdl_name(current(lookahead - 1U).text);
    return vhdl_source_declares_type(target)
        || std::ranges::find(predefined_types, target)
            != predefined_types.end();
  };
  if (is_subtype_attribute_alias() || is_type_name_alias()) {
    (void)match_keyword("is", true);
    auto type = parse_vhdl_type(true, true);
    expect(TokenKind::Semicolon, "';' after alias declaration",
        "FSIM-VHDL-PARSE-236");
    const auto canonical = vhdl_name(name.text);
    type.vhdl_type_declaration = vhdl_declaration_identity(start, canonical);
    type.builtin_declaration = false;
    TypeAliasDeclaration alias;
    alias.name = canonical;
    alias.vhdl_spelling = vhdl_written_spelling(name);
    alias.type = std::move(type);
    alias.span = span_from(start, previous());
    alias.declaration_kind = TypeDeclarationKind::VhdlSubtype;
    type_aliases.push_back(std::move(alias));
    return;
  }
  if (is_converse_alias()) {
    (void)match_keyword("is", true);
    require_vhdl_standard(
        start, VhdlStandard::Vhdl2019,
        "a converse mode view alias",
        "select VHDL-2019 or declare an explicit mode view");
    const auto target = parse_vhdl_selected_name(
        "converse mode view name");
    expect(TokenKind::Apostrophe,
        "apostrophe before converse", "FSIM-VHDL-PARSE-295");
    const auto attribute = expect_identifier("converse attribute");
    if (vhdl_name(attribute.text) != "converse") {
      error(attribute, "FSIM-VHDL-SEM-113",
          "an untyped alias may denote only the predefined 'converse mode "
          "view attribute");
    }
    if (at(TokenKind::LeftParen)) {
      error(current(), "FSIM-VHDL-SEM-113",
          "the predefined 'converse attribute does not accept an argument");
      skip_to_semicolon();
    } else {
      expect(TokenKind::Semicolon, "';' after converse mode view alias",
          "FSIM-VHDL-PARSE-295");
    }
    const auto canonical = vhdl_name(name.text);
    if (std::ranges::any_of(type_aliases, [&](const auto &alias) {
          return alias.name == canonical;
        })) {
      error(name, "FSIM-VHDL-SEM-114",
          "duplicate converse mode view alias '" + canonical + "'");
      return;
    }
    TypeAliasDeclaration alias;
    alias.name = canonical;
    alias.vhdl_spelling = vhdl_written_spelling(name);
    alias.span = span_from(start, previous());
    alias.declaration_kind = TypeDeclarationKind::VhdlModeView;
    alias.vhdl_mode_view_converse_of = target;
    alias.vhdl_mode_view_converse_parity = true;
    type_aliases.push_back(std::move(alias));
    return;
  }
  // Without a subtype indication, an object alias takes the subtype of
  // the object it names (IEEE 1076-2008 6.6.2).
  Type type;
  if (match(TokenKind::Colon)) {
    type = parse_vhdl_type(true, true);
  }
  expect_keyword("is", true, "FSIM-VHDL-PARSE-236");
  if (at(TokenKind::ShiftLeft)) {
    auto external = parse_expression();
    expect(TokenKind::Semicolon, "';' after alias declaration",
           "FSIM-VHDL-PARSE-236");
    vhdl_external_aliases_.insert_or_assign(
        vhdl_name(name.text), std::move(external));
    return;
  }
  // An alias of an enumeration literal (`alias high is std.standard.'1'
  // [return bit];`, IEEE 1076-2008 6.6.3) denotes that literal.
  {
    std::size_t lookahead = 0;
    while (at(TokenKind::Identifier, lookahead)
        && at(TokenKind::Dot, lookahead + 1)) {
      lookahead += 2;
    }
    if (at(TokenKind::CharacterLiteral, lookahead)) {
      index_ += lookahead;
      const auto literal = advance();
      if (match(TokenKind::LeftBracket)) {
        while (!at_end() && !at(TokenKind::RightBracket)
            && !at(TokenKind::Semicolon)) {
          advance();
        }
        expect(TokenKind::RightBracket, "']' after alias signature",
            "FSIM-VHDL-PARSE-236");
      }
      expect(TokenKind::Semicolon, "';' after alias declaration",
          "FSIM-VHDL-PARSE-236");
      vhdl_external_aliases_.insert_or_assign(vhdl_name(name.text),
          Expression { ExpressionKind::LogicLiteral, literal.text, { },
              literal.span });
      return;
    }
  }
  const auto target_start = position();
  const auto actual = parse_vhdl_selected_name("alias target");
  // An object alias may denote an element or slice of an object (IEEE
  // 1076-2008 6.6.2): the whole name is kept as an expression. A selected
  // name without a signature is kept too: whether it is an expanded name
  // of a whole object or a type, subprogram, ... (`p.s`, `work.p.s`, 8.3)
  // or names a record element (`r.f`) is what its prefix denotes, which
  // name analysis decides (complete_whole_object_aliases drops the
  // expression of a name that denotes a whole named entity).
  std::optional<Expression> actual_expression;
  const bool indexed_target = at(TokenKind::LeftParen);
  if (indexed_target) {
    rewind(target_start);
    actual_expression = parse_expression();
  } else if (support::find_outside_vhdl_extended_identifier(actual, '.')
          != std::string::npos
      && !at(TokenKind::LeftBracket)) {
    rewind(target_start);
    actual_expression = parse_expression();
  }
  // The front end's user-attribute values (7.2) follow an alias of a
  // named object to that object's simple name.
  if (!indexed_target) {
    // The simple name, decoded as the attribute owners are (the last part,
    // split outside extended identifiers).
    const auto separator
        = support::rfind_outside_vhdl_extended_identifier(actual, '.');
    vhdl_object_alias_targets_.insert_or_assign(vhdl_name(name.text),
        vhdl_name(separator == std::string::npos
                ? std::string_view { actual }
                : std::string_view { actual }.substr(separator + 1U)));
  }
  std::optional<VhdlAliasSignature> signature;
  if (match(TokenKind::LeftBracket)) {
    signature = parse_alias_signature();
  }
  expect(TokenKind::Semicolon, "';' after alias declaration",
         "FSIM-VHDL-PARSE-236");
  const auto canonical = vhdl_name(name.text);
  // Subprogram aliases overload one another (IEEE 1076-2008 4.5.3).
  if (vhdl_declared("vhdl-alias-duplicate", aliases, vhdl_identity_key(name),
          [&](const SignalAliasDeclaration &alias) {
            return !(signature && alias.signature);
          }) != nullptr) {
    error(name, "FSIM-VHDL-SEM-083",
          "duplicate bounded object alias '" + canonical + "'");
    return;
  }
  aliases.push_back(SignalAliasDeclaration {
      canonical, std::move(actual), std::move(type),
      PortDirection::Unknown, span_from(start, previous()),
      std::move(actual_expression), std::move(signature) });
  // An extended identifier is distinct from every basic identifier (IEEE
  // 1076-2008 15.4.3): `\al\` is not `al`, so the alias keeps its written
  // identifier as every other declaration does.
  aliases.back().vhdl_spelling = vhdl_written_spelling(name);
}

bool VhdlParser::parse_vhdl_local_nonobject_declaration(
    std::vector<ParameterDeclaration> &constants,
    std::vector<TypeAliasDeclaration> &type_aliases,
    std::vector<SignalAliasDeclaration> &signal_aliases,
    const std::vector<VariableDeclaration> &variables,
    std::vector<PackageInstantiation> &package_instances,
    std::vector<FunctionDeclaration> &functions,
    std::vector<ProcedureDeclaration> &procedures,
    std::vector<VhdlAttributeDeclaration> &attributes,
    std::vector<VhdlGroupDeclaration> &groups,
    std::vector<DesignUnit> *local_packages) {
  if (match_keyword("constant", true)) {
    GenerateBody declarations;
    const VhdlDeclarationIndexes::Frame declarations_declarations{
        declaration_indexes_, declarations};
    declarations.constants = std::move(constants);
    declarations.type_aliases = std::move(type_aliases);
    declarations.signals.reserve(variables.size());
    for (const auto &variable : variables) {
      declarations.signals.push_back(
          SignalDeclaration{variable.name, variable.type,
                            PortDirection::Unknown, false, variable.span});
      declarations.signals.back().vhdl_spelling = variable.vhdl_spelling;
    }
    parse_vhdl_generate_constant(declarations, previous());
    constants = std::move(declarations.constants);
    type_aliases = std::move(declarations.type_aliases);
    return true;
  }
  if (match_keyword("alias", true)) {
    parse_vhdl_object_alias(type_aliases, signal_aliases, previous());
    return true;
  }
  if (keyword("package", 0, true) && at(TokenKind::Identifier, 1) &&
      keyword("is", 2, true) && keyword("new", 3, true)) {
    const auto package_start = advance();
    parse_local_vhdl_package_instantiation(package_instances, package_start);
    return true;
  }
  // A package declaration or body in a process statement, subprogram body
  // or protected type body declarative part (IEEE 1076-2008 11.3, 4.3,
  // 5.6.3): a declaration of the region with its own nested declarative
  // region (4.7, 4.8).
  if (local_packages != nullptr && keyword("package", 0, true) &&
      (keyword("body", 1, true) ||
       (at(TokenKind::Identifier, 1) && keyword("is", 2, true)))) {
    const auto package_start = advance();
    const bool package_body = match_keyword("body", true);
    (void)require_vhdl_standard(
        package_start, VhdlStandard::Vhdl2008,
        package_body ? "a package body in a process, subprogram or protected type body"
                     : "a package declaration in a process, subprogram or protected type body",
        "select VHDL-2008 or declare the package in a design unit");
    ++vhdl_sequential_local_package_depth_;
    auto nested = parse_local_vhdl_package(package_start, package_body);
    --vhdl_sequential_local_package_depth_;
    check_vhdl_sequential_local_package(nested);
    local_packages->push_back(std::move(nested));
    return true;
  }
  if (keyword("pure", 0, true) || keyword("impure", 0, true)) {
    const auto pure = keyword("pure", 0, true);
    (void)advance();
    expect_keyword("function", true, "FSIM-VHDL-PARSE-235");
    functions.push_back(parse_vhdl_function(previous(), pure, true));
    return true;
  }
  if (match_keyword("function", true)) {
    functions.push_back(parse_vhdl_function(previous(), true, true));
    return true;
  }
  if (match_keyword("procedure", true)) {
    procedures.push_back(parse_vhdl_procedure(previous(), true));
    return true;
  }
  if (match_keyword("attribute", true)) {
    DesignUnit declarations;
    const VhdlDeclarationIndexes::Frame declarations_declarations{
        declaration_indexes_, declarations};
    declarations.vhdl_attributes = std::move(attributes);
    declarations.vhdl_groups = std::move(groups);
    parse_vhdl_attribute_declaration(declarations, previous());
    attributes = std::move(declarations.vhdl_attributes);
    groups = std::move(declarations.vhdl_groups);
    return true;
  }
  if (match_keyword("group", true)) {
    DesignUnit declarations;
    const VhdlDeclarationIndexes::Frame declarations_declarations{
        declaration_indexes_, declarations};
    declarations.vhdl_attributes = std::move(attributes);
    declarations.vhdl_groups = std::move(groups);
    parse_vhdl_group_declaration(declarations, previous());
    attributes = std::move(declarations.vhdl_attributes);
    groups = std::move(declarations.vhdl_groups);
    return true;
  }
  if (match_keyword("view", true)) {
    parse_vhdl_mode_view_declaration(type_aliases, previous(), true);
    return true;
  }
  if (!match_keyword("type", true) && !match_keyword("subtype", true)) {
    return false;
  }
  const auto declaration = previous();
  const auto subtype = vhdl_name(declaration.text) == "subtype";
  DesignUnit declarations;
  const VhdlDeclarationIndexes::Frame declarations_declarations{
      declaration_indexes_, declarations};
  declarations.type_aliases = std::move(type_aliases);
  if (subtype) {
    parse_subtype_declaration(declarations, declaration, true);
  } else {
    parse_type_declaration(declarations, declaration, true);
  }
  type_aliases = std::move(declarations.type_aliases);
  return true;
}

void VhdlParser::validate_vhdl_local_declaration_names(
    const std::vector<ParameterDeclaration> &constants,
    const std::vector<TypeAliasDeclaration> &type_aliases,
    const std::vector<SignalAliasDeclaration> &signal_aliases,
    const std::vector<VariableDeclaration> &variables,
    const std::vector<PackageInstantiation> &package_instances,
    const std::vector<FunctionDeclaration> &functions,
    const std::vector<ProcedureDeclaration> &procedures) {
  struct LocalName {
    std::string name;
    std::string family;
    SourceSpan span;
    bool callable{};
  };
  std::vector<LocalName> names;
  const auto append = [&](const auto &declarations,
                          const std::string_view family,
                          const bool callable = false) {
    for (const auto &declaration : declarations) {
      names.push_back(
          {declaration.name, std::string{family}, declaration.span, callable});
    }
  };
  append(constants, "constant");
  append(type_aliases, "type");
  append(signal_aliases, "alias");
  append(variables, "variable");
  append(package_instances, "package");
  append(functions, "function", true);
  append(procedures, "procedure", true);
  std::ranges::stable_sort(names, {}, [](const auto &declaration) {
    return declaration.span.begin.offset;
  });
  std::unordered_map<std::string, LocalName> prior;
  for (const auto &declaration : names) {
    const auto [found, inserted] =
        prior.try_emplace(declaration.name, declaration);
    if (inserted || found->second.family == declaration.family ||
        (found->second.callable && declaration.callable)) {
      continue;
    }
    error(Token{TokenKind::Identifier, declaration.name, declaration.span, {}},
          "FSIM-VHDL-SEM-082",
          "local " + declaration.family + " declaration '" + declaration.name +
              "' conflicts with prior " + found->second.family +
              " declaration");
  }
}

void VhdlParser::parse_concurrent_statement(DesignUnit &unit) {
  if (parse_vhdl_psl_directive(unit)) {
    return;
  }
  std::optional<Token> label_token;
  if (at(TokenKind::Identifier) && at(TokenKind::Colon, 1)) {
    label_token = advance();
    advance();
  }

  const auto postponed_token = match_keyword("postponed", true)
      ? std::optional<Token>{previous()} : std::nullopt;
  if (postponed_token) {
      (void)require_vhdl_standard(
          *postponed_token,
          VhdlStandard::Vhdl1993,
          "postponed concurrent statements",
          "use an ordinary process, assertion, or procedure call");
  }
  if (keyword("process", 0, true)) {
    unit.processes.push_back(
        parse_process(label_token, postponed_token.has_value()));
    return;
  }
  if (match_keyword("assert", true)) {
    auto statement = parse_vhdl_assertion(previous());
    statement.vhdl_postponed = postponed_token.has_value();
    if (postponed_token) {
      statement.span = cover(postponed_token->span, statement.span);
    }
    if (label_token) {
      statement.label = vhdl_name(label_token->text);
    }
    unit.concurrent_statements.push_back(std::move(statement));
    return;
  }
  if (postponed_token) {
    if (auto procedure = parse_vhdl_procedure_call()) {
      procedure->vhdl_postponed = true;
      procedure->span = cover(postponed_token->span, procedure->span);
      if (label_token) {
        procedure->label = vhdl_name(label_token->text);
        procedure->span = cover(label_token->span, procedure->span);
      }
      unit.concurrent_statements.push_back(std::move(*procedure));
      return;
    }
    error(
        *postponed_token,
        "FSIM-VHDL-SEM-104",
        "postponed is permitted only on a process, concurrent assertion, "
        "or concurrent procedure call");
    skip_to_semicolon();
    return;
  }
  if (match_keyword("with", true)) {
    auto statement = parse_vhdl_selected_assignment(previous(), true);
    if (label_token) {
      statement.label = vhdl_name(label_token->text);
    }
    unit.concurrent_statements.push_back(std::move(statement));
    return;
  }
  if (label_token && match_keyword("if", true)) {
    unit.generate_regions.push_back(
        parse_vhdl_conditional_generate(*label_token, previous()));
    return;
  }
  if (label_token && match_keyword("for", true)) {
    unit.generate_regions.push_back(
        parse_vhdl_iterative_generate(*label_token, previous()));
    return;
  }
  if (label_token && match_keyword("case", true)) {
      (void)require_vhdl_standard(
          previous(),
          VhdlStandard::Vhdl2008,
          "case-generate statements",
          "replace the case generate with VHDL-93 if-generate statements");
      unit.generate_regions.push_back(
          parse_vhdl_selection_generate(*label_token, previous()));
      return;
  }
  if (label_token && match_keyword("block", true)) {
    unit.generate_regions.push_back(
        parse_vhdl_static_block(*label_token, previous()));
    return;
  }
  // `label : name;` instantiates a declared component without maps (IEEE
  // 1076-2008 11.7.1); otherwise it is a concurrent procedure call.
  const bool component_without_maps = label_token && at(TokenKind::Identifier)
      && at(TokenKind::Semicolon, 1)
      && (vhdl_named("vhdl-component-without-maps",
              unit.vhdl_component_declarations, vhdl_name(current().text),
              [](const VhdlComponentDeclaration&) { return true; })
              != nullptr
          // A component declared in a package analyzed earlier.
          || vhdl_component_names_.contains(vhdl_name(current().text)));
  if (label_token &&
      (keyword("entity", 0, true) || keyword("configuration", 0, true) ||
       keyword("component", 0, true) || component_without_maps ||
       (at(TokenKind::Identifier) &&
        (keyword("port", 1, true) || keyword("generic", 1, true))))) {
    unit.instances.push_back(parse_vhdl_instance(*label_token));
    return;
  }
  // A name followed by `<=` is a signal assignment target (`d(1) <= x;`),
  // never a procedure call (IEEE 1076-2008 11.6).
  const auto assignment_target_ahead = [&] {
    std::size_t lookahead = 0;
    if (!at(TokenKind::Identifier, lookahead)) {
      return false;
    }
    ++lookahead;
    for (;;) {
      if (at(TokenKind::Dot, lookahead)
          && at(TokenKind::Identifier, lookahead + 1)) {
        lookahead += 2;
      } else if (at(TokenKind::LeftParen, lookahead)) {
        const auto closed = skip_vhdl_parentheses(lookahead);
        if (!closed) {
          return false;
        }
        lookahead = *closed;
      } else {
        break;
      }
    }
    return at(TokenKind::LessEqual, lookahead);
  };
  if (label_token) {
    const auto label = vhdl_name(label_token->text);
    if (assignment_target_ahead()) {
      if (auto statement = parse_assignment(true)) {
        statement->label = label;
        statement->span = cover(label_token->span, statement->span);
        unit.concurrent_statements.push_back(std::move(*statement));
        return;
      }
    }
    if (auto procedure = parse_vhdl_procedure_call()) {
      procedure->label = label;
      procedure->span = cover(label_token->span, procedure->span);
      unit.concurrent_statements.push_back(std::move(*procedure));
      return;
    }
    if (auto statement = parse_assignment(true)) {
      statement->label = label;
      statement->span = cover(label_token->span, statement->span);
      unit.concurrent_statements.push_back(std::move(*statement));
      return;
    }
    error(previous(), "FSIM-VHDL-UNSUPPORTED-005",
          "this labeled concurrent statement is not supported");
  }

  // An unlabeled name that is not an assignment target, such as
  // `proc (a => 1, b => 2);`, is a concurrent procedure call (11.4).
  if (at(TokenKind::Identifier) && !assignment_target_ahead()) {
    const auto call_start = position();
    const auto diagnostics_before = diagnostics_.size();
    if (auto procedure = parse_vhdl_procedure_call();
        procedure && diagnostics_.size() == diagnostics_before) {
      unit.concurrent_statements.push_back(std::move(*procedure));
      return;
    }
    rewind(call_start);
    diagnostics_.resize(diagnostics_before);
  }
  const auto before = position();
  auto statement = parse_assignment(true);
  if (statement && statement->kind == StatementKind::Block) {
    // An aggregate target assigns each of its names separately.
    for (auto& part : statement->statements) {
      unit.concurrent_statements.push_back(std::move(part));
    }
    return;
  }
  if (statement) {
    unit.concurrent_statements.push_back(std::move(*statement));
    return;
  }
  rewind(before);
  if (auto procedure = parse_vhdl_procedure_call()) {
    unit.concurrent_statements.push_back(std::move(*procedure));
    return;
  }
  const auto unexpected = advance();
  error(unexpected, "FSIM-VHDL-UNSUPPORTED-006",
        "unsupported concurrent statement starting with '" + unexpected.text +
            "'");
  skip_to_semicolon();
}

void VhdlParser::check_vhdl_sequential_local_package(const DesignUnit &package) {
  const auto reject = [&](const SourceSpan &span, const std::string_view what) {
    diagnostics_.push_back(Diagnostic{
        DiagnosticSeverity::Error, "FSIM-VHDL-SEM-131",
        std::string{"a package declared in a subprogram body, process statement or "
                    "protected type body declares no "} +
            std::string{what} + " (IEEE 1076-2008 4.7)",
        span, {}});
  };
  for (const auto &signal : package.signals) {
    reject(signal.span, "signal");
  }
  for (const auto &variable : package.variables) {
    if (variable.vhdl_shared) {
      reject(variable.span, "shared variable");
    }
  }
  for (const auto &disconnection : package.vhdl_disconnections) {
    reject(disconnection.span, "disconnection specification");
  }
  for (const auto &psl : package.vhdl_psl_declarations) {
    reject(psl.span, "PSL declaration");
  }
  // A package nested in such a package appears in that body too.
  for (const auto &nested : package.vhdl_local_packages) {
    check_vhdl_sequential_local_package(nested);
  }
}

} // namespace fsim::frontend
