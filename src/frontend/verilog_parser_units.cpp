// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/support/systemverilog_literal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "parser_support.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::frontend {

namespace {

} // namespace

DesignUnit VerilogParser::parse_package(const Token& start) {
  non_ansi_ports_.clear();
  explicit_port_types_.clear();
  body_port_declarations_.clear();
    const SystemVerilogDeclaredNames::Scope unit_names { declared_names_ };
    unit_container_names_.clear();
    unit_string_names_.clear();
    unit_port_names_.clear();
    unit_foreach_types_.clear();
  port_type_refinements_.clear();
  implicit_net_references_.clear();
  procedural_typedef_names_.clear();
  container_iterator_names_.clear();
  current_procedural_names_.clear();
  current_procedural_types_.clear();
  current_generate_names_.clear();
  declared_genvars_.clear();
  external_genvar_uses_.clear();
  next_implicit_generate_scope_ = 1;
  module_time_unit_magnitude_ =
      current_time_unit_.empty()
          ? compilation_time_unit_magnitude_
          : current_time_unit_magnitude_;
  module_time_unit_ =
      current_time_unit_.empty()
          ? compilation_time_unit_
          : current_time_unit_;
  module_time_precision_ =
      current_time_precision_.empty()
          ? compilation_time_precision_
          : current_time_precision_;
  module_time_unit_declared_ = false;
  module_time_precision_declared_ = false;
  module_has_non_time_item_ = false;
  DesignUnit unit;
  unit.kind = UnitKind::SystemVerilogPackage;
  unit.language = language_;
  unit.standard_revision = standard_revision_;
  unit.verilog_compatibility_profile = compatibility_profile_;
  // A package shall not refer to items defined in the compilation-unit
  // scope (IEEE 1800-2023 26.2): it keeps the file-level imports, not the
  // import of the compilation-unit package.
  for (const auto& import : compilation_unit_imports_) {
    if (!import.compilation_unit_package) {
      unit.systemverilog_imports.push_back(import);
    }
  }
  active_package_imports_ =
      unit.systemverilog_imports;
  update_unit_time(unit);
  unit_default_automatic_ = false;
  if (keyword("automatic") || keyword("static")
      || (at(TokenKind::Identifier)
          && (current().text == "automatic"
              || current().text == "static"))) {
    const auto lifetime = advance();
    (void)require_standard(
        "package lifetime '" + lifetime.text + "'",
        StandardRevision::SystemVerilog2005,
        lifetime);
    unit_default_automatic_ = lifetime.text == "automatic";
  }
  const auto name = expect_identifier("package name");
  unit.name = name.text;
  parsing_package_ = unit.name;
  package_wildcard_references_.clear();
  if (unit.name == "std") {
    error(
        name,
        "FSIM-SV-SEM-270",
        "the compiler-owned SystemVerilog standard package 'std' cannot be redeclared");
  }
  expect(
      TokenKind::Semicolon,
      "';' after package header",
      "FSIM-SV-PARSE-080");
  while (!at_end() && !keyword("endpackage")) {
    const auto before = position();
    if (time_declaration_start()) {
      const auto declaration = advance();
      parse_time_declaration(&unit, declaration);
    } else if (match_keyword("parameter")
        || match_keyword("localparam")) {
      module_has_non_time_item_ = true;
      parse_parameter_group(
          unit, true, false, previous());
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
      parse_import_clause(
          unit.systemverilog_imports, previous());
      active_package_imports_ =
          unit.systemverilog_imports;
    } else if (match_keyword("export")) {
      module_has_non_time_item_ = true;
      parse_export_clause(
          unit.systemverilog_exports, previous());
    } else if (match_keyword("nettype")) {
        module_has_non_time_item_ = true;
        parse_nettype(unit, previous());
    } else if (match_keyword("alias")) {
        module_has_non_time_item_ = true;
        parse_alias_statement(unit, previous());
    } else if (match_keyword("let")
        || (at(TokenKind::Identifier)
            && current().text == "let" && (advance(), true))) {
        module_has_non_time_item_ = true;
        (void)require_standard(
            "a let declaration", StandardRevision::SystemVerilog2009,
            previous(), "FSIM-SV-PARSE-348");
        parse_let_declaration(unit, previous());
    } else if (match_keyword("event")) {
        module_has_non_time_item_ = true;
        parse_event_declaration(unit, previous());
    } else if (match_keyword("typedef")) {
        module_has_non_time_item_ = true;
        const auto declaration = previous();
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
            // A variable of a virtual interface type is a data declaration
            // (IEEE 1800-2023 A.2.1.3, 25.9).
            parse_virtual_interface_declaration(unit, qualifier);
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
                "package 'interface' must introduce a class");
            skip_to_semicolon();
        }
    } else if (match_keyword("class")) {
        module_has_non_time_item_ = true;
        const auto declaration = previous();
        add_class_declaration(
            unit.systemverilog_classes,
            parse_class(declaration, support::scoped_name(unit.name)),
            declaration);
    } else if (
        at(TokenKind::Identifier)
        && current().text == "covergroup") {
        module_has_non_time_item_ = true;
        const auto declaration = advance();
        add_covergroup_declaration(
            unit.systemverilog_covergroups,
            parse_covergroup_declaration(
                declaration,
                SystemVerilogCovergroupOwnerKind::DesignUnit,
                &unit),
            declaration);
    } else if (match_keyword("function")) {
        module_has_non_time_item_ = true;
        const auto declaration = previous();
        if (compilation_unit_class_method_definition_start()) {
            unit.systemverilog_class_method_definitions.push_back(
                parse_class_out_of_block_method(
                    declaration,
                    SystemVerilogClassMethodKind::Function));
        } else {
            auto function = parse_function(declaration);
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
                    "duplicate package function '" + function.name + "'");
            } else {
                unit.functions.push_back(std::move(function));
            }
        }
    } else if (match_keyword("task")) {
        module_has_non_time_item_ = true;
        const auto declaration = previous();
        if (compilation_unit_class_method_definition_start()) {
            unit.systemverilog_class_method_definitions.push_back(
                parse_class_out_of_block_method(
                    declaration,
                    SystemVerilogClassMethodKind::Task));
        } else {
            auto task = parse_task(declaration);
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
                    "duplicate package task '" + task.name + "'");
            } else {
                unit.tasks.push_back(std::move(task));
            }
        }
    } else if (at(TokenKind::Identifier)
        && (current().text == "sequence" || current().text == "property")) {
        // A sequence or property declared in a package (IEEE 1800-2023
        // 16.8, 16.12, 26.2); a design element imports it or names it
        // `pkg::name`.
        module_has_non_time_item_ = true;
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
            error(declaration_start, "FSIM-SV-SEM-192",
                "duplicate assertion declaration '" + declaration.name + "'");
        } else {
            package_members_.add_member(unit.name, declaration.name,
                SystemVerilogPackageMember::value);
            unit.systemverilog_assertion_declarations.push_back(
                std::move(declaration));
        }
    } else if (keyword("const")) {
        module_has_non_time_item_ = true;
        parse_declaration(unit);
    } else if (is_declaration_start()) {
        module_has_non_time_item_ = true;
        parse_declaration(unit);
    } else if (match(TokenKind::Semicolon)) {
        // An empty package item (IEEE 1800-2017 A.1.11).
    } else {
        module_has_non_time_item_ = true;
        const auto unsupported = advance();
        error(
            unsupported,
            "FSIM-SV-UNSUPPORTED-023",
            "unsupported package item starting with '"
                + unsupported.text + "'");
        skip_to_semicolon();
    }
    if (position() == before) {
      advance();
    }
  }
  expect_keyword(
      "endpackage", false, "FSIM-SV-PARSE-081");
  if (match(TokenKind::Colon)) {
    const auto end_name =
        expect_identifier("package name after endpackage");
    if (end_name.text != unit.name) {
      error(
          end_name,
          "FSIM-SV-SEM-023",
          "package end name does not match '"
              + unit.name + "'");
    }
  }
  // A package's exports get no export service: no call chain runs in a
  // package scope (svGetScopeFromName names module, program, interface and
  // generate scopes, IEEE 1800-2023 H.9.3).
  resolve_dpi_declarations(
      unit.systemverilog_dpi_declarations,
      unit.functions,
      unit.tasks);
  unit.span = span_from(start, previous());
  unit_default_automatic_ = false;
  unit.systemverilog_wildcard_references.assign(
      package_wildcard_references_.begin(),
      package_wildcard_references_.end());
  std::ranges::sort(unit.systemverilog_wildcard_references);
  parsing_package_.clear();
  package_wildcard_references_.clear();
  return unit;
}

void VerilogParser::parse_genvar_declaration(DesignUnit& unit) {
  for (;;) {
    const auto name = expect_identifier("genvar name");
    const bool object_conflict =
        std::any_of(
            unit.parameters.begin(),
            unit.parameters.end(),
            [&](const ParameterDeclaration& parameter) {
              return parameter.name == name.text;
            })
        || std::any_of(
            unit.ports.begin(),
            unit.ports.end(),
            [&](const SignalDeclaration& port) {
              return port.name == name.text;
            })
        || std::any_of(
            unit.signals.begin(),
            unit.signals.end(),
            [&](const SignalDeclaration& signal) {
              return signal.name == name.text;
            });
    if (object_conflict
        || !declared_genvars_.insert(name.text).second) {
      error(
          name,
          "FSIM-SV-SEM-022",
          "duplicate or conflicting genvar declaration '"
              + name.text + "'");
    } else {
      declared_names_.declare(name.text,
          SystemVerilogDeclaredNames::Kind::constant);
      ++current_generate_names_[name.text];
    }
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after genvar declaration",
      "FSIM-SV-PARSE-077");
}

