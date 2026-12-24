// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/support/symbol.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include "fsim/frontend/systemverilog_standard_package.hpp"

namespace fsim::frontend {

void VerilogParser::parse_import_clause(
    std::vector<SystemVerilogImport>& imports,
    const Token& start) {
  const auto source_order = systemverilog_source_order();
  for (;;) {
    const auto package = expect_identifier("package name in import");
    expect(
        TokenKind::Scope,
        "'::' after imported package name",
        "FSIM-SV-PARSE-078");
    std::string name;
    if (match(TokenKind::Star)) {
      name.clear();
    } else {
      name = expect_identifier("imported package item").text;
      declare_imported_name(package.text, name);
    }
    imports.push_back({
        package.text,
        std::move(name),
        cover(start.span, previous().span),
        source_order});
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after package import",
      "FSIM-SV-PARSE-079");
}

void VerilogParser::declare_imported_name(
    const std::string& package, const std::string& name) {
  // An explicit import declares its name in the importing scope (26.3).
  switch (package_member(package, name)) {
  case SystemVerilogPackageMember::none:
    return;
  case SystemVerilogPackageMember::value:
    declared_names_.declare(name, SystemVerilogDeclaredNames::Kind::constant);
    return;
  case SystemVerilogPackageMember::class_type:
    declared_names_.declare_class(name, support::member_identity(package, name));
    return;
  case SystemVerilogPackageMember::type:
  case SystemVerilogPackageMember::unpacked_type:
    declared_names_.declare(name, SystemVerilogDeclaredNames::Kind::type);
    return;
  }
}

void VerilogParser::parse_export_clause(
    std::vector<SystemVerilogExport>& exports,
    const Token& start) {
  for (;;) {
    std::string package;
    if (match(TokenKind::Star)) {
      package = "*";
    } else {
      package = expect_identifier("package name in export").text;
    }
    expect(
        TokenKind::Scope,
        "'::' after exported package name",
        "FSIM-SV-PARSE-215");
    std::string name;
    if (!match(TokenKind::Star)) {
      name = expect_identifier("exported package item").text;
    }
    exports.push_back({
        std::move(package),
        std::move(name),
        cover(start.span, previous().span)});
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after package export",
      "FSIM-SV-PARSE-216");
}

std::optional<std::uint64_t> VerilogParser::time_unit_femtoseconds(
  const std::string_view unit) {
  if (unit == "fs") {
    return 1;
  }
  if (unit == "ps") {
    return 1'000;
  }
  if (unit == "ns") {
    return 1'000'000;
  }
  if (unit == "us") {
    return 1'000'000'000;
  }
  if (unit == "ms") {
    return 1'000'000'000'000;
  }
  if (unit == "s") {
    return 1'000'000'000'000'000;
  }
  return std::nullopt;
}

[[nodiscard]] bool VerilogParser::time_declaration_start() const  {
  return at(TokenKind::Identifier)
      && (current().text == "timeunit"
          || current().text == "timeprecision")
      && (language_ == Language::SystemVerilog2017
          || at(TokenKind::Number, 1));
}

VerilogParser::DeclaredTime VerilogParser::parse_declared_time_value(
  const std::string_view description) {
  const auto magnitude = expect(
      TokenKind::Number,
      std::string{description} + " magnitude",
      "FSIM-SV-PARSE-131");
  const auto unit = expect(
      TokenKind::Identifier,
      std::string{description} + " unit",
      "FSIM-SV-PARSE-132");
  DeclaredTime result;
  result.span = cover(magnitude.span, unit.span);
  const auto parsed_magnitude = decimal_u64(magnitude.text);
  const auto factor = time_unit_femtoseconds(unit.text);
  if (!parsed_magnitude
      || (*parsed_magnitude != 1 && *parsed_magnitude != 10
          && *parsed_magnitude != 100)
      || !factor) {
    error(
        magnitude,
        "FSIM-SV-SEM-045",
        std::string{description}
            + " must use magnitude 1, 10, or 100 and unit "
              "fs, ps, ns, us, ms, or s");
    return result;
  }
  result.magnitude = *parsed_magnitude;
  result.unit = unit.text;
  result.valid = true;
  return result;
}

void VerilogParser::validate_effective_time_declaration(
  const Token& declaration,
  const std::uint64_t unit_magnitude,
  const std::string_view unit,
  const std::string_view precision) {
  if (unit.empty() || precision.empty()) {
    return;
  }
  const auto unit_factor = time_unit_femtoseconds(unit);
  const auto parsed_precision =
      parse_declared_time_spelling(precision);
  if (!unit_factor || !parsed_precision) {
    return;
  }
  if (unit_magnitude
          > std::numeric_limits<std::uint64_t>::max() / *unit_factor) {
    error(
        declaration,
        "FSIM-SV-SEM-048",
        "effective SystemVerilog time unit overflows");
    return;
  }
  const auto unit_fs = unit_magnitude * *unit_factor;
  if (parsed_precision->first
          > std::numeric_limits<std::uint64_t>::max()
              / parsed_precision->second
      || parsed_precision->first * parsed_precision->second > unit_fs) {
    error(
        declaration,
        "FSIM-SV-SEM-048",
        "SystemVerilog timeprecision cannot be coarser than timeunit");
  }
}

std::optional<std::pair<std::uint64_t, std::uint64_t>>
VerilogParser::parse_declared_time_spelling(const std::string_view spelling) {
  const auto split = std::find_if(
      spelling.begin(),
      spelling.end(),
      [](const char character) {
        return character < '0' || character > '9';
      });
  if (split == spelling.begin()) {
    return std::nullopt;
  }
  const auto magnitude = decimal_u64(
      spelling.substr(
          0,
          static_cast<std::size_t>(
              std::distance(spelling.begin(), split))));
  const auto factor = time_unit_femtoseconds(
      spelling.substr(
          static_cast<std::size_t>(
              std::distance(spelling.begin(), split))));
  if (!magnitude || !factor) {
    return std::nullopt;
  }
  return std::pair{*magnitude, *factor};
}

void VerilogParser::update_unit_time(DesignUnit& unit) {
  if (module_time_unit_.empty()) {
    unit.time_unit.clear();
  } else {
    unit.time_unit =
        std::to_string(module_time_unit_magnitude_)
        + module_time_unit_;
  }
  unit.time_precision = module_time_precision_;
}

void VerilogParser::parse_time_declaration(
  DesignUnit* unit,
  const Token& declaration) {
  const bool declares_unit = declaration.text == "timeunit";
  if (language_ != Language::SystemVerilog2017) {
    error(
        declaration,
        "FSIM-SV-SEM-044",
        "timeunit and timeprecision declarations require "
        "SystemVerilog-2017");
  }
  auto primary = parse_declared_time_value(declaration.text);
  std::optional<DeclaredTime> combined_precision;
  if (declares_unit && match(TokenKind::Slash)) {
    combined_precision =
        parse_declared_time_value("timeunit precision");
  }
  expect(
      TokenKind::Semicolon,
      "';' after time declaration",
      "FSIM-SV-PARSE-133");

  // A declaration may be repeated, even after other items, when it matches
  // the earlier one in the same time scope (IEEE 1800-2017 3.14.2.2).
  {
    const bool unit_known = unit == nullptr
        ? compilation_time_unit_declared_
        : module_time_unit_declared_;
    const bool precision_known = unit == nullptr
        ? compilation_time_precision_declared_
        : module_time_precision_declared_;
    const auto& known_unit = unit == nullptr
        ? compilation_time_unit_ : module_time_unit_;
    const auto known_magnitude = unit == nullptr
        ? compilation_time_unit_magnitude_ : module_time_unit_magnitude_;
    const auto& known_precision = unit == nullptr
        ? compilation_time_precision_ : module_time_precision_;
    const auto same_unit = [&](const DeclaredTime& value) {
      return unit_known && value.valid && value.unit == known_unit
          && value.magnitude == known_magnitude;
    };
    const auto same_precision = [&](const DeclaredTime& value) {
      return precision_known && value.valid
          && value.spelling() == known_precision;
    };
    const bool repeated = declares_unit
        ? same_unit(primary)
            && (!combined_precision || same_precision(*combined_precision))
        : same_precision(primary);
    if (repeated) {
      return;
    }
  }
  if (unit == nullptr && compilation_unit_has_design_item_) {
    error(
        declaration,
        "FSIM-SV-SEM-047",
        "compilation-unit time declarations must precede design items");
  }
  if (unit != nullptr && module_has_non_time_item_) {
    error(
        declaration,
        "FSIM-SV-SEM-047",
        "module/package time declarations must precede other items");
  }

  bool& unit_declared =
      unit == nullptr
          ? compilation_time_unit_declared_
          : module_time_unit_declared_;
  bool& precision_declared =
      unit == nullptr
          ? compilation_time_precision_declared_
          : module_time_precision_declared_;
  if (declares_unit) {
    if (unit_declared) {
      error(
          declaration,
          "FSIM-SV-SEM-046",
          "duplicate timeunit declaration in the same scope");
    }
    unit_declared = true;
  } else {
    if (precision_declared) {
      error(
          declaration,
          "FSIM-SV-SEM-046",
          "duplicate timeprecision declaration in the same scope");
    }
    precision_declared = true;
  }
  if (combined_precision) {
    if (precision_declared) {
      error(
          declaration,
          "FSIM-SV-SEM-046",
          "duplicate timeprecision declaration in the same scope");
    }
    precision_declared = true;
  }

  if (primary.valid) {
    if (unit == nullptr) {
      if (declares_unit) {
        compilation_time_unit_magnitude_ = primary.magnitude;
        compilation_time_unit_ = primary.unit;
      } else {
        compilation_time_precision_ = primary.spelling();
      }
    } else if (declares_unit) {
      module_time_unit_magnitude_ = primary.magnitude;
      module_time_unit_ = primary.unit;
    } else {
      module_time_precision_ = primary.spelling();
    }
  }
  if (combined_precision && combined_precision->valid) {
    if (unit == nullptr) {
      compilation_time_precision_ =
          combined_precision->spelling();
    } else {
      module_time_precision_ =
          combined_precision->spelling();
    }
  }

  const auto effective_unit_magnitude =
      unit == nullptr
          ? (compilation_time_unit_.empty()
                 ? current_time_unit_magnitude_
                 : compilation_time_unit_magnitude_)
          : module_time_unit_magnitude_;
  const auto& effective_unit =
      unit == nullptr
          ? (compilation_time_unit_.empty()
                 ? current_time_unit_
                 : compilation_time_unit_)
          : module_time_unit_;
  const auto& effective_precision =
      unit == nullptr
          ? (compilation_time_precision_.empty()
                 ? current_time_precision_
                 : compilation_time_precision_)
          : module_time_precision_;
  // A timeunit directly followed by its timeprecision is checked with that
  // precision, not the inherited one (IEEE 1800-2017 3.14.2.2).
  if (!(declares_unit && !combined_precision && keyword("timeprecision"))) {
    validate_effective_time_declaration(
        declaration,
        effective_unit_magnitude,
        effective_unit,
        effective_precision);
  }
  if (unit != nullptr) {
    update_unit_time(*unit);
  }
}

void VerilogParser::parse_timescale(const Token& directive) {
  const auto unit_magnitude_token = expect(
      TokenKind::Number,
      "time-unit magnitude after `timescale",
      "FSIM-SV-PARSE-039");
  const auto unit_token = expect(
      TokenKind::Identifier,
      "time-unit name after `timescale magnitude",
      "FSIM-SV-PARSE-040");
  expect(
      TokenKind::Slash,
      "'/' between `timescale unit and precision",
      "FSIM-SV-PARSE-041");
  const auto precision_magnitude_token = expect(
      TokenKind::Number,
      "time-precision magnitude after '/'",
      "FSIM-SV-PARSE-042");
  const auto precision_token = expect(
      TokenKind::Identifier,
      "time-precision unit",
      "FSIM-SV-PARSE-043");

  const auto unit_magnitude =
      decimal_u64(unit_magnitude_token.text);
  const auto precision_magnitude =
      decimal_u64(precision_magnitude_token.text);
  const auto unit_factor = time_unit_femtoseconds(unit_token.text);
  const auto precision_factor =
      time_unit_femtoseconds(precision_token.text);
  const auto legal_magnitude = [](const std::uint64_t value) {
    return value == 1 || value == 10 || value == 100;
  };
  if (!unit_magnitude || !precision_magnitude
      || !legal_magnitude(*unit_magnitude)
      || !legal_magnitude(*precision_magnitude)
      || !unit_factor || !precision_factor) {
    error(
        directive,
        "FSIM-SV-SEM-007",
        "`timescale magnitudes must be 1, 10, or 100 and units must "
        "be fs, ps, ns, us, ms, or s");
    return;
  }
  if (*unit_magnitude
          > std::numeric_limits<std::uint64_t>::max() / *unit_factor
      || *precision_magnitude
          > std::numeric_limits<std::uint64_t>::max()
              / *precision_factor) {
    error(
        directive,
        "FSIM-SV-SEM-008",
        "`timescale value exceeds fsim's 64-bit time range");
    return;
  }
  const auto unit_fs = *unit_magnitude * *unit_factor;
  const auto precision_fs = *precision_magnitude * *precision_factor;
  if (precision_fs > unit_fs) {
    error(
        directive,
        "FSIM-SV-SEM-009",
        "`timescale precision cannot be coarser than its time unit");
    return;
  }
  current_time_unit_magnitude_ = *unit_magnitude;
  current_time_unit_ = unit_token.text;
  current_time_precision_ =
      std::to_string(*precision_magnitude) + precision_token.text;
}

void VerilogParser::note_implicit_net_reference(
    const Token& name, const bool call) {
  // `new` (a dynamic array or class constructor) and `$` (an unbounded
  // range end) are never nets.
  if (name.text == "new" || name.text.starts_with('$')) {
    return;
  }
  if (!current_procedural_names_.contains(name.text)
      && !current_function_arguments_.contains(name.text)) {
    for (std::size_t index = active_package_imports_.size(); index > 0U;
         --index) {
      const auto& import_item = active_package_imports_[index - 1U];
      const bool imported_member = !import_item.name.empty()
          ? import_item.name == name.text
          : package_member(import_item.package, name.text)
              != SystemVerilogPackageMember::none;
      if (!imported_member) {
        continue;
      }
      if (import_item.name.empty() && !parsing_package_.empty()) {
        package_wildcard_references_.insert(name.text);
      }
      if (import_item.name.empty()
          && index - 1U < unit_package_import_count_
          && !call) {
        wildcard_import_uses_.push_back(
            { name.text, name.span });
      }
      return;
    }
  }
  // A built-in type keyword reaches here only as a type argument
  // (`$typename(logic)`, `$bits(int)`); it is not a name reference.
  static constexpr std::array builtin_types {
      std::string_view { "logic" }, std::string_view { "bit" },
      std::string_view { "reg" }, std::string_view { "byte" },
      std::string_view { "shortint" }, std::string_view { "int" },
      std::string_view { "longint" }, std::string_view { "integer" },
      std::string_view { "time" }, std::string_view { "real" },
      std::string_view { "shortreal" }, std::string_view { "realtime" },
      std::string_view { "string" }, std::string_view { "chandle" },
  };
  if (language_ == Language::SystemVerilog2017
      && std::ranges::find(builtin_types, std::string_view { name.text })
          != builtin_types.end()) {
    return;
  }
  if (!current_procedural_names_.contains(name.text)
      && !current_generate_names_.contains(name.text)
      && !current_loop_names_.contains(name.text)) {
    implicit_net_references_.push_back(
        {name.text, current_default_nettype_, name.span,
         name.expansion_stack, implicit_net_context_});
  }
}

void VerilogParser::note_wildcard_import_type_reference(
    const Token& name) {
  for (std::size_t index = active_package_imports_.size(); index > 0U;
       --index) {
    const auto& import_item = active_package_imports_[index - 1U];
    if (!import_item.name.empty()
        || package_member(import_item.package, name.text)
            == SystemVerilogPackageMember::none) {
      continue;
    }
    if (!parsing_package_.empty()) {
      package_wildcard_references_.insert(name.text);
    }
    if (index - 1U < unit_package_import_count_) {
      wildcard_import_uses_.push_back(
          { name.text, name.span });
    }
    return;
  }
}

SystemVerilogPackageMember VerilogParser::package_member(
    const std::string_view package, const std::string_view member) const {
  return package_members_.find(package, member, package_member_lookup_);
}

bool VerilogParser::standard_class_name_visible(
    const std::string_view name) const {
  const auto* declaration = find_systemverilog_standard_package_declaration(
      standard_revision_, name);
  if (declaration == nullptr
      || declaration->kind != SystemVerilogStandardPackageMemberKind::class_type) {
    return false;
  }
  // A type of that name still makes the actual a type; the resolver binds
  // it to the design's type.
  const std::string key { name };
  return declared_names_.find(key)
          != SystemVerilogDeclaredNames::Kind::constant
      && !unit_port_names_.contains(key)
      && !unit_foreach_types_.contains(key)
      && !non_ansi_ports_.contains(key)
      && !current_generate_names_.contains(key)
      && !current_procedural_names_.contains(key)
      && !unit_container_names_.contains(key)
      && !unit_string_names_.contains(key)
      && imported_member(support::scoped_name(key))
          != SystemVerilogPackageMember::value;
}

std::string VerilogParser::named_class_identity(
    const support::ScopedName& written) const {
  if (written.empty()) return {};
  if (written.scoped()) {
    // `p::C`, `C::D`.
    const auto exact = support::spelled(written);
    if (declared_names_.knows_class(exact)) return exact;
    const auto owner = named_class_identity(written.qualifier());
    const auto nested = support::member_identity(owner, written.last());
    return !owner.empty() && declared_names_.knows_class(nested)
        ? nested : std::string{};
  }
  if (declared_names_.find(written.last())) {
    return declared_names_.class_identity(written.last());
  }
  for (std::size_t index = active_package_imports_.size(); index > 0U;
       --index) {
    const auto& import_item = active_package_imports_[index - 1U];
    if (!import_item.name.empty() && import_item.name != written.last()) {
      continue;
    }
    const auto identity
        = support::member_identity(import_item.package, written.last());
    if (declared_names_.knows_class(identity)) return identity;
  }
  return {};
}

void VerilogParser::declare_method_class_names(
    const support::ScopedName& method) {
  if (!method.scoped()) return;
  const auto owner = method.qualifier();
  declare_method_class_names(owner);
  declared_names_.inherit(named_class_identity(owner));
}

bool VerilogParser::names_constant(const support::ScopedName& written) const {
  if (written.empty()) return false;
  if (!written.scoped()) {
    if (const auto kind = declared_names_.find(written.last())) {
      return *kind == SystemVerilogDeclaredNames::Kind::constant;
    }
  } else if (const auto owner = named_class_identity(written.qualifier());
             !owner.empty()) {
    return declared_names_.find_in_class(owner, written.last())
        == SystemVerilogDeclaredNames::Kind::constant;
  }
  return imported_member(written) == SystemVerilogPackageMember::value;
}

bool VerilogParser::names_constant(const Expression& written) const {
  // A name selected with `.` names an object or a constant: a type has no
  // hierarchical name (IEEE 1800-2023 A.2.2.1, 23.6).
  const auto& components = written.name_components;
  return (components.size() > 1U && !components.back().scoped)
      || names_constant(expression_scope_path(written));
}

SystemVerilogPackageMember VerilogParser::imported_member(
    const support::ScopedName& written) const {
  if (written.empty()) return SystemVerilogPackageMember::none;
  if (written.scoped()) {
    // `p::t`: a member of package p; a longer name is no package member.
    return written.size() == 2U
        ? package_member(written.first(), written.last())
        : SystemVerilogPackageMember::none;
  }
  const auto& name = written.last();
  for (std::size_t index = active_package_imports_.size(); index > 0U;
       --index) {
    const auto& import_item = active_package_imports_[index - 1U];
    if (!import_item.name.empty() && import_item.name != name) {
      continue;
    }
    if (const auto kind = package_member(import_item.package, name);
        kind != SystemVerilogPackageMember::none) {
      return kind;
    }
  }
  return SystemVerilogPackageMember::none;
}

bool VerilogParser::imported_packed_type_at(const std::size_t cursor) const {
  if (!at(TokenKind::Identifier, cursor)) {
    return false;
  }
  const bool qualified = at(TokenKind::Scope, cursor + 1U)
      && at(TokenKind::Identifier, cursor + 2U);
  if (!at(TokenKind::LeftBracket, cursor + (qualified ? 3U : 1U))) {
    return false;
  }
  return imported_member(qualified
             ? support::ScopedName{{std::string{current(cursor).text},
                   std::string{current(cursor + 2U).text}}}
             : support::scoped_name(std::string{current(cursor).text}))
      == SystemVerilogPackageMember::type;
}

void VerilogParser::resolve_compilation_unit_references(
    const std::size_t first, const std::string& callable) {
  if (implicit_net_references_.size() <= first) {
    return;
  }
  std::unordered_set<std::string> known{callable};
  known.insert(known_class_names_.begin(), known_class_names_.end());
  known.insert(procedural_typedef_names_.begin(),
      procedural_typedef_names_.end());
  if (compilation_unit_package_) {
    const auto& outer = *compilation_unit_package_;
    for (const auto& item : outer.parameters) known.insert(item.name);
    for (const auto& item : outer.signals) known.insert(item.name);
    for (const auto& item : outer.variables) known.insert(item.name);
    for (const auto& item : outer.type_aliases) known.insert(item.name);
    for (const auto& item : outer.functions) known.insert(item.name);
    for (const auto& item : outer.tasks) known.insert(item.name);
    for (const auto& item : outer.systemverilog_classes) known.insert(item.name);
    for (const auto& item : outer.systemverilog_lets) known.insert(item.name);
    for (const auto& item : outer.systemverilog_dpi_declarations) {
      known.insert(item.systemverilog_name);
    }
  }
  std::unordered_set<std::string> reported;
  for (auto index = first; index < implicit_net_references_.size(); ++index) {
    const auto& reference = implicit_net_references_[index];
    if (reference.declares || known.contains(reference.name)
        || reference.name.find('.') != std::string::npos
        || !reported.insert(reference.name).second) {
      continue;
    }
    diagnostics_.push_back({
        DiagnosticSeverity::Error,
        "FSIM-SV-SEM-411",
        "identifier '" + reference.name + "' is not declared",
        reference.span,
        reference.expansion_stack});
  }
  implicit_net_references_.resize(first);
}

void VerilogParser::resolve_implicit_nets(DesignUnit& unit) {
  std::unordered_set<std::string> rejected_late_imports;
  for (const auto& use : wildcard_import_uses_) {
    if (!rejected_late_imports.insert(use.name).second) {
      continue;
    }
    const auto later_declaration = [&](const auto& declarations)
        -> const SourceSpan* {
      for (const auto& declaration : declarations) {
        if (declaration.name == use.name
            && declaration.span.source_name == use.use_span.source_name
            && declaration.span.begin.offset > use.use_span.begin.offset) {
          return &declaration.span;
        }
      }
      return nullptr;
    };
    const SourceSpan* conflict { };
    conflict = later_declaration(unit.parameters);
    if (conflict == nullptr) conflict = later_declaration(unit.ports);
    if (conflict == nullptr) conflict = later_declaration(unit.signals);
    if (conflict == nullptr) conflict = later_declaration(unit.variables);
    if (conflict == nullptr) conflict = later_declaration(unit.type_aliases);
    if (conflict == nullptr) {
      conflict = later_declaration(unit.functions);
    }
    if (conflict == nullptr) {
      conflict = later_declaration(unit.tasks);
    }
    if (conflict != nullptr) {
      diagnostics_.push_back({
          DiagnosticSeverity::Error,
          "FSIM-SV-SEM-421",
          "wildcard-imported identifier '" + use.name
              + "' became visible before a later local declaration",
          *conflict,
          {}});
    }
  }
  std::unordered_set<std::string> known;
  known.insert(
      declared_genvars_.begin(), declared_genvars_.end());
  // The module's own name names its instance as a scope, as in a system
  // task argument (IEEE 1800-2017 23.8).
  known.insert(unit.name);
  for (const auto& parameter : unit.parameters) {
    known.insert(parameter.name);
  }
  for (const auto& port : unit.ports) {
    known.insert(port.name);
  }
  for (const auto& signal : unit.signals) {
    known.insert(signal.name);
  }
  for (const auto& variable : unit.variables) {
    known.insert(variable.name);
  }
  for (const auto& instance : unit.instances) {
    known.insert(instance.name);
  }
  for (const auto& block : unit.systemverilog_clocking_blocks) {
    known.insert(block.name);
  }
  // A concurrent assertion's label names it in the module scope: an
  // assertion control task's list item (`$assertoff(0, a1)`, IEEE 1800-2023
  // 20.11) names the assertion, not an implicit net (6.10).
  for (const auto& assertion : unit.systemverilog_concurrent_assertions) {
    if (!assertion.label.empty()) {
      known.insert(assertion.label);
    }
  }
  // A type or callable name used as an operand (`$bits(word_t)`) is not
  // an implicit net (IEEE 1800-2017 6.10).
  for (const auto& alias : unit.type_aliases) {
    known.insert(alias.name);
  }
  for (const auto& function : unit.functions) {
    known.insert(function.name);
  }
  for (const auto& task : unit.tasks) {
    known.insert(task.name);
  }
  for (const auto& declaration : unit.systemverilog_dpi_declarations) {
    known.insert(declaration.systemverilog_name);
  }
  for (const auto& modport : unit.systemverilog_modports) {
    known.insert(modport.name);
  }
  for (const auto& covergroup : unit.systemverilog_covergroups) {
    known.insert(covergroup.name);
  }
  // A generate block name is declared in the enclosing module scope (IEEE
  // 1800-2023 27.6): a scope-task argument such as `$dumpvars(0, g)` names
  // it and must not declare an implicit net beside it. A branch without a
  // label of its own passes its nested regions' labels up to that scope.
  std::unordered_set<std::string> generate_labels;
  const std::function<void(const GenerateRegion&)> remember_generate_labels
      = [&](const GenerateRegion& region) {
          const auto remember_branch = [&](const std::string& label,
                                           const std::size_t implicit_ordinal,
                                           const GenerateBody& body) {
            if (!label.empty()) {
              generate_labels.insert(label);
            } else if (implicit_ordinal == 0U) {
              for (const auto& nested : body.generate_regions) {
                remember_generate_labels(nested);
              }
            }
          };
          remember_branch(
              region.then_scope, region.then_implicit_scope_ordinal,
              region.then_body);
          remember_branch(
              region.else_scope, region.else_implicit_scope_ordinal,
              region.else_body);
          for (const auto& alternative : region.alternatives) {
            remember_branch(
                alternative.scope, alternative.implicit_scope_ordinal,
                alternative.body);
          }
        };
  for (const auto& region : unit.generate_regions) {
    remember_generate_labels(region);
  }
  for (const auto& declared : unit.systemverilog_classes) {
    known.insert(declared.name);
  }
  for (const auto& block : unit.verilog_specify_blocks) {
    for (const auto& specparam : block.specparams) {
      known.insert(specparam.name);
    }
  }
  for (const auto& let : unit.systemverilog_lets) {
    known.insert(let.name);
    // A let formal is referenced only within its let body.
    for (const auto& port : let.ports) {
      known.insert(port.name);
    }
  }
  known.insert(known_class_names_.begin(), known_class_names_.end());
  known.insert(procedural_typedef_names_.begin(),
      procedural_typedef_names_.end());
  // Compilation-unit declarations are visible in every module.
  if (compilation_unit_package_) {
    const auto& outer = *compilation_unit_package_;
    for (const auto& item : outer.parameters) known.insert(item.name);
    for (const auto& item : outer.signals) known.insert(item.name);
    for (const auto& item : outer.variables) known.insert(item.name);
    for (const auto& item : outer.type_aliases) known.insert(item.name);
    for (const auto& item : outer.functions) known.insert(item.name);
    for (const auto& item : outer.tasks) known.insert(item.name);
    for (const auto& item : outer.systemverilog_classes) {
      known.insert(item.name);
    }
    for (const auto& item : outer.systemverilog_dpi_declarations) {
      known.insert(item.systemverilog_name);
    }
  }
  // The innermost enclosing unit of a nested unit that declares a name.
  const auto enclosing_declaration = [&](const std::string& name)
      -> std::optional<std::string> {
    for (auto parent = nested_unit_parents_.find(unit.name);
         parent != nested_unit_parents_.end();
         parent = nested_unit_parents_.find(parent->second)) {
      const auto names = nested_parent_known_names_.find(parent->second);
      if (names != nested_parent_known_names_.end()
          && names->second.contains(name)) {
        return parent->second;
      }
    }
    return std::nullopt;
  };
  std::unordered_set<std::string> rejected;
  // Implicitly declared nets first: a use elsewhere may precede the
  // connection that declares the net.
  std::stable_partition(implicit_net_references_.begin(),
      implicit_net_references_.end(),
      [](const ImplicitNetReference& reference) { return reference.declares; });
  for (const auto& reference : implicit_net_references_) {
    const auto member_separator = reference.name.find('.');
    if (member_separator != std::string::npos
        && known.contains(reference.name.substr(0, member_separator))) {
      continue;
    }
    if (known.contains(reference.name)
        || rejected.contains(reference.name)) {
      continue;
    }
    // Only a scope-name context (`declares`) may name a generate block; a
    // value operand still reports it undeclared below.
    if (reference.declares && generate_labels.contains(reference.name)) {
      continue;
    }
    if (const auto ancestor = enclosing_declaration(
            reference.name.substr(0, member_separator))) {
      nested_upward_references_.push_back({ reference.span,
          reference.name.substr(0, member_separator), *ancestor });
      continue;
    }
    if (container_iterator_names_.contains(reference.name)) {
      diagnostics_.push_back({
          DiagnosticSeverity::Error,
          "FSIM-SV-SEM-090",
          "container iterator '" + reference.name
              + "' is visible only inside its with-clause expression",
          reference.span,
          reference.expansion_stack});
      rejected.insert(reference.name);
      continue;
    }
    if (!reference.declares) {
      diagnostics_.push_back({
          DiagnosticSeverity::Error,
          "FSIM-SV-SEM-411",
          "identifier '" + reference.name + "' is not declared",
          reference.span,
          reference.expansion_stack});
      rejected.insert(reference.name);
      continue;
    }
    if (reference.net_type == "none") {
      diagnostics_.push_back({
          DiagnosticSeverity::Error,
          "FSIM-SV-SEM-015",
          "implicit net '" + reference.name
              + "' is forbidden by `default_nettype none",
          reference.span,
          reference.expansion_stack});
      rejected.insert(reference.name);
      continue;
    }
    // The `default_nettype keyword names the implicit net's type (22.8).
    Type type = systemverilog_net_type(
        support::systemverilog_net_kind_keyword(reference.net_type));
    unit.signals.push_back({
        reference.name,
        std::move(type),
        PortDirection::Unknown,
        false,
        reference.span});
    unit.implicit_nets.push_back(reference.name);
    known.insert(reference.name);
  }
  // A unit enclosing nested units lends them its declarations (23.4).
  if (std::ranges::any_of(nested_unit_parents_,
          [&](const auto& entry) { return entry.second == unit.name; })) {
    nested_parent_known_names_[unit.name] = std::move(known);
  }
}

DesignUnit VerilogParser::parse_scoped_unit(
    const Token start, const UnitKind kind)
{
    const auto body = position();
    const auto diagnostic_count = diagnostics_.size();
    nested_upward_references_.clear();
    auto unit = parse_module(start, kind);
    if (nested_upward_references_.empty()) {
        return unit;
    }
    // A nested unit sees the declarations of the units enclosing it (IEEE
    // 1800-2017 23.4); each such name becomes an upward name through the
    // enclosing unit's definition name (23.8), and the unit is read again.
    const auto references = std::move(nested_upward_references_);
    nested_upward_references_.clear();
    for (auto index = position(); index-- > body;) {
        const auto& token = tokens_[index];
        if (token.kind != TokenKind::Identifier
            || (index > 0U && tokens_[index - 1U].kind == TokenKind::Dot)) {
            continue;
        }
        const auto reference = std::ranges::find_if(references,
            [&](const NestedUpwardReference& candidate) {
                return candidate.name == token.text
                    && candidate.span.begin.offset == token.span.begin.offset
                    && candidate.span.source_name == token.span.source_name;
            });
        if (reference == references.end()) {
            continue;
        }
        auto ancestor = token;
        ancestor.text = reference->ancestor;
        auto dot = token;
        dot.kind = TokenKind::Dot;
        dot.text = ".";
        const std::array prefix { std::move(ancestor), std::move(dot) };
        tokens_.insert(tokens_.begin() + static_cast<std::ptrdiff_t>(index),
            prefix.begin(), prefix.end());
    }
    diagnostics_.erase(
        diagnostics_.begin() + static_cast<std::ptrdiff_t>(diagnostic_count),
        diagnostics_.end());
    rewind(body);
    return parse_module(start, kind);
}

void VerilogParser::hoist_nested_units()
{
    if (language_ != Language::SystemVerilog2017) {
        return;
    }
    const auto word = [&](const std::size_t index, const std::string_view text) {
        return index < tokens_.size()
            && tokens_[index].kind == TokenKind::Identifier
            && tokens_[index].text == text;
    };
    // A unit declaration is an item: it follows `;`, an `end...` keyword or
    // an end label.
    const auto opens_unit = [&](const std::size_t index) {
        if (index == 0U
            || !(word(index, "module") || word(index, "macromodule")
                || word(index, "program") || word(index, "interface"))
            || (word(index, "interface") && word(index + 1U, "class"))) {
            return false;
        }
        const auto& prior = tokens_[index - 1U];
        return prior.kind == TokenKind::Semicolon
            || (prior.kind == TokenKind::Identifier
                && prior.text.starts_with("end"))
            || (index >= 3U && tokens_[index - 2U].kind == TokenKind::Colon
                && tokens_[index - 3U].text.starts_with("end"));
    };
    const auto closes_unit = [&](const std::size_t index) {
        return word(index, "endmodule") || word(index, "endprogram")
            || word(index, "endinterface");
    };
    // The position after the end (and end label) of a unit whose body
    // starts at `from`.
    const auto unit_end = [&](const std::size_t from)
        -> std::optional<std::size_t> {
        std::size_t depth { 1U };
        for (auto index = from; index < tokens_.size(); ++index) {
            if (opens_unit(index)) {
                ++depth;
            } else if (closes_unit(index) && --depth == 0U) {
                auto after = index + 1U;
                if (after + 1U < tokens_.size()
                    && tokens_[after].kind == TokenKind::Colon
                    && tokens_[after + 1U].kind == TokenKind::Identifier) {
                    after += 2U;
                }
                return after;
            }
        }
        return std::nullopt;
    };
    auto name_at = index_;
    if (word(name_at, "automatic") || word(name_at, "static")) {
        ++name_at;
    }
    if (name_at >= tokens_.size()
        || tokens_[name_at].kind != TokenKind::Identifier) {
        return;
    }
    const auto parent = tokens_[name_at].text;
    for (auto cursor = name_at + 1U; cursor < tokens_.size(); ++cursor) {
        if (closes_unit(cursor)) {
            return;
        }
        if (!opens_unit(cursor)) {
            continue;
        }
        const auto nested_end = unit_end(cursor + 1U);
        if (!nested_end) {
            return;
        }
        std::vector<Token> nested(
            tokens_.begin() + static_cast<std::ptrdiff_t>(cursor),
            tokens_.begin() + static_cast<std::ptrdiff_t>(*nested_end));
        std::size_t nested_name { 1U };
        if (nested.size() > 1U
            && (nested[1].text == "automatic" || nested[1].text == "static")) {
            nested_name = 2U;
        }
        if (nested_name >= nested.size()
            || nested[nested_name].kind != TokenKind::Identifier) {
            return;
        }
        const auto original = nested[nested_name].text;
        const auto hoisted = parent + "$" + original;
        const auto name_token = nested[nested_name];
        nested[nested_name].text = hoisted;
        if (nested.size() >= 2U
            && nested[nested.size() - 2U].kind == TokenKind::Colon
            && nested.back().text == original) {
            nested.back().text = hoisted;
        }
        // The header: a parameter port list, then a port list, then `;`.
        auto header = nested_name + 1U;
        const auto skip_parenthesized = [&](std::size_t open) {
            std::size_t depth { };
            for (; open < nested.size(); ++open) {
                if (nested[open].kind == TokenKind::LeftParen) {
                    ++depth;
                } else if (nested[open].kind == TokenKind::RightParen
                    && --depth == 0U) {
                    return open + 1U;
                }
            }
            return open;
        };
        if (header < nested.size() && nested[header].kind == TokenKind::Hash) {
            header = skip_parenthesized(header + 1U);
        }
        const bool portless = header >= nested.size()
            || nested[header].kind != TokenKind::LeftParen
            || (header + 1U < nested.size()
                && nested[header + 1U].kind == TokenKind::RightParen);
        if (header < nested.size()
            && nested[header].kind == TokenKind::LeftParen) {
            header = skip_parenthesized(header);
        }
        while (header < nested.size()
            && nested[header].kind != TokenKind::Semicolon) {
            ++header;
        }
        // Without its own time declarations a nested unit has its enclosing
        // unit's (IEEE 1800-2017 3.14.2.3).
        const bool own_time = std::ranges::any_of(nested,
            [](const Token& token) {
                return token.kind == TokenKind::Identifier
                    && (token.text == "timeunit"
                        || token.text == "timeprecision");
            });
        if (!own_time && header < nested.size()) {
            std::vector<Token> inherited;
            for (auto index = name_at + 1U; index < cursor; ++index) {
                if (!(word(index, "timeunit") || word(index, "timeprecision"))
                    || tokens_[index - 1U].kind != TokenKind::Semicolon) {
                    continue;
                }
                for (; index < cursor; ++index) {
                    inherited.push_back(tokens_[index]);
                    if (tokens_[index].kind == TokenKind::Semicolon) {
                        break;
                    }
                }
            }
            nested.insert(
                nested.begin() + static_cast<std::ptrdiff_t>(header + 1U),
                inherited.begin(), inherited.end());
        }
        tokens_.erase(tokens_.begin() + static_cast<std::ptrdiff_t>(cursor),
            tokens_.begin() + static_cast<std::ptrdiff_t>(*nested_end));
        const auto parent_end = unit_end(name_at + 1U);
        if (!parent_end) {
            return;
        }
        // Instances of the nested unit in its enclosing unit name the
        // hoisted unit; one without ports and without instances is
        // instantiated once under its own name (23.4).
        bool instantiated = false;
        for (auto index = name_at + 1U; index < *parent_end; ++index) {
            if (tokens_[index].kind == TokenKind::Identifier
                && tokens_[index].text == original
                && tokens_[index - 1U].kind != TokenKind::Dot
                && index + 1U < tokens_.size()
                && (tokens_[index + 1U].kind == TokenKind::Identifier
                    || tokens_[index + 1U].kind == TokenKind::Hash)) {
                tokens_[index].text = hoisted;
                tokens_[index].symbol = support::systemverilog_symbol(hoisted);
                instantiated = true;
            }
        }
        std::vector<Token> implicit;
        if (portless && !instantiated) {
            auto make = [&](const TokenKind token_kind, std::string text) {
                auto token = name_token;
                token.kind = token_kind;
                token.text = std::move(text);
                token.symbol = token_kind == TokenKind::Identifier
                    ? support::systemverilog_symbol(token.text)
                    : support::SymbolId { };
                return token;
            };
            implicit = { make(TokenKind::Identifier, hoisted),
                make(TokenKind::Identifier, original),
                make(TokenKind::LeftParen, "("),
                make(TokenKind::RightParen, ")"),
                make(TokenKind::Semicolon, ";") };
        }
        tokens_.insert(
            tokens_.begin() + static_cast<std::ptrdiff_t>(*parent_end),
            nested.begin(), nested.end());
        tokens_.insert(tokens_.begin() + static_cast<std::ptrdiff_t>(cursor),
            implicit.begin(), implicit.end());
        nested_unit_parents_[hoisted] = parent;
        // Resume at the item after the implicit instance.
        cursor += implicit.size();
        --cursor;
    }
}

DesignUnit VerilogParser::parse_module(
    const Token& start,
    const UnitKind kind,
    const bool extern_declaration)
{
    if (!extern_declaration) {
        hoist_nested_units();
    }
    non_ansi_ports_.clear();
    non_ansi_port_selections_.clear();
    non_ansi_port_expressions_.clear();
    const SystemVerilogDeclaredNames::Scope unit_names { declared_names_ };
    explicit_port_types_.clear();
    body_port_declarations_.clear();
    unit_container_names_.clear();
    unit_string_names_.clear();
    unit_port_names_.clear();
    unit_foreach_types_.clear();
    generate_dpi_declarations_.clear();
    generate_block_dpi_exports_.clear();
    port_type_refinements_.clear();
    implicit_net_references_.clear();
    wildcard_import_uses_.clear();
    unit_package_import_count_ = 0U;
    container_iterator_names_.clear();
    current_procedural_names_.clear();
    current_procedural_types_.clear();
    current_generate_names_.clear();
    current_loop_names_.clear();
    declared_genvars_.clear();
    external_genvar_uses_.clear();
    next_implicit_generate_scope_ = 1;
    // A module without its own timeunit takes the last `timescale, else
    // the compilation-unit timeunit (IEEE 1800-2017 3.14.2.3).
    module_time_unit_magnitude_ = current_time_unit_.empty()
        ? compilation_time_unit_magnitude_
        : current_time_unit_magnitude_;
    module_time_unit_ = current_time_unit_.empty()
        ? compilation_time_unit_
        : current_time_unit_;
    module_time_precision_ = current_time_precision_.empty()
        ? compilation_time_precision_
        : current_time_precision_;
    module_time_unit_declared_ = false;
    module_time_precision_declared_ = false;
    module_has_non_time_item_ = false;
    DesignUnit unit;
    unit.systemverilog_assertion_declarations
        = compilation_unit_checkers_;
    // A checker may be instantiated before its declaration (IEEE
    // 1800-2017 17.3): note every checker the body declares and every
    // checker declared later in the compilation unit, outside other
    // modules, interfaces and programs.
    unit_checker_names_.clear();
    bool past_body = false;
    bool in_other_unit = false;
    for (auto index = index_; index + 1U < tokens_.size(); ++index) {
        const auto& token = tokens_[index];
        if (token.kind != TokenKind::Identifier) {
            continue;
        }
        if (token.text == "endmodule" || token.text == "endinterface"
            || token.text == "endprogram") {
            past_body = true;
            in_other_unit = false;
            continue;
        }
        if (past_body
            && (token.text == "module" || token.text == "macromodule"
                || token.text == "interface" || token.text == "program")) {
            in_other_unit = true;
            continue;
        }
        if (!in_other_unit && token.text == "checker"
            && tokens_[index + 1U].kind == TokenKind::Identifier) {
            unit_checker_names_.insert(tokens_[index + 1U].text);
        }
    }
    if (pending_systemverilog_fsm_pragma_target_position_
            && *pending_systemverilog_fsm_pragma_target_position_ + 1U
                == position()) {
        unit.systemverilog_fsm_pragmas
            = std::move(pending_systemverilog_fsm_pragmas_);
    }
    pending_systemverilog_fsm_pragmas_.clear();
    pending_systemverilog_fsm_pragma_target_position_.reset();
    unit.kind = kind;
    unit.unconnected_drive = current_unconnected_drive_;
    const bool interface_unit = kind == UnitKind::SystemVerilogInterface;
    const bool program_unit = kind == UnitKind::SystemVerilogProgram;
    const auto unit_kind = interface_unit
        ? std::string_view { "interface" }
        : program_unit ? std::string_view { "program" }
                       : std::string_view { "module" };
    unit.language = language_;
    unit.standard_revision = standard_revision_;
    unit.verilog_compatibility_profile = compatibility_profile_;
    unit.systemverilog_imports = compilation_unit_imports_;
    active_package_imports_ = unit.systemverilog_imports;
    unit_package_import_count_ = active_package_imports_.size();
    unit.default_nettype = current_default_nettype_;
    unit.default_net_kind
        = support::systemverilog_net_kind_keyword(current_default_nettype_);
    unit.default_decay_time = current_default_decay_time_;
    unit.is_cell = current_cell_define_;
    unit.systemverilog_extern = extern_declaration;
    if (language_ == Language::SystemVerilog2017) {
        unit.systemverilog_scheduling_declaration
            = SystemVerilogDesignSchedulingDeclaration {
                program_unit
                    ? SystemVerilogProcessRegion::Reactive
                    : SystemVerilogProcessRegion::Active,
                extern_declaration,
                start.span
            };
    }
    update_unit_time(unit);
    unit_default_automatic_ = false;
    if (keyword("automatic") || keyword("static")
        || (at(TokenKind::Identifier)
            && (current().text == "automatic"
                || current().text == "static"))) {
        const auto lifetime = advance();
        (void)require_standard(
            std::string(unit_kind) + " lifetime '" + lifetime.text + "'",
            StandardRevision::SystemVerilog2005,
            lifetime);
        unit_default_automatic_ = lifetime.text == "automatic";
    }
    const auto name = expect_identifier(
        std::string { unit_kind } + " name");
    unit.name = name.text;

    bool has_header_import = false;
    while (match_keyword("import")) {
        has_header_import = true;
        module_has_non_time_item_ = true;
        (void)require_standard(
            "a package import in a design-unit header",
            StandardRevision::SystemVerilog2005,
            previous(),
            "FSIM-SV-PARSE-348");
        parse_import_clause(
            unit.systemverilog_imports, previous());
        active_package_imports_ = unit.systemverilog_imports;
        unit_package_import_count_ = active_package_imports_.size();
    }

    const bool has_parameter_port_list = match(TokenKind::Hash);
    if (has_parameter_port_list) {
        const auto hash = previous();
        (void)require_standard(
            "a module parameter port list",
            StandardRevision::Verilog2001,
            hash);
        parse_parameter_port_list(unit, hash);
    }
    const bool body_parameters_are_local = has_parameter_port_list
        && kind == UnitKind::VerilogModule
        && (language_ == Language::SystemVerilog2017
            || !unit.parameters.empty());

    const bool has_port_list = match(TokenKind::LeftParen);
    if (has_port_list) {
        parse_module_ports(unit);
        expect(TokenKind::RightParen, "')' after module ports",
            "FSIM-SV-PARSE-002");
    }
    if (has_header_import
        && !has_parameter_port_list
        && !has_port_list) {
        error(
            name,
            "FSIM-SV-PARSE-385",
            "a design-unit header package import must be followed by "
            "a parameter-port list or port list");
    }
    expect(TokenKind::Semicolon,
        "';' after " + std::string { unit_kind } + " header",
        "FSIM-SV-PARSE-003");

    if (extern_declaration) {
        unit.span = span_from(start, previous());
        unit_default_automatic_ = false;
        return unit;
    }

    const auto previous_program_generate_context
        = program_generate_context_;
    program_generate_context_ = program_unit;

    const auto terminator = interface_unit
        ? std::string_view { "endinterface" }
        : program_unit ? std::string_view { "endprogram" }
                       : std::string_view { "endmodule" };
    while (!at_end() && !keyword(terminator)) {
        const auto before = position();
        if (verilog_attribute_instance_start()) {
            parse_verilog_attribute_instances();
        } else if (time_declaration_start()) {
            const auto declaration = advance();
            parse_time_declaration(&unit, declaration);
        } else if (match_keyword("parameter")) {
            module_has_non_time_item_ = true;
            parse_parameter_group(
                unit,
                body_parameters_are_local,
                false,
                previous());
        } else if (match_keyword("localparam")) {
            module_has_non_time_item_ = true;
            parse_parameter_group(unit, true, false, previous());
        } else if (match_keyword("defparam")) {
            module_has_non_time_item_ = true;
            parse_defparam_declaration(
                unit.verilog_defparams, previous());
        } else if (match_keyword("bind")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a bind directive", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            // A bind instance's actuals resolve in the target scope (IEEE
            // 1800-2017 23.11), not this unit.
            const ImplicitNetDiscard target_scope { implicit_net_references_,
                implicit_net_references_.size(), true };
            unit.systemverilog_binds.push_back(
                parse_systemverilog_bind(previous()));
        } else if (dpi_declaration_start("import")) {
            module_has_non_time_item_ = true;
            const auto declaration = advance();
            parse_dpi_declaration(
                unit.systemverilog_dpi_declarations,
                declaration,
                SystemVerilogDpiDirection::Import,
                SystemVerilogDpiOwnerKind::DesignUnit,
                unit.name);
        } else if (dpi_declaration_start("export")) {
            module_has_non_time_item_ = true;
            const auto declaration = advance();
            parse_dpi_declaration(
                unit.systemverilog_dpi_declarations,
                declaration,
                SystemVerilogDpiDirection::Export,
                SystemVerilogDpiOwnerKind::DesignUnit,
                unit.name);
        } else if (match_keyword("import")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a package import", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            parse_import_clause(
                unit.systemverilog_imports, previous());
            active_package_imports_ = unit.systemverilog_imports;
            unit_package_import_count_ = active_package_imports_.size();
        } else if (match_keyword("nettype")) {
            module_has_non_time_item_ = true;
            parse_nettype(unit, previous());
        } else if (match_keyword("alias")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "an alias statement", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            parse_alias_statement(unit, previous());
        } else if (match_keyword("let")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a let declaration", StandardRevision::SystemVerilog2009,
                previous(), "FSIM-SV-PARSE-348");
            parse_let_declaration(unit, previous());
        } else if (match_keyword("typedef")) {
            module_has_non_time_item_ = true;
            const auto declaration = previous();
            (void)require_standard(
                "a typedef declaration", StandardRevision::SystemVerilog2005,
                declaration, "FSIM-SV-PARSE-348");
            if (keyword("class")) {
                add_class_declaration(
                    unit.systemverilog_classes,
                    parse_class_forward_declaration(declaration, support::scoped_name(unit.name)),
                    declaration);
            } else {
                parse_typedef(unit, declaration);
            }
        } else if (match_keyword("virtual")) {
            module_has_non_time_item_ = true;
            const auto qualifier = previous();
            if (match_keyword("class")) {
                add_class_declaration(
                    unit.systemverilog_classes,
                    parse_class(previous(), support::scoped_name(unit.name), true),
                    qualifier);
            } else {
                parse_virtual_interface_declaration(
                    unit, qualifier);
            }
        } else if (match_keyword("interface")) {
            module_has_non_time_item_ = true;
            const auto qualifier = previous();
            if (match_keyword("class")) {
                (void)require_standard(
                    "an interface class",
                    StandardRevision::SystemVerilog2012,
                    previous(),
                    "FSIM-SV-PARSE-348");
                add_class_declaration(
                    unit.systemverilog_classes,
                    parse_class(previous(), support::scoped_name(unit.name), false, true),
                    qualifier);
            } else {
                error(
                    qualifier,
                    "FSIM-SV-PARSE-255",
                    "a nested interface declaration must be an interface class");
                skip_to_semicolon();
            }
        } else if (match_keyword("class")) {
            module_has_non_time_item_ = true;
            const auto declaration = previous();
            (void)require_standard(
                "a class declaration", StandardRevision::SystemVerilog2005,
                declaration, "FSIM-SV-PARSE-348");
            add_class_declaration(
                unit.systemverilog_classes,
                parse_class(declaration, support::scoped_name(unit.name)),
                declaration);
        } else if (match_keyword("modport")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a modport declaration", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            if (!interface_unit) {
                error(
                    previous(),
                    "FSIM-SV-SEM-115",
                    "a modport declaration is only valid inside an interface");
                skip_to_semicolon();
            } else {
                parse_modport(unit, previous());
            }
        } else if (language_ == Language::SystemVerilog2017
            && keyword("constraint") && at(TokenKind::Identifier, 1)
            && at(TokenKind::Scope, 2)) {
            // An out-of-block constraint of a class declared in this
            // module (IEEE 1800-2017 18.5.1).
            module_has_non_time_item_ = true;
            const auto constraint_start = advance();
            const auto owner = advance();
            advance();
            // The constraint's names are members of the class.
            const ImplicitNetDiscard member_scope { implicit_net_references_,
                implicit_net_references_.size(), true };
            auto definition = parse_class_constraint(
                constraint_start, support::scoped_name(owner.text),
                SystemVerilogClassVisibility::Public, false, false, false);
            out_of_block_constraints_.emplace_back(
                owner.text, std::move(definition));
        } else if (language_ == Language::SystemVerilog2017
            && at(TokenKind::Identifier) && current().text == "global"
            && keyword("clocking", 1)) {
            module_has_non_time_item_ = true;
            advance();
            const auto clocking_start = advance();
            parse_clocking_block(unit, clocking_start, true);
        } else if (match_keyword("clocking")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a clocking block", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            parse_clocking_block(unit, previous());
        } else if (match_keyword("default")) {
            module_has_non_time_item_ = true;
            const auto default_start = previous();
            if (at(TokenKind::Identifier) && current().text == "disable") {
                parse_default_disable(
                    unit.systemverilog_default_disable_tokens, default_start);
                {
                    const auto saved = diagnostics_.size();
                    unit.systemverilog_default_disable_condition
                        = assertion_expression(
                            unit.systemverilog_default_disable_tokens);
                    diagnostics_.resize(saved);
                }
            } else if (!match_keyword("clocking")) {
                error(
                    default_start,
                    "FSIM-SV-SEM-187",
                    "a design-unit default declaration must select a clocking block");
                skip_to_semicolon();
            } else {
                parse_default_clocking(unit, default_start);
            }
        } else if (
            at(TokenKind::Identifier)
            && current().text == "covergroup") {
            module_has_non_time_item_ = true;
            const auto declaration_start = advance();
            (void)require_standard(
                "a covergroup declaration",
                StandardRevision::SystemVerilog2005,
                declaration_start, "FSIM-SV-PARSE-348");
            add_covergroup_declaration(
                unit.systemverilog_covergroups,
                parse_covergroup_declaration(
                    declaration_start,
                    SystemVerilogCovergroupOwnerKind::DesignUnit,
                    &unit),
                declaration_start);
        } else if (
            at(TokenKind::Identifier)
            && contains_word(
                { "sequence", "property", "checker" },
                current().text)) {
            module_has_non_time_item_ = true;
            const auto declaration_start = advance();
            (void)require_standard(
                "an assertion declaration '" + declaration_start.text + "'",
                declaration_start.text == "checker"
                    ? StandardRevision::SystemVerilog2009
                    : StandardRevision::SystemVerilog2005,
                declaration_start,
                "FSIM-SV-PARSE-348");
            const auto assertion_kind = declaration_start.text == "sequence"
                ? SystemVerilogAssertionDeclarationKind::Sequence
                : declaration_start.text == "property"
                ? SystemVerilogAssertionDeclarationKind::Property
                : SystemVerilogAssertionDeclarationKind::Checker;
            auto declaration = parse_assertion_declaration(declaration_start, assertion_kind);
            const auto existing = std::ranges::find_if(
                unit.systemverilog_assertion_declarations,
                [&](const SystemVerilogAssertionDeclaration& entry) {
                    return !declaration.name.empty()
                        && entry.name == declaration.name;
                });
            // A declaration of the design element hides one of the
            // compilation unit with its name (3.12.1, 3.13).
            const auto compilation_unit_copy
                = existing != unit.systemverilog_assertion_declarations.end()
                && std::ranges::any_of(compilation_unit_checkers_,
                    [&](const SystemVerilogAssertionDeclaration& outer) {
                        return outer.kind == existing->kind
                            && outer.name == existing->name
                            && outer.name_span == existing->name_span;
                    });
            if (compilation_unit_copy) {
                *existing = std::move(declaration);
            } else if (existing
                != unit.systemverilog_assertion_declarations.end()) {
                error(
                    declaration_start,
                    "FSIM-SV-SEM-192",
                    "duplicate assertion declaration '" + declaration.name + "'");
            } else {
                unit.systemverilog_assertion_declarations.push_back(
                    std::move(declaration));
            }
        } else if (
            (at(TokenKind::Identifier)
                && contains_word(
                    { "assert", "assume", "cover", "restrict" },
                    current().text))
            || (at(TokenKind::Identifier)
                && at(TokenKind::Colon, 1)
                && at(TokenKind::Identifier, 2)
                && contains_word(
                    { "assert", "assume", "cover", "restrict" },
                    current(2).text))) {
            module_has_non_time_item_ = true;
            const auto directive_offset = at(TokenKind::Colon, 1) ? 3U : 1U;
            if (language_ == Language::SystemVerilog2017
                && (keyword("final", directive_offset)
                    || (at(TokenKind::Hash, directive_offset)
                        && at(TokenKind::Number, directive_offset + 1U)
                        && current(directive_offset + 1U).text == "0"))) {
                // A deferred immediate assertion as a module item behaves
                // as one in an always_comb procedure (IEEE 1800-2017
                // 16.4.3).
                auto procedure = current();
                procedure.text = "always_comb";
                tokens_.insert(
                    tokens_.begin() + static_cast<std::ptrdiff_t>(index_),
                    std::move(procedure));
                continue;
            }
            std::optional<Token> label;
            if (at(TokenKind::Colon, 1)) {
                label = advance();
                advance();
            }
            const auto directive = advance();
            (void)require_standard(
                "a concurrent assertion",
                StandardRevision::SystemVerilog2005,
                directive,
                "FSIM-SV-PARSE-348");
            const auto assertion_kind = directive.text == "assert"
                ? SystemVerilogConcurrentAssertionKind::Assert
                : directive.text == "assume"
                ? SystemVerilogConcurrentAssertionKind::Assume
                : directive.text == "cover"
                ? SystemVerilogConcurrentAssertionKind::Cover
                : SystemVerilogConcurrentAssertionKind::Restrict;
            auto parsed_assertion = parse_concurrent_assertion(
                directive, assertion_kind, std::move(label));
            declare_inline_property(
                parsed_assertion, unit.systemverilog_assertion_declarations);
            unit.systemverilog_concurrent_assertions.push_back(
                std::move(parsed_assertion));
        } else if (match_keyword("function")
            && compilation_unit_class_method_definition_start()) {
            // An out-of-block definition of a class declared in this unit
            // (IEEE 1800-2017 8.24).
            module_has_non_time_item_ = true;
            unit.systemverilog_class_method_definitions.push_back(
                parse_class_out_of_block_method(
                    previous(), SystemVerilogClassMethodKind::Function));
        } else if (language_ == Language::SystemVerilog2017
            && unit_kind == "interface" && keyword("extern")
            && (keyword("function", 1) || keyword("task", 1)
                || (keyword("forkjoin", 1) && keyword("task", 2)))) {
            // An interface subroutine prototype whose body a module
            // connected through an exporting modport defines (IEEE
            // 1800-2017 25.7.3). `extern forkjoin task` lets several
            // modules export the task; a call runs every body as the
            // branches of a fork...join.
            module_has_non_time_item_ = true;
            advance();
            const bool forkjoin = match_keyword("forkjoin");
            const auto keyword_token = advance();
            if (keyword_token.text == "function") {
                auto function = parse_function(keyword_token, true);
                function.extern_prototype = true;
                declare_member_enumerations(unit);
                declare_interface_prototype(unit, start, std::move(function));
            } else {
                auto task = parse_task(keyword_token, true);
                task.extern_prototype = true;
                task.extern_forkjoin = forkjoin;
                declare_interface_prototype(unit, start, std::move(task));
            }
        } else if (previous().text == "function" || match_keyword("function")) {
            module_has_non_time_item_ = true;
            auto function = parse_function(previous());
            declare_member_enumerations(unit);
            if (replace_modport_prototype(unit, function)) {
                continue;
            }
            const bool duplicate = std::ranges::any_of(
                                       unit.functions,
                                       [&](const FunctionDeclaration& existing) {
                                           return existing.name == function.name;
                                       })
                || std::ranges::any_of(
                    unit.tasks,
                    [&](const TaskDeclaration& existing) {
                        return existing.name == function.name;
                    });
            if (duplicate) {
                error(
                    start,
                    "FSIM-SV-SEM-066",
                    "duplicate module function '" + function.name + "'");
            } else {
                unit.functions.push_back(std::move(function));
            }
        } else if (match_keyword("task")
            && compilation_unit_class_method_definition_start()) {
            module_has_non_time_item_ = true;
            unit.systemverilog_class_method_definitions.push_back(
                parse_class_out_of_block_method(
                    previous(), SystemVerilogClassMethodKind::Task));
        } else if (previous().text == "task" || match_keyword("task")) {
            module_has_non_time_item_ = true;
            auto task = parse_task(previous());
            if (replace_modport_prototype(unit, task)) {
                continue;
            }
            const bool duplicate = std::ranges::any_of(
                                       unit.tasks,
                                       [&](const TaskDeclaration& existing) {
                                           return existing.name == task.name;
                                       })
                || std::ranges::any_of(
                    unit.functions,
                    [&](const FunctionDeclaration& existing) {
                        return existing.name == task.name;
                    });
            if (duplicate) {
                error(
                    start,
                    "FSIM-SV-SEM-073",
                    "duplicate module task '" + task.name + "'");
            } else {
                unit.tasks.push_back(std::move(task));
            }
        } else if (match_keyword("genvar")) {
            module_has_non_time_item_ = true;
            parse_genvar_declaration(unit);
        } else if (match_keyword("event")) {
            module_has_non_time_item_ = true;
            parse_event_declaration(unit, previous());
        } else if (!interface_unit && !program_unit
            && match_keyword("specparam")) {
            // A specparam may also be declared as a module item (IEEE
            // 1800-2017 6.20.5); it is held like one of a specify block.
            module_has_non_time_item_ = true;
            VerilogSpecifyBlock block;
            parse_specparam_declaration(block, previous());
            unit.verilog_specify_blocks.push_back(std::move(block));
        } else if (match_keyword("specify")) {
            module_has_non_time_item_ = true;
            if (interface_unit || program_unit) {
                error(
                    previous(),
                    "FSIM-SV-SEM-164",
                    "a specify block is legal only in a module");
            }
            auto block = parse_specify_block(previous());
            for (const auto& declaration : block.specparams) {
                const bool duplicate = std::ranges::any_of(
                    unit.verilog_specify_blocks,
                    [&](const VerilogSpecifyBlock& existing_block) {
                        return std::ranges::any_of(
                            existing_block.specparams,
                            [&](const VerilogSpecparamDeclaration& existing) {
                                return existing.name == declaration.name;
                            });
                    });
                if (duplicate) {
                    error(
                        Token {
                            TokenKind::Identifier,
                            declaration.name,
                            declaration.span,
                            { } },
                        "FSIM-SV-SEM-165",
                        "duplicate specparam declaration '"
                            + declaration.name + "'");
                }
            }
            unit.verilog_specify_blocks.push_back(std::move(block));
        } else if (
            keyword("final")
            || (language_ == Language::Verilog2005
                && at(TokenKind::Identifier)
                && current().text == "final")) {
            module_has_non_time_item_ = true;
            unit.processes.push_back(parse_final());
        } else if (
            at(TokenKind::Identifier)
            && structural_word_standard(current().text)
            && !keyword_reserved(keyword_set_, current().text)) {
            module_has_non_time_item_ = true;
            const auto later_structure = advance();
            (void)require_standard(
                "structural form '" + later_structure.text + "'",
                *structural_word_standard(later_structure.text),
                later_structure,
                "FSIM-SV-PARSE-348");
            skip_to_semicolon();
        } else if (
            at(TokenKind::Identifier)
            && declaration_word_standard(current().text)
            && !keyword_reserved(keyword_set_, current().text)) {
            module_has_non_time_item_ = true;
            const auto later_declaration = advance();
            const auto required =
                later_declaration.text == "automatic"
                    || later_declaration.text == "static"
                ? StandardRevision::SystemVerilog2005
                : *declaration_word_standard(later_declaration.text);
            (void)require_standard(
                "declaration form '" + later_declaration.text + "'",
                required,
                later_declaration);
            skip_to_semicolon();
        } else if (language_ == Language::SystemVerilog2017
            && at(TokenKind::Identifier)
            && !keyword_reserved(keyword_set_, current().text)
            && at(TokenKind::Dot, 1) && at(TokenKind::Identifier, 2)
            && at(TokenKind::Identifier, 3)
            && non_ansi_ports_.contains(current(3).text)
            && at(TokenKind::Semicolon, 4)) {
            // A non-ANSI interface port declaration
            // (`counter_if.counter_mp c_data;`, IEEE 1800-2017 25.5).
            module_has_non_time_item_ = true;
            const auto interface_start = advance();
            std::string modport;
            if (match(TokenKind::Dot)) {
                modport = expect_identifier("interface modport name").text;
            }
            const auto port_name = expect_identifier("interface port name");
            expect(TokenKind::Semicolon, "';' after interface port",
                "FSIM-SV-PARSE-008");
            body_port_declarations_.insert(port_name.text);
            SignalDeclaration declaration {
                port_name.text,
                Type { ValueDomain::Unknown, "interface", std::nullopt,
                    false },
                PortDirection::Unknown,
                true,
                cover(interface_start.span, port_name.span),
                std::nullopt,
                interface_start.text,
                std::move(modport) };
            const auto existing = std::ranges::find(
                unit.ports, port_name.text, &SignalDeclaration::name);
            if (existing != unit.ports.end()) {
                *existing = std::move(declaration);
            } else {
                unit_port_names_.insert(declaration.name);
                unit.ports.push_back(std::move(declaration));
            }
        } else if (is_declaration_start() && !instance_start()) {
            module_has_non_time_item_ = true;
            parse_declaration(unit);
        } else if (is_gate_primitive()) {
            module_has_non_time_item_ = true;
            parse_gate_primitive(unit.concurrent_statements,
                unit.verilog_primitives, unit.signals, unit.ports,
                &unit.generate_regions);
        } else if (any_keyword({ "cmos", "rcmos", "nmos", "pmos", "rnmos",
                       "rpmos", "tran", "rtran", "tranif0", "tranif1",
                       "rtranif0", "rtranif1", "pullup", "pulldown" })) {
            module_has_non_time_item_ = true;
            parse_switch_primitive(unit.concurrent_statements,
                unit.verilog_primitives, unit.signals, unit.ports);
        } else if (match_keyword("assign")) {
            module_has_non_time_item_ = true;
            const auto assign_token = previous();
            auto assignments = parse_continuous_assignments(assign_token);
            for (const auto& assignment : assignments) {
                check_verilog_primitive_net_terminal(assignment.target,
                    unit.signals, assign_token, false, true);
                // A continuous assignment to a variable takes only the
                // default drive strength (IEEE 1800-2017 10.3.4, 6.5).
                if (assignment.verilog_drive_strength
                    && (assignment.verilog_drive_strength->zero
                            != VerilogStrength::Strong
                        || assignment.verilog_drive_strength->one
                            != VerilogStrength::Strong)) {
                    std::vector<const Expression*> pending {
                        &assignment.target };
                    while (!pending.empty()) {
                        const auto* target = pending.back();
                        pending.pop_back();
                        if (target->kind == ExpressionKind::Concatenation) {
                            for (const auto& operand : target->operands) {
                                pending.push_back(&operand);
                            }
                            continue;
                        }
                        while ((target->kind == ExpressionKind::Index
                                   || target->kind == ExpressionKind::Slice)
                            && !target->operands.empty()) {
                            target = &target->operands.front();
                        }
                        if (target->kind != ExpressionKind::Identifier) {
                            continue;
                        }
                        const auto signal = std::ranges::find_if(
                            unit.signals, [&](const SignalDeclaration& candidate) {
                                return candidate.name == target->text;
                            });
                        if (signal == unit.signals.end()
                            || !signal->type.systemverilog_net_type.empty()) {
                            continue;
                        }
                        const auto signal_kind = signal->type.systemverilog_builtin;
                        if (support::systemverilog_integral(signal_kind)
                            || signal_kind == support::SystemVerilogBuiltinType::real
                            || signal_kind
                                == support::SystemVerilogBuiltinType::realtime) {
                            error(assign_token, "FSIM-SV-SEM-412",
                                "a continuous assignment with a drive "
                                "strength must target a net, not variable '"
                                    + target->text + "'");
                        }
                    }
                }
            }
            unit.concurrent_statements.insert(
                unit.concurrent_statements.end(),
                std::make_move_iterator(assignments.begin()),
                std::make_move_iterator(assignments.end()));
        } else if (program_unit
            && (keyword("$fatal") || keyword("$error")
                || keyword("$warning") || keyword("$info"))) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a program elaboration severity system task",
                StandardRevision::SystemVerilog2023,
                current(),
                "FSIM-SV-PARSE-381");
            if (auto statement = parse_statement()) {
                unit.concurrent_statements.push_back(
                    std::move(*statement));
            }
        } else if (
            keyword("always") || keyword("always_ff")
            || keyword("always_comb") || keyword("always_latch")
            || (language_ == Language::Verilog2005
                && at(TokenKind::Identifier)
                && (current().text == "always_ff"
                    || current().text == "always_comb"
                    || current().text == "always_latch"))) {
            module_has_non_time_item_ = true;
            // A program contains no always procedures (IEEE 1800-2017 24.3).
            if (program_unit) {
                error(current(), "FSIM-SV-SEM-400",
                    "a program block cannot contain an always procedure or "
                    "a module, interface, or program instance");
            }
            const auto always_start = current();
            unit.processes.push_back(parse_always());
            // An edge event on a real variable is illegal (IEEE 1800-2017
            // 9.4.2).
            for (const auto& sensitivity :
                unit.processes.back().sensitivities) {
                if (sensitivity.edge == EdgeKind::Any
                    || sensitivity.signal.empty()) {
                    continue;
                }
                const auto real_signal = std::ranges::find_if(
                    unit.signals, [&](const SignalDeclaration& signal) {
                        const auto scalar = signal.type.systemverilog_scalar;
                        return signal.name == sensitivity.signal
                            && (frontend::is_real_scalar_kind(scalar));
                    });
                if (real_signal != unit.signals.end()) {
                    error(always_start, "FSIM-SV-SEM-406",
                        "an edge event cannot name the real variable '"
                            + sensitivity.signal + "'");
                    break;
                }
            }
        } else if (keyword("initial")) {
            module_has_non_time_item_ = true;
            unit.processes.push_back(parse_initial());
        } else if (match_keyword("generate")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a generate region", StandardRevision::Verilog2001,
                previous(), "FSIM-SV-PARSE-348");
            parse_generate_region(unit, previous());
        } else if (match_keyword("if")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a conditional generate", StandardRevision::Verilog2001,
                previous(), "FSIM-SV-PARSE-348");
            unit.generate_regions.push_back(
                parse_conditional_generate(previous()));
        } else if (match_keyword("for")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "an iterative generate", StandardRevision::Verilog2001,
                previous(), "FSIM-SV-PARSE-348");
            unit.generate_regions.push_back(
                parse_iterative_generate(previous()));
        } else if (match_keyword("case")) {
            module_has_non_time_item_ = true;
            (void)require_standard(
                "a selection generate", StandardRevision::Verilog2001,
                previous(), "FSIM-SV-PARSE-348");
            unit.generate_regions.push_back(
                parse_selection_generate(previous()));
        } else if (
            instance_start()
            && (unit_checker_names_.contains(current().text)
                || std::ranges::any_of(
                    unit.systemverilog_assertion_declarations,
                    [&](const SystemVerilogAssertionDeclaration& declaration) {
                        return declaration.kind
                                == SystemVerilogAssertionDeclarationKind::Checker
                            && declaration.name == current().text;
                    }))) {
            module_has_non_time_item_ = true;
            auto instances = parse_checker_instances();
            for (auto& instance : instances) {
                const auto duplicate = std::ranges::any_of(
                                           unit.systemverilog_checker_instances,
                                           [&](const auto& existing) {
                                               return existing.name
                                                   == instance.name;
                                           })
                    || std::ranges::any_of(
                        unit.instances,
                        [&](const auto& existing) {
                            return existing.name == instance.name;
                        });
                if (duplicate) {
                    error(
                        Token {
                            TokenKind::Identifier,
                            instance.name,
                            instance.span,
                            { } },
                        "FSIM-SV-SEM-256",
                        "duplicate checker instance '" + instance.name + "'");
                } else {
                    unit.systemverilog_checker_instances.push_back(
                        std::move(instance));
                }
            }
        } else if (instance_start()) {
            module_has_non_time_item_ = true;
            if (program_unit) {
                error(current(), "FSIM-SV-SEM-400",
                    "a program block cannot contain an always procedure or "
                    "a module, interface, or program instance");
            }
            auto instances = parse_instances();
            unit.instances.insert(
                unit.instances.end(),
                std::make_move_iterator(instances.begin()),
                std::make_move_iterator(instances.end()));
        } else if (at(TokenKind::Backtick)) {
            parse_directive(true);
        } else if (language_ == Language::SystemVerilog2017
            && match(TokenKind::Semicolon)) {
            // An empty module item (IEEE 1800-2017 A.1.10).
        } else if (language_ == Language::SystemVerilog2017
            && (keyword("$fatal") || keyword("$error")
                || keyword("$warning") || keyword("$info"))) {
            // An elaboration severity system task (IEEE 1800-2017 20.11).
            module_has_non_time_item_ = true;
            if (auto statement = parse_statement()) {
                unit.concurrent_statements.push_back(std::move(*statement));
            }
        } else {
            module_has_non_time_item_ = true;
            const auto unexpected = advance();
            error(
                unexpected,
                "FSIM-SV-UNSUPPORTED-004",
                "unsupported " + std::string { unit_kind }
                    + " item starting with '" + unexpected.text + "'");
            skip_to_semicolon();
        }
        if (position() == before) {
            advance();
        }
    }
    expect_keyword(terminator, false, "FSIM-SV-PARSE-004");
    import_interface_member_references(unit);
    if (match(TokenKind::Colon)) {
        const auto end_name = expect_identifier(
            std::string { unit_kind } + " name after "
            + std::string { terminator });
        if (end_name.text != unit.name) {
            error(
                end_name,
                "FSIM-SV-SEM-129",
                std::string { unit_kind }
                    + " end name does not match '" + unit.name + "'");
        }
    }
    // Modport callables declared after the modport (25.7).
    for (const auto& pending : pending_modport_callables_) {
      if (pending.modport >= unit.systemverilog_modports.size()
          || pending.member
              >= unit.systemverilog_modports[pending.modport].members.size()) {
        continue;
      }
      auto& member = unit.systemverilog_modports[pending.modport]
                         .members[pending.member];
      const bool function = std::ranges::any_of(unit.functions,
          [&](const FunctionDeclaration& candidate) {
            return candidate.name == pending.token.text;
          });
      const bool task = std::ranges::any_of(unit.tasks,
          [&](const TaskDeclaration& candidate) {
            return candidate.name == pending.token.text;
          });
      if (!function && !task) {
        error(pending.token, "FSIM-SV-SEM-122",
            "modport callable '" + pending.token.text
                + "' is not declared by the interface");
      } else if (pending.explicit_function
          && *pending.explicit_function != function) {
        error(pending.token, "FSIM-SV-SEM-123",
            "modport callable kind does not match '"
                + pending.token.text + "'");
      } else {
        member.kind = function
            ? (pending.import ? SystemVerilogModportMemberKind::FunctionImport
                              : SystemVerilogModportMemberKind::FunctionExport)
            : (pending.import ? SystemVerilogModportMemberKind::TaskImport
                              : SystemVerilogModportMemberKind::TaskExport);
      }
    }
    pending_modport_callables_.clear();
    modport_prototype_callables_.clear();
    // A specparam is a constant usable in expressions outside the specify
    // block (IEEE 1800-2017 6.20.5); expose it as a local parameter. An
    // overridable parameter's value shall not name a specparam.
    std::unordered_set<std::string> specparam_names;
    for (const auto& block : unit.verilog_specify_blocks) {
      for (const auto& specparam : block.specparams) {
        specparam_names.insert(specparam.name);
      }
    }
    const auto names_specparam = [&](const auto& self, const Expression& value)
        -> std::optional<std::string> {
      if (value.kind == ExpressionKind::Identifier
          && specparam_names.contains(value.text)) {
        return value.text;
      }
      for (const auto& operand : value.operands) {
        if (auto found = self(self, operand)) {
          return found;
        }
      }
      return std::nullopt;
    };
    for (const auto& parameter : unit.parameters) {
      if (parameter.kind != ParameterKind::Value || parameter.local
          || specparam_names.contains(parameter.name)) {
        continue;
      }
      if (const auto found = names_specparam(names_specparam,
              parameter.default_value)) {
        error(Token { TokenKind::Identifier, parameter.name, parameter.span,
                  { } },
            "FSIM-SV-SEM-419",
            "parameter '" + parameter.name + "' names specparam '" + *found
                + "' in its value");
      }
    }
    for (const auto& block : unit.verilog_specify_blocks) {
      for (const auto& specparam : block.specparams) {
        if (specparam.path_pulse || specparam.value.kind == ExpressionKind::Invalid
            || std::ranges::any_of(unit.parameters,
                [&](const ParameterDeclaration& existing) {
                  return existing.name == specparam.name;
                })) {
          continue;
        }
        ParameterDeclaration parameter;
        parameter.name = specparam.name;
        parameter.type = Type { ValueDomain::Integer, "implicit",
                                std::nullopt, true };
        parameter.type.implicit_type = true;
        parameter.default_value = specparam.value;
        parameter.local = true;
        parameter.span = specparam.span;
        unit.parameters.push_back(std::move(parameter));
      }
    }
    // A non-ANSI port declared in the body only by a type name and never
    // given a direction is an interface port: `module m(c); ifc c;`
    // (IEEE 1800-2017 25.5).
    if (language_ == Language::SystemVerilog2017) {
      for (auto& port : unit.ports) {
        if (port.direction == PortDirection::Unknown
            && port.interface_type.empty()
            && non_ansi_ports_.contains(port.name)
            && !port.type.named_type.empty()
            && !named_type_scoped(port.type)
            && !port.type.packed_range
            && port.type.systemverilog_class_name.empty()) {
          port.interface_type = port.type.named_type;
          port.type = Type{ValueDomain::Unknown, "interface", std::nullopt,
              false};
        }
      }
    }
    finalize_non_ansi_port_expressions(unit);
    // Each port named in a non-ANSI port list is declared in the body
    // (IEEE 1364-2005 12.3.3, IEEE 1800-2017 23.2.2.1).
    for (const auto& port : unit.ports) {
      if (port.direction == PortDirection::Unknown && port.interface_type.empty()
          && !port.name.empty() && non_ansi_ports_.contains(port.name)
          && !body_port_declarations_.contains(port.name)
          && port.type.named_type.empty()) {
        diagnostics_.push_back({
            DiagnosticSeverity::Error,
            "FSIM-SV-SEM-414",
            "port '" + port.name + "' of the port list is not declared in the "
                + std::string { unit_kind } + " body",
            port.span,
            {}});
      }
    }
    validate_non_ansi_port_selections(unit);
    // A generate block and a named block of a process share the module's
    // name space (IEEE 1364-2005 12.4.3, IEEE 1800-2017 27.6).
    {
      std::unordered_set<std::string> generate_names;
      const auto remember = [&](const std::string& scope) {
        if (!scope.empty()) {
          generate_names.insert(scope);
        }
      };
      for (const auto& region : unit.generate_regions) {
        remember(region.then_scope);
        remember(region.else_scope);
        for (const auto& alternative : region.alternatives) {
          remember(alternative.scope);
        }
      }
      for (const auto& process : unit.processes) {
        for (const auto& statement : process.statements) {
          if (statement.kind == StatementKind::Block && !statement.label.empty()
              && generate_names.contains(statement.label)) {
            diagnostics_.push_back({
                DiagnosticSeverity::Error,
                "FSIM-SV-SEM-416",
                "named block '" + statement.label
                    + "' has the name of a generate block in the same scope",
                statement.span,
                {}});
          }
        }
      }
    }
    check_systemverilog_name_spaces(unit);
    normalize_systemverilog_generate_names(unit);
    for (const auto& use : external_genvar_uses_) {
        if (!declared_genvars_.contains(use.text)) {
            error(
                use,
                "FSIM-SV-PARSE-066",
                "generate loop variable '" + use.text
                    + "' is not declared by inline or module-scope genvar");
        }
    }
    resolve_implicit_nets(unit);
    // A checker declared later in the compilation unit (17.3) is
    // instantiated once the whole unit has been read.
    const bool later_checker = std::ranges::any_of(
        unit.systemverilog_checker_instances,
        [&](const SystemVerilogCheckerInstance& instance) {
            return unit_checker_names_.contains(instance.declaration_name)
                && std::ranges::none_of(
                    unit.systemverilog_assertion_declarations,
                    [&](const SystemVerilogAssertionDeclaration& declaration) {
                        return declaration.kind
                                == SystemVerilogAssertionDeclarationKind::Checker
                            && declaration.name == instance.declaration_name;
                    });
        });
    if (later_checker) {
        deferred_checker_units_.push_back(unit.name);
    } else {
        resolve_unit_checkers(unit);
    }
    for (auto& declaration : generate_dpi_declarations_) {
        declaration.owner_identity = unit.name;
        // Each generate block repeats the same declaration.
        if (std::ranges::none_of(unit.systemverilog_dpi_declarations,
                [&](const SystemVerilogDpiDeclaration& existing) {
                    return existing.direction == declaration.direction
                        && existing.systemverilog_name
                            == declaration.systemverilog_name;
                })) {
            unit.systemverilog_dpi_declarations.push_back(
                std::move(declaration));
        }
    }
    generate_dpi_declarations_.clear();
    generate_dpi_export_service(
        unit, unit.systemverilog_dpi_declarations, callable_type_tokens_,
        false);
    resolve_dpi_declarations(
        unit.systemverilog_dpi_declarations,
        unit.functions,
        unit.tasks);
    // A block's own exports were resolved in the block; the module declares
    // them for the C header, one C name once however many blocks repeat it.
    for (auto& declaration : generate_block_dpi_exports_) {
        declaration.owner_identity = unit.name;
        if (std::ranges::none_of(unit.systemverilog_dpi_declarations,
                [&](const SystemVerilogDpiDeclaration& existing) {
                    return existing.direction == declaration.direction
                        && existing.systemverilog_name
                            == declaration.systemverilog_name;
                })) {
            unit.systemverilog_dpi_declarations.push_back(
                std::move(declaration));
        }
    }
    generate_block_dpi_exports_.clear();
    pending_systemverilog_fsm_pragmas_.clear();
    pending_systemverilog_fsm_pragma_target_position_.reset();
    program_generate_context_ = previous_program_generate_context;
    unit.span = span_from(start, previous());
    unit_default_automatic_ = false;
    return unit;
}

