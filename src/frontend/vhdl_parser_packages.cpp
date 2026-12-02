// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"

#include "fsim/support/vhdl_identifier.hpp"

namespace fsim::frontend {

VhdlStandard vhdl_simulator_api_standard(const VhdlSimulatorApi api) noexcept {
  return api == VhdlSimulatorApi::stop || api == VhdlSimulatorApi::finish ||
                 api == VhdlSimulatorApi::resolution_limit
             ? VhdlStandard::Vhdl2008
             : VhdlStandard::Vhdl2019;
}

VhdlSimulatorApi vhdl_simulator_api(
    const std::string_view selected_name) noexcept {
  if (selected_name == "std.env.stop") {
    return VhdlSimulatorApi::stop;
  }
  if (selected_name == "std.env.finish") {
    return VhdlSimulatorApi::finish;
  }
  if (selected_name == "std.env.resolution_limit") {
    return VhdlSimulatorApi::resolution_limit;
  }
  if (selected_name == "std.env.dayofweek") {
    return VhdlSimulatorApi::dayofweek;
  }
  if (selected_name == "std.env.time_record") {
    return VhdlSimulatorApi::time_record;
  }
  if (selected_name == "std.env.localtime") {
    return VhdlSimulatorApi::localtime;
  }
  if (selected_name == "std.env.gmtime") {
    return VhdlSimulatorApi::gmtime;
  }
  if (selected_name == "std.env.epoch") {
    return VhdlSimulatorApi::epoch;
  }
  if (selected_name == "std.env.time_to_seconds") {
    return VhdlSimulatorApi::time_to_seconds;
  }
  if (selected_name == "std.env.seconds_to_time") {
    return VhdlSimulatorApi::seconds_to_time;
  }
  if (selected_name == "std.env.to_string") {
    return VhdlSimulatorApi::to_string;
  }
  if (selected_name == "std.env.getenv") {
    return VhdlSimulatorApi::getenv;
  }
  if (selected_name == "std.env.vhdl_version") {
    return VhdlSimulatorApi::vhdl_version;
  }
  if (selected_name == "std.env.tool_type") {
    return VhdlSimulatorApi::tool_type;
  }
  if (selected_name == "std.env.tool_vendor") {
    return VhdlSimulatorApi::tool_vendor;
  }
  if (selected_name == "std.env.tool_name") {
    return VhdlSimulatorApi::tool_name;
  }
  if (selected_name == "std.env.tool_edition") {
    return VhdlSimulatorApi::tool_edition;
  }
  if (selected_name == "std.env.tool_version") {
    return VhdlSimulatorApi::tool_version;
  }
  if (selected_name == "std.env.call_path_element") {
    return VhdlSimulatorApi::call_path_element;
  }
  if (selected_name == "std.env.call_path_vector") {
    return VhdlSimulatorApi::call_path_vector;
  }
  if (selected_name == "std.env.call_path_vector_ptr") {
    return VhdlSimulatorApi::call_path_vector_ptr;
  }
  if (selected_name == "std.env.get_call_path") {
    return VhdlSimulatorApi::get_call_path;
  }
  if (selected_name == "std.env.file_name") {
    return VhdlSimulatorApi::file_name;
  }
  if (selected_name == "std.env.file_path") {
    return VhdlSimulatorApi::file_path;
  }
  if (selected_name == "std.env.file_line") {
    return VhdlSimulatorApi::file_line;
  }
  if (selected_name == "std.env.directory_items") {
    return VhdlSimulatorApi::directory_items;
  }
  if (selected_name == "std.env.directory") {
    return VhdlSimulatorApi::directory;
  }
  if (selected_name == "std.env.dir_open_status") {
    return VhdlSimulatorApi::dir_open_status;
  }
  if (selected_name == "std.env.dir_create_status") {
    return VhdlSimulatorApi::dir_create_status;
  }
  if (selected_name == "std.env.dir_delete_status") {
    return VhdlSimulatorApi::dir_delete_status;
  }
  if (selected_name == "std.env.file_delete_status") {
    return VhdlSimulatorApi::file_delete_status;
  }
  if (selected_name == "std.env.dir_open") {
    return VhdlSimulatorApi::dir_open;
  }
  if (selected_name == "std.env.dir_close") {
    return VhdlSimulatorApi::dir_close;
  }
  if (selected_name == "std.env.dir_itemexists") {
    return VhdlSimulatorApi::dir_itemexists;
  }
  if (selected_name == "std.env.dir_itemisdir") {
    return VhdlSimulatorApi::dir_itemisdir;
  }
  if (selected_name == "std.env.dir_itemisfile") {
    return VhdlSimulatorApi::dir_itemisfile;
  }
  if (selected_name == "std.env.dir_workingdir") {
    return VhdlSimulatorApi::dir_workingdir;
  }
  if (selected_name == "std.env.dir_createdir") {
    return VhdlSimulatorApi::dir_createdir;
  }
  if (selected_name == "std.env.dir_deletedir") {
    return VhdlSimulatorApi::dir_deletedir;
  }
  if (selected_name == "std.env.dir_deletefile") {
    return VhdlSimulatorApi::dir_deletefile;
  }
  if (selected_name == "std.env.dir_separator") {
    return VhdlSimulatorApi::dir_separator;
  }
  if (selected_name == "std.env.pslassertfailed") {
    return VhdlSimulatorApi::psl_assert_failed;
  }
  if (selected_name == "std.env.psliscovered") {
    return VhdlSimulatorApi::psl_is_covered;
  }
  if (selected_name == "std.env.getpslcoverassert") {
    return VhdlSimulatorApi::get_psl_cover_assert;
  }
  if (selected_name == "std.env.pslisassertcovered") {
    return VhdlSimulatorApi::psl_is_assert_covered;
  }
  if (selected_name == "std.env.setpslcoverassert") {
    return VhdlSimulatorApi::set_psl_cover_assert;
  }
  if (selected_name == "std.env.clearpslstate") {
    return VhdlSimulatorApi::clear_psl_state;
  }
  if (selected_name == "std.env.isvhdlassertfailed") {
    return VhdlSimulatorApi::is_vhdl_assert_failed;
  }
  if (selected_name == "std.env.getvhdlassertcount") {
    return VhdlSimulatorApi::get_vhdl_assert_count;
  }
  if (selected_name == "std.env.clearvhdlassert") {
    return VhdlSimulatorApi::clear_vhdl_assert;
  }
  if (selected_name == "std.env.setvhdlassertenable") {
    return VhdlSimulatorApi::set_vhdl_assert_enable;
  }
  if (selected_name == "std.env.getvhdlassertenable") {
    return VhdlSimulatorApi::get_vhdl_assert_enable;
  }
  if (selected_name == "std.env.setvhdlassertformat") {
    return VhdlSimulatorApi::set_vhdl_assert_format;
  }
  if (selected_name == "std.env.getvhdlassertformat") {
    return VhdlSimulatorApi::get_vhdl_assert_format;
  }
  if (selected_name == "std.env.setvhdlreadseverity") {
    return VhdlSimulatorApi::set_vhdl_read_severity;
  }
  if (selected_name == "std.env.getvhdlreadseverity") {
    return VhdlSimulatorApi::get_vhdl_read_severity;
  }
  return VhdlSimulatorApi::none;
}

std::optional<Type> vhdl_reflection_type(const std::string_view simple_name) {
  if (simple_name == "type_class" || simple_name == "value_class") {
    Type type;
    type.domain = ValueDomain::Bit2;
    type.spelling = "std.reflection." + std::string { simple_name };
    type.nominal_type = "std.reflection.type_class";
    type.builtin_nominal = true;
    type.vhdl_type_declaration = type.nominal_type;
    type.builtin_declaration = true;
    type.packed_range = PackedRange { 3, 0, true };
    type.enumeration_literals = { "class_enumeration", "class_integer",
        "class_floating", "class_physical", "class_record", "class_array",
        "class_access", "class_file", "class_protected" };
    type.enumeration_range = EnumerationRange { 0, 8, false };
    return type;
  }
  constexpr std::array mirror_names {
    std::string_view { "value_mirror" },
    std::string_view { "subtype_mirror" },
    std::string_view { "enumeration_value_mirror" },
    std::string_view { "enumeration_subtype_mirror" },
    std::string_view { "integer_value_mirror" },
    std::string_view { "integer_subtype_mirror" },
    std::string_view { "floating_value_mirror" },
    std::string_view { "floating_subtype_mirror" },
    std::string_view { "physical_value_mirror" },
    std::string_view { "physical_subtype_mirror" },
    std::string_view { "record_value_mirror" },
    std::string_view { "record_subtype_mirror" },
    std::string_view { "array_value_mirror" },
    std::string_view { "array_subtype_mirror" },
    std::string_view { "access_value_mirror" },
    std::string_view { "access_subtype_mirror" },
    std::string_view { "file_value_mirror" },
    std::string_view { "file_subtype_mirror" },
    std::string_view { "protected_value_mirror" },
    std::string_view { "protected_subtype_mirror" }
  };
  if (std::ranges::find(mirror_names, simple_name) == mirror_names.end()) {
    return std::nullopt;
  }
  Type type;
  type.domain = ValueDomain::Bit2;
  type.spelling = "std.reflection." + std::string { simple_name };
  type.nominal_type = type.spelling;
  type.builtin_nominal = true;
  type.vhdl_type_declaration = type.nominal_type;
  type.builtin_declaration = true;
  type.packed_range = PackedRange { 31, 0, true };
  return type;
}


std::string VhdlParser::parse_vhdl_selected_name(
    const std::string_view description,
    std::string* const source_spelling) {
  const auto first = expect_identifier(description);
  std::string result = vhdl_selected_part(first.text);
  std::string spelling = first.text;
  while (match(TokenKind::Dot)) {
    const auto part = expect_identifier(description);
    result += '.';
    result += vhdl_selected_part(part.text);
    spelling += '.';
    spelling += part.text;
  }
  if (source_spelling != nullptr) {
    *source_spelling = std::move(spelling);
  }
  return result;
}

std::string VhdlParser::parse_vhdl_resolution_indication(
    const bool signal_kind_follows) {
  // An element resolution `(f) T` or `((f)) T` resolves each element of
  // the array (or of its elements) with `f`; the function's result width
  // sets the granularity (IEEE 1076-2008 6.3).
  if (at(TokenKind::LeftParen)) {
    std::size_t depth = 0;
    while (at(TokenKind::LeftParen, depth)) {
      ++depth;
    }
    std::size_t lookahead = depth;
    if (!at(TokenKind::Identifier, lookahead)) {
      return {};
    }
    ++lookahead;
    while (at(TokenKind::Dot, lookahead) &&
           at(TokenKind::Identifier, lookahead + 1)) {
      lookahead += 2;
    }
    for (std::size_t closing = 0; closing < depth; ++closing) {
      if (!at(TokenKind::RightParen, lookahead + closing)) {
        return {};
      }
    }
    if (!at(TokenKind::Identifier, lookahead + depth)) {
      return {};
    }
    // An element resolution indication is a VHDL-2008 form (IEEE 1076-2008
    // 6.3); VHDL-1987 and VHDL-1993 resolve only whole subtypes by name.
    (void)require_vhdl_standard(
        current(), VhdlStandard::Vhdl2008, "an element resolution indication",
        "select VHDL-2008 or declare an array type of the resolved element "
        "subtype");
    for (std::size_t opening = 0; opening < depth; ++opening) {
      match(TokenKind::LeftParen);
    }
    auto name = parse_vhdl_selected_name("resolution function name");
    for (std::size_t closing = 0; closing < depth; ++closing) {
      match(TokenKind::RightParen);
    }
    // The parentheses stay in the spelling: each level resolves one
    // element level deeper.
    return std::string(depth, '(') + name + std::string(depth, ')');
  }
  if (!at(TokenKind::Identifier)) {
    return {};
  }
  std::size_t lookahead = 1;
  while (at(TokenKind::Dot, lookahead) &&
         at(TokenKind::Identifier, lookahead + 1)) {
    lookahead += 2;
  }
  if (!at(TokenKind::Identifier, lookahead) ||
      keyword("range", lookahead, true) ||
      (signal_kind_follows && (keyword("bus", lookahead, true) ||
                               keyword("register", lookahead, true)))) {
    return {};
  }
  return parse_vhdl_selected_name("resolution function name");
}

Type VhdlParser::parse_vhdl_resolved_subtype() {
  auto resolution_function = parse_vhdl_resolution_indication(false);
  auto type = parse_vhdl_type(true);
  if (!resolution_function.empty()) {
    type.vhdl_resolution_function = std::move(resolution_function);
  }
  return type;
}

void VhdlParser::parse_vhdl_generic_associations(
    std::vector<ParameterOverride>& associations,
    const VhdlGenericAssociationText& text) {
  const VhdlDeclarationIndexes::Frame association_frame{
      declaration_indexes_, associations};
  bool saw_named = false;
  const auto begins_unambiguous_subtype_indication = [&]() {
    if (!at(TokenKind::Identifier)) {
      return false;
    }
    std::size_t lookahead = 1;
    while (at(TokenKind::Dot, lookahead)
           && at(TokenKind::Identifier, lookahead + 1)) {
      lookahead += 2;
    }
    return keyword("range", lookahead, true);
  };
  // Individually associated subelements of one generic become one named
  // aggregate actual (IEEE 1076-2008 6.5.7.1, 6.5.7.2).
  std::vector<std::pair<std::string, std::vector<VhdlIndividualPart>>>
      individual;
  while (!at_end() && !at(TokenKind::RightParen)) {
    const auto association_start = current();
    ParameterOverride actual;
    if (vhdl_individual_formal_ahead()) {
      saw_named = true;
      VhdlIndividualPart part;
      auto formal = parse_vhdl_individual_part(part);
      auto group = std::ranges::find(individual, formal,
          &std::pair<std::string, std::vector<VhdlIndividualPart>>::first);
      if (group == individual.end()) {
        individual.emplace_back(formal, std::vector<VhdlIndividualPart> { });
        group = std::prev(individual.end());
        actual.name = std::move(formal);
        actual.value = Expression { ExpressionKind::Aggregate, "", { },
            association_start.span };
        actual.span = cover(association_start.span, previous().span);
        associations.push_back(std::move(actual));
      }
      group->second.push_back(std::move(part));
      if (!match(TokenKind::Comma)) {
        break;
      }
      continue;
    }
    // A generic function formal may be an operator symbol (`"=" => eq`,
    // IEEE 1076-2008 6.5.7.2).
    if ((at(TokenKind::Identifier) || at(TokenKind::StringLiteral))
        && at(TokenKind::Arrow, 1)) {
      saw_named = true;
      const auto name = advance();
      advance();
      actual.name = vhdl_name(name.text);
      if (declaration_indexes_.find(
              "vhdl-generic-association-duplicate", associations,
              VhdlDeclarationIndexes::Key::name, *actual.name,
              [](const ParameterOverride& existing) {
                return existing.name.value_or(std::string{});
              },
              [](const ParameterOverride& existing) {
                return existing.name.has_value();
              }) != nullptr) {
        error(
            name,
            std::string { text.duplicate_code },
            std::string { text.duplicate } + " '" + *actual.name + "'");
      }
    } else if (saw_named) {
      error(
          current(),
          std::string { text.positional_code },
          std::string { text.positional });
    }

    if (text.allow_open && match_keyword("open", true)) {
      actual.default_box = true;
    } else if (match(TokenKind::Less)) {
      expect(TokenKind::Greater, text.box, std::string { text.box_code });
      actual.default_box = true;
    } else if (begins_unambiguous_subtype_indication()) {
      actual.type_value = parse_vhdl_type(true, true);
    } else {
      actual.value = parse_expression();
    }
    actual.span =
        cover(association_start.span, previous().span);
    associations.push_back(std::move(actual));
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  for (const auto& [formal, parts] : individual) {
    auto* const target = (
        declaration_indexes_.find("vhdl-generic-individual-association",
            associations, VhdlDeclarationIndexes::Key::name, formal,
            [](const ParameterOverride& existing) {
              return existing.name.value_or(std::string{});
            },
            [](const ParameterOverride& candidate) {
              return candidate.name.has_value()
                  && candidate.value.kind == ExpressionKind::Aggregate
                  && candidate.value.operands.empty();
            }));
    if (target != nullptr) {
      target->value = build_vhdl_individual_aggregate(
          parts, target->value.span);
    }
  }
}

void VhdlParser::parse_vhdl_package_generic_map(
    std::vector<ParameterOverride>& associations,
    bool& box,
    const Token& start) {
  expect_keyword("map", true, "FSIM-VHDL-PARSE-181");
  expect(
      TokenKind::LeftParen,
      "'(' after package generic map",
      "FSIM-VHDL-PARSE-182");
  if (match(TokenKind::Less)) {
    expect(
        TokenKind::Greater,
        "'>' in package generic box",
        "FSIM-VHDL-PARSE-183");
    box = true;
    expect(
        TokenKind::RightParen,
        "')' after package generic box",
        "FSIM-VHDL-PARSE-184");
    return;
  }

  parse_vhdl_generic_associations(associations, {
      "FSIM-VHDL-SEM-057", "duplicate package generic association",
      "FSIM-VHDL-SEM-058",
      "a positional package generic association cannot follow a named "
      "association",
      "'>' in default package generic association",
      "FSIM-VHDL-PARSE-185", true });  // `open` actual: the formal's default (6.5.7.2)
  expect(
      TokenKind::RightParen,
      "')' after package generic associations",
      "FSIM-VHDL-PARSE-186");
  (void)start;
}

ParameterDeclaration VhdlParser::parse_vhdl_interface_package(
    const Token& start) {
  const auto name =
      expect_identifier("interface package generic name");
  expect_keyword("is", true, "FSIM-VHDL-PARSE-187");
  expect_keyword("new", true, "FSIM-VHDL-PARSE-188");

  InterfacePackageProfile profile;
  profile.template_name =
      parse_vhdl_selected_name("generic package template name");
  const auto generic =
      expect_keyword("generic", true, "FSIM-VHDL-PARSE-189");
  parse_vhdl_package_generic_map(
      profile.generic_map, profile.generic_map_box, generic);
  profile.span = span_from(start, previous());

  ParameterDeclaration result;
  result.name = vhdl_name(name.text);
  result.vhdl_spelling = vhdl_written_spelling(name);
  result.span = profile.span;
  result.kind = ParameterKind::Package;
  result.package_profile = std::move(profile);
  return result;
}

PackageInstantiation VhdlParser::parse_vhdl_package_instantiation(
    const Token& start) {
    require_vhdl_standard(
        start, VhdlStandard::Vhdl2008, "a local package instantiation",
        "select VHDL-2008 or use a non-generic package declaration");
    PackageInstantiation result;
    const auto name = expect_identifier("local package instance name");
    result.name = vhdl_name(name.text);
    result.vhdl_spelling = vhdl_written_spelling(name);
    expect_keyword("is", true, "FSIM-VHDL-PARSE-190");
    expect_keyword("new", true, "FSIM-VHDL-PARSE-191");
    result.template_name = parse_vhdl_selected_name("generic package template name");
    // The generic map aspect is optional (4.9): without one, every generic
    // takes its default (6.5.6.2).
    if (match_keyword("generic", true)) {
        parse_vhdl_package_generic_map(
            result.generic_map, result.generic_map_box, previous());
    }
    expect(
        TokenKind::Semicolon,
        "';' after local package instantiation",
        "FSIM-VHDL-PARSE-193");
    result.span = span_from(start, previous());
    return result;
}

DesignUnit VhdlParser::parse_vhdl_library_package_instance(
    const Token& start) {
  // A design-unit package instantiation declaration (IEEE 1076-2019 13.1,
  // 4.9): `package X is new [lib.]G generic map (...);` is a library unit
  // with no declarations of its own. The elaborated copy is made by the
  // semantic analysis of the unit (instantiate_vhdl_package), for a template
  // of any source file or library.
  vhdl_named_types_.clear();
  vhdl_named_type_kinds_.clear();
  ExternalAliasUnit external_aliases{*this};
  DesignUnit unit;
  const VhdlDeclarationIndexes::Frame unit_declarations{
      declaration_indexes_, unit};
  unit.kind = UnitKind::VhdlPackage;
  unit.language = Language::Vhdl2008;
  const auto name = current();
  unit.vhdl_package_instance = parse_vhdl_package_instantiation(start);
  unit.name = unit.vhdl_package_instance->name;
  unit.vhdl_extended_name = support::is_extended_vhdl_identifier(name.text);
  unit.span = span_from(start, previous());
  return unit;
}

std::string VhdlParser::vhdl_declaration_identity(const Token& start,
    const std::string_view name) const {
  auto identity = start.span.source_name + ":"
      + std::to_string(start.span.begin.offset);
  if (!name.empty()) {
    identity += ":";
    identity += name;
  }
  return identity;
}

Type VhdlParser::vhdl_interface_object_type(const Type& type,
    const Token& object) const {
  if (!type.vhdl_unspecified) {
    return type;
  }
  auto info = std::make_shared<VhdlUnspecifiedTypeInfo>(*type.vhdl_unspecified);
  for (auto& component : info->component_types) {
    component = vhdl_interface_object_type(component, object);
  }
  // The object's identifier as a key only (15.4: a basic identifier case
  // folded, an extended one exactly as written); never compared as a name.
  info->inference_identity += "@";
  info->inference_identity += object.text.starts_with('\\')
      ? object.text
      : vhdl_name(object.text);
  Type result = type;
  result.vhdl_unspecified = std::move(info);
  return result;
}

} // namespace fsim::frontend