void VerilogParser::parse_generated_genvar_declaration(
  GenerateBody& body,
  std::vector<std::string>& local_genvars) {
  for (;;) {
    const auto name = expect_identifier("generated genvar name");
    const bool object_conflict =
        std::ranges::any_of(
            body.constants,
            [&](const ParameterDeclaration& parameter) {
              return parameter.name == name.text;
            })
        || std::ranges::any_of(
            body.signals,
            [&](const SignalDeclaration& signal) {
              return signal.name == name.text;
            })
        || std::ranges::any_of(
            body.variables,
            [&](const VariableDeclaration& variable) {
              return variable.name == name.text;
            });
    // A generate block is a scope: its genvar may hide an outer one with
    // the same name (IEEE 1800-2017 27.4, 23.9).
    if (object_conflict
        || std::ranges::find(local_genvars, name.text)
            != local_genvars.end()) {
      error(
          name,
          "FSIM-SV-SEM-022",
          "duplicate or conflicting generated genvar declaration '"
              + name.text + "'");
    } else {
      declared_genvars_.insert(name.text);
      declared_names_.declare(name.text, SystemVerilogDeclaredNames::Kind::constant);
      ++current_generate_names_[name.text];
      local_genvars.push_back(name.text);
    }
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after generated genvar declaration",
      "FSIM-SV-PARSE-077");
}

void VerilogParser::parse_generate_region(
  DesignUnit& unit, const Token& generate_token) {
  GenerateRegion direct_region;
  direct_region.kind = GenerateKind::StaticBlock;
  std::vector<std::string> direct_local_names;
  while (!at_end() && !keyword("endgenerate")) {
    if (verilog_attribute_instance_start()) {
      parse_verilog_attribute_instances();
      continue;
    }
    if (match_keyword("if")) {
      direct_region.then_body.generate_regions.push_back(
          parse_conditional_generate(previous()));
      continue;
    }
    if (match_keyword("for")) {
      direct_region.then_body.generate_regions.push_back(
          parse_iterative_generate(previous()));
      continue;
    }
    if (match_keyword("case")) {
      direct_region.then_body.generate_regions.push_back(
          parse_selection_generate(previous()));
      continue;
    }
    if (keyword("begin")) {
      direct_region.then_body.generate_regions.push_back(
          parse_static_generate_block());
      continue;
    }
    if ((unit.kind == UnitKind::SystemVerilogProgram
            || language_ == Language::SystemVerilog2017)
        && (keyword("$fatal") || keyword("$error")
            || keyword("$warning") || keyword("$info"))) {
      // An elaboration severity system task (IEEE 1800-2017 20.11); a
      // program allows one only from IEEE 1800-2023.
      if (unit.kind == UnitKind::SystemVerilogProgram) {
        (void)require_standard(
            "a program elaboration severity system task",
            StandardRevision::SystemVerilog2023,
            current(),
            "FSIM-SV-PARSE-381");
      }
      if (auto statement = parse_statement()) {
        direct_region.then_body.concurrent_statements.push_back(
            std::move(*statement));
      }
      continue;
    }
    if (match_keyword("parameter")) {
      parse_generated_parameter_group(
          direct_region.then_body,
          direct_local_names,
          false,
          previous());
      continue;
    }
    if (match_keyword("localparam")) {
      parse_generated_parameter_group(
          direct_region.then_body,
          direct_local_names,
          true,
          previous());
      continue;
    }
    if (match_keyword("defparam")) {
        parse_defparam_declaration(
            direct_region.then_body.verilog_defparams,
            previous());
        continue;
    }
    if (match_keyword("function")) {
      direct_region.then_body.functions.push_back(
          parse_function(previous()));
      continue;
    }
    if (match_keyword("task")) {
      direct_region.then_body.tasks.push_back(
          parse_task(previous()));
      continue;
    }
    if (match_keyword("typedef")) {
      const auto declaration = previous();
      if (keyword("class")) {
        add_class_declaration(
            direct_region.then_body.systemverilog_classes,
            parse_class_forward_declaration(declaration, support::scoped_name(unit.name)),
            declaration);
      } else {
        parse_generate_typedef(
            direct_region.then_body,
            direct_local_names,
            declaration);
      }
      continue;
    }
    if (match_keyword("virtual")) {
      const auto qualifier = previous();
      if (match_keyword("class")) {
        add_class_declaration(
            direct_region.then_body.systemverilog_classes,
            parse_class(previous(), support::scoped_name(unit.name), true),
            qualifier);
      } else {
        const auto declared = direct_region.then_body.variables.size();
        parse_virtual_interface_declaration(
            direct_region.then_body.variables,
            direct_region.then_body.signals, {}, qualifier);
        for (auto index = declared;
             index < direct_region.then_body.variables.size(); ++index) {
          ++current_generate_names_[
              direct_region.then_body.variables[index].name];
          direct_local_names.push_back(
              direct_region.then_body.variables[index].name);
        }
      }
      continue;
    }
    if (match_keyword("interface")) {
      const auto qualifier = previous();
      if (match_keyword("class")) {
        (void)require_standard(
            "an interface class in a generate region",
            StandardRevision::SystemVerilog2023,
            previous(),
            "FSIM-SV-PARSE-387");
        add_class_declaration(
            direct_region.then_body.systemverilog_classes,
            parse_class(previous(), support::scoped_name(unit.name), false, true),
            qualifier);
      } else {
        error(
            qualifier,
            "FSIM-SV-PARSE-387",
            "generated 'interface' must introduce a class declaration");
        skip_to_semicolon();
      }
      continue;
    }
    if (match_keyword("class")) {
      const auto declaration = previous();
      (void)require_standard(
          "a class declaration in a generate region",
          StandardRevision::SystemVerilog2005,
          declaration,
          "FSIM-SV-PARSE-348");
      add_class_declaration(
          direct_region.then_body.systemverilog_classes,
          parse_class(declaration, support::scoped_name(unit.name)),
          declaration);
      continue;
    }
    // A generate region is not a scope: its genvars belong to the module
    // (IEEE 1800-2017 27.3).
    if (match_keyword("genvar")) {
      parse_genvar_declaration(unit);
      continue;
    }
    if (
        keyword("final")
        || (language_ == Language::Verilog2005
            && at(TokenKind::Identifier)
            && current().text == "final")) {
      direct_region.then_body.processes.push_back(
          parse_final());
      continue;
    }
    if (is_declaration_start() && !instance_start()) {
      parse_generate_declaration(
          direct_region.then_body,
          direct_local_names);
      continue;
    }
    if (match_keyword("assign")) {
        auto assignments = parse_continuous_assignments(previous());
        direct_region.then_body.concurrent_statements.insert(
            direct_region.then_body.concurrent_statements.end(),
            std::make_move_iterator(assignments.begin()),
            std::make_move_iterator(assignments.end()));
        continue;
    }
    if (
        keyword("always") || keyword("always_ff")
        || keyword("always_comb") || keyword("always_latch")) {
      direct_region.then_body.processes.push_back(
          parse_always());
      continue;
    }
    if (keyword("initial")) {
      direct_region.then_body.processes.push_back(
          parse_initial());
      continue;
    }
    if (parse_generate_concurrent_assertion(direct_region.then_body)) {
      continue;
    }
    if (instance_start()) {
      auto instances = parse_instances();
      // An instance names itself in the generate block's scope: a later
      // port actual naming it (an interface instance, IEEE 1800-2017 25.3)
      // declares no implicit net (6.10).
      for (const auto& instance : instances) {
        ++current_generate_names_[instance.name];
        direct_local_names.push_back(instance.name);
      }
      direct_region.then_body.instances.insert(
          direct_region.then_body.instances.end(),
          std::make_move_iterator(instances.begin()),
          std::make_move_iterator(instances.end()));
      continue;
    }
    const auto unsupported = advance();
    error(
        unsupported,
        "FSIM-SV-UNSUPPORTED-021",
        "only conditional, canonical genvar-for, and case instance "
        "generate regions are executable");
    while (!at_end() && !keyword("endgenerate")
           && !keyword("if") && !keyword("for")
           && !keyword("case")) {
      advance();
    }
  }
  expect_keyword(
      "endgenerate", false, "FSIM-SV-PARSE-064");
  direct_region.span =
      span_from(generate_token, previous());
  const bool has_direct_items = !direct_region.then_body.constants.empty()
      || !direct_region.then_body.type_aliases.empty()
      || !direct_region.then_body.signals.empty()
      || !direct_region.then_body.variables.empty()
      || !direct_region.then_body.functions.empty()
      || !direct_region.then_body.tasks.empty()
      || !direct_region.then_body.systemverilog_classes.empty()
      || !direct_region.then_body.concurrent_statements.empty()
      || !direct_region.then_body.processes.empty()
      || !direct_region.then_body.instances.empty()
      || !direct_region.then_body.verilog_defparams.empty();
  if (has_direct_items) {
    unit.generate_regions.push_back(
        std::move(direct_region));
  } else {
    auto& nested =
        direct_region.then_body.generate_regions;
    unit.generate_regions.insert(
        unit.generate_regions.end(),
        std::make_move_iterator(nested.begin()),
        std::make_move_iterator(nested.end()));
  }
  for (const auto& local_name : direct_local_names) {
    const auto found = current_generate_names_.find(local_name);
    if (found != current_generate_names_.end()
        && --found->second == 0) {
      current_generate_names_.erase(found);
    }
  }
}