void VerilogParser::parse_anonymous_program(
    ParsedDesign& design, const Token& start)
{
    expect(
        TokenKind::Semicolon,
        "';' after anonymous program",
        "FSIM-SV-PARSE-382");
    // Anonymous-program items belong to the compilation-unit scope (IEEE
    // 1800-2017 24.9).
    auto& compilation_unit = compilation_unit_package(start);
    const auto duplicate_callable = [&](const std::string_view name) {
        return std::ranges::any_of(
                   compilation_unit.functions,
                   [&](const FunctionDeclaration& function) {
                       return function.name == name;
                   })
            || std::ranges::any_of(
                compilation_unit.tasks,
                [&](const TaskDeclaration& task) {
                    return task.name == name;
                });
    };
    while (!at_end() && !keyword("endprogram")) {
        if (match(TokenKind::Semicolon)) {
            continue;
        }
        if (match_keyword("function")) {
            const auto declaration = previous();
            const auto references = implicit_net_references_.size();
            auto function = parse_function(declaration);
            if (duplicate_callable(function.name)) {
                error(
                    declaration,
                    "FSIM-SV-SEM-267",
                    "duplicate anonymous-program callable '"
                        + function.name + "'");
            } else {
                compilation_unit.functions.push_back(std::move(function));
                resolve_compilation_unit_references(
                    references, compilation_unit.functions.back().name);
            }
            continue;
        }
        if (match_keyword("task")) {
            const auto declaration = previous();
            const auto references = implicit_net_references_.size();
            auto task = parse_task(declaration);
            if (duplicate_callable(task.name)) {
                error(
                    declaration,
                    "FSIM-SV-SEM-267",
                    "duplicate anonymous-program callable '"
                        + task.name + "'");
            } else {
                compilation_unit.tasks.push_back(std::move(task));
                resolve_compilation_unit_references(
                    references, compilation_unit.tasks.back().name);
            }
            continue;
        }
        if (match_keyword("interface")) {
            const auto declaration = previous();
            if (!match_keyword("class")) {
                error(
                    declaration,
                    "FSIM-SV-PARSE-383",
                    "an anonymous-program interface item must declare an "
                    "interface class");
                skip_to_semicolon();
                continue;
            }
            (void)require_standard(
                "an anonymous-program interface class",
                StandardRevision::SystemVerilog2023,
                declaration,
                "FSIM-SV-PARSE-381");
            add_class_declaration(
                design.systemverilog_classes,
                parse_class(previous(), support::scoped_name("$unit"), false, true),
                declaration);
            continue;
        }
        if (match_keyword("class")) {
            const auto declaration = previous();
            add_class_declaration(
                design.systemverilog_classes,
                parse_class(declaration, support::scoped_name("$unit")),
                declaration);
            continue;
        }
        const auto unsupported = advance();
        error(
            unsupported,
            "FSIM-SV-UNSUPPORTED-025",
            "unsupported anonymous-program item starting with '"
                + unsupported.text + "'");
        skip_to_semicolon();
    }
    expect_keyword("endprogram", false, "FSIM-SV-PARSE-384");
    if (match(TokenKind::Colon)) {
        error(
            previous(),
            "FSIM-SV-SEM-268",
            "an anonymous program cannot have an end name");
        (void)expect_identifier("anonymous-program end name");
    }
    (void)start;
}

