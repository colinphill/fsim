// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "fsim/semantic/vhdl_block_guard.hpp"
#include "fsim/support/stack_growth.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fsim::app::application_detail {
namespace {

namespace vh = semantic::vhdl;

class VhdlExecutableBuilder final {
 public:
  VhdlExecutableBuilder(semantic::Model& model, vh::Hir& hir)
      : model_(model), hir_(hir) {}

  void add_design(const frontend::ParsedDesign& parsed) {
    // BD2 E1 R2: the HIR units are complete here and fill_unit appends none:
    // unit id -> first position, once.
    catch_up_units();
    for (std::size_t index = 0; index < parsed.units.size(); ++index) {
      const auto& input = parsed.units[index];
      if (input.language != frontend::Language::Vhdl2008) {
        continue;
      }
      const auto unit_id = semantic::UnitId::from_index(
          static_cast<std::uint32_t>(index));
      const auto position = unit_position(unit_id);
      if (!position) {
        throw std::logic_error{"missing VHDL HIR unit"};
      }
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_found = std::ranges::find_if(
            hir_.mutable_units(),
            [&](const vh::Unit& unit) { return unit.id == unit_id; });
        if (static_cast<std::size_t>(std::distance(
                hir_.mutable_units().begin(), old_found))
            != *position) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:add_design: HIR unit by "
              "id");
        }
      }
      fill_unit(input, hir_.mutable_units()[*position]);
    }
    rebuild_overload_sets();
    resolve_expression_names();
  }

 private:
  [[nodiscard]] semantic::SourceSpanId source(
      const frontend::SourceSpan& span) {
    return intern_semantic_span(model_, span);
  }

  [[nodiscard]] semantic::OriginId origin(
      const semantic::SourceSpanId span,
      const semantic::OriginId parent,
      const std::string_view detail) {
    return model_.add_origin(
        semantic::OriginKind::parsed, span, parent, std::string{detail});
  }

  [[nodiscard]] std::optional<semantic::ScopeId> parent_scope(
      const semantic::ScopeId scope) const noexcept {
    return model_.scopes()[scope.value()].parent;
  }

  [[nodiscard]] semantic::UnitId scope_unit(
      const semantic::ScopeId scope) const noexcept {
    return model_.scopes()[scope.value()].unit;
  }

  [[nodiscard]] vh::Name name(
      const std::string_view spelling,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope) {
      vh::Name result;
      result.spelling = std::string { spelling };
      result.canonical = support::canonical_vhdl_spelling(std::string { spelling });
      result.source = source(span);
      auto visible_scope = std::optional<semantic::ScopeId> { scope };
      // BD2 E1 R2: (scope, canonical name) -> first overload set; the sets
      // are fixed until rebuild_overload_sets.
      catch_up_overload_sets();
      while (visible_scope) {
          const auto found = overload_by_key_.find(
              Key { visible_scope->value(), 0U, 0U, result.canonical });
          if (semantic::detail::verify_lookup_shadow()) {
              // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
              const auto old_found = std::ranges::find_if(
                  hir_.overload_sets(), [&](const vh::OverloadSet& overload) {
                      return overload.scope == *visible_scope
                          && overload.canonical_name == result.canonical;
                  });
              const auto old_position = old_found == hir_.overload_sets().end()
                  ? hir_.overload_sets().size()
                  : static_cast<std::size_t>(std::distance(
                      hir_.overload_sets().begin(), old_found));
              const auto new_position = found == overload_by_key_.end()
                  ? hir_.overload_sets().size()
                  : static_cast<std::size_t>(found->second);
              if (old_position != new_position) {
                  semantic::detail::lookup_shadow_mismatch(
                      "application_vhdl_executable_hir.cpp:name: overload "
                      "set by scope and name");
              }
          }
          if (found != overload_by_key_.end()) {
              result.overloads = hir_.overload_sets()[found->second].declarations;
              if (result.overloads.size() == 1) {
                  result.selected = result.overloads.front();
              }
              break;
          }
          visible_scope = parent_scope(*visible_scope);
      }
    return result;
  }

  [[nodiscard]] vh::ExpressionKind expression_kind(
      const frontend::Expression& expression) const noexcept {
    switch (expression.kind) {
      case frontend::ExpressionKind::Invalid:
        return vh::ExpressionKind::invalid;
      case frontend::ExpressionKind::Identifier:
        return vh::ExpressionKind::name;
      case frontend::ExpressionKind::IntegerLiteral:
        return expression.systemverilog_scalar_kind
                == frontend::SystemVerilogScalarKind::Real
            ? vh::ExpressionKind::real_literal
            : vh::ExpressionKind::integer_literal;
      case frontend::ExpressionKind::BooleanLiteral:
        return vh::ExpressionKind::boolean_literal;
      case frontend::ExpressionKind::LogicLiteral:
        return vh::ExpressionKind::logic_literal;
      case frontend::ExpressionKind::StringLiteral:
        return vh::ExpressionKind::string_literal;
      case frontend::ExpressionKind::Unary:
        return vh::ExpressionKind::unary;
      case frontend::ExpressionKind::Update:
        return vh::ExpressionKind::update;
      case frontend::ExpressionKind::Binary:
        return vh::ExpressionKind::binary;
      case frontend::ExpressionKind::Call:
        return vh::ExpressionKind::call;
      case frontend::ExpressionKind::Index:
        return vh::ExpressionKind::index;
      case frontend::ExpressionKind::Slice:
        return vh::ExpressionKind::slice;
      case frontend::ExpressionKind::Aggregate:
        return vh::ExpressionKind::aggregate;
      case frontend::ExpressionKind::Concatenation:
        return vh::ExpressionKind::concatenation;
      case frontend::ExpressionKind::Replication:
        return vh::ExpressionKind::replication;
      case frontend::ExpressionKind::DefaultChoice:
        return vh::ExpressionKind::default_choice;
      case frontend::ExpressionKind::Conditional:
        return vh::ExpressionKind::conditional;
      // A SystemVerilog case pattern (12.6) is no VHDL expression.
      case frontend::ExpressionKind::Pattern:
        return vh::ExpressionKind::invalid;
      }
      return vh::ExpressionKind::invalid;
  }

  [[nodiscard]] std::optional<semantic::ExpressionId> expression(
      const frontend::Expression& input,
      const semantic::ScopeId scope,
      const semantic::OriginId parent)
  {
      if (input.kind == frontend::ExpressionKind::Invalid) {
          return std::nullopt;
      }
      const auto expression_source = source(input.span);
      const auto expression_origin = origin(
          expression_source, parent, "VHDL expression");
      const auto id = model_.add_expression_identity(
          scope, expression_source, expression_origin);
      vh::Expression output;
      output.id = id;
      output.scope = scope;
      output.kind = expression_kind(input);
      if (input.kind == frontend::ExpressionKind::Identifier
          && (input.text == "std.env.pslassertfailed"
              || input.text == "std.env.psliscovered"
              || input.text == "std.env.getpslcoverassert"
              || input.text == "std.env.pslisassertcovered")) {
          // VHDL permits a parameterless function call without parentheses.
          // Retain these standardized PSL queries as calls so type profiling
          // and executable lowering do not confuse them with constants.
          output.kind = vh::ExpressionKind::call;
      }
      output.text = input.text;
      // The parser keeps a range's or slice's reserved word, lowered, as the
      // node's text (5.2.1, 8.5); the HIR stores the direction it means.
      if (input.kind == frontend::ExpressionKind::Binary
          || input.kind == frontend::ExpressionKind::Slice) {
        output.range_direction
            = vh::range_direction_of_reserved_word(input.text);
      }
      output.source = expression_source;
      output.origin = expression_origin;
      output.nominal_type = input.nominal_type;
      output.builtin_nominal = input.builtin_nominal;
      output.user_attribute_value = input.vhdl_user_attribute_value;
      if (input.kind == frontend::ExpressionKind::Call
          && input.marker == support::ExpressionMarker::vhdl_external
          && input.operands.size() == 2U
          && input.operands[1].call_result_width != 0U) {
          output.external_width = static_cast<std::uint32_t>(
              input.operands[1].call_result_width);
          output.external_domain = static_cast<std::uint8_t>(
              input.operands[1].call_result_domain);
      }
      output.decoded_string = input.decoded_string;
      if (!input.vhdl_not_a_name
          && (input.kind == frontend::ExpressionKind::Identifier
              || input.kind == frontend::ExpressionKind::LogicLiteral
              || input.kind == frontend::ExpressionKind::Call
              || input.kind == frontend::ExpressionKind::Unary
              || input.kind == frontend::ExpressionKind::Binary)) {
          // A qualified expression T'(e) names its type mark T (9.3.5).
          auto spelling
              = input.marker == support::ExpressionMarker::vhdl_qualified
              ? input.marker_argument
              : input.text;
          if (input.selected_operator_prefix) {
              spelling = *input.selected_operator_prefix + "." + input.text;
          }
          output.referenced_name = name(spelling, input.span, scope);
          if (input.vhdl_selected_name_spelling) {
              output.referenced_name->spelling
                  = *input.vhdl_selected_name_spelling;
          }
      }
      output.operator_symbol_call = input.vhdl_operator_symbol_call;
      output.marker = input.marker;
      output.marker_argument = input.marker_argument;
      output.argument_names = input.call_argument_names;
      for (const auto& operand : input.operands) {
          if (const auto operand_id = expression(
                  operand, scope, expression_origin)) {
              output.operands.push_back(*operand_id);
          }
      }
      if (input.kind == frontend::ExpressionKind::Aggregate) {
          for (std::size_t index = 0; index < output.operands.size(); ++index) {
              vh::AggregateAssociation association;
              association.value = output.operands[index];
              association.source = index < input.operands.size()
                  ? source(input.operands[index].span)
                  : expression_source;
              if (index < input.aggregate_choices.size()) {
                  association.choice_spelling = input.aggregate_choices[index];
              }
              association.choice_marker
                  = frontend::aggregate_choice_marker(input, index);
              if (index < input.aggregate_choice_expressions.size()) {
                  for (const auto& choice :
                      input.aggregate_choice_expressions[index]) {
                      if (const auto choice_id = expression(
                              choice, scope, expression_origin)) {
                          association.choices.push_back(*choice_id);
                      }
                  }
              }
              output.associations.push_back(std::move(association));
          }
      }
      hir_.mutable_expressions().push_back(std::move(output));
      return id;
  }

  [[nodiscard]] vh::DelayValue delay_value(
      const std::uint64_t magnitude,
      const std::uint64_t divisor,
      const std::string& unit,
      const std::optional<frontend::Expression>& input_expression,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const semantic::OriginId parent) {
    // Parser delay records use zero as the literal default. An expression is
    // independently evaluated, so its retained tick multiplier is one.
    return {
        input_expression && magnitude == 0U ? 1U : magnitude,
        divisor,
        unit,
        input_expression
            ? expression(*input_expression, scope, parent)
            : std::nullopt,
        source(span)};
  }

  [[nodiscard]] vh::Delay delay(
      const frontend::Delay& input,
      const semantic::ScopeId scope,
      const semantic::OriginId parent) {
    vh::Delay output;
    output.primary = delay_value(
        input.magnitude,
        input.divisor,
        input.unit,
        input.expression,
        input.span,
        scope,
        parent);
    const auto alternative = [&](
        const std::optional<frontend::DelayAlternative>& value)
        -> std::optional<vh::DelayValue> {
      if (!value) {
        return std::nullopt;
      }
      return delay_value(
          value->magnitude,
          value->divisor,
          value->unit,
          value->expression,
          value->span,
          scope,
          parent);
    };
    output.minimum = alternative(input.minimum);
    output.typical = alternative(input.typical);
    output.maximum = alternative(input.maximum);
    for (const auto& additional : input.additional_values) {
      output.additional.push_back(delay(additional, scope, parent));
    }
    return output;
  }

  [[nodiscard]] vh::Sensitivity sensitivity(
      const frontend::Sensitivity& input,
      const semantic::ScopeId scope,
      const semantic::OriginId parent) {
    vh::Sensitivity output {
        input.signal,
        expression(input.expression, scope, parent),
        source(input.span),
        std::nullopt};
    // A direct signal entry (no expression): its simple name, resolved by
    // name analysis (10.2, 11.3).
    // `process (all)` (11.3) is the parser's "*", no name.
    if (!output.expression && !input.signal.empty() && input.signal != "*"
        && input.signal.find_first_of(".(") == std::string::npos) {
      output.name = name(input.vhdl_name_text.empty() ? input.signal
                                                       : input.vhdl_name_text,
          input.span, scope);
      // An extended identifier keeps its written spelling (15.4.3), as an
      // expression's name does.
      if (!input.vhdl_spelling.empty()) {
        output.name->spelling = input.vhdl_spelling;
      }
    }
    return output;
  }

  [[nodiscard]] vh::StatementKind statement_kind(
      const frontend::Statement& input) const noexcept {
    switch (input.kind) {
      case frontend::StatementKind::Assignment:
        return input.assignment_kind == frontend::AssignmentKind::Blocking
            ? vh::StatementKind::variable_assignment
            : vh::StatementKind::signal_assignment;
      case frontend::StatementKind::If:
        return vh::StatementKind::conditional;
      case frontend::StatementKind::Case:
        return vh::StatementKind::selection;
      case frontend::StatementKind::Loop:
        return vh::StatementKind::loop;
      case frontend::StatementKind::Break:
        return vh::StatementKind::exit_loop;
      case frontend::StatementKind::Continue:
        return vh::StatementKind::next_loop;
      case frontend::StatementKind::Return:
        return vh::StatementKind::return_statement;
      case frontend::StatementKind::ProcedureCall:
        return vh::StatementKind::procedure_call;
      case frontend::StatementKind::Assert:
        return vh::StatementKind::assertion;
      case frontend::StatementKind::Report:
        return vh::StatementKind::report;
      case frontend::StatementKind::Delay:
      case frontend::StatementKind::WaitOn:
      case frontend::StatementKind::WaitUntil:
        return vh::StatementKind::wait_statement;
      case frontend::StatementKind::Block:
        return vh::StatementKind::block;
      case frontend::StatementKind::Force:
        return vh::StatementKind::force;
      case frontend::StatementKind::Release:
        return vh::StatementKind::release;
      default:
        return vh::StatementKind::null_statement;
    }
  }

  [[nodiscard]] vh::DelayMechanism delay_mechanism(
      const frontend::VhdlDelayMechanism mechanism) const noexcept {
    switch (mechanism) {
      case frontend::VhdlDelayMechanism::ImplicitInertial:
        return vh::DelayMechanism::implicit_inertial;
      case frontend::VhdlDelayMechanism::Inertial:
        return vh::DelayMechanism::inertial;
      case frontend::VhdlDelayMechanism::Transport:
        return vh::DelayMechanism::transport;
    }
    return vh::DelayMechanism::implicit_inertial;
  }

  [[nodiscard]] semantic::TypeReference type_reference(
      const frontend::Type& input,
      const frontend::SourceSpan& fallback,
      const semantic::ScopeId scope) {
    const auto spelling = !input.vhdl_type_declaration.empty()
        ? input.vhdl_type_declaration
        : (!input.named_type.empty() ? input.named_type : input.spelling);
    if (input.builtin_declaration) {
      // A predefined type the tool supplies is not a declaration visible
      // from any scope.
      return {semantic::TypeId {}, source(fallback), spelling, true};
    }
    semantic::TypeId target;
    auto visible_scope = std::optional<semantic::ScopeId>{scope};
    // BD2 E1 R2: the first model type of (scope, canonical name), from the
    // local type map.
    catch_up_types();
    const auto canonical_spelling = support::canonical_vhdl_spelling(spelling);
    while (visible_scope && !target.valid()) {
      const auto found = types_by_scope_name_.find(
          Key { visible_scope->value(), 0U, 0U, canonical_spelling });
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_found = std::ranges::find_if(
            model_.types(), [&](const semantic::Type& type) {
              return type.scope == *visible_scope
                  && support::canonical_vhdl_spelling(type.name)
                      == support::canonical_vhdl_spelling(spelling);
            });
        const auto old_position = old_found == model_.types().end()
            ? model_.types().size()
            : static_cast<std::size_t>(
                std::distance(model_.types().begin(), old_found));
        const auto new_position = found == types_by_scope_name_.end()
            ? model_.types().size()
            : static_cast<std::size_t>(found->second.front());
        if (old_position != new_position) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:type_reference: model "
              "type by scope and name");
        }
      }
      if (found != types_by_scope_name_.end()) {
        target = model_.types()[found->second.front()].id;
      }
      visible_scope = parent_scope(*visible_scope);
    }
    const auto separator = spelling.rfind('.');
    if (!target.valid() && separator != std::string::npos) {
      const auto member = std::string_view {spelling}.substr(separator + 1U);
      const auto package_type_indexed = [&](std::string_view package_name) {
        auto library = std::string_view {"work"};
        catch_up_units();
        if (const auto owner = unit_position(scope_unit(scope));
            owner && !hir_.units()[*owner].library.empty()) {
          library = hir_.units()[*owner].library;
        }
        if (const auto selected_separator = package_name.rfind('.');
            selected_separator != std::string_view::npos) {
          library = package_name.substr(0U, selected_separator);
          package_name.remove_prefix(selected_separator + 1U);
        }
        const auto normalized_library = [](const std::string_view value) {
          return value.empty() ? std::string_view {"work"} : value;
        };
        semantic::TypeId selected;
        const auto package_canonical = support::canonical_vhdl_spelling(
            std::string { package_name });
        const auto member_canonical = support::canonical_vhdl_spelling(
            std::string { member });
        // The units named like the package (local name map), then the old
        // predicate.
        const auto named_units = units_by_name_.find(package_canonical);
        const Positions no_positions;
        for (const auto unit_index : named_units == units_by_name_.end()
                 ? no_positions
                 : named_units->second) {
            const auto& unit = hir_.units()[unit_index];
            if (unit.kind != vh::UnitKind::package || !unit.primary_name.empty()
                || support::canonical_vhdl_spelling(unit.name)
                    != support::canonical_vhdl_spelling(
                        std::string { package_name })
                || support::canonical_vhdl_spelling(
                       std::string { normalized_library(unit.library) })
                    != support::canonical_vhdl_spelling(
                        std::string { normalized_library(library) })) {
                continue;
            }
          const auto scoped_types = types_by_scope_name_.find(
              Key { unit.scope.value(), 0U, 0U, member_canonical });
          if (scoped_types == types_by_scope_name_.end()) {
            continue;
          }
          for (const auto type_index : scoped_types->second) {
            const auto& type = model_.types()[type_index];
            if (selected.valid() && selected != type.id) {
              return semantic::TypeId { };
            }
            selected = type.id;
          }
        }
        return selected;
      };
      const auto package_type = [&](const std::string_view package_name_in)
          -> semantic::TypeId {
        const auto result = package_type_indexed(package_name_in);
        if (semantic::detail::verify_lookup_shadow()) {
          // BD2 E2 shadow (verify only): the 2ca63ec8 package_type body.
          auto package_name = package_name_in;
          auto library = std::string_view {"work"};
          if (const auto owner = std::ranges::find(
                  hir_.units(), scope_unit(scope), &vh::Unit::id);
              owner != hir_.units().end() && !owner->library.empty()) {
            library = owner->library;
          }
          if (const auto selected_separator = package_name.rfind('.');
              selected_separator != std::string_view::npos) {
            library = package_name.substr(0U, selected_separator);
            package_name.remove_prefix(selected_separator + 1U);
          }
          const auto normalized_library = [](const std::string_view value) {
            return value.empty() ? std::string_view {"work"} : value;
          };
          semantic::TypeId old_selected;
          const auto old_answer = [&]() {
            for (const auto& unit : hir_.units()) {
              if (unit.kind != vh::UnitKind::package
                  || !unit.primary_name.empty()
                  || support::canonical_vhdl_spelling(unit.name)
                      != support::canonical_vhdl_spelling(
                          std::string { package_name })
                  || support::canonical_vhdl_spelling(
                         std::string { normalized_library(unit.library) })
                      != support::canonical_vhdl_spelling(
                          std::string { normalized_library(library) })) {
                continue;
              }
              for (const auto& type : model_.types()) {
                if (type.scope != unit.scope
                    || support::canonical_vhdl_spelling(type.name)
                        != support::canonical_vhdl_spelling(
                            std::string {member})) {
                  continue;
                }
                if (old_selected.valid() && old_selected != type.id) {
                  return semantic::TypeId { };
                }
                old_selected = type.id;
              }
            }
            return old_selected;
          }();
          if (old_answer != result) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_executable_hir.cpp:type_reference: "
                "package member type");
          }
        }
        return result;
      };

      const auto qualifier = std::string_view {spelling}.substr(
          0U, separator);
      visible_scope = scope;
      while (visible_scope && !target.valid()) {
        std::optional<semantic::TypeId> selected;
        bool ambiguous { };
        // The declarations of this scope named like the qualifier (local
        // (scope, name) map), then the old predicate.
        catch_up_declarations();
        const auto scoped_declarations = declarations_by_scope_name_.find(
            Key { visible_scope->value(), 0U, 0U,
                support::canonical_vhdl_spelling(std::string {qualifier}) });
        const Positions no_declarations;
        if (semantic::detail::verify_lookup_shadow()) {
          // BD2 E2 shadow (verify only): the 2ca63ec8 scan of every
          // declaration (the package instances named like the qualifier).
          std::vector<std::uint32_t> old_positions;
          for (std::size_t position = 0; position < hir_.declarations().size();
              ++position) {
            const auto& declaration = hir_.declarations()[position];
            if (declaration.scope != *visible_scope
                || (declaration.form != vh::DeclarationForm::package_instance
                    && declaration.form
                        != vh::DeclarationForm::generic_package)
                || support::canonical_vhdl_spelling(declaration.name)
                    != support::canonical_vhdl_spelling(
                        std::string {qualifier})
                || !declaration.package) {
              continue;
            }
            old_positions.push_back(static_cast<std::uint32_t>(position));
          }
          std::vector<std::uint32_t> new_positions;
          for (const auto declaration_index
               : scoped_declarations == declarations_by_scope_name_.end()
                   ? no_declarations
                   : scoped_declarations->second) {
            const auto& declaration = hir_.declarations()[declaration_index];
            if ((declaration.form != vh::DeclarationForm::package_instance
                    && declaration.form
                        != vh::DeclarationForm::generic_package)
                || !declaration.package) {
              continue;
            }
            new_positions.push_back(declaration_index);
          }
          if (old_positions != new_positions) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_executable_hir.cpp:type_reference: "
                "package declarations named like the qualifier");
          }
        }
        for (const auto declaration_index
             : scoped_declarations == declarations_by_scope_name_.end()
                 ? no_declarations
                 : scoped_declarations->second) {
          const auto& declaration = hir_.declarations()[declaration_index];
          if ((declaration.form != vh::DeclarationForm::package_instance
                  && declaration.form
                      != vh::DeclarationForm::generic_package)
              || !declaration.package) {
            continue;
          }
          const auto& reference = declaration.package->template_name;
          const auto candidate = package_type(
              reference.text());
          if (!candidate.valid()) {
            continue;
          }
          if (selected && *selected != candidate) {
            ambiguous = true;
            break;
          }
          selected = candidate;
        }
        if (!ambiguous && selected) {
          target = *selected;
        }
        if (ambiguous) {
          break;
        }
        visible_scope = parent_scope(*visible_scope);
      }
      if (!target.valid()) {
        target = package_type(qualifier);
      }
    }
    return {target, source(fallback), spelling};
  }

  [[nodiscard]] semantic::DeclarationId block_variable(
      const frontend::VariableDeclaration& input,
      const semantic::ScopeId scope,
      const semantic::OriginId parent) {
    const auto variable_source = source(input.span);
    const auto variable_origin = origin(
        variable_source, parent, input.name);
    const auto common_kind = input.vhdl_file
        ? semantic::DeclarationKind::file
        : semantic::DeclarationKind::variable;
    const auto declaration_id = model_.add_declaration(
        scope, common_kind, input.name, variable_source, variable_origin);
    vh::Declaration output;
    output.id = declaration_id;
    output.scope = scope;
    output.form = input.vhdl_file
        ? vh::DeclarationForm::file
        : vh::DeclarationForm::variable;
    output.name = input.name;
    output.source = variable_source;
    output.origin = variable_origin;
    output.object_class = input.vhdl_file
        ? vh::ObjectClass::file
        : vh::ObjectClass::variable;
    output.shared = input.vhdl_shared;
    vh::SubtypeIndication subtype;
    subtype.type_mark = type_reference(input.type, input.span, scope);
    subtype.signed_value = input.type.is_signed;
    subtype.integer_storage_width =
        input.type.vhdl_integer_storage_width;
    output.subtype = subtype;
    output.declared_value = model_.add_value(
        scope,
        semantic::ValueKind::variable,
        input.name,
        subtype.type_mark,
        variable_source,
        variable_origin);
    if (input.initializer) {
      output.initializer = expression(
          *input.initializer, scope, variable_origin);
    }
    if (input.vhdl_file_open_kind) {
      output.file_open_kind = expression(
          *input.vhdl_file_open_kind, scope, variable_origin);
    }
    hir_.mutable_declarations().push_back(std::move(output));
    return declaration_id;
  }

  [[nodiscard]] semantic::DeclarationId loop_parameter(
      const std::string_view name,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const semantic::OriginId parent) {
    const auto parameter_source = source(span);
    const auto parameter_origin = origin(
        parameter_source, parent, name);
    const auto declaration_id = model_.add_declaration(
        scope,
        semantic::DeclarationKind::constant,
        std::string{name},
        parameter_source,
        parameter_origin);
    frontend::Type integer_type;
    integer_type.domain = frontend::ValueDomain::Integer;
    integer_type.spelling = "integer";
    integer_type.is_signed = true;

    vh::Declaration output;
    output.id = declaration_id;
    output.scope = scope;
    output.form = vh::DeclarationForm::constant;
    output.name = name;
    output.source = parameter_source;
    output.origin = parameter_origin;
    output.object_class = vh::ObjectClass::constant;
    vh::SubtypeIndication subtype;
    subtype.type_mark = type_reference(integer_type, span, scope);
    // The parameter's subtype is that of its discrete range (10.10), which
    // the compile-time typing stores in place of this mark when it decides
    // the range. A range it leaves undecided (an operator of a projected
    // package visible, BD2) keeps STANDARD INTEGER: a stored STANDARD row,
    // no written name (name analysis skips it), as for the representation
    // of an integer type definition (application_vhdl_hir_types.cpp).
    vh::Name integer_mark;
    integer_mark.standard = support::StandardDeclaration::integer;
    integer_mark.analyzed = true;
    subtype.written_type_mark = std::move(integer_mark);
    subtype.domain = vh::ValueDomain::integer;
    subtype.signed_value = true;
    catch_up_units();
    const auto owner = unit_position(scope_unit(scope));
    if (semantic::detail::verify_lookup_shadow()) {
      // BD2 E2 shadow (verify only): the 2ca63ec8 find.
      const auto old_owner = std::ranges::find(
          hir_.units(), scope_unit(scope), &vh::Unit::id);
      if ((old_owner == hir_.units().end()
              ? hir_.units().size()
              : static_cast<std::size_t>(
                  std::distance(hir_.units().begin(), old_owner)))
          != (owner ? *owner : hir_.units().size())) {
        semantic::detail::lookup_shadow_mismatch(
            "application_vhdl_executable_hir.cpp:parameter declaration: "
            "owner unit by id");
      }
    }
    const auto integer_width = owner
            && hir_.units()[*owner].standard == "vhdl-2019"
        ? 64U
        : 32U;
    subtype.executable_width = integer_width;
    subtype.integer_storage_width = static_cast<std::uint8_t>(
        integer_width);
    output.subtype = subtype;
    output.declared_value = model_.add_value(
        scope,
        semantic::ValueKind::constant,
        std::string{name},
        subtype.type_mark,
        parameter_source,
        parameter_origin);
    hir_.mutable_declarations().push_back(std::move(output));
    return declaration_id;
  }

  [[nodiscard]] semantic::StatementId statement(
      const frontend::Statement& input,
      const semantic::ScopeId enclosing_scope,
      const semantic::OriginId parent) {
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return statement(input, enclosing_scope, parent); });
    }
    const auto statement_source = source(input.span);
    const auto statement_origin = origin(
        statement_source, parent,
        input.label.empty() ? "VHDL statement" : input.label);
    const auto id = model_.add_statement_identity(
        enclosing_scope, statement_source, statement_origin);
    vh::Statement output;
    output.id = id;
    output.scope = enclosing_scope;
    output.kind = statement_kind(input);
    output.label = input.label;
    output.formal_conversion = input.formal_conversion;
    output.source = statement_source;
    output.origin = statement_origin;
    auto child_scope = enclosing_scope;
    const bool declares_loop_parameter
        = input.kind == frontend::StatementKind::Loop
        && !input.loop_variable.empty();
    if (declares_loop_parameter) {
      // The region builder already created the loop region of a loop that
      // contains a block statement.
      // BD2 E1 R2: the first scope of (parent, source, role) from the local
      // scope map (model scopes only grow).
      catch_up_scopes();
      const auto existing = scope_by_key_.find(Key {
          enclosing_scope.value(), statement_source.value(),
          static_cast<std::uint32_t>(semantic::ScopeRole::loop_parameters),
          std::string { } });
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_existing = std::ranges::find_if(
            model_.scopes(), [&](const semantic::Scope& candidate) {
              return candidate.parent == enclosing_scope
                  && candidate.role == semantic::ScopeRole::loop_parameters
                  && candidate.source == statement_source;
            });
        const auto old_position = old_existing == model_.scopes().end()
            ? model_.scopes().size()
            : static_cast<std::size_t>(
                std::distance(model_.scopes().begin(), old_existing));
        const auto new_position = existing == scope_by_key_.end()
            ? model_.scopes().size()
            : static_cast<std::size_t>(existing->second);
        if (old_position != new_position) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:statement: loop "
              "parameter scope");
        }
      }
      child_scope = existing != scope_by_key_.end()
          ? model_.scopes()[existing->second].id
          : model_.add_scope(
                scope_unit(enclosing_scope),
                enclosing_scope,
                "<loop>",
                statement_source,
                statement_origin,
                semantic::ScopeRole::loop_parameters);
      output.nested_scope = child_scope;
      output.declarations.push_back(loop_parameter(
          input.loop_variable,
          input.span,
          child_scope,
          statement_origin));
    } else if (input.kind == frontend::StatementKind::Block) {
      // The region builder created the block's scope; an unlabeled one has
      // no name to find it by.
      catch_up_scopes();
      const auto found_scope = scope_by_key_.find(Key {
          enclosing_scope.value(), statement_source.value(),
          static_cast<std::uint32_t>(input.label.empty()
                  ? semantic::ScopeRole::unnamed_block
                  : semantic::ScopeRole::named),
          input.label });
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_scope_found = std::ranges::find_if(
            model_.scopes(), [&](const semantic::Scope& candidate) {
              return candidate.parent == enclosing_scope
                  && (input.label.empty()
                          ? candidate.role == semantic::ScopeRole::unnamed_block
                          : candidate.role == semantic::ScopeRole::named
                              && candidate.name == input.label)
                  && candidate.source == statement_source;
            });
        const auto old_position = old_scope_found == model_.scopes().end()
            ? model_.scopes().size()
            : static_cast<std::size_t>(
                std::distance(model_.scopes().begin(), old_scope_found));
        const auto new_position = found_scope == scope_by_key_.end()
            ? model_.scopes().size()
            : static_cast<std::size_t>(found_scope->second);
        if (old_position != new_position) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:statement: block scope");
        }
      }
      if (found_scope == scope_by_key_.end()) {
        throw std::logic_error{"missing VHDL sequential block scope"};
      }
      child_scope = model_.scopes()[found_scope->second].id;
      output.nested_scope = child_scope;
      // The declarations of the block's scope, in table order.
      catch_up_declarations();
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
        // declaration.
        std::vector<semantic::DeclarationId> old_declarations;
        for (const auto& declaration : hir_.declarations()) {
          if (declaration.scope == child_scope) {
            old_declarations.push_back(declaration.id);
          }
        }
        std::vector<semantic::DeclarationId> new_declarations;
        if (const auto shadow_scope = declarations_by_scope_.find(
                child_scope.value());
            shadow_scope != declarations_by_scope_.end()) {
          for (const auto declaration_index : shadow_scope->second) {
            new_declarations.push_back(
                hir_.declarations()[declaration_index].id);
          }
        }
        if (old_declarations != new_declarations) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:statement: declarations "
              "of the block scope");
        }
      }
      if (const auto in_scope = declarations_by_scope_.find(
              child_scope.value());
          in_scope != declarations_by_scope_.end()) {
        for (const auto declaration_index : in_scope->second) {
          output.declarations.push_back(
              hir_.declarations()[declaration_index].id);
        }
      }
    }
    output.target = expression(input.target, child_scope, statement_origin);
    output.value = expression(input.value, child_scope, statement_origin);
    const auto indefinite_wait
        = output.kind == vh::StatementKind::wait_statement
        && input.sensitivities.empty() && !input.delay
        && input.condition.kind == frontend::ExpressionKind::BooleanLiteral
        && support::canonical_vhdl_spelling(input.condition.text) == "true";
    if (!indefinite_wait) {
      output.condition = expression(
          input.condition, child_scope, statement_origin);
    }
    output.procedure = name(
        input.procedure_name, input.span, child_scope);
    for (const auto& association : input.procedure_arguments) {
      const auto actual = expression(
          association.value, child_scope, statement_origin);
      if (!actual) {
        continue;
      }
      vh::ProcedureAssociation converted;
      if (association.formal) {
        converted.formal = name(
            *association.formal, association.span, child_scope);
      }
      converted.actual = *actual;
      converted.source = source(association.span);
      output.procedure_arguments.push_back(std::move(converted));
    }
    output.loop_variable = input.loop_variable;
    output.loop_label = input.loop_label;
    output.loop_control_label = input.loop_control_label;
    const auto loop_range_scope = declares_loop_parameter
        ? enclosing_scope
        : child_scope;
    output.loop_initial = expression(
        input.loop_initial, loop_range_scope, statement_origin);
    output.loop_limit = expression(
        input.loop_limit, loop_range_scope, statement_origin);
    output.loop_descending = input.loop_descending;
    if (input.delay) {
      output.delay = delay(*input.delay, child_scope, statement_origin);
    }
    if (input.vhdl_delay_mechanism) {
      output.delay_mechanism = delay_mechanism(
          *input.vhdl_delay_mechanism);
    }
    if (input.vhdl_rejection_limit) {
      output.rejection_limit = delay(
          *input.vhdl_rejection_limit, child_scope, statement_origin);
    }
    output.force_driving_value = input.vhdl_force_driving_value;
    output.postponed = input.vhdl_postponed;
    output.conditional_assignment = input.vhdl_conditional_assignment;
    output.elsif_branch = input.vhdl_elsif;
    output.selected_assignment = input.vhdl_selected_assignment;
    output.matching_case
        = input.case_match_kind == frontend::CaseMatchKind::VhdlMatching;
    output.guarded_assignment = input.vhdl_guarded_assignment;
    output.guard = expression(
        input.vhdl_guard, child_scope, statement_origin);
    if (input.vhdl_disconnection_delay) {
      output.disconnection_delay = delay(
          *input.vhdl_disconnection_delay,
          child_scope,
          statement_origin);
    }
    for (const auto& waveform : input.vhdl_waveform) {
      // A null waveform has no frontend value expression, but it is still a
      // complete waveform element: its delay controls when the guarded driver
      // disconnects.  Keep a source-backed placeholder expression so the HIR's
      // required value identity remains valid; consumers select the resolved
      // high-impedance value whenever `disconnect` is set.
      const auto value = waveform.disconnect
          ? expression(
                frontend::Expression{
                    frontend::ExpressionKind::LogicLiteral,
                    "'Z'",
                    {},
                    waveform.span},
                child_scope,
                statement_origin)
          : expression(waveform.value, child_scope, statement_origin);
      if (!value) {
        continue;
      }
      output.waveform.push_back({
          *value,
          waveform.delay
              ? std::optional<vh::Delay>{delay(
                    *waveform.delay, child_scope, statement_origin)}
              : std::nullopt,
          waveform.disconnect,
          source(waveform.span)});
    }
    output.unaffected = input.vhdl_unaffected;
    for (const auto& item : input.sensitivities) {
      output.sensitivities.push_back(sensitivity(
          item, child_scope, statement_origin));
    }
    output.report = expression(
        input.vhdl_report_expression, child_scope, statement_origin);
    output.severity = expression(
        input.vhdl_severity_expression, child_scope, statement_origin);
    for (const auto& child : input.statements) {
      output.statements.push_back(statement(
          child, child_scope, statement_origin));
    }
    for (const auto& child : input.else_statements) {
      output.else_statements.push_back(statement(
          child, child_scope, statement_origin));
    }
    for (const auto& alternative : input.case_alternatives) {
      vh::CaseAlternative converted;
      converted.is_default = alternative.is_default;
      converted.source = source(alternative.span);
      for (const auto& choice : alternative.choices) {
        if (const auto choice_id = expression(
                choice, child_scope, statement_origin)) {
          converted.choices.push_back(*choice_id);
        }
      }
      for (const auto& child : alternative.statements) {
        converted.statements.push_back(statement(
            child, child_scope, statement_origin));
      }
      output.alternatives.push_back(std::move(converted));
    }
    if (input.kind == frontend::StatementKind::Block) {
      fill_callable_bodies(input.functions, input.procedures, child_scope);
      fill_protected_types(input.type_aliases, child_scope);
    }
    hir_.mutable_statements().push_back(std::move(output));
    return id;
  }

  [[nodiscard]] vh::Process& process(const semantic::ProcessId id) {
    // BD2 E1 R2: the indexed find (first record with the id), then the same
    // record through the mutable table.
    const auto* found = hir_.find_process(id);
    if (semantic::detail::verify_lookup_shadow()) {
      // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
      const auto old_found = std::ranges::find_if(
          hir_.processes(),
          [&](const vh::Process& process) { return process.id == id; });
      if ((old_found == hir_.processes().end() ? nullptr : &*old_found)
          != found) {
        semantic::detail::lookup_shadow_mismatch(
            "application_vhdl_executable_hir.cpp:process: process by id");
      }
    }
    if (found == nullptr) {
      throw std::logic_error{"missing VHDL HIR process"};
    }
    return hir_.mutable_processes()[static_cast<std::size_t>(
        found - hir_.processes().data())];
  }

  void fill_process(
      const frontend::Process& input,
      const semantic::ProcessId id) {
    auto& output = process(id);
    const auto process_scope = output.scope;
    const auto process_origin = output.origin;
    for (const auto& item : input.sensitivities) {
      output.sensitivities.push_back(sensitivity(
          item, process_scope, process_origin));
    }
    for (const auto& item : input.statements) {
      output.statements.push_back(statement(
          item, process_scope, process_origin));
    }
    fill_callable_bodies(
        input.functions, input.procedures, process_scope);
    fill_protected_types(input.type_aliases, process_scope);
  }

  [[nodiscard]] vh::Declaration* find_callable(
      const std::string_view callable_name,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const vh::DeclarationForm form) {
    auto* const result = find_callable_indexed(
        callable_name, span, scope, form);
    if (semantic::detail::verify_lookup_shadow()) {
      // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
      const auto callable_source = source(span);
      const auto old_found = std::ranges::find_if(
          hir_.mutable_declarations(),
          [&](const vh::Declaration& declaration) {
            return declaration.scope == scope && declaration.form == form
                && declaration.source == callable_source
                && support::canonical_vhdl_spelling(declaration.name)
                == support::canonical_vhdl_spelling(
                    std::string { callable_name });
          });
      if ((old_found == hir_.mutable_declarations().end() ? nullptr
                                                          : &*old_found)
          != result) {
        semantic::detail::lookup_shadow_mismatch(
            "application_vhdl_executable_hir.cpp:find_callable: callable "
            "declaration by scope, form, source and name");
      }
    }
    return result;
  }

  [[nodiscard]] vh::Declaration* find_callable_indexed(
      const std::string_view callable_name,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const vh::DeclarationForm form) {
    const auto callable_source = source(span);
    // BD2 E1 R2: the declarations of (scope, canonical name) in table order
    // from the local map, then the old form and source filter.
    catch_up_declarations();
    const auto named = declarations_by_scope_name_.find(Key {
        scope.value(), 0U, 0U,
        support::canonical_vhdl_spelling(std::string { callable_name }) });
    if (named == declarations_by_scope_name_.end()) {
      return nullptr;
    }
    for (const auto declaration_index : named->second) {
      const auto& declaration = hir_.declarations()[declaration_index];
      if (declaration.form == form
          && declaration.source == callable_source) {
        return &hir_.mutable_declarations()[declaration_index];
      }
    }
    return nullptr;
  }

  void fill_callable_bodies(
      const std::span<const frontend::FunctionDeclaration> functions,
      const std::span<const frontend::ProcedureDeclaration> procedures,
      const semantic::ScopeId scope) {
    for (const auto& input : functions) {
      auto* output = find_callable(
          input.name, input.span, scope, vh::DeclarationForm::function);
      if (output == nullptr || !output->nested_scope) {
        continue;
      }
      const auto id = output->id;
      const auto callable_scope = *output->nested_scope;
      const auto callable_origin = output->origin;
      std::vector<semantic::StatementId> statements;
      for (const auto& item : input.statements) {
        statements.push_back(statement(
            item, callable_scope, callable_origin));
      }
      const auto* refreshed_found = hir_.find_declaration(id);
      shadow_declaration(id, refreshed_found,
          "application_vhdl_executable_hir.cpp:fill_callable_bodies: "
          "refreshed declaration by id");
      hir_.mutable_declarations()[static_cast<std::size_t>(
          refreshed_found - hir_.declarations().data())]
          .statements = std::move(statements);
      fill_callable_bodies(
          input.functions, input.procedures, callable_scope);
      fill_protected_types(input.type_aliases, callable_scope);
    }
    for (const auto& input : procedures) {
      auto* output = find_callable(
          input.name, input.span, scope, vh::DeclarationForm::procedure);
      if (output == nullptr || !output->nested_scope) {
        continue;
      }
      const auto id = output->id;
      const auto callable_scope = *output->nested_scope;
      const auto callable_origin = output->origin;
      std::vector<semantic::StatementId> statements;
      for (const auto& item : input.statements) {
        statements.push_back(statement(
            item, callable_scope, callable_origin));
      }
      const auto* refreshed_found = hir_.find_declaration(id);
      shadow_declaration(id, refreshed_found,
          "application_vhdl_executable_hir.cpp:fill_callable_bodies: "
          "refreshed declaration by id");
      hir_.mutable_declarations()[static_cast<std::size_t>(
          refreshed_found - hir_.declarations().data())]
          .statements = std::move(statements);
      fill_callable_bodies(
          input.functions, input.procedures, callable_scope);
      fill_protected_types(input.type_aliases, callable_scope);
    }
  }

  void fill_protected_types(
      const std::span<const frontend::TypeAliasDeclaration> types,
      const semantic::ScopeId scope) {
    for (const auto& input : types) {
      if (!input.type.vhdl_protected) {
        continue;
      }
      const auto input_source = source(input.span);
      catch_up_declarations();
      const vh::Declaration* found { };
      if (const auto named = declarations_by_scope_name_.find(Key {
              scope.value(), 0U, 0U,
              support::canonical_vhdl_spelling(input.name) });
          named != declarations_by_scope_name_.end()) {
        for (const auto declaration_index : named->second) {
          const auto& declaration = hir_.declarations()[declaration_index];
          if (declaration.form == vh::DeclarationForm::type
              && declaration.source == input_source) {
            found = &declaration;
            break;
          }
        }
      }
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_found = std::ranges::find_if(
            hir_.declarations(), [&](const vh::Declaration& declaration) {
              return declaration.scope == scope
                  && declaration.form == vh::DeclarationForm::type
                  && declaration.source == input_source
                  && support::canonical_vhdl_spelling(declaration.name)
                      == support::canonical_vhdl_spelling(input.name);
            });
        if ((old_found == hir_.declarations().end() ? nullptr : &*old_found)
            != found) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:fill_protected_types: "
              "protected type declaration");
        }
      }
      if (found == nullptr || !found->nested_scope) {
        continue;
      }
      fill_callable_bodies(
          input.type.vhdl_protected->functions,
          input.type.vhdl_protected->procedures,
          *found->nested_scope);
    }
  }

  void fill_generic_templates(
      const std::span<const frontend::GenericFunctionTemplate> functions,
      const std::span<const frontend::GenericProcedureTemplate> procedures,
      const semantic::ScopeId scope) {
    for (const auto& input : functions) {
      auto* declaration = find_callable(
          input.function.name,
          input.span,
          scope,
          vh::DeclarationForm::generic_function_template);
      if (declaration != nullptr && declaration->nested_scope) {
        const std::span<const frontend::FunctionDeclaration> function{
            &input.function, 1};
        fill_callable_bodies(function, {}, *declaration->nested_scope);
      }
    }
    for (const auto& input : procedures) {
      auto* declaration = find_callable(
          input.procedure.name,
          input.span,
          scope,
          vh::DeclarationForm::generic_procedure_template);
      if (declaration != nullptr && declaration->nested_scope) {
        const std::span<const frontend::ProcedureDeclaration> procedure{
            &input.procedure, 1};
        fill_callable_bodies({}, procedure, *declaration->nested_scope);
      }
    }
  }

  void fill_generate_body(
      const frontend::GenerateBody& input,
      vh::GenerateRegion& output) {
    for (std::size_t index = 0;
         index < input.processes.size() && index < output.processes.size();
         ++index) {
      fill_process(input.processes[index], output.processes[index]);
    }
    for (const auto& item : input.concurrent_statements) {
      output.concurrent_statements.push_back(statement(
          item, output.scope, output.origin));
    }
    fill_callable_bodies(input.functions, input.procedures, output.scope);
    fill_generic_templates(
        input.generic_function_templates,
        input.generic_procedure_templates,
        output.scope);
    fill_protected_types(input.type_aliases, output.scope);
    for (const auto& nested_input : input.generate_regions) {
      const auto nested_source = source(nested_input.span);
      const auto nested = std::ranges::find_if(
          output.nested, [&](const vh::GenerateRegion& candidate) {
            return candidate.source == nested_source;
          });
      if (nested != output.nested.end()) {
        fill_generate(nested_input, *nested);
      }
    }
  }

  void fill_generate(
      const frontend::GenerateRegion& input,
      vh::GenerateRegion& output) {
    if (output.kind == vh::GenerateKind::block
        && input.condition.valid()) {
      frontend::Statement driver;
      driver.kind = frontend::StatementKind::Assignment;
      driver.assignment_kind = frontend::AssignmentKind::Continuous;
      driver.target = frontend::Expression{
          frontend::ExpressionKind::Identifier,
          "guard",
          {},
          input.condition.span};
      driver.value = input.condition;
      driver.vhdl_delay_mechanism =
          frontend::VhdlDelayMechanism::ImplicitInertial;
      driver.span = input.condition.span;
      const auto driver_id = statement(driver, output.scope, output.origin);
      output.concurrent_statements.push_back(driver_id);
      // The block's implicit GUARD, by its place among the declarations.
      const auto guard = vh::block_guard_declaration(output,
          [&](const semantic::DeclarationId id) -> const vh::Declaration* {
            const auto* const indexed = hir_.find_declaration(id);
            shadow_declaration(id, indexed,
                "application_vhdl_executable_hir.cpp:fill_generate: guard "
                "declaration by id");
            return indexed;
          });
      const auto* record = hir_.find_statement(driver_id);
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_record = std::ranges::find_if(
            hir_.statements(), [&](const vh::Statement& candidate) {
              return candidate.id == driver_id;
            });
        if ((old_record == hir_.statements().end() ? nullptr : &*old_record)
            != record) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:fill_generate: guard "
              "driver statement by id");
        }
      }
      if (guard && record != nullptr && record->target) {
        implicit_guard_targets_.emplace_back(*record->target, *guard);
      }
    }
    fill_generate_body(input.then_body, output);
    for (const auto& alternative : input.alternatives) {
      const auto alternative_source = source(alternative.span);
      const auto found = std::ranges::find_if(
          output.nested, [&](const vh::GenerateRegion& candidate) {
            return candidate.source == alternative_source;
          });
      if (found != output.nested.end()) {
        fill_generate_body(alternative.body, *found);
      }
    }
    if (!input.else_scope.empty()
        || !input.else_body.processes.empty()
        || !input.else_body.concurrent_statements.empty()) {
      const auto found = std::ranges::find_if(
          output.nested, [&](const vh::GenerateRegion& candidate) {
            return candidate.label == input.else_scope
                || candidate.source == source(input.span);
          });
      if (found != output.nested.end()) {
        fill_generate_body(input.else_body, *found);
      }
    }
  }

  void fill_unit(
      const frontend::DesignUnit& input,
      vh::Unit& output) {
    for (std::size_t index = 0;
         index < input.processes.size() && index < output.processes.size();
         ++index) {
      fill_process(input.processes[index], output.processes[index]);
    }
    for (const auto& item : input.concurrent_statements) {
      output.concurrent_statements.push_back(statement(
          item, output.scope, output.origin));
    }
    fill_callable_bodies(input.functions, input.procedures, output.scope);
    fill_generic_templates(
        input.generic_function_templates,
        input.generic_procedure_templates,
        output.scope);
    fill_protected_types(input.type_aliases, output.scope);
    for (std::size_t index = 0;
         index < input.generate_regions.size()
         && index < output.generates.size();
         ++index) {
      fill_generate(input.generate_regions[index], output.generates[index]);
    }
  }

  // BD2 E1 R2 (W5): structure-local lookup maps over the tables this builder
  // appends to. Each is indexed lazily from the first position not yet
  // indexed, which is exact because the keyed fields (ids, names, scopes,
  // sources, roles, unit library/kind/names) are set before a record is
  // appended and never rewritten here.
  using Positions = std::vector<std::uint32_t>;

  // BD2 E2 shadows (verify only): the 2ca63ec8 find / find_if over the whole
  // table, compared with the indexed answer (the same record).
  void shadow_declaration(const semantic::DeclarationId id,
      const vh::Declaration* indexed, const char* site) const {
    if (!semantic::detail::verify_lookup_shadow()) {
      return;
    }
    const auto old_found = std::ranges::find_if(
        hir_.declarations(),
        [&](const vh::Declaration& declaration) { return declaration.id == id; });
    if ((old_found == hir_.declarations().end() ? nullptr : &*old_found)
        != indexed) {
      semantic::detail::lookup_shadow_mismatch(site);
    }
  }
  void shadow_expression(const semantic::ExpressionId id,
      const vh::Expression* indexed, const char* site) const {
    if (!semantic::detail::verify_lookup_shadow()) {
      return;
    }
    const auto old_found = std::ranges::find_if(
        hir_.expressions(),
        [&](const vh::Expression& expression) { return expression.id == id; });
    if ((old_found == hir_.expressions().end() ? nullptr : &*old_found)
        != indexed) {
      semantic::detail::lookup_shadow_mismatch(site);
    }
  }
  void shadow_type(const semantic::TypeId id, const vh::TypeDefinition* indexed,
      const char* site) const {
    if (!semantic::detail::verify_lookup_shadow()) {
      return;
    }
    const auto old_found = std::ranges::find_if(
        hir_.types(),
        [&](const vh::TypeDefinition& type) { return type.id == id; });
    if ((old_found == hir_.types().end() ? nullptr : &*old_found) != indexed) {
      semantic::detail::lookup_shadow_mismatch(site);
    }
  }

  struct Key {
    std::uint32_t first { };
    std::uint32_t second { };
    std::uint32_t third { };
    std::string name;
    [[nodiscard]] friend bool operator==(const Key&, const Key&) = default;
  };
  struct KeyHash {
    [[nodiscard]] std::size_t operator()(const Key& key) const noexcept {
      return std::hash<std::string>{}(key.name)
          ^ (static_cast<std::size_t>(key.first) * 0x9e3779b97f4a7c15ULL)
          ^ (static_cast<std::size_t>(key.second) << 17U)
          ^ (static_cast<std::size_t>(key.third) << 31U);
    }
  };

  void catch_up_types() {
    const auto& types = model_.types();
    if (types_indexed_ > types.size()) {
      types_indexed_ = 0U;
      types_by_scope_name_.clear();
    }
    for (auto position = types_indexed_; position < types.size(); ++position) {
      types_by_scope_name_[Key { types[position].scope.value(), 0U, 0U,
                              support::canonical_vhdl_spelling(
                                  types[position].name) }]
          .push_back(static_cast<std::uint32_t>(position));
    }
    types_indexed_ = types.size();
  }

  void catch_up_units() {
    const auto& units = hir_.units();
    if (units_indexed_ > units.size()) {
      units_indexed_ = 0U;
      unit_by_id_.clear();
      units_by_name_.clear();
    }
    for (auto position = units_indexed_; position < units.size(); ++position) {
      unit_by_id_.try_emplace(units[position].id.value(), position);
      units_by_name_[support::canonical_vhdl_spelling(units[position].name)]
          .push_back(static_cast<std::uint32_t>(position));
    }
    units_indexed_ = units.size();
  }

  // The first HIR unit with this id.
  [[nodiscard]] std::optional<std::size_t> unit_position(
      const semantic::UnitId id) {
    catch_up_units();
    const auto found = unit_by_id_.find(id.value());
    return found == unit_by_id_.end() ? std::nullopt
                                      : std::optional { found->second };
  }

  void catch_up_declarations() {
    const auto& declarations = hir_.declarations();
    if (declarations_indexed_ > declarations.size()) {
      declarations_indexed_ = 0U;
      declarations_by_scope_name_.clear();
      declarations_by_scope_.clear();
    }
    for (auto position = declarations_indexed_; position < declarations.size();
        ++position) {
      const auto& declaration = declarations[position];
      const auto index = static_cast<std::uint32_t>(position);
      declarations_by_scope_name_[Key { declaration.scope.value(), 0U, 0U,
                                      support::canonical_vhdl_spelling(
                                          declaration.name) }]
          .push_back(index);
      declarations_by_scope_[declaration.scope.value()].push_back(index);
    }
    declarations_indexed_ = declarations.size();
  }

  void catch_up_scopes() {
    const auto& scopes = model_.scopes();
    if (scopes_indexed_ > scopes.size()) {
      scopes_indexed_ = 0U;
      scope_by_key_.clear();
    }
    for (auto position = scopes_indexed_; position < scopes.size(); ++position) {
      const auto& scope = scopes[position];
      if (!scope.parent) {
        continue;
      }
      // Only a named scope is looked up by its name.
      scope_by_key_.try_emplace(
          Key { scope.parent->value(), scope.source.value(),
              static_cast<std::uint32_t>(scope.role),
              scope.role == semantic::ScopeRole::named ? scope.name
                                                       : std::string { } },
          static_cast<std::uint32_t>(position));
    }
    scopes_indexed_ = scopes.size();
  }

  void catch_up_overload_sets() {
    const auto& sets = hir_.overload_sets();
    if (overload_sets_stale_ || overload_sets_indexed_ > sets.size()) {
      overload_sets_indexed_ = 0U;
      overload_by_key_.clear();
      overload_sets_stale_ = false;
    }
    for (auto position = overload_sets_indexed_; position < sets.size();
        ++position) {
      overload_by_key_.try_emplace(
          Key { sets[position].scope.value(), 0U, 0U,
              sets[position].canonical_name },
          static_cast<std::uint32_t>(position));
    }
    overload_sets_indexed_ = sets.size();
  }

  void rebuild_overload_sets() {
    overload_sets_stale_ = true;
    std::map<std::pair<semantic::ScopeId, std::string>,
             std::vector<semantic::DeclarationId>> groups;
    for (const auto& declaration : hir_.declarations()) {
        groups[{ declaration.scope,
                   support::canonical_vhdl_spelling(declaration.name) }]
            .push_back(declaration.id);
    }
    auto& overloads = hir_.mutable_overload_sets();
    overloads.clear();
    for (auto& [key, declarations] : groups) {
      std::ranges::sort(
          declarations,
          [](const semantic::DeclarationId left,
             const semantic::DeclarationId right) {
            return left.value() < right.value();
          });
      overloads.push_back(
          {key.first, std::move(key.second), std::move(declarations)});
    }
  }

  void resolve_expression_names() {
    // Resolution rewrites only expression names; the units, scopes and
    // overload sets it looks names up in are fixed, so they are indexed
    // once. Each index keeps the first record of a key, as a linear search
    // would find.
    std::unordered_map<std::uint32_t,
        std::unordered_map<std::string_view, const vh::OverloadSet*>>
        overloads_by_scope;
    for (const auto& overload : hir_.overload_sets()) {
      overloads_by_scope[overload.scope.value()].try_emplace(
          overload.canonical_name, &overload);
    }
    std::unordered_map<std::uint32_t, const vh::Unit*> units_by_id;
    // BD2 E1 R2: the units by canonical name and by lower-cased name (a
    // superset of unit_name_matches), in table order; the units are fixed.
    std::unordered_map<std::string, std::vector<const vh::Unit*>>
        units_by_canonical_name;
    std::unordered_map<std::string, std::vector<const vh::Unit*>>
        units_by_lower_name;
    for (const auto& unit : hir_.units()) {
      units_by_id.try_emplace(unit.id.value(), &unit);
      units_by_canonical_name[support::canonical_vhdl_spelling(unit.name)]
          .push_back(&unit);
      units_by_lower_name[support::ascii_lower(unit.name)].push_back(&unit);
    }
    static const std::vector<const vh::Unit*> no_units;
    const auto units_named = [&](const auto& map, const std::string& key)
        -> const std::vector<const vh::Unit*>& {
      const auto found = map.find(key);
      return found == map.end() ? no_units : found->second;
    };
    const auto overload_in_scope = [&](const semantic::ScopeId scope,
                                       const std::string_view name)
        -> const vh::OverloadSet* {
      const auto in_scope = overloads_by_scope.find(scope.value());
      if (in_scope == overloads_by_scope.end()) {
        return nullptr;
      }
      const auto found = in_scope->second.find(name);
      return found == in_scope->second.end() ? nullptr : found->second;
    };
    const auto owner_unit = [&](const semantic::ScopeId scope)
        -> const vh::Unit* {
      const auto& scopes = model_.scopes();
      if (!scope.valid() || scope.value() >= scopes.size()
          || scopes[scope.value()].id != scope) {
        return nullptr;
      }
      const auto unit = units_by_id.find(scopes[scope.value()].unit.value());
      return unit == units_by_id.end() ? nullptr : unit->second;
    };
    // The entity of an architecture, or the package of a package body.
    std::unordered_map<std::uint32_t, const vh::Unit*> primaries;
    const auto primary_unit = [&](const vh::Unit& owner) -> const vh::Unit* {
      if (owner.kind != vh::UnitKind::architecture
          && (owner.kind != vh::UnitKind::package
              || owner.primary_name.empty())) {
        return nullptr;
      }
      if (const auto known = primaries.find(owner.id.value());
          known != primaries.end()) {
        return known->second;
      }
      const auto expected_kind = owner.kind == vh::UnitKind::architecture
          ? vh::UnitKind::entity
          : vh::UnitKind::package;
      const auto library = support::canonical_vhdl_spelling(owner.library);
      const auto primary_name
          = support::canonical_vhdl_spelling(owner.primary_name);
      const vh::Unit* result { };
      for (const auto* candidate :
          units_named(units_by_canonical_name, primary_name)) {
        const auto& unit = *candidate;
        if (unit.kind == expected_kind
            && (expected_kind != vh::UnitKind::package
                || unit.primary_name.empty())
            && support::canonical_vhdl_spelling(unit.library) == library
            && support::canonical_vhdl_spelling(unit.name) == primary_name) {
          result = candidate;
          break;
        }
      }
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_primary = std::ranges::find_if(
            hir_.units(), [&](const vh::Unit& unit) {
              return unit.kind == expected_kind
                  && (expected_kind != vh::UnitKind::package
                      || unit.primary_name.empty())
                  && support::canonical_vhdl_spelling(unit.library) == library
                  && support::canonical_vhdl_spelling(unit.name)
                      == primary_name;
            });
        if ((old_primary == hir_.units().end() ? nullptr : &*old_primary)
            != result) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: primary unit");
        }
      }
      primaries.emplace(owner.id.value(), result);
      return result;
    };
    const auto lexical_declaration = [&](const semantic::ScopeId scope,
                                         const std::string_view name)
        -> std::optional<semantic::DeclarationId> {
      auto visible_scope = std::optional<semantic::ScopeId>{scope};
      while (visible_scope) {
        if (const auto* found = overload_in_scope(*visible_scope, name)) {
          if (found->declarations.size() == 1) {
            return found->declarations.front();
          }
          return std::nullopt;
        }
        visible_scope = parent_scope(*visible_scope);
      }
      const auto* owner = owner_unit(scope);
      if (const auto* primary
          = owner != nullptr ? primary_unit(*owner) : nullptr) {
        if (const auto* found = overload_in_scope(primary->scope, name);
            found != nullptr && found->declarations.size() == 1U) {
          return found->declarations.front();
        }
      }
      return std::nullopt;
    };
    std::unordered_map<std::string, const vh::Unit*> packages;
    const auto package_unit = [&](std::string_view selected)
        -> const vh::Unit* {
      if (selected.ends_with(".all")) {
        selected.remove_suffix(4U);
      }
      const auto [known, inserted]
          = packages.try_emplace(std::string { selected }, nullptr);
      if (!inserted) {
        return known->second;
      }
      auto library = std::string_view { "work" };
      auto package = selected;
      if (const auto separator = selected.rfind('.');
          separator != std::string_view::npos) {
        library = selected.substr(0U, separator);
        package = selected.substr(separator + 1U);
      }
      const auto library_name
          = support::canonical_vhdl_spelling(std::string { library });
      const auto package_name
          = support::canonical_vhdl_spelling(std::string { package });
      for (const auto* candidate :
          units_named(units_by_canonical_name, package_name)) {
        const auto& unit = *candidate;
        if (unit.kind == vh::UnitKind::package
            && unit.primary_name.empty()
            && support::canonical_vhdl_spelling(unit.library) == library_name
            && support::canonical_vhdl_spelling(unit.name) == package_name) {
          known->second = candidate;
          break;
        }
      }
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_found = std::ranges::find_if(
            hir_.units(), [&](const vh::Unit& unit) {
              return unit.kind == vh::UnitKind::package
                  && unit.primary_name.empty()
                  && support::canonical_vhdl_spelling(unit.library)
                      == library_name
                  && support::canonical_vhdl_spelling(unit.name)
                      == package_name;
            });
        if ((old_found == hir_.units().end() ? nullptr : &*old_found)
            != known->second) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: package unit");
        }
      }
      return known->second;
    };
    std::unordered_map<std::string, const vh::Unit*> contexts;
    const auto context_unit = [&](const std::string_view selected)
        -> const vh::Unit* {
      const auto [known, inserted]
          = contexts.try_emplace(std::string { selected }, nullptr);
      if (!inserted) {
        return known->second;
      }
      const auto parts = support::split_vhdl_selected_name(selected);
      if (parts.empty()) {
        return nullptr;
      }
      const auto library = parts.size() >= 2U
          ? parts[parts.size() - 2U]
          : std::string_view { "work" };
      const auto context = parts.back();
      const auto library_name
          = support::canonical_vhdl_spelling(std::string { library });
      for (const auto* candidate : units_named(units_by_lower_name,
               support::ascii_lower(
                   support::decode_vhdl_identifier(context)))) {
        const auto& unit = *candidate;
        if (unit.kind == vh::UnitKind::context
            && support::canonical_vhdl_spelling(unit.library) == library_name
            && vh::unit_name_matches(unit, context)) {
          known->second = candidate;
          break;
        }
      }
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_found = std::ranges::find_if(
            hir_.units(), [&](const vh::Unit& unit) {
              return unit.kind == vh::UnitKind::context
                  && support::canonical_vhdl_spelling(unit.library)
                      == library_name
                  && vh::unit_name_matches(unit, context);
            });
        if ((old_found == hir_.units().end() ? nullptr : &*old_found)
            != known->second) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: context unit");
        }
      }
      return known->second;
    };
    const auto package_from_prefix = [&](const semantic::ScopeId scope,
                                         const std::string_view prefix)
        -> const vh::Unit* {
      if (const auto declaration_id = lexical_declaration(scope, prefix)) {
        const auto* declaration = hir_.find_declaration(*declaration_id);
        if (declaration != nullptr
            && declaration->package) {
          const auto& target = declaration->package->template_name;
          return package_unit(target.text());
        }
      }
      return package_unit(prefix);
    };
    const auto append_package_member = [&](vh::Name& name,
                                           const vh::Unit& package,
                                           const std::string_view member) {
      if (const auto* overload = overload_in_scope(
              package.scope, member)) {
        name.overloads.insert(name.overloads.end(),
            overload->declarations.begin(), overload->declarations.end());
      }
    };
    // `use pkg.T` with a type mark also makes visible the package's
    // explicit homographs of T's predefined operators: those whose profile
    // names T's base type (IEEE 1076-2008 12.4).
    const auto append_type_mark_operators = [&](vh::Name& name,
        const semantic::ScopeId scope, const vh::Unit& context_owner,
        const std::string_view spelling, const std::size_t separator,
        const std::string_view wanted) {
      static constexpr std::array<std::string_view, 16U> word_operators {
          "and", "or", "nand", "nor", "xor", "xnor", "not", "abs", "mod",
          "rem", "sll", "srl", "sla", "sra", "rol", "ror" };
      const bool operator_symbol = !wanted.empty()
          && ((std::isalpha(static_cast<unsigned char>(wanted.front())) == 0
                  && wanted.front() != '\\' && wanted.front() != '\'')
              || std::ranges::any_of(word_operators,
                  [&](const std::string_view word) {
                    return support::canonical_vhdl_spelling(std::string { word })
                        == support::canonical_vhdl_spelling(
                            std::string { wanted });
                  }));
      // The base type's enumeration literals and physical units are also
      // made visible (12.4).
      if (wanted.empty() || context_owner.standard == "vhdl-1987"
          || context_owner.standard == "vhdl-1993"
          || context_owner.standard == "vhdl-2002") {
        return;
      }
      const auto* package = package_from_prefix(
          scope, spelling.substr(0U, separator));
      if (package == nullptr) {
        return;
      }
      const auto mark_name = support::canonical_vhdl_spelling(
          std::string { spelling.substr(separator + 1U) });
      const auto root = [&](semantic::TypeId type) {
        std::set<std::uint32_t> visited;
        while (type.valid() && visited.insert(type.value()).second) {
          const auto* record = hir_.find_type(type);
          if (record == nullptr
              || (record->form != vh::TypeForm::subtype
                  && record->form != vh::TypeForm::alias)) {
            break;
          }
          type = record->base.type_mark.target;
        }
        return type;
      };
      // Type marks may not be linked yet; then a mark's base is found by
      // following the package's subtype declarations by spelling.
      const auto base_spelling = [&](std::string spelling_name) {
        std::vector<std::string> followed;
        for (;;) {
          if (const auto dot = spelling_name.rfind('.');
              dot != std::string::npos) {
            spelling_name.erase(0U, dot + 1U);
          }
          // A subtype chain that returns to a name already followed ends
          // the walk.
          if (std::ranges::find(followed, spelling_name) != followed.end()) {
            break;
          }
          followed.push_back(spelling_name);
          const auto found = std::ranges::find_if(package->declarations,
              [&](const semantic::DeclarationId id) {
                const auto* declaration = hir_.find_declaration(id);
                return declaration != nullptr
                    && declaration->form == vh::DeclarationForm::subtype
                    && declaration->subtype
                    && support::canonical_vhdl_spelling(declaration->name)
                        == spelling_name;
              });
          if (found == package->declarations.end()) {
            break;
          }
          spelling_name = support::canonical_vhdl_spelling(
              hir_.find_declaration(*found)->subtype->type_mark.spelling);
        }
        return spelling_name;
      };
      for (const auto mark_id : package->declarations) {
        const auto* mark = hir_.find_declaration(mark_id);
        if (mark == nullptr
            || (mark->form != vh::DeclarationForm::type
                && mark->form != vh::DeclarationForm::subtype)
            || support::canonical_vhdl_spelling(mark->name) != mark_name) {
          continue;
        }
        const auto base = root(mark->declared_type ? *mark->declared_type
                : mark->subtype ? mark->subtype->type_mark.target
                : semantic::TypeId { });
        const auto base_name = base_spelling(mark_name);
        const auto names_base = [&](const std::optional<vh::SubtypeIndication>&
                                        subtype) {
          if (!subtype) {
            return false;
          }
          const auto target = root(subtype->type_mark.target);
          if (base.valid() && target.valid()) {
            return target == base;
          }
          return base_spelling(support::canonical_vhdl_spelling(
                     subtype->type_mark.spelling))
              == base_name;
        };
        vh::Name operators;
        append_package_member(operators, *package, name.canonical);
        const auto* base_type = base.valid() ? hir_.find_type(base) : nullptr;
        for (const auto candidate : operators.overloads) {
          const auto* callable = hir_.find_declaration(candidate);
          if (callable != nullptr && !callable->callable) {
            const bool base_literal = base_type != nullptr
                && (std::ranges::any_of(base_type->enumeration_literals,
                        [&](const auto& literal) {
                          return literal.declaration == candidate;
                        })
                    || std::ranges::any_of(base_type->physical_units,
                        [&](const auto& unit) {
                          return unit.declaration == candidate;
                        }));
            if (base_literal
                && std::ranges::find(name.overloads, candidate)
                    == name.overloads.end()) {
              name.overloads.push_back(candidate);
            }
            continue;
          }
          if (callable == nullptr || !operator_symbol) {
            continue;
          }
          const bool related = names_base(callable->callable->return_type)
              || std::ranges::any_of(callable->callable->formals,
                  [&](const semantic::DeclarationId formal_id) {
                    const auto* formal = hir_.find_declaration(formal_id);
                    return formal != nullptr && names_base(formal->subtype);
                  });
          if (related
              && std::ranges::find(name.overloads, candidate)
                  == name.overloads.end()) {
            name.overloads.push_back(candidate);
          }
        }
      }
    };
    const auto resolve_name = [&](vh::Name& name,
                                  const semantic::ScopeId scope) {
      auto prior_overloads = std::move(name.overloads);
      const auto prior_selected = name.selected;
      name.overloads.clear();
      name.selected.reset();
      name.analyzed = false;
      if (const auto separator = name.canonical.rfind('.');
          separator != std::string::npos) {
        const auto prefix = std::string_view { name.canonical }.substr(
            0U, separator);
        const auto member = std::string_view { name.canonical }.substr(
            separator + 1U);
        if (const auto* package = package_from_prefix(scope, prefix)) {
          append_package_member(name, *package, member);
        } else {
          // A flat selected record name retains its root object identity;
          // elaboration walks the remaining member path from its subtype.
          const auto root_separator = name.canonical.find('.');
          const auto root = std::string_view { name.canonical }.substr(
              0U, root_separator);
          if (const auto declaration = lexical_declaration(scope, root)) {
            const auto* record = hir_.find_declaration(*declaration);
            if (record != nullptr
                && record->subtype) {
              name.overloads.push_back(*declaration);
            }
          }
        }
      } else {
        // Enumeration literals are overloadable, and literals of different
        // types are not homographs: an inner literal leaves an outer one of
        // another type visible (IEEE 1076-2008 12.3). The walk continues
        // into the primary unit's region (12.1).
        const auto literals_only = [&](const std::vector<semantic::DeclarationId>&
                                           declarations) {
          return !declarations.empty()
              && std::ranges::all_of(declarations,
                  [&](const semantic::DeclarationId id) {
                    const auto* declaration = hir_.find_declaration(id);
                    return declaration != nullptr
                        && declaration->form
                            == vh::DeclarationForm::enumeration_literal;
                  });
        };
        const auto primary_scope = [&]() -> std::optional<semantic::ScopeId> {
          const auto* unit = owner_unit(scope);
          const auto* primary
              = unit != nullptr ? primary_unit(*unit) : nullptr;
          return primary == nullptr
              ? std::nullopt
              : std::optional { primary->scope };
        };
        // A declaration is visible from its end onwards (IEEE 1076-2008
        // 12.3): in the use's own region, one written after the use does
        // not hide an outer declaration yet.
        const auto declared_after_use = [&](const semantic::DeclarationId id) {
          const auto* declaration = hir_.find_declaration(id);
          const auto& spans = model_.source_spans();
          if (declaration == nullptr || !declaration->source.valid()
              || !name.source.valid()
              || declaration->source.value() >= spans.size()
              || name.source.value() >= spans.size()) {
            return false;
          }
          const auto& declared = spans[declaration->source.value()];
          const auto& used = spans[name.source.value()];
          return declared.file == used.file && !declared.expansion
              && !used.expansion
              && declared.begin.offset > used.begin.offset;
        };
        auto visible_scope = std::optional<semantic::ScopeId> { scope };
        bool primary_visited { };
        while (visible_scope) {
          if (const auto* overload = overload_in_scope(
                  *visible_scope, name.canonical);
              overload != nullptr
              && !(*visible_scope == scope
                  && std::ranges::all_of(overload->declarations,
                      declared_after_use))) {
            if (name.overloads.empty()) {
              if (primary_visited) {
                break;
              }
              name.overloads = overload->declarations;
            } else if (literals_only(overload->declarations)) {
              name.overloads.insert(name.overloads.end(),
                  overload->declarations.begin(),
                  overload->declarations.end());
            } else {
              break;
            }
            if (!literals_only(name.overloads)) {
              break;
            }
          }
          visible_scope = parent_scope(*visible_scope);
          if (!visible_scope && !primary_visited) {
            primary_visited = true;
            visible_scope = primary_scope();
          }
        }
        if (name.overloads.empty()) {
          if (const auto declaration = lexical_declaration(
                  scope, name.canonical)) {
            name.overloads.push_back(*declaration);
          }
        }
        if (name.overloads.empty()) {
          if (const auto* unit = owner_unit(scope)) {
            const auto append_context = [&](const vh::Unit& initial) {
              std::vector<const vh::Unit*> pending { &initial };
              std::set<semantic::UnitId> visited;
              while (!pending.empty()) {
                const auto* context_owner = pending.back();
                pending.pop_back();
                if (!visited.insert(context_owner->id).second) {
                  continue;
                }
                for (const auto& context : context_owner->context) {
                  for (const auto& selected : context.selected_names) {
                    const auto spelling = selected.text();
                    if (context.kind == vh::ContextKind::context_reference) {
                      if (const auto* referenced = context_unit(spelling)) {
                        pending.push_back(referenced);
                      }
                      continue;
                    }
                    if (context.kind != vh::ContextKind::use_clause) {
                      continue;
                    }
                    // `use pkg.member` makes that one member visible
                    // (IEEE 1076-2008 12.4); an operator symbol is spelled
                    // with or without its quotes.
                    if (!spelling.ends_with(".all")) {
                      const auto separator = spelling.rfind('.');
                      if (separator == std::string::npos) {
                        continue;
                      }
                      auto member = std::string_view { spelling }.substr(
                          separator + 1U);
                      if (member.size() >= 2U && member.front() == '"'
                          && member.back() == '"') {
                        member = member.substr(1U, member.size() - 2U);
                      }
                      auto wanted = std::string_view { name.canonical };
                      if (wanted.size() >= 2U && wanted.front() == '"'
                          && wanted.back() == '"') {
                        wanted = wanted.substr(1U, wanted.size() - 2U);
                      }
                      if (support::canonical_vhdl_spelling(std::string { member })
                          != support::canonical_vhdl_spelling(
                              std::string { wanted })) {
                        append_type_mark_operators(name, scope, *context_owner,
                            spelling, separator, wanted);
                        continue;
                      }
                      if (const auto* package = package_from_prefix(scope,
                              std::string_view { spelling }.substr(
                                  0U, separator))) {
                        append_package_member(
                            name, *package, name.canonical);
                      }
                      continue;
                    }
                    // `use inst.all` of a package instance declared in a
                    // declarative region names the instance (4.9, 12.4).
                    if (const auto* package = package_from_prefix(scope,
                            std::string_view { spelling }.substr(
                                0U, spelling.size() - 4U))) {
                      append_package_member(
                          name, *package, name.canonical);
                    }
                  }
                }
              }
            };
            append_context(*unit);
            if (const auto* primary = primary_unit(*unit)) {
              append_context(*primary);
            }
          }
        }
      }
      if (name.overloads.empty()) {
        name.overloads = std::move(prior_overloads);
        name.selected = prior_selected;
        return;
      }
      std::ranges::sort(name.overloads,
          [](const semantic::DeclarationId left,
             const semantic::DeclarationId right) {
            return left.value() < right.value();
          });
      const auto duplicate = std::ranges::unique(name.overloads);
      name.overloads.erase(duplicate.begin(), duplicate.end());
      if (name.overloads.size() == 1U) {
        name.selected = name.overloads.front();
      }
    };

    for (auto& expression : hir_.mutable_expressions()) {
      if (expression.referenced_name) {
        resolve_name(*expression.referenced_name, expression.scope);
      }
    }
    for (const auto& [target, guard] : implicit_guard_targets_) {
      // Expression ids are unique: the indexed find replaces the scan.
      const auto* const found = hir_.find_expression(target);
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop rewrote every
        // expression with the id; the indexed find rewrites the first, so
        // the id must match exactly one record.
        std::size_t old_matches { };
        for (const auto& candidate : hir_.expressions()) {
          if (candidate.id == target) {
            ++old_matches;
          }
        }
        if (old_matches != (found != nullptr ? 1U : 0U)) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: implicit GUARD target expression "
              "by id");
        }
      }
      if (found != nullptr) {
        auto& expression = hir_.mutable_expressions()[static_cast<std::size_t>(
            found - hir_.expressions().data())];
        if (expression.referenced_name) {
          expression.referenced_name->selected = guard;
          expression.referenced_name->overloads = { guard };
        }
      }
    }
    for (auto& statement : hir_.mutable_statements()) {
      if (statement.kind == vh::StatementKind::procedure_call) {
        resolve_name(statement.procedure, statement.scope);
      }
    }
    const auto find_declaration = [&](const semantic::DeclarationId id)
        -> const vh::Declaration* {
      const auto* const indexed = hir_.find_declaration(id);
      shadow_declaration(id, indexed,
          "application_vhdl_executable_hir.cpp:resolve_expression_names: "
          "declaration by id");
      return indexed;
    };
    // BD2 E1 R2: the declarations by canonical name (table order) and the
    // types by the declaration they define, once: this pass appends neither
    // (it appends expressions only).
    std::unordered_map<std::string, std::vector<std::uint32_t>>
        declarations_by_canonical_name;
    for (std::size_t position = 0; position < hir_.declarations().size();
        ++position) {
      declarations_by_canonical_name[support::canonical_vhdl_spelling(
                                         hir_.declarations()[position].name)]
          .push_back(static_cast<std::uint32_t>(position));
    }
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>>
        types_by_declaration;
    for (std::size_t position = 0; position < hir_.types().size();
        ++position) {
      types_by_declaration[hir_.types()[position].declaration.value()]
          .push_back(static_cast<std::uint32_t>(position));
    }
    const auto indexed_object = [](const vh::DeclarationForm form) {
      switch (form) {
        case vh::DeclarationForm::generic_constant:
        case vh::DeclarationForm::port:
        case vh::DeclarationForm::signal:
        case vh::DeclarationForm::constant:
        case vh::DeclarationForm::variable:
        case vh::DeclarationForm::alias:
          return true;
        default:
          return false;
      }
    };
    // `obj.f(i)` of a protected object whose type declares `f` only as
    // functions without parameters calls `f` and indexes its result (IEEE
    // 1076-2008 9.3.4, 5.6.2).
    const auto parameterless_protected_function_indexed = [&](
        const vh::Expression& call) {
      const auto dot = call.text.rfind('.');
      if (dot == std::string::npos || dot == 0U) {
        return false;
      }
      const auto object = support::canonical_vhdl_spelling(
          call.text.substr(0U, dot));
      const auto method = support::canonical_vhdl_spelling(
          call.text.substr(dot + 1U));
      bool found = false;
      const auto named_declarations = declarations_by_canonical_name.find(object);
      if (named_declarations == declarations_by_canonical_name.end()) {
        return found;
      }
      for (const auto declaration_index : named_declarations->second) {
        const auto& declaration = hir_.declarations()[declaration_index];
        if (!declaration.subtype || declaration.callable) {
          continue;
        }
        const auto* type = hir_.find_type(declaration.subtype->type_mark.target);
        if (type == nullptr
            || type->form != vh::TypeForm::protected_type) {
          continue;
        }
        for (const auto member_id : type->protected_members) {
          const auto* member = find_declaration(member_id);
          if (member == nullptr
              || support::canonical_vhdl_spelling(member->name) != method) {
            continue;
          }
          if (!member->callable || !member->callable->function
              || !member->callable->formals.empty()
              || !member->callable->return_type) {
            return false;
          }
          found = true;
        }
      }
      return found;
    };
    const auto parameterless_protected_function = [&](
        const vh::Expression& call) {
      const bool result = parameterless_protected_function_indexed(call);
      if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
        // declaration with a types find_if inside.
        const auto old_answer = [&]() {
          const auto dot = call.text.rfind('.');
          if (dot == std::string::npos || dot == 0U) {
            return false;
          }
          const auto object = support::canonical_vhdl_spelling(
              call.text.substr(0U, dot));
          const auto method = support::canonical_vhdl_spelling(
              call.text.substr(dot + 1U));
          bool old_found = false;
          for (const auto& declaration : hir_.declarations()) {
            if (!declaration.subtype || declaration.callable
                || support::canonical_vhdl_spelling(declaration.name)
                    != object) {
              continue;
            }
            const auto type = std::ranges::find_if(hir_.types(),
                [&](const vh::TypeDefinition& candidate) {
                  return candidate.id
                      == declaration.subtype->type_mark.target;
                });
            if (type == hir_.types().end()
                || type->form != vh::TypeForm::protected_type) {
              continue;
            }
            for (const auto member_id : type->protected_members) {
              const auto* member = find_declaration(member_id);
              if (member == nullptr
                  || support::canonical_vhdl_spelling(member->name)
                      != method) {
                continue;
              }
              if (!member->callable || !member->callable->function
                  || !member->callable->formals.empty()
                  || !member->callable->return_type) {
                return false;
              }
              old_found = true;
            }
          }
          return old_found;
        }();
        if (old_answer != result) {
          semantic::detail::lookup_shadow_mismatch(
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: parameterless protected function");
        }
      }
      return result;
    };
    std::vector<vh::Expression> indexed_prefixes;
    for (auto& expression : hir_.mutable_expressions()) {
      // One actual per index of a multidimensional object (`t('1', '0')`).
      if (expression.kind != vh::ExpressionKind::call
          || expression.operands.empty()
          || std::ranges::any_of(expression.argument_names,
              [](const std::string& argument) { return !argument.empty(); })
          || !expression.referenced_name) {
        continue;
      }
      const bool protected_result = !expression.referenced_name->selected
          && expression.referenced_name->overloads.empty()
          && parameterless_protected_function(expression);
      if (!expression.referenced_name->selected && !protected_result) {
        continue;
      }
      const auto* declaration = protected_result
          ? nullptr
          : find_declaration(*expression.referenced_name->selected);
      // A function without parameters called with actuals is called and
      // its result indexed (IEEE 1076-2008 8.1, 9.3.4).
      const bool indexed_result = protected_result
          || (declaration != nullptr
          && declaration->callable && declaration->callable->function
          && declaration->callable->formals.empty()
          && declaration->callable->return_type
          && std::ranges::all_of(expression.referenced_name->overloads,
              [&](const semantic::DeclarationId overload) {
                const auto* candidate = find_declaration(overload);
                return candidate != nullptr && candidate->callable
                    && candidate->callable->function
                    && candidate->callable->formals.empty();
              }));
      if (indexed_result) {
        const auto prefix_origin = origin(
            expression.source, expression.origin, "VHDL indexed function result");
        const auto prefix_id = model_.add_expression_identity(
            expression.scope, expression.source, prefix_origin);
        vh::Expression prefix;
        prefix.id = prefix_id;
        prefix.scope = expression.scope;
        prefix.kind = vh::ExpressionKind::name;
        prefix.text = expression.text;
        prefix.source = expression.source;
        prefix.origin = prefix_origin;
        prefix.referenced_name = expression.referenced_name;
        indexed_prefixes.push_back(std::move(prefix));
        expression.kind = vh::ExpressionKind::index;
        expression.text = "index";
        expression.referenced_name.reset();
        expression.operands.insert(expression.operands.begin(), prefix_id);
        expression.argument_names.clear();
        continue;
      }
      // An object alias without a subtype indication denotes its object
      // and has that object's subtype (IEEE 1076-2008 6.6.2).
      // An alias of a record element or other subelement of an object
      // (`alias a is s.f`) is an object alias too (6.6.2).
      const bool untyped_object_alias = declaration != nullptr
          && declaration->form == vh::DeclarationForm::alias
          && !declaration->subtype && declaration->alias_target
          && !declaration->alias_signature
          && expression.operands.size() == 1U
          && (declaration->alias_target->selected
                 ? [&] {
                       const auto* aliased = find_declaration(
                           *declaration->alias_target->selected);
                       return aliased != nullptr && aliased->subtype
                           && !aliased->callable
                           && indexed_object(aliased->form);
                   }()
                 : declaration->initializer.has_value());
      if (declaration == nullptr
          || (!declaration->subtype && !untyped_object_alias)
          || !indexed_object(declaration->form)) {
        continue;
      }
      if (expression.operands.size() > 1U) {
        // Several actuals index a multidimensional array only when there is
        // one per dimension; the character literal indices of an
        // enumeration-indexed table (`t('1', '0')`) are converted here,
        // while integer indices keep the call form that already lowers.
        const auto character_index = std::ranges::any_of(
            expression.operands, [&](const semantic::ExpressionId operand) {
              const auto* found = hir_.find_expression(operand);
              shadow_expression(operand, found,
                  "application_vhdl_executable_hir.cpp:"
                  "resolve_expression_names: index operand by id");
              return found != nullptr
                  && found->kind == vh::ExpressionKind::logic_literal;
            });
        std::size_t dimensions { };
        auto type_id = declaration->subtype->type_mark.target;
        std::unordered_set<std::uint32_t> visiting;
        while (type_id.valid() && visiting.insert(type_id.value()).second) {
          const auto* type = hir_.find_type(type_id);
          shadow_type(type_id, type,
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: type by id");
          if (type == nullptr) {
            break;
          }
          if (type->form == vh::TypeForm::array) {
            dimensions = type->array_dimensions.size();
            break;
          }
          type_id = type->base.type_mark.target;
        }
        if (!character_index || dimensions != expression.operands.size()) {
          continue;
        }
      }
      auto designator = std::string_view { expression.text };
      if (const auto separator = designator.find_last_of(".:");
          separator != std::string_view::npos) {
        designator.remove_prefix(separator + 1U);
      }
      // A selected record element of the object (`v.re1(1)`) is an indexed
      // name too.
      const auto record_member = [&] {
        if (!declaration->subtype) {
          return false;
        }
        const auto text = support::canonical_vhdl_spelling(expression.text);
        const auto root = support::canonical_vhdl_spelling(declaration->name);
        const auto at = text.find(root + ".");
        if (at == std::string::npos
            || (at != 0U && text[at - 1U] != '.')) {
          return false;
        }
        auto member = std::string_view { text }.substr(at + root.size() + 1U);
        member = member.substr(0U, member.find('.'));
        auto type_id = declaration->subtype->type_mark.target;
        std::unordered_set<std::uint32_t> visiting;
        while (type_id.valid() && visiting.insert(type_id.value()).second) {
          const auto* type = hir_.find_type(type_id);
          shadow_type(type_id, type,
              "application_vhdl_executable_hir.cpp:"
              "resolve_expression_names: type by id");
          if (type == nullptr) {
            return false;
          }
          if (type->form == vh::TypeForm::record) {
              return std::ranges::any_of(
                  type->record_elements, [&](const vh::RecordElement& element) {
                      return support::canonical_vhdl_spelling(element.name)
                          == member;
                  });
          }
          if (type->form != vh::TypeForm::subtype
              && type->form != vh::TypeForm::alias) {
            return false;
          }
          type_id = type->base.type_mark.target;
        }
        return false;
      };
      if (support::canonical_vhdl_spelling(std::string { designator })
              != support::canonical_vhdl_spelling(declaration->name)
          && !record_member()) {
        // A selected-name method with one actual can resolve its receiver as
        // an object while callable overload resolution is still pending. It
        // is not an indexed name merely because that receiver is indexable.
        continue;
      }

      const auto prefix_origin = origin(
          expression.source, expression.origin, "VHDL indexed-name prefix");
      const auto prefix_id = model_.add_expression_identity(
          expression.scope, expression.source, prefix_origin);
      vh::Expression prefix;
      prefix.id = prefix_id;
      prefix.scope = expression.scope;
      prefix.kind = vh::ExpressionKind::name;
      prefix.text = expression.text;
      prefix.source = expression.source;
      prefix.origin = prefix_origin;
      prefix.referenced_name = expression.referenced_name;
      indexed_prefixes.push_back(std::move(prefix));

      expression.kind = vh::ExpressionKind::index;
      expression.text = "index";
      expression.referenced_name.reset();
      expression.operands.insert(expression.operands.begin(), prefix_id);
      expression.argument_names.clear();
    }
    hir_.mutable_expressions().insert(
        hir_.mutable_expressions().end(),
        std::make_move_iterator(indexed_prefixes.begin()),
        std::make_move_iterator(indexed_prefixes.end()));
    // A discrete subtype name as the sole index is a slice over the
    // subtype's range (IEEE 1076-2008 8.5): `v(idx)` is
    // `v(idx'left to idx'right)` in the subtype's direction.
    {
      std::vector<vh::Expression> bounds;
      for (auto& expression : hir_.mutable_expressions()) {
        if (expression.kind != vh::ExpressionKind::index
            || expression.operands.size() != 2U) {
          continue;
        }
        const auto* operand = hir_.find_expression(expression.operands[1]);
        shadow_expression(expression.operands[1], operand,
            "application_vhdl_executable_hir.cpp:resolve_expression_names: "
            "slice operand by id");
        if (operand == nullptr
            || operand->kind != vh::ExpressionKind::name
            || !operand->referenced_name
            || !operand->referenced_name->selected) {
          continue;
        }
        const auto* declaration = find_declaration(
            *operand->referenced_name->selected);
        if (declaration == nullptr
            || (declaration->form != vh::DeclarationForm::type
                && declaration->form != vh::DeclarationForm::subtype)) {
          continue;
        }
        // The direction of the subtype's own range, or of its type's.
        std::optional<bool> descending;
        if (declaration->subtype) {
          for (const auto& constraint : declaration->subtype->constraints) {
            if (constraint.kind == vh::RangeKind::discrete) {
              descending = constraint.descending;
            }
          }
        }
        if (!descending && semantic::detail::verify_lookup_shadow()) {
          // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every type
          // (the last scalar range of the types defined by the declaration).
          std::optional<bool> old_descending;
          for (const auto& type : hir_.types()) {
            if (type.declaration == declaration->id && type.scalar_range) {
              old_descending = type.scalar_range->descending;
            }
          }
          std::optional<bool> new_descending;
          if (const auto shadow_defined = types_by_declaration.find(
                  declaration->id.value());
              shadow_defined != types_by_declaration.end()) {
            for (const auto type_index : shadow_defined->second) {
              const auto& type = hir_.types()[type_index];
              if (type.scalar_range) {
                new_descending = type.scalar_range->descending;
              }
            }
          }
          if (old_descending != new_descending) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_executable_hir.cpp:"
                "resolve_expression_names: types defined by a declaration");
          }
        }
        if (!descending) {
          if (const auto defined = types_by_declaration.find(
                  declaration->id.value());
              defined != types_by_declaration.end()) {
            for (const auto type_index : defined->second) {
              const auto& type = hir_.types()[type_index];
              if (type.scalar_range) {
                descending = type.scalar_range->descending;
              }
            }
          }
        }
        if (!descending) {
          continue;
        }
        const auto operand_id = expression.operands[1];
        const auto bound = [&](const std::string_view attribute) {
          const auto bound_origin = origin(expression.source,
              expression.origin, "VHDL subtype slice bound");
          const auto bound_id = model_.add_expression_identity(
              expression.scope, expression.source, bound_origin);
          vh::Expression value;
          value.id = bound_id;
          value.scope = expression.scope;
          value.kind = vh::ExpressionKind::call;
          value.text = std::string { attribute };
          value.source = expression.source;
          value.origin = bound_origin;
          value.operands.push_back(operand_id);
          bounds.push_back(std::move(value));
          return bound_id;
        };
        const auto left = bound("'left");
        const auto right = bound("'right");
        expression.kind = vh::ExpressionKind::slice;
        expression.text = *descending ? "downto" : "to";
        expression.range_direction = *descending
            ? vh::WrittenRangeDirection::downto
            : vh::WrittenRangeDirection::to;
        expression.operands = { expression.operands[0], left, right };
      }
      hir_.mutable_expressions().insert(hir_.mutable_expressions().end(),
          std::make_move_iterator(bounds.begin()),
          std::make_move_iterator(bounds.end()));
    }
    const auto find_expression = [&](const semantic::ExpressionId id)
        -> const vh::Expression* {
      const auto* const indexed = hir_.find_expression(id);
      shadow_expression(id, indexed,
          "application_vhdl_executable_hir.cpp:resolve_expression_names: "
          "expression by id");
      return indexed;
    };
    const auto actual_type_identity = [&](const vh::Expression& expression)
        -> std::optional<std::string> {
      if (!expression.nominal_type.empty()) {
        return "nominal:" + expression.nominal_type;
      }
      if (!expression.referenced_name
          || !expression.referenced_name->selected) {
        return std::nullopt;
      }
      const auto* declaration = find_declaration(
          *expression.referenced_name->selected);
      if (declaration == nullptr || !declaration->subtype) {
        return std::nullopt;
      }
      const auto& mark = declaration->subtype->type_mark;
      return mark.target.valid()
          ? std::optional<std::string>{
                "type:" + std::to_string(mark.target.value())}
          : !mark.spelling.empty()
              ? std::optional<std::string>{"mark:" + mark.spelling}
              : std::nullopt;
    };

    for (auto& expression : hir_.mutable_expressions()) {
      if (expression.kind != vh::ExpressionKind::call
          || !expression.referenced_name) {
        continue;
      }
      std::vector<std::pair<semantic::DeclarationId,
                            std::vector<std::string>>> inferred_candidates;
      bool has_unspecified_candidate = false;
      auto candidate_ids = expression.referenced_name->overloads;
      if (expression.referenced_name->selected
          && std::ranges::find(candidate_ids,
                 *expression.referenced_name->selected)
              == candidate_ids.end()) {
        candidate_ids.push_back(*expression.referenced_name->selected);
      }
      for (const auto candidate_id : candidate_ids) {
        const auto* candidate = find_declaration(candidate_id);
        if (candidate == nullptr || !candidate->callable
            || !candidate->callable->function
            || candidate->callable->formals.size()
                != expression.operands.size()) {
          continue;
        }
        std::vector<const vh::Expression*> actuals(
            candidate->callable->formals.size());
        bool association_valid = true;
        for (std::size_t index = 0;
             index < expression.operands.size(); ++index) {
          std::size_t formal_index = index;
          if (index < expression.argument_names.size()
              && !expression.argument_names[index].empty()) {
            const auto named = std::ranges::find_if(
                candidate->callable->formals,
                [&](const semantic::DeclarationId formal_id) {
                  const auto* formal = find_declaration(formal_id);
                  return formal != nullptr
                      && support::canonical_vhdl_spelling(formal->name)
                          == support::canonical_vhdl_spelling(
                              expression.argument_names[index]);
                });
            if (named == candidate->callable->formals.end()) {
              association_valid = false;
              break;
            }
            formal_index = static_cast<std::size_t>(std::distance(
                candidate->callable->formals.begin(), named));
          }
          if (actuals[formal_index] != nullptr) {
            association_valid = false;
            break;
          }
          actuals[formal_index] = find_expression(
              expression.operands[index]);
        }
        if (!association_valid
            || std::ranges::any_of(actuals, [](const auto* actual) {
                 return actual == nullptr;
               })) {
          continue;
        }

        std::unordered_map<std::string, std::string> inference;
        bool candidate_uses_unspecified = false;
        bool candidate_valid = true;
        for (std::size_t index = 0;
             index < candidate->callable->formals.size(); ++index) {
          const auto* formal = find_declaration(
              candidate->callable->formals[index]);
          if (formal == nullptr || !formal->subtype
              || formal->subtype->unspecified_class
                  == vh::UnspecifiedTypeClass::none) {
            continue;
          }
          candidate_uses_unspecified = true;
          const auto identity = actual_type_identity(*actuals[index]);
          if (!identity) {
            candidate_valid = false;
            break;
          }
          const auto key =
              formal->subtype->unspecified_inference_identity.empty()
              ? std::to_string(index)
              : formal->subtype->unspecified_inference_identity;
          const auto [found, inserted] = inference.emplace(key, *identity);
          if (!inserted && found->second != *identity) {
            candidate_valid = false;
            break;
          }
        }
        has_unspecified_candidate = has_unspecified_candidate
            || candidate_uses_unspecified;
        if (!candidate_uses_unspecified || !candidate_valid) {
          continue;
        }
        std::vector<std::string> identities;
        identities.reserve(inference.size());
        for (const auto& [key, identity] : inference) {
          identities.push_back(key + "=" + identity);
        }
        std::ranges::sort(identities);
        inferred_candidates.emplace_back(
            candidate_id, std::move(identities));
      }
      if (!has_unspecified_candidate) {
        continue;
      }
      expression.referenced_name->selected.reset();
      expression.inferred_type_identities.clear();
      expression.unspecified_type_inference_unique =
          inferred_candidates.size() == 1U;
      if (expression.unspecified_type_inference_unique) {
        expression.referenced_name->selected =
            inferred_candidates.front().first;
        expression.inferred_type_identities =
            std::move(inferred_candidates.front().second);
      }
    }
  }

  semantic::Model& model_;
  vh::Hir& hir_;
  std::size_t types_indexed_ { };
  std::unordered_map<Key, Positions, KeyHash> types_by_scope_name_;
  std::size_t units_indexed_ { };
  std::unordered_map<std::uint32_t, std::size_t> unit_by_id_;
  std::unordered_map<std::string, Positions> units_by_name_;
  std::size_t declarations_indexed_ { };
  std::unordered_map<Key, Positions, KeyHash> declarations_by_scope_name_;
  std::unordered_map<std::uint32_t, Positions> declarations_by_scope_;
  std::size_t scopes_indexed_ { };
  std::unordered_map<Key, std::uint32_t, KeyHash> scope_by_key_;
  std::size_t overload_sets_indexed_ { };
  bool overload_sets_stale_ { true };
  std::unordered_map<Key, std::uint32_t, KeyHash> overload_by_key_;
  // The implicit GUARD driver of a guarded block assigns the block's own
  // GUARD signal, while its expression sees an enclosing GUARD (IEEE
  // 1076-2008 11.2): target expression and declaration.
  std::vector<std::pair<semantic::ExpressionId, semantic::DeclarationId>>
      implicit_guard_targets_;
};

} // namespace

void complete_vhdl_executable_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics,
    semantic::vhdl::Hir& hir) {
  VhdlExecutableBuilder builder{semantics, hir};
  builder.add_design(parsed);
}

} // namespace fsim::app::application_detail