GenerateRegion VerilogParser::parse_static_generate_block() {
  GenerateRegion result;
  result.kind = GenerateKind::StaticBlock;
  const auto start = current();
  const auto implicit_ordinal = next_implicit_generate_scope_++;
  parse_generate_branch(
      result.then_scope,
      result.then_implicit_scope_ordinal,
      result.then_body,
      implicit_ordinal,
      false);
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VerilogParser::parse_conditional_generate(
  const Token& start,
  std::optional<std::size_t> direct_ordinal) {
  GenerateRegion result;
  const auto implicit_ordinal = direct_ordinal
      ? *direct_ordinal
      : next_implicit_generate_scope_++;
  expect(
      TokenKind::LeftParen,
      "'(' after generate if",
      "FSIM-SV-PARSE-059");
  result.condition = parse_expression();
  expect(
      TokenKind::RightParen,
      "')' after generate condition",
      "FSIM-SV-PARSE-060");
  parse_generate_branch(
      result.then_scope,
      result.then_implicit_scope_ordinal,
      result.then_body,
      implicit_ordinal,
      true);
  if (match_keyword("else")) {
    parse_generate_branch(
        result.else_scope,
        result.else_implicit_scope_ordinal,
        result.else_body,
        implicit_ordinal,
        true);
  }
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VerilogParser::parse_iterative_generate(const Token& start) {
  GenerateRegion result;
  result.kind = GenerateKind::Iterative;
  const auto implicit_ordinal = next_implicit_generate_scope_++;
  expect(
      TokenKind::LeftParen,
      "'(' after generate for",
      "FSIM-SV-PARSE-065");
  const bool inline_genvar = match_keyword("genvar");
  const auto variable = expect_identifier("generate loop variable");
  result.variable = variable.text;
  if (!inline_genvar
      && !declared_genvars_.contains(variable.text)) {
    external_genvar_uses_.push_back(variable);
  }
  ++current_generate_names_[result.variable];
  const SystemVerilogDeclaredNames::Scope loop_names { declared_names_ };
  declared_names_.declare(result.variable,
      SystemVerilogDeclaredNames::Kind::constant);
  expect(
      TokenKind::Assign,
      "'=' after generate loop variable",
      "FSIM-SV-PARSE-067");
  result.initial = parse_expression();
  expect(
      TokenKind::Semicolon,
      "';' after generate loop initializer",
      "FSIM-SV-PARSE-068");
  result.condition = parse_expression();
  expect(
      TokenKind::Semicolon,
      "';' after generate loop condition",
      "FSIM-SV-PARSE-069");
  std::optional<Token> prefix_update;
  if (match(TokenKind::PlusPlus)
      || match(TokenKind::MinusMinus)) {
    prefix_update = previous();
  }
  const auto iteration_variable =
      expect_identifier("generate iteration variable");
  if (iteration_variable.text != result.variable) {
    error(
        iteration_variable,
        "FSIM-SV-PARSE-070",
        "generate iteration must assign loop variable '"
            + result.variable + "'");
  }
  const auto stepped_iteration =
      [&](const std::string_view operation,
          Expression amount,
          const SourceSpan& span) {
        return Expression{
            ExpressionKind::Binary,
            std::string{operation},
            {
                Expression{
                    ExpressionKind::Identifier,
                    result.variable,
                    {},
                    iteration_variable.span},
                std::move(amount)},
            span};
      };
  const auto one = [&]() {
    return Expression{
        ExpressionKind::IntegerLiteral,
        "1",
        {},
        iteration_variable.span};
  };
  if (prefix_update) {
    result.iteration = stepped_iteration(
        prefix_update->kind == TokenKind::PlusPlus
            ? "+" : "-",
        one(),
        cover(
            prefix_update->span,
            iteration_variable.span));
  } else if (match(TokenKind::Assign)) {
    result.iteration = parse_expression();
  } else if (
      match(TokenKind::PlusPlus)
      || match(TokenKind::MinusMinus)) {
    const auto update = previous();
    result.iteration = stepped_iteration(
        update.kind == TokenKind::PlusPlus ? "+" : "-",
        one(),
        cover(iteration_variable.span, update.span));
  } else if (const auto compound = [&]() -> std::optional<std::string> {
               // Any assignment operator may step a genvar (IEEE
               // 1800-2017 27.4, genvar_iteration).
               const auto text = compound_assignment_operator(current().kind);
               if (text.empty()) return std::nullopt;
               match(current().kind);
               return std::string{text};
             }()) {
    auto amount = parse_expression();
    result.iteration = stepped_iteration(
        *compound,
        std::move(amount),
        cover(iteration_variable.span, previous().span));
  } else {
    error(
        current(),
        "FSIM-SV-PARSE-071",
        "generate loop iteration must use assignment, increment, "
        "decrement, +=, or -=");
    result.iteration = Expression{
        ExpressionKind::Invalid,
        current().text,
        {},
        current().span};
    while (!at_end() && !at(TokenKind::RightParen)) {
      advance();
    }
  }
  expect(
      TokenKind::RightParen,
      "')' after generate loop header",
      "FSIM-SV-PARSE-072");
  parse_generate_branch(
      result.then_scope,
      result.then_implicit_scope_ordinal,
      result.then_body,
      implicit_ordinal,
      false);
  const auto generate_name =
      current_generate_names_.find(result.variable);
  if (generate_name != current_generate_names_.end()
      && --generate_name->second == 0) {
    current_generate_names_.erase(generate_name);
  }
  result.span = span_from(start, previous());
  return result;
}

GenerateRegion VerilogParser::parse_selection_generate(
    const Token& start,
    std::optional<std::size_t> direct_ordinal) {
  GenerateRegion result;
  result.kind = GenerateKind::Selection;
  const auto implicit_ordinal = direct_ordinal
      ? *direct_ordinal
      : next_implicit_generate_scope_++;
  expect(
      TokenKind::LeftParen,
      "'(' after generate case",
      "FSIM-SV-PARSE-073");
  result.condition = parse_expression();
  expect(
      TokenKind::RightParen,
      "')' after generate case selector",
      "FSIM-SV-PARSE-074");
  bool saw_default = false;
  while (!at_end() && !keyword("endcase")) {
    GenerateAlternative alternative;
    const auto alternative_start = current();
    if (match_keyword("default")) {
      alternative.is_default = true;
      if (saw_default) {
        error(
            previous(),
            "FSIM-SV-SEM-021",
            "generate case contains more than one default item");
      }
      saw_default = true;
    } else {
      do {
        auto expression = parse_expression();
        const auto span = expression.span;
        alternative.choices.push_back(GenerateChoice{
            std::move(expression),
            std::nullopt,
            false,
            span});
      } while (match(TokenKind::Comma));
    }
    expect(
        TokenKind::Colon,
        "':' after generate case choices",
        "FSIM-SV-PARSE-075");
    parse_generate_branch(
        alternative.scope,
        alternative.implicit_scope_ordinal,
        alternative.body,
        implicit_ordinal,
        true);
    alternative.span =
        span_from(alternative_start, previous());
    result.alternatives.push_back(std::move(alternative));
  }
  expect_keyword("endcase", false, "FSIM-SV-PARSE-076");
  result.span = span_from(start, previous());
  return result;
}

void VerilogParser::parse_generate_branch(
  std::string& scope,
  std::size_t& implicit_scope_ordinal,
  GenerateBody& body,
  const std::size_t implicit_ordinal,
  const bool allow_direct_conditional_nesting) {
  const bool block = match_keyword("begin");
  if (block && match(TokenKind::Colon)) {
    scope = expect_identifier("generate block label").text;
    implicit_scope_ordinal = 0;
  } else {
    scope.clear();
    implicit_scope_ordinal = implicit_ordinal;
  }
  if (!block && allow_direct_conditional_nesting
      && (keyword("if") || keyword("case"))) {
    implicit_scope_ordinal = 0;
    if (match_keyword("if")) {
      body.generate_regions.push_back(
          parse_conditional_generate(previous(), implicit_ordinal));
    } else {
      (void)match_keyword("case");
      body.generate_regions.push_back(
          parse_selection_generate(previous(), implicit_ordinal));
    }
    return;
  }
  const SystemVerilogDeclaredNames::Scope block_names { declared_names_ };
  const auto parent_generate_ordinal = next_implicit_generate_scope_;
  next_implicit_generate_scope_ = 1;
  auto outer_dpi_exports = std::move(block_dpi_exports_);
  block_dpi_exports_.clear();
  const auto shadowed_at_entry = shadowed_callable_tokens_.size();
  ++generate_block_depth_;
  std::vector<std::string> local_names;
  std::vector<std::string> local_genvars;
  bool parsed_direct_item = false;
  while (!at_end()
      && !(block && keyword("end"))
      && (block || !parsed_direct_item)) {
    if (verilog_attribute_instance_start()) {
      parse_verilog_attribute_instances();
      continue;
    }
    parsed_direct_item = true;
    if (
        keyword("final")
        || (language_ == Language::Verilog2005
            && at(TokenKind::Identifier)
            && current().text == "final")) {
      body.processes.push_back(parse_final());
    } else if (is_declaration_start() && !instance_start()) {
      parse_generate_declaration(body, local_names);
    } else if (match_keyword("parameter")) {
      parse_generated_parameter_group(
          body, local_names, false, previous());
    } else if (match_keyword("localparam")) {
      parse_generated_parameter_group(
          body, local_names, true, previous());
    } else if (match_keyword("defparam")) {
        parse_defparam_declaration(
            body.verilog_defparams, previous());
    } else if (match_keyword("function")) {
        body.functions.push_back(parse_function(previous()));
    } else if (match_keyword("task")) {
        body.tasks.push_back(parse_task(previous()));
    } else if (match_keyword("typedef")) {
        const auto declaration = previous();
        if (keyword("class")) {
          add_class_declaration(
              body.systemverilog_classes,
              parse_class_forward_declaration(declaration, scope.empty() ? support::ScopedName{} : support::scoped_name(scope)),
              declaration);
        } else {
          parse_generate_typedef(body, local_names, declaration);
        }
    } else if (match_keyword("virtual")) {
        const auto qualifier = previous();
        if (match_keyword("class")) {
          add_class_declaration(
              body.systemverilog_classes,
              parse_class(previous(), scope.empty() ? support::ScopedName{} : support::scoped_name(scope), true),
              qualifier);
        } else {
          // A virtual interface variable of the block (IEEE 1800-2023 25.9).
          const auto declared = body.variables.size();
          parse_virtual_interface_declaration(
              body.variables, body.signals, {}, qualifier);
          for (auto index = declared; index < body.variables.size(); ++index) {
            ++current_generate_names_[body.variables[index].name];
            local_names.push_back(body.variables[index].name);
          }
        }
    } else if (match_keyword("interface")) {
        const auto qualifier = previous();
        if (match_keyword("class")) {
          (void)require_standard(
              "an interface class in a generate block",
              StandardRevision::SystemVerilog2023,
              previous(),
              "FSIM-SV-PARSE-387");
          add_class_declaration(
              body.systemverilog_classes,
              parse_class(previous(), scope.empty() ? support::ScopedName{} : support::scoped_name(scope), false, true),
              qualifier);
        } else {
          error(
              qualifier,
              "FSIM-SV-PARSE-387",
              "generated 'interface' must introduce a class declaration");
          skip_to_semicolon();
        }
    } else if (match_keyword("class")) {
        const auto declaration = previous();
        (void)require_standard(
            "a class declaration in a generate block",
            StandardRevision::SystemVerilog2005,
            declaration,
            "FSIM-SV-PARSE-348");
        add_class_declaration(
            body.systemverilog_classes,
            parse_class(declaration, scope.empty() ? support::ScopedName{} : support::scoped_name(scope)),
            declaration);
    } else if (match_keyword("genvar")) {
        parse_generated_genvar_declaration(body, local_genvars);
    } else if (match_keyword("alias")) {
        DesignUnit generated;
        parse_alias_statement(generated, previous());
        body.systemverilog_aliases.insert(
            body.systemverilog_aliases.end(),
            std::make_move_iterator(
                generated.systemverilog_aliases.begin()),
            std::make_move_iterator(
                generated.systemverilog_aliases.end()));
    } else if (at(TokenKind::Identifier)
        && (current().text == "sequence" || current().text == "property")) {
        // A sequence or property declared in a generate block (IEEE
        // 1800-2023 16.8, 16.12, 27.3) is visible in that block.
        const auto declaration_start = advance();
        auto declaration = parse_assertion_declaration(declaration_start,
            declaration_start.text == "sequence"
                ? SystemVerilogAssertionDeclarationKind::Sequence
                : SystemVerilogAssertionDeclarationKind::Property);
        if (std::ranges::any_of(body.systemverilog_assertion_declarations,
                [&](const SystemVerilogAssertionDeclaration& existing) {
                    return !declaration.name.empty()
                        && existing.name == declaration.name;
                })) {
            error(declaration_start, "FSIM-SV-SEM-192",
                "duplicate assertion declaration '" + declaration.name + "'");
        } else {
            body.systemverilog_assertion_declarations.push_back(
                std::move(declaration));
        }
    } else if (match_keyword("clocking")) {
        // A clocking block of a generate block (IEEE 1800-2023 14.3, 27.3);
        // a sequence or property declared in it joins the block's
        // assertion declarations.
        DesignUnit generated;
        parse_clocking_block(generated, previous(), false, &body);
        body.systemverilog_assertion_declarations.insert(
            body.systemverilog_assertion_declarations.end(),
            std::make_move_iterator(
                generated.systemverilog_assertion_declarations.begin()),
            std::make_move_iterator(
                generated.systemverilog_assertion_declarations.end()));
    } else if (match_keyword("let")) {
        DesignUnit generated;
        parse_let_declaration(generated, previous());
        body.systemverilog_lets.insert(
            body.systemverilog_lets.end(),
            std::make_move_iterator(generated.systemverilog_lets.begin()),
            std::make_move_iterator(generated.systemverilog_lets.end()));
    } else if (match_keyword("assign")) {
        auto assignments = parse_continuous_assignments(previous());
        body.concurrent_statements.insert(
            body.concurrent_statements.end(),
            std::make_move_iterator(assignments.begin()),
            std::make_move_iterator(assignments.end()));
    } else if ((program_generate_context_
                   || language_ == Language::SystemVerilog2017)
        && (keyword("$fatal") || keyword("$error")
            || keyword("$warning") || keyword("$info"))) {
        // An elaboration severity system task (IEEE 1800-2017 20.11).
        if (program_generate_context_) {
            (void)require_standard(
                "a program elaboration severity system task",
                StandardRevision::SystemVerilog2023,
                current(),
                "FSIM-SV-PARSE-381");
        }
        if (auto statement = parse_statement()) {
            body.concurrent_statements.push_back(std::move(*statement));
        }
    } else if (match(TokenKind::Semicolon)) {
        // An empty generate item (`if (0);`, IEEE 1800-2017 A.4.1.1;
        // generate_block_or_null in IEEE 1364-2005 12.4).
    } else if (is_gate_primitive()) {
        parse_gate_primitive(body.concurrent_statements,
            body.verilog_primitives, body.signals, { },
            &body.generate_regions);
    } else if (any_keyword({ "cmos", "rcmos", "nmos", "pmos", "rnmos",
                   "rpmos", "tran", "rtran", "tranif0", "tranif1",
                   "rtranif0", "rtranif1", "pullup", "pulldown" })) {
        parse_switch_primitive(body.concurrent_statements,
            body.verilog_primitives, body.signals, { });
    } else if (
        keyword("always") || keyword("always_ff")
        || keyword("always_comb") || keyword("always_latch")) {
        body.processes.push_back(parse_always());
    } else if (keyword("initial")) {
        body.processes.push_back(parse_initial());
    } else if (match_keyword("if")) {
        body.generate_regions.push_back(
            parse_conditional_generate(previous()));
    } else if (match_keyword("for")) {
        body.generate_regions.push_back(
            parse_iterative_generate(previous()));
    } else if (match_keyword("case")) {
        body.generate_regions.push_back(
            parse_selection_generate(previous()));
    } else if (keyword("begin")) {
        body.generate_regions.push_back(
            parse_static_generate_block());
    } else if (parse_generate_concurrent_assertion(body)) {
    } else if (instance_start()) {
        auto instances = parse_instances();
        // As a generated signal: a later port actual naming the instance
        // (an interface instance, IEEE 1800-2017 25.3) declares no
        // implicit net (6.10).
        for (const auto& instance : instances) {
          ++current_generate_names_[instance.name];
          local_names.push_back(instance.name);
        }
        body.instances.insert(
            body.instances.end(),
            std::make_move_iterator(instances.begin()),
            std::make_move_iterator(instances.end()));
    } else if (dpi_declaration_start("import")
        || dpi_declaration_start("export")) {
        // A DPI declaration in a generate block (IEEE 1800-2017 35.5.4)
        // is declared with its module's other subroutines.
        const bool import = dpi_declaration_start("import");
        const auto declaration = advance();
        // An export is in the scope of the function it exports (35.7), so
        // it is collected for the end of the block.
        parse_dpi_declaration(
            import ? generate_dpi_declarations_ : block_dpi_exports_,
            declaration,
            import ? SystemVerilogDpiDirection::Import
                   : SystemVerilogDpiDirection::Export,
            SystemVerilogDpiOwnerKind::DesignUnit, std::string { });
    } else {
        const auto unsupported = advance();
        error(
            unsupported,
            "FSIM-SV-UNSUPPORTED-021",
            "unsupported item in generated module body");
        skip_to_semicolon();
    }
  }
  if (block) {
    expect_keyword("end", false, "FSIM-SV-PARSE-063");
  }
  if (block && match(TokenKind::Colon)) {
    const auto end_label = expect_identifier(
        "generate block label after end");
    if (end_label.text != scope) {
      error(
          end_label,
          "FSIM-SV-PARSE-063",
          "generate end label does not match '" + scope + "'");
    }
  }
  for (const auto& local_name : local_names) {
    const auto found = current_generate_names_.find(local_name);
    if (found != current_generate_names_.end()
        && --found->second == 0) {
      current_generate_names_.erase(found);
    }
  }
  for (const auto& local_genvar : local_genvars) {
    const auto found = current_generate_names_.find(local_genvar);
    if (found != current_generate_names_.end()
        && --found->second == 0) {
      current_generate_names_.erase(found);
      declared_genvars_.erase(local_genvar);
    }
  }
  next_implicit_generate_scope_ = parent_generate_ordinal;
  finish_generate_block_dpi_exports(body, std::move(block_dpi_exports_));
  block_dpi_exports_ = std::move(outer_dpi_exports);
  --generate_block_depth_;
  // The module's callables of the same names read their own tokens again
  // (the service of the module's exports is generated at its end).
  while (shadowed_callable_tokens_.size() > shadowed_at_entry) {
    callable_type_tokens_[shadowed_callable_tokens_.back().first]
        = std::move(shadowed_callable_tokens_.back().second);
    shadowed_callable_tokens_.pop_back();
  }
}

void VerilogParser::parse_generate_typedef(
  GenerateBody& body,
  std::vector<std::string>& local_names,
  const Token& start) {
  DesignUnit parsed;
  parse_typedef(parsed, start);
  if (parsed.type_aliases.empty()) {
    return;
  }
  auto alias = std::move(parsed.type_aliases.front());
  const auto conflicts = [&](const std::string_view name) {
    return std::ranges::any_of(
               body.type_aliases,
               [&](const TypeAliasDeclaration& candidate) {
                 return candidate.name == name;
               })
        || std::ranges::any_of(
               body.constants,
               [&](const ParameterDeclaration& candidate) {
                 return candidate.name == name;
               })
        || std::ranges::any_of(
               body.signals,
               [&](const SignalDeclaration& candidate) {
                 return candidate.name == name;
               });
  };
  if (conflicts(alias.name)) {
    error(
        start,
        "FSIM-SV-SEM-124",
        "generated typedef '" + alias.name
            + "' conflicts with another generated declaration");
    return;
  }
  ++current_generate_names_[alias.name];
  local_names.push_back(alias.name);
  body.type_aliases.push_back(std::move(alias));
  for (auto& parameter : parsed.parameters) {
    if (conflicts(parameter.name)) {
      error(
          start,
          "FSIM-SV-SEM-124",
          "generated enum literal '" + parameter.name
              + "' conflicts with another generated declaration");
      continue;
    }
    ++current_generate_names_[parameter.name];
    local_names.push_back(parameter.name);
    body.constants.push_back(std::move(parameter));
  }
}

void VerilogParser::parse_generate_declaration(
  GenerateBody& body,
  std::vector<std::string>& local_names) {
  const auto start = current();
  const auto start_position = position();
  Type type = default_verilog_type();
  if (is_direction_keyword()) {
    error(
        current(),
        "FSIM-SV-UNSUPPORTED-022",
        "port directions are not legal generated local "
        "declarations");
    (void)parse_direction();
  }
  if (match_keyword("event")) {
    // A named event of a generate block (IEEE 1800-2017 15.5).
    set_systemverilog_builtin_type(type, support::SystemVerilogBuiltinType::event);
    type.domain = ValueDomain::Logic4;
  } else if (is_named_type_reference_start()) {
    type = parse_named_type();
  } else if (keyword("string") || keyword("chandle")) {
    // A string or chandle variable of a generate block (IEEE 1800-2023
    // 27.2, 6.16, 6.14).
    type = parse_parameter_type();
  } else {
    parse_optional_net_type(type);
    parse_optional_signedness(type);
    parse_optional_range(type);
  }
  std::optional<Delay> net_delay;
  if (match(TokenKind::Hash)) {
    net_delay = parse_verilog_delay(previous(), 3);
    if (type.systemverilog_net_kind != support::SystemVerilogNetKind::wire) {
      error(
          start,
          "FSIM-SV-SEM-110",
          "a net-declaration delay requires a wire net type");
    }
  }
  for (;;) {
    const auto name = expect_identifier(
        "generated local signal name");
    auto declaration_type = type;
    (void)parse_optional_container_dimension(declaration_type);
    const bool container_declaration =
        declaration_type.systemverilog_container.has_value();
    const bool class_handle_declaration = std::ranges::any_of(
        body.systemverilog_classes,
        [&](const SystemVerilogClassDeclaration& declaration) {
          return declaration.name == declaration_type.named_type;
        });
    std::optional<Expression> initializer;
    if (match(TokenKind::Assign)) {
      initializer = parse_expression();
    }
    // A handle of a class declared in the generate block (`C c = new();`) is
    // set at time zero like a module variable (IEEE 1800-2017 6.8, 8.7).
    std::optional<Expression> handle_initializer;
    if (initializer && class_handle_declaration && !container_declaration) {
      handle_initializer = std::move(initializer);
      initializer.reset();
    }
    const auto duplicate = std::find_if(
        body.signals.begin(),
        body.signals.end(),
        [&](const SignalDeclaration& signal) {
          return signal.name == name.text;
        });
    const auto duplicate_variable = std::find_if(
        body.variables.begin(),
        body.variables.end(),
        [&](const VariableDeclaration& variable) {
          return variable.name == name.text;
        });
    const bool parameter_conflict =
        std::any_of(
            body.constants.begin(),
            body.constants.end(),
            [&](const ParameterDeclaration& parameter) {
              return parameter.name == name.text;
            });
    const bool type_conflict = std::ranges::any_of(
        body.type_aliases,
        [&](const TypeAliasDeclaration& alias) {
          return alias.name == name.text;
        });
    if (type_conflict) {
      error(
          name,
          "FSIM-SV-SEM-124",
          "generated signal '" + name.text
              + "' conflicts with a typedef declaration");
    } else if (parameter_conflict) {
      error(
          name,
          "FSIM-SV-SEM-020",
          "generated signal '" + name.text
              + "' conflicts with a parameter declaration");
    } else if (duplicate != body.signals.end()
        || duplicate_variable != body.variables.end()) {
      error(
          name,
          "FSIM-SV-SEM-006",
          "duplicate generated signal declaration '"
              + name.text + "'");
    } else if (container_declaration || class_handle_declaration
        || declaration_type.domain == ValueDomain::String) {
      body.variables.emplace_back(
          name.text,
          std::move(declaration_type),
          std::move(initializer),
          span_from(start, previous()));
      body.variables.back().systemverilog_declared_order
          = systemverilog_source_order();
      ++current_generate_names_[name.text];
      local_names.push_back(name.text);
    } else {
      body.signals.push_back({
          name.text,
          std::move(declaration_type),
          PortDirection::Unknown,
          false,
          span_from(start, previous()),
          net_delay});
      body.signals.back().systemverilog_declared_order
          = systemverilog_source_order();
      ++current_generate_names_[name.text];
      local_names.push_back(name.text);
    }
    if (initializer
        && type.systemverilog_net_kind == support::SystemVerilogNetKind::wire
        && !container_declaration) {
      Statement driver;
      driver.kind = StatementKind::Assignment;
      driver.assignment_kind = AssignmentKind::Continuous;
      driver.target = Expression{
          ExpressionKind::Identifier, name.text, {}, name.span};
      driver.value = std::move(*initializer);
      driver.span = span_from(name, previous());
      driver.systemverilog_source_order = systemverilog_source_order();
      body.concurrent_statements.push_back(std::move(driver));
    } else if ((initializer && !container_declaration
                   && declaration_type.domain != ValueDomain::String)
        || handle_initializer) {
      // A variable initializer sets the generated variable at time zero
      // (IEEE 1800-2017 6.8), as for a module variable.
      Statement assignment;
      assignment.kind = StatementKind::Assignment;
      assignment.assignment_kind = AssignmentKind::Blocking;
      assignment.target = Expression{
          ExpressionKind::Identifier, name.text, {}, name.span};
      assignment.value = handle_initializer
          ? std::move(*handle_initializer) : std::move(*initializer);
      assignment.span = span_from(name, previous());
      Process process;
      process.kind = ProcessKind::Initial;
      process.name = "$declaration_initializer_" + name.text;
      process.declaration_initializer = true;
      process.systemverilog_source_order = systemverilog_source_order();
      process.statements.push_back(std::move(assignment));
      process.span = process.statements.front().span;
      body.processes.push_back(std::move(process));
    }
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after generated declaration",
      "FSIM-SV-PARSE-008");
  if (position() == start_position && !at_end()) {
    // An unrecognized item must not stall the generate body's item loop.
    (void)advance();
  }
}

void VerilogParser::parse_generated_parameter_group(
  GenerateBody& body,
  std::vector<std::string>& local_names,
  const bool local,
  const Token& start) {
  // Verilog-2005 admits only local parameters in a generate block (IEEE
  // 1364-2005 12.4); SystemVerilog treats `parameter` there as local.
  if (!local && language_ == Language::Verilog2005) {
    error(
        start,
        "FSIM-VERILOG-SEM-015",
        "a generate block parameter must be a localparam in Verilog-2005");
  }
  const auto type = parse_parameter_type();
  const bool signing_only = parameter_signing_only_;
  for (;;) {
    const auto name = expect_identifier(
        local
            ? "generated localparam name"
            : "generated parameter name");
    Expression value;
    if (match(TokenKind::Assign)) {
      value = signed_parameter_value(parse_expression(), signing_only,
          type.is_signed);
    } else {
      error(
          current(),
          "FSIM-SV-PARSE-050",
          "value parameters require a default constant expression");
    }
    const bool signal_conflict =
        std::any_of(
            body.signals.begin(),
            body.signals.end(),
            [&](const SignalDeclaration& signal) {
              return signal.name == name.text;
            });
    const bool duplicate =
        std::any_of(
            body.constants.begin(),
            body.constants.end(),
            [&](const ParameterDeclaration& parameter) {
              return parameter.name == name.text;
            });
    const bool type_conflict = std::ranges::any_of(
        body.type_aliases,
        [&](const TypeAliasDeclaration& alias) {
          return alias.name == name.text;
        });
    if (type_conflict) {
      error(
          name,
          "FSIM-SV-SEM-124",
          "generated parameter '" + name.text
              + "' conflicts with a typedef declaration");
    } else if (signal_conflict) {
      error(
          name,
          "FSIM-SV-SEM-020",
          "generated parameter '" + name.text
              + "' conflicts with a signal declaration");
    } else if (duplicate) {
      error(
          name,
          "FSIM-SV-SEM-017",
          "duplicate generated parameter declaration '"
              + name.text + "'");
    } else {
      body.constants.push_back(ParameterDeclaration{
          name.text,
          type,
          std::move(value),
          true,
          cover(start.span, previous().span),
          ParameterKind::Value,
          std::nullopt});
      declared_names_.declare(name.text, SystemVerilogDeclaredNames::Kind::constant);
      ++current_generate_names_[name.text];
      local_names.push_back(name.text);
    }
    if (!match(TokenKind::Comma)) {
      break;
    }
  }
  expect(
      TokenKind::Semicolon,
      "';' after generated parameter declaration",
      "FSIM-SV-PARSE-051");
}

Expression VerilogParser::signed_parameter_value(Expression value,
    const bool signing_only, const bool is_signed) {
  // A parameter declared with only a signing takes its value's range with
  // that signing (IEEE 1800-2017 6.20.2).
  // A real value keeps its real type.
  const auto real_valued = [](const auto& self,
                               const Expression& expression) -> bool {
    if (expression.kind == ExpressionKind::IntegerLiteral
        && expression.systemverilog_decimal_literal) {
      return true;
    }
    if (expression.kind == ExpressionKind::Call
        && (expression.text == "$itor" || expression.text == "$bitstoreal"
            || expression.text == "$realtime")) {
      return true;
    }
    return std::ranges::any_of(expression.operands,
        [&](const Expression& operand) { return self(self, operand); });
  };
  if (!signing_only || real_valued(real_valued, value)) {
    return value;
  }
  const auto span = value.span;
  return Expression{ExpressionKind::Call,
      is_signed ? "$signed" : "$unsigned", {std::move(value)}, span};
}

Type VerilogParser::parse_parameter_type() {
  auto parsed = [this]() -> Type {
    parameter_signing_only_ = false;
    if (at(TokenKind::Identifier)
        && declaration_word_standard(current().text)
        && !keyword_reserved(keyword_set_, current().text)
        && contains_word(
            {"bit", "byte", "chandle", "int", "interconnect", "logic",
             "longint", "shortint", "shortreal", "signed",
             "string", "unsigned", "uwire"},
            current().text)) {
      const auto later_type = advance();
      (void)require_standard(
          "parameter type '" + later_type.text + "'",
          *declaration_word_standard(later_type.text),
          later_type);
      Type type;
      if (!apply_systemverilog_integral_type(type, later_type.text)) {
        type = Type{
            later_type.text == "string" ? ValueDomain::String
                                        : ValueDomain::Logic4,
            { },
            std::nullopt,
            later_type.text != "unsigned"};
        set_systemverilog_type_keyword(type, later_type.text);
      }
      const auto descriptor =
          systemverilog_integral_type_descriptor(later_type.text);
      if (!descriptor || !descriptor->fixed_width) parse_optional_range(type);
      return type;
    }
    if (keyword("struct") || keyword("union")) {
      return parse_systemverilog_aggregate_type();
    }
    if (keyword("enum")) {
      return parse_systemverilog_enum_type();
    }
    Type type{
        ValueDomain::Integer,
        "implicit",
        std::nullopt,
        true};
    if (keyword("string")) {
      (void)advance();
      set_systemverilog_builtin_type(type, support::SystemVerilogBuiltinType::string);
      type.domain = ValueDomain::String;
      type.is_signed = false;
      skip_packed_dimensions_over(type);
      return type;
    }
    if (keyword("chandle")) {
      const auto token = advance();
      set_systemverilog_type_keyword(type, token.text);
      type.domain = ValueDomain::Bit2;
      type.is_signed = false;
      type.systemverilog_scalar = SystemVerilogScalarKind::Chandle;
      skip_packed_dimensions_over(type);
      return type;
    }
    if (keyword("event")) {
      (void)advance();
      set_systemverilog_builtin_type(type, support::SystemVerilogBuiltinType::event);
      type.domain = ValueDomain::Logic4;
      type.is_signed = false;
      skip_packed_dimensions_over(type);
      return type;
    }
    if (keyword("shortreal") || keyword("real")
        || keyword("realtime")) {
      const auto token = advance();
      set_systemverilog_type_keyword(type, token.text);
      type.domain = ValueDomain::Bit2;
      type.is_signed = true;
      type.systemverilog_scalar =
          token.text == "shortreal"
              ? SystemVerilogScalarKind::ShortReal
          : token.text == "real"
              ? SystemVerilogScalarKind::Real
              : SystemVerilogScalarKind::Realtime;
      skip_packed_dimensions_over(type);
      return type;
    }
    if (keyword("bit") || keyword("logic") || keyword("reg")
        || keyword("byte") || keyword("shortint") || keyword("int")
        || keyword("longint") || keyword("integer") || keyword("time")) {
      const auto token = advance();
      (void)apply_systemverilog_integral_type(type, token.text);
    } else if (
        keyword("signed") || keyword("unsigned")
        || at(TokenKind::LeftBracket)) {
      const bool signing_only = !at(TokenKind::LeftBracket);
      set_systemverilog_builtin_type(type, support::SystemVerilogBuiltinType::logic);
      type.domain = ValueDomain::Logic4;
      type.is_signed = false;
      parse_optional_signedness(type);
      parse_optional_range(type);
      // A signing without a range takes the range of the parameter's final
      // value (IEEE 1800-2017 6.20.2).
      if (signing_only && !type.packed_range && !type.packed_range_expression
          && type.systemverilog_packed_dimensions.empty()) {
        set_systemverilog_type_name(type, "implicit");
        type.implicit_type = true;
        type.signing_written = true;
        type.domain = ValueDomain::Integer;
        parameter_signing_only_ = true;
      }
      return type;
    } else if (is_named_type_reference_start()) {
      auto named_type = parse_named_type();
      parse_optional_range(named_type);
      return named_type;
    } else {
      // No data type was written (IEEE 1800-2023 6.20.2): the spelling is
      // a placeholder, and a user type named `implicit` is a named type.
      type.implicit_type = true;
    }
    parse_optional_signedness(type);
    if (type.implicit_type
        || support::systemverilog_integer_vector(
            type.systemverilog_builtin)) {
      parse_optional_range(type);
    } else {
      // An integer atom takes no packed dimensions (7.4.1).
      skip_packed_dimensions_over(type);
    }
    return type;
  }();
  return parsed;
}

Type VerilogParser::parse_type_parameter_actual() {
  if (auto operator_type = parse_type_operator_type()) {
    return std::move(*operator_type);
  }
  if (at(TokenKind::Identifier)
      && !keyword_reserved(keyword_set_, current().text)) {
    if (auto expanded = parse_named_packed_array_type()) {
      return std::move(*expanded);
    }
    auto named = parse_named_type();
    // `foo_t [1:0]`: packed dimensions of a named type (6.20.3, 7.4.1).
    if (at(TokenKind::LeftBracket)) {
      parse_named_type_dimensions(named);
    }
    return named;
  }
  if (keyword("string") || keyword("chandle")) {
    return parse_parameter_type();
  }
  if (keyword("virtual")) {
    const auto start = advance();
    return parse_virtual_interface_type(start);
  }
  if (keyword("byte") || keyword("shortint")
      || keyword("longint") || keyword("time")
      || keyword("shortreal") || keyword("real")
      || keyword("realtime")
      || keyword("integer") || keyword("int")
      || keyword("logic") || keyword("reg") || keyword("bit")
      || keyword("struct") || keyword("union") || keyword("enum")
      || keyword("signed") || keyword("unsigned")
      || at(TokenKind::LeftBracket)) {
    return parse_parameter_type();
  }
  const auto unsupported = advance();
  error(
      unsupported,
      "FSIM-SV-UNSUPPORTED-019",
      "bounded type parameters require an integral built-in or visible "
      "named packed type");
  return {};
}

void VerilogParser::add_parameter(
  DesignUnit& unit,
  ParameterDeclaration parameter,
  const Token& name) {
  if (parameter.kind == ParameterKind::Type
      && std::ranges::any_of(
          unit.type_aliases,
          [&](const TypeAliasDeclaration& alias) {
              return alias.name == parameter.name;
          })) {
    error(
        name,
        "FSIM-SV-SEM-055",
        "type parameter '" + parameter.name
            + "' conflicts with a typedef declaration");
    return;
  }
  if (declared_genvars_.contains(parameter.name)) {
    error(
        name,
        "FSIM-SV-SEM-022",
        "parameter '" + parameter.name
            + "' conflicts with a genvar declaration");
    return;
  }
  const auto object_conflict =
      std::any_of(
          unit.ports.begin(),
          unit.ports.end(),
          [&](const SignalDeclaration& declaration) {
            return declaration.name == parameter.name;
          })
      || std::any_of(
          unit.signals.begin(),
          unit.signals.end(),
          [&](const SignalDeclaration& declaration) {
            return declaration.name == parameter.name;
          });
  if (object_conflict) {
    error(
        name,
        "FSIM-SV-SEM-020",
        "parameter '" + parameter.name
            + "' conflicts with a port or signal declaration");
    return;
  }
  if (std::any_of(
          unit.parameters.begin(),
          unit.parameters.end(),
          [&](const ParameterDeclaration& existing) {
            return existing.name == parameter.name;
          })) {
    error(
        name,
        "FSIM-SV-SEM-017",
        "duplicate parameter declaration '" + parameter.name + "'");
    return;
  }
  if (parameter.kind == ParameterKind::Value) {
    declared_names_.declare(parameter.name,
        SystemVerilogDeclaredNames::Kind::constant);
  } else {
    declared_names_.declare(parameter.name, SystemVerilogDeclaredNames::Kind::type);
  }
  unit.parameters.push_back(std::move(parameter));
}

void VerilogParser::parse_parameter_group(
  DesignUnit& unit,
  const bool local,
  const bool port_list,
  const Token& start,
  const bool class_list) {
  bool type_parameter = match_keyword("type");
  if (!type_parameter && at(TokenKind::Identifier)
      && current().text == "type") {
    const auto type_token = advance();
    (void)require_standard(
        "a type parameter",
        StandardRevision::SystemVerilog2005,
        type_token);
    type_parameter = true;
  }
  const bool implicit_value_type =
      !type_parameter && at(TokenKind::Identifier)
      && current(1).kind == TokenKind::Assign;
  auto type =
      type_parameter || implicit_value_type
          ? Type{} : parse_parameter_type();
  const bool signing_only = !type_parameter && !implicit_value_type
      && parameter_signing_only_;
  if (implicit_value_type) {
    set_systemverilog_type_name(type, "implicit");
    type.implicit_type = true;
    type.domain = ValueDomain::Integer;
    type.is_signed = true;
  }
  for (;;) {
    const auto name = expect_identifier(
        local ? "localparam name" : "parameter name");
    // An unpacked array parameter (IEEE 1800-2017 6.20.2) is kept as a
    // constant container object initialized by its value.
    // A parameter of a typedef'd unpacked array type (`typedef logic [9:0]
    // t [0:7]; localparam t P = ...;`) is one too.
    const auto typedef_array = [&]() -> std::optional<Type> {
      if (type.systemverilog_container) return type;
      if (type.named_type.empty()) return std::nullopt;
      const auto found = packed_typedef_types_.find(named_type_name(type));
      if (found == packed_typedef_types_.end()
          || !found->second.systemverilog_container) {
        return std::nullopt;
      }
      return found->second;
    }();
    // One of another unit's package keeps its name, which elaboration
    // resolves.
    const bool imported_array = !typedef_array && !type.named_type.empty()
        && imported_member(named_type_name(type))
            == SystemVerilogPackageMember::unpacked_type;
    if (!type_parameter && !class_list
        && language_ == Language::SystemVerilog2017
        && (at(TokenKind::LeftBracket) || typedef_array || imported_array)) {
      auto container_type = at(TokenKind::LeftBracket) || !typedef_array
          ? type
          : *typedef_array;
      if (at(TokenKind::LeftBracket)) {
        (void)parse_optional_container_dimension(container_type);
      }
      std::optional<Expression> initializer;
      if (match(TokenKind::Assign)) {
        initializer = parse_expression();
      } else if (!port_list || local) {
        // A parameter port without a default must be overridden by every
        // instance (IEEE 1800-2017 6.20.1).
        error(
            current(),
            "FSIM-SV-PARSE-050",
            "value parameters require a default constant expression");
      }
      if (container_type.systemverilog_container || imported_array) {
        unit_container_names_.insert(name.text);
        VariableDeclaration variable {
            name.text,
            std::move(container_type),
            std::move(initializer),
            cover(start.span, previous().span) };
        variable.systemverilog_const = true;
        variable.systemverilog_named_container = imported_array;
        variable.systemverilog_parameter = !local;
        variable.systemverilog_local_parameter = local;
        unit.variables.push_back(std::move(variable));
      }
      if (!match(TokenKind::Comma)) {
        break;
      }
      if (port_list
          && (keyword("parameter") || keyword("localparam"))) {
        break;
      }
      continue;
    }
    // An unpacked array value parameter of a class (`T A[2]`, IEEE
    // 1800-2017 8.25, 6.20.2) keeps its dimensions in its type.
    auto parameter_type = type;
    if (class_list && !type_parameter && at(TokenKind::LeftBracket)) {
      (void)parse_optional_container_dimension(parameter_type);
    }
    Expression value;
    std::optional<Type> default_type;
    if (match(TokenKind::Assign)) {
      if (type_parameter) {
        auto imported = import_interface_type(unit);
        if (imported && at(TokenKind::LeftBracket)) {
          // `if0.rq_t [1:0]`: a packed array of the interface type.
          auto element = *imported;
          if (element.packed_range
              || aggregate_width_expression(element, current().span)) {
            imported = packed_array_of_type(element, current().span);
          } else {
            parse_optional_range(*imported);
          }
        }
        if (imported && local) {
          // A local type parameter naming an interface type is a typedef of
          // it (IEEE 1800-2017 6.20.3).
          TypeAliasDeclaration alias;
          alias.name = name.text;
          alias.type = std::move(*imported);
          alias.span = cover(start.span, previous().span);
          alias.declaration_kind = TypeDeclarationKind::SystemVerilogTypedef;
          unit.type_aliases.push_back(std::move(alias));
          packed_typedef_types_.insert_or_assign(
              support::scoped_name(name.text), unit.type_aliases.back().type);
          if (!match(TokenKind::Comma)) {
            break;
          }
          continue;
        }
        default_type = imported ? std::move(*imported)
                                : parse_type_parameter_actual();
      } else {
        value = signed_parameter_value(parse_expression(), signing_only,
            type.is_signed);
      }
    } else if (!type_parameter
        && !((port_list || class_list) && !local
            && language_ == Language::SystemVerilog2017)) {
      // IEEE 1800-2017 6.20.1: a parameter port without a default must be
      // overridden by every instance.
      error(
          current(),
          "FSIM-SV-PARSE-050",
          "value parameters require a default constant expression");
    }
    // An untyped parameter takes the type of its final value (IEEE
    // 1800-2017 6.20.2); a string literal is an integral value (5.9).
    auto declared_type = std::move(parameter_type);
    ParameterDeclaration declaration{
        name.text,
        std::move(declared_type),
        std::move(value),
        local,
        cover(start.span, previous().span),
        type_parameter
            ? ParameterKind::Type
            : ParameterKind::Value,
        std::move(default_type)};
    add_parameter(unit, std::move(declaration), name);
    if (!match(TokenKind::Comma)) {
      break;
    }
    if (verilog_attribute_instance_start()) {
        parse_verilog_attribute_instances();
    }
    // In a SystemVerilog parameter port list a data type or `type` after a
    // comma starts a new parameter declaration (IEEE 1800-2017 A.1.3).
    const bool next_class_parameter =
        (class_list
            || (port_list && language_ == Language::SystemVerilog2017))
        && (keyword("type") || keyword("string")
            || keyword("chandle")
            || keyword("struct") || keyword("union") || keyword("enum")
            || keyword("int") || keyword("integer") || keyword("logic")
            || keyword("bit") || keyword("byte") || keyword("shortint")
            || keyword("longint") || keyword("reg") || keyword("real")
            || keyword("shortreal") || keyword("realtime")
            || keyword("time") || keyword("signed")
            || keyword("unsigned")
            || is_net_type_keyword()
            || is_named_type_reference_start());
    if (port_list
        && (keyword("parameter") || keyword("localparam")
            || next_class_parameter)) {
      break;
    }
  }
  if (!port_list) {
    expect(
        TokenKind::Semicolon,
        "';' after parameter declaration",
        "FSIM-SV-PARSE-051");
  }
}

void VerilogParser::parse_parameter_port_list(
  DesignUnit& unit,
  const Token& hash,
  const bool class_list) {
  expect(
      TokenKind::LeftParen,
      class_list
          ? "'(' after class parameter '#'"
          : "'(' after module parameter '#'",
      "FSIM-SV-PARSE-052");
  // A declaration without a keyword keeps the kind of the previous one, so
  // items after `localparam` stay local until the next `parameter`
  // (IEEE 1800-2017 6.20.1).
  bool previous_local = false;
  while (!at_end() && !at(TokenKind::RightParen)) {
      const auto item_start = index_;
      if (verilog_attribute_instance_start()) {
          parse_verilog_attribute_instances();
      } else if (match_keyword("parameter")) {
          previous_local = false;
          parse_parameter_group(
              unit, false, true, previous(), class_list);
      } else if (match_keyword("localparam")) {
          previous_local = true;
          parse_parameter_group(
              unit, true, true, previous(), class_list);
      } else if (class_list || language_ == Language::SystemVerilog2017) {
          // IEEE 1800-2017 A.1.3: a parameter port list may begin with a
          // param assignment, a data type, or `type` without `parameter`.
          parse_parameter_group(
              unit, previous_local, true, current(), class_list);
          if (index_ == item_start) {
              // Not a parameter declaration (an error was reported); skip
              // the item so the list still makes progress.
              while (!at_end() && !at(TokenKind::Comma)
                  && !at(TokenKind::RightParen)) {
                  advance();
              }
              (void)match(TokenKind::Comma);
          }
      } else {
          error(
              current(),
              "FSIM-SV-PARSE-053",
              "a module parameter port list item must begin with parameter "
              "or localparam");
          while (!at_end() && !at(TokenKind::Comma)
              && !at(TokenKind::RightParen)) {
              advance();
          }
          (void)match(TokenKind::Comma);
      }
  }
  expect(
      TokenKind::RightParen,
      class_list
          ? "')' after class parameter port list"
          : "')' after module parameter port list",
      "FSIM-SV-PARSE-054");
  (void)hash;
}

std::vector<SystemVerilogCheckerInstance>
VerilogParser::parse_checker_instances()
{
  const auto declaration = expect_identifier("instantiated checker name");
  std::vector<SystemVerilogCheckerInstance> instances;
  const auto actual_tokens = [&] {
    std::vector<Token> result;
    int parentheses { };
    int brackets { };
    int braces { };
    while (!at_end()) {
      if (parentheses == 0 && brackets == 0 && braces == 0
          && (at(TokenKind::Comma) || at(TokenKind::RightParen))) {
        break;
      }
      const auto token = advance();
      if (token.kind == TokenKind::LeftParen) {
        ++parentheses;
      } else if (token.kind == TokenKind::RightParen && parentheses != 0) {
        --parentheses;
      } else if (token.kind == TokenKind::LeftBracket) {
        ++brackets;
      } else if (token.kind == TokenKind::RightBracket && brackets != 0) {
        --brackets;
      } else if (token.kind == TokenKind::LeftBrace) {
        ++braces;
      } else if (token.kind == TokenKind::RightBrace && braces != 0) {
        --braces;
      }
      result.push_back(token);
    }
    return result;
  };

  do {
    SystemVerilogCheckerInstance instance;
    instance.declaration_name = declaration.text;
    if (!at(TokenKind::Identifier)) {
      error(
          current(),
          "FSIM-SV-PARSE-372",
          "expected a checker instance name");
      skip_to_semicolon();
      break;
    }
    const auto instance_name = advance();
    instance.name = instance_name.text;
    expect(
        TokenKind::LeftParen,
        "'(' after checker instance name",
        "FSIM-SV-PARSE-373");
    bool saw_named { };
    bool saw_ordered { };
    while (!at_end() && !at(TokenKind::RightParen)) {
      SystemVerilogCheckerConnection connection;
      const auto connection_start = current();
      if (match(TokenKind::Dot)) {
        saw_named = true;
        if (match(TokenKind::Star)) {
          connection.formal_name = "*";
          connection.span = span_from(connection_start, previous());
        } else {
          const auto formal = expect_identifier("checker formal name");
          connection.formal_name = formal.text;
          if (match(TokenKind::LeftParen)) {
            connection.actual_tokens = actual_tokens();
            connection.open = connection.actual_tokens.empty();
            expect(
                TokenKind::RightParen,
                "')' after named checker connection",
                "FSIM-SV-PARSE-374");
          } else {
            connection.actual_tokens.push_back(formal);
          }
          connection.span = span_from(connection_start, previous());
        }
      } else {
        saw_ordered = true;
        connection.actual_tokens = actual_tokens();
        connection.open = connection.actual_tokens.empty();
        connection.span = connection.actual_tokens.empty()
            ? connection_start.span
            : span_from(
                connection.actual_tokens.front(),
                connection.actual_tokens.back());
      }
      if (saw_named && saw_ordered) {
        error(
            connection_start,
            "FSIM-SV-SEM-252",
            "checker connections cannot mix ordered and named forms");
      }
      instance.connections.push_back(std::move(connection));
      if (!match(TokenKind::Comma)) {
        break;
      }
    }
    expect(
        TokenKind::RightParen,
        "')' after checker connections",
        "FSIM-SV-PARSE-375");
    instance.span = span_from(declaration, previous());
    instances.push_back(std::move(instance));
  } while (match(TokenKind::Comma));
  expect(
      TokenKind::Semicolon,
      "';' after checker instance",
      "FSIM-SV-PARSE-376");
  return instances;
}

std::vector<Instance> VerilogParser::parse_instances() {
  const auto start = expect_identifier("instantiated module name");
  Instance common;
  common.unit_name = start.text;
  common.drive_strength =
      parse_verilog_drive_strength("UDP instance");
  if (match(TokenKind::Hash)) {
    const auto hash = previous();
    if (at(TokenKind::LeftParen)) {
      parse_parameter_overrides(common, hash);
    } else {
      common.udp_delay = parse_verilog_delay(hash, 3);
    }
  }
  std::vector<Instance> instances;
  do {
  Instance instance = common;
  if (at(TokenKind::Identifier)) {
    instance.name = advance().text;
  } else {
    instance.anonymous = true;
    instance.name = "$udp$" + std::to_string(start.span.begin.offset)
        + "$" + std::to_string(instances.size());
  }
  // Each instance-array dimension (`bus[A-1:0][B-1:0]`, IEEE 1800-2017
  // 23.3.2); all but the last expand during elaboration.
  std::vector<std::pair<Expression, Expression>> array_ranges;
  std::optional<Token> last_range;
  while (match(TokenKind::LeftBracket)) {
    const auto range = previous();
    last_range = range;
    auto left_expression = parse_expression();
    Expression right_expression;
    if (at(TokenKind::RightBracket)) {
      // A C-style size `[N]` declares the range `[0:N-1]` (IEEE 1800-2017
      // 23.3.3.5).
      right_expression = Expression{
          ExpressionKind::Binary, "-",
          {std::move(left_expression),
           Expression{ExpressionKind::IntegerLiteral, "1", {}, range.span}},
          range.span};
      left_expression
          = Expression{ExpressionKind::IntegerLiteral, "0", {}, range.span};
    } else {
      expect(
          TokenKind::Colon,
          "':' in instance-array range",
          "FSIM-SV-PARSE-217");
      right_expression = parse_expression();
    }
    expect(
        TokenKind::RightBracket,
        "']' after instance-array range",
        "FSIM-SV-PARSE-218");
    array_ranges.emplace_back(
        std::move(left_expression), std::move(right_expression));
  }
  if (!array_ranges.empty()) {
    const auto range = *last_range;
    for (std::size_t dimension = 0;
         dimension + 1U < array_ranges.size(); ++dimension) {
      instance.outer_array_ranges.push_back(
          std::move(array_ranges[dimension]));
    }
    auto left_expression = std::move(array_ranges.back().first);
    auto right_expression = std::move(array_ranges.back().second);
    const auto literal_value =
        [&](auto& self,
            const Expression& expression)
            -> std::optional<std::int64_t> {
          if (expression.kind == ExpressionKind::IntegerLiteral) {
            return detail::decimal_i64(expression.text);
          }
          if (expression.kind == ExpressionKind::Binary
              && expression.operands.size() == 2
              && (expression.text == "+" || expression.text == "-")) {
            const auto lhs = self(self, expression.operands[0]);
            const auto rhs = self(self, expression.operands[1]);
            if (lhs && rhs && std::abs(*lhs) < (std::int64_t{1} << 40)
                && std::abs(*rhs) < (std::int64_t{1} << 40)) {
              return expression.text == "+" ? *lhs + *rhs : *lhs - *rhs;
            }
            return std::nullopt;
          }
          if (expression.kind == ExpressionKind::Unary
              && expression.operands.size() == 1
              && (expression.text == "+" || expression.text == "-")) {
            const auto operand = self(self, expression.operands.front());
            if (!operand
                || (expression.text == "-"
                    && *operand
                        == std::numeric_limits<std::int64_t>::min())) {
              return std::nullopt;
            }
            return expression.text == "-" ? -*operand : *operand;
          }
          return std::nullopt;
        };
    const auto left = literal_value(literal_value, left_expression);
    const auto right = literal_value(literal_value, right_expression);
    if (!left || !right) {
      // Bounds that name parameters expand during elaboration.
      instance.array_left = std::move(left_expression);
      instance.array_right = std::move(right_expression);
    } else {
      const auto distance = support::index_distance(*left, *right);
      if (distance >= maximum_instance_array_elements) {
        error(
            range,
            "FSIM-SV-SEM-121",
            "materializing the instance array would exceed the 256 MiB "
            "frontend owning-storage budget");
      } else {
        for (std::uint64_t ordinal = 0;
             ordinal <= distance; ++ordinal) {
          instance.array_indices.push_back(
              *left >= *right
                  ? *left - static_cast<std::int64_t>(ordinal)
                  : *left + static_cast<std::int64_t>(ordinal));
        }
      }
    }
  }
  instance.unconnected_drive = current_unconnected_drive_;
  expect(
      TokenKind::LeftParen, "'(' after instance name",
      "FSIM-SV-PARSE-034");
  // An empty positional entry, as in `m u(a, , b);` or `m u(,);`, leaves
  // that port unconnected (IEEE 1800-2017 23.3.2.1).
  bool after_comma = false;
  const auto saved_context = std::exchange(implicit_net_context_, true);
  while (!at_end() && (after_comma || !at(TokenKind::RightParen))) {
    PortConnection connection;
    if (verilog_attribute_instance_start()) {
      parse_verilog_attribute_instances();
    }
    const auto connection_start = current();
    if (at(TokenKind::Comma) || at(TokenKind::RightParen)) {
      connection.kind = PortActualKind::Open;
      connection.value.span = connection_start.span;
    } else if (match(TokenKind::Dot)) {
      if (match(TokenKind::Star)) {
        connection.port = "*";
        connection.value.kind = ExpressionKind::Identifier;
        connection.value.text = "*";
        connection.value.span = previous().span;
      } else {
        const auto port = expect_identifier("port name");
        connection.port = port.text;
        if (match(TokenKind::LeftParen)) {
          if (!at(TokenKind::RightParen)) {
            connection.value = parse_expression();
          } else {
            connection.kind = PortActualKind::Open;
          }
          expect(
              TokenKind::RightParen, "')' after named port connection",
              "FSIM-SV-PARSE-036");
        } else {
          connection.value.kind = ExpressionKind::Identifier;
          connection.value.text = port.text;
          connection.value.span = port.span;
        }
      }
    } else {
      connection.value = parse_expression();
    }
    connection.span = cover(connection_start.span, previous().span);
    instance.connections.push_back(std::move(connection));
    if (!match(TokenKind::Comma)) {
      break;
    }
    after_comma = true;
  }
  implicit_net_context_ = saved_context;
  expect(
      TokenKind::RightParen, "')' after instance connections",
      "FSIM-SV-PARSE-037");
  instance.span = span_from(start, previous());
  instances.push_back(std::move(instance));
  } while (match(TokenKind::Comma));
  expect(
      TokenKind::Semicolon, "';' after module or UDP instance",
      "FSIM-SV-PARSE-038");
  return instances;
}

// A concurrent assertion item of a generate block (IEEE 1800-2017 27.3,
// 16.14); it is resolved into a process of the block with the module's
// assertion context.
bool VerilogParser::parse_generate_concurrent_assertion(GenerateBody& body)
{
  if (language_ == Language::SystemVerilog2017 && keyword("default")
      && keyword("disable", 1) && keyword("iff", 2)) {
    const auto start = advance();
    parse_default_disable(body.systemverilog_default_disable_tokens, start);
    return true;
  }
  const bool labeled = at(TokenKind::Identifier) && at(TokenKind::Colon, 1)
      && at(TokenKind::Identifier, 2)
      && contains_word({ "assert", "assume", "cover", "restrict" },
          current(2).text);
  const bool direct = at(TokenKind::Identifier)
      && contains_word({ "assert", "assume", "cover", "restrict" },
          current().text);
  if (language_ != Language::SystemVerilog2017 || (!labeled && !direct)) {
    return false;
  }
  const auto directive_offset = labeled ? 3U : 1U;
  // Only `assert property (...)` and its kin; immediate and deferred
  // assertions stay procedural.
  if (!keyword("property", directive_offset)
      && !keyword("sequence", directive_offset)) {
    return false;
  }
  std::optional<Token> label;
  if (labeled) {
    label = advance();
    advance();
  }
  const auto directive = advance();
  const auto assertion_kind = directive.text == "assert"
      ? SystemVerilogConcurrentAssertionKind::Assert
      : directive.text == "assume"
      ? SystemVerilogConcurrentAssertionKind::Assume
      : directive.text == "cover"
      ? SystemVerilogConcurrentAssertionKind::Cover
      : SystemVerilogConcurrentAssertionKind::Restrict;
  auto parsed = parse_concurrent_assertion(
      directive, assertion_kind, std::move(label));
  declare_inline_property(parsed, body.systemverilog_assertion_declarations);
  body.systemverilog_concurrent_assertions.push_back(std::move(parsed));
  return true;
}

}  // namespace fsim::frontend