bool VerilogParser::instance_start() const {
  if (!at(TokenKind::Identifier)) {
    return false;
  }
  if (keyword_reserved(keyword_set_, current().text)) {
    return false;
  }
  if (at(TokenKind::LeftParen, 1)) {
    return true;
  }
  if (at(TokenKind::Hash, 1)) {
    // `C #(...) name;` declares a variable of a parameterized class; an
    // instantiation has a port list after the instance name (and its
    // optional array dimensions).
    std::size_t cursor = 2U;
    if (!at(TokenKind::LeftParen, cursor)) {
      return true;
    }
    std::size_t parentheses = 0U;
    for (; !at(TokenKind::EndOfFile, cursor); ++cursor) {
      if (at(TokenKind::LeftParen, cursor)) {
        ++parentheses;
      } else if (at(TokenKind::RightParen, cursor) && --parentheses == 0U) {
        ++cursor;
        break;
      }
    }
    // `C #(...)::t name;` declares a variable of a class-scoped type.
    if (at(TokenKind::Scope, cursor)) {
      return false;
    }
    if (!at(TokenKind::Identifier, cursor)) {
      return true;
    }
    ++cursor;
    std::size_t brackets = 0U;
    for (; !at(TokenKind::EndOfFile, cursor); ++cursor) {
      if (at(TokenKind::LeftBracket, cursor)) {
        ++brackets;
      } else if (at(TokenKind::RightBracket, cursor)) {
        --brackets;
      } else if (brackets == 0U) {
        break;
      }
    }
    return at(TokenKind::LeftParen, cursor);
  }
  if (!at(TokenKind::Identifier, 1)) {
    return false;
  }
  if (at(TokenKind::LeftParen, 2)) {
    return true;
  }
  if (!at(TokenKind::LeftBracket, 2)) {
    return false;
  }
  // One or more instance-array dimensions precede the port list
  // (`bus[1:0][2:0] ()`, IEEE 1800-2017 23.3.2).
  std::size_t depth = 1;
  for (std::size_t lookahead = 3;
       !at(TokenKind::EndOfFile, lookahead); ++lookahead) {
    if (at(TokenKind::LeftBracket, lookahead)) {
      ++depth;
    } else if (at(TokenKind::RightBracket, lookahead)
               && --depth == 0) {
      if (at(TokenKind::LeftBracket, lookahead + 1)) {
        ++lookahead;
        depth = 1;
        continue;
      }
      return at(TokenKind::LeftParen, lookahead + 1);
    }
  }
  return false;
}

}  // namespace fsim::frontend
