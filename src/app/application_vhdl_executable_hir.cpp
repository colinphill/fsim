// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_vhdl_hir_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace fsim::app::application_detail {
namespace {

namespace vh = semantic::vhdl;

class VhdlExecutableBuilder final {
 public:
  VhdlExecutableBuilder(semantic::Model& model, vh::Hir& hir)
      : model_(model), hir_(hir) {}

  void add_design(const frontend::ParsedDesign& parsed,
      frontend::ParsedDesign* const release) {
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
      fill_unit(input, hir_.mutable_units()[*position]);
      if (release != nullptr) {
        release_syntax(release->units[index]);
      }
    }
    rebuild_overload_sets();
    // The written forms that depend on what names denote (indexed names,
    // subtype slices, unspecified-type inference) are completed by name
    // analysis on the names it stores (Analysis::complete_written_forms).
  }

 private:
  // A VHDL unit whose HIR is complete: its syntax tree is freed; it keeps
  // what identifies it (the SystemVerilog builders skip it by language).
  static void release_syntax(frontend::DesignUnit& unit) {
    frontend::DesignUnit released;
    released.kind = unit.kind;
    released.language = unit.language;
    released.vhdl_standard = unit.vhdl_standard;
    released.standard_revision = unit.standard_revision;
    released.name = std::move(unit.name);
    released.library = std::move(unit.library);
    released.primary_name = std::move(unit.primary_name);
    released.span = unit.span;
    unit = std::move(released);
  }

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

  [[nodiscard]] semantic::UnitId scope_unit(
      const semantic::ScopeId scope) const noexcept {
    return model_.scopes()[scope.value()].unit;
  }

  // A name as written (K3): compile-time name analysis decides what it
  // denotes and records it (Analysis::store: selected, overloads, standard,
  // analyzed; Typing::record_on_name), so it carries no selection here.
  [[nodiscard]] vh::Name name(
      const std::string_view spelling,
      const frontend::SourceSpan& span) {
    vh::Name result;
    result.spelling = std::string { spelling };
    result.canonical = support::canonical_vhdl_spelling(std::string { spelling });
    result.source = source(span);
    return result;
  }

  // A signature's type marks as written (4.5.3): name analysis resolves
  // them by visibility (12.3), and the typing reads the marks it stores.
  [[nodiscard]] vh::AliasSignature signature(
      const frontend::VhdlAliasSignature& input) {
    const auto mark = [&](const frontend::Type& type) {
      vh::SubtypeIndication result;
      const auto& written = type.vhdl_written_type_mark.empty()
          ? type.spelling
          : type.vhdl_written_type_mark;
      result.type_mark.spelling = written;
      result.type_mark.source = source(type.vhdl_written_type_mark_span);
      result.written_type_mark = name(written, type.vhdl_written_type_mark_span);
      return result;
    };
    vh::AliasSignature result;
    for (const auto& parameter : input.parameters) {
      result.parameters.push_back(mark(parameter));
    }
    if (input.result) {
      result.result = mark(*input.result);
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
      output.text = input.text;
      // The parser keeps a range's or slice's reserved word, lowered, as the
      // node's text (5.2.1, 8.5); the HIR stores the direction it means.
      if (input.kind == frontend::ExpressionKind::Binary
          || input.kind == frontend::ExpressionKind::Slice) {
        output.range_direction
            = vh::range_direction_of_reserved_word(input.text);
      }
      store_operator_symbol(output, input);
      output.source = expression_source;
      output.origin = expression_origin;
      output.nominal_type = input.nominal_type;
      output.builtin_nominal = input.builtin_nominal;
      // The signature after an attribute name's prefix (8.6): its type
      // marks as written, which name analysis resolves (12.3).
      if (input.vhdl_attribute_signature) {
          output.attribute_signature = signature(*input.vhdl_attribute_signature);
      }
      if (input.vhdl_not_a_name && !input.name_components.empty()) {
          output.external_pathname = vhdl_external_pathname(input);
      }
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
          // An expression written without a name (a call of a non-name
          // prefix, an anonymous operand) has no name to resolve (8.1).
          const bool named = input.vhdl_selected_name_spelling
              ? !input.vhdl_selected_name_spelling->empty()
              : !spelling.empty();
          if (named) {
              output.referenced_name = name(spelling, input.span);
              if (input.vhdl_selected_name_spelling) {
                  output.referenced_name->spelling
                      = *input.vhdl_selected_name_spelling;
              }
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
          input.span);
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
      case frontend::StatementKind::PslSample:
        return vh::StatementKind::psl_sample;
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

  [[nodiscard]] semantic::DeclarationId loop_parameter(
      const std::string_view name,
      const std::string_view written_spelling,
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
    vh::Declaration output;
    output.id = declaration_id;
    output.scope = scope;
    output.form = vh::DeclarationForm::constant;
    output.name = name;
    // The written identifier of the parameter (15.4; gate BD2 m44).
    output.spelling = written_spelling;
    output.source = parameter_source;
    output.origin = parameter_origin;
    output.object_class = vh::ObjectClass::constant;
    vh::SubtypeIndication subtype;
    // No model type is looked up by the spelling "integer" (a declaration
    // named INTEGER in an enclosing region is no type of the parameter):
    // the written mark below is the STANDARD row, and typing stores the
    // range's type (10.10).
    subtype.type_mark = {semantic::TypeId {}, source(span), "integer"};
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
    subtype.provided_type = vh::ProvidedType::integer;
    subtype.domain = vh::ValueDomain::integer;
    subtype.signed_value = true;
    catch_up_units();
    const auto owner = unit_position(scope_unit(scope));
    const auto integer_width = owner
            && hir_.units()[*owner].standard == "2019"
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
          input.vhdl_loop_variable_extended
              ? support::encode_vhdl_identifier(input.loop_variable, true)
              : std::string{},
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
      if (found_scope == scope_by_key_.end()) {
        throw std::logic_error{"missing VHDL sequential block scope"};
      }
      child_scope = model_.scopes()[found_scope->second].id;
      output.nested_scope = child_scope;
      // The declarations of the block's scope, in table order.
      catch_up_declarations();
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
        && input.condition.marker
            == support::ExpressionMarker::vhdl_implicit_true;
    if (!indefinite_wait) {
      output.condition = expression(
          input.condition, child_scope, statement_origin);
    }
    output.procedure = name(input.procedure_name, input.span);
    for (const auto& association : input.procedure_arguments) {
      const auto actual = expression(
          association.value, child_scope, statement_origin);
      if (!actual) {
        continue;
      }
      vh::ProcedureAssociation converted;
      if (association.formal) {
        converted.formal = name(*association.formal, association.span);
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
        input.loop_initial.get(), loop_range_scope, statement_origin);
    output.loop_limit = expression(
        input.loop_limit.get(), loop_range_scope, statement_origin);
    if (input.vhdl_loop_range_type) {
      output.loop_range_type = expression(
          *input.vhdl_loop_range_type, loop_range_scope, statement_origin);
    }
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
    if (input.vhdl_psl_sample) {
      output.psl_sample = vh::PslSampleControl {
          input.vhdl_psl_sample->group, input.vhdl_psl_sample->leaf_base,
          input.vhdl_psl_sample->leaf_count,
          input.vhdl_psl_sample->asynchronous,
          input.vhdl_psl_sample->check_only };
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
        input.vhdl_guard.get(), child_scope, statement_origin);
    // A guarded assignment is controlled by the signal GUARD (IEEE
    // 1076-2019 11.6): its equivalent process tests `if GUARD then`, the
    // name GUARD as visible at the statement (a guarded block's implicit
    // GUARD, 11.2, or an explicitly declared signal GUARD). The HIR keeps
    // that implied name as the statement's guard; analysis resolves it
    // (gate BD2 K3) and lowering reads what analysis stored.
    if (input.vhdl_guarded_assignment && !output.guard) {
      frontend::Expression implied;
      implied.kind = frontend::ExpressionKind::Identifier;
      implied.text = "guard";
      implied.span = input.span;
      output.guard = expression(implied, child_scope, statement_origin);
    }
    if (input.vhdl_disconnection_delay) {
      output.disconnection_delay = delay(
          *input.vhdl_disconnection_delay,
          child_scope,
          statement_origin);
    }
    for (const auto& waveform : input.vhdl_waveform) {
      // The statement's value and delay are those of its first waveform
      // element (the parser sets them from it): one expression, so the first
      // element denotes the statement's own value and delay records.
      const auto first = &waveform == &input.vhdl_waveform.front()
          && !waveform.disconnect && input.value.span == waveform.value.span;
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
          : first && output.value
          ? output.value
          : expression(waveform.value, child_scope, statement_origin);
      if (!value) {
        continue;
      }
      output.waveform.push_back({
          *value,
          !waveform.delay ? std::nullopt
              : first && output.delay
              ? output.delay
              : std::optional<vh::Delay>{delay(
                    *waveform.delay, child_scope, statement_origin)},
          waveform.disconnect,
          source(waveform.span)});
    }
    output.unaffected = input.vhdl_unaffected;
    for (const auto& item : input.sensitivities) {
      output.sensitivities.push_back(sensitivity(
          item, child_scope, statement_origin));
    }
    output.report = expression(
        input.vhdl_report_expression.get(), child_scope, statement_origin);
    output.severity = expression(
        input.vhdl_severity_expression.get(), child_scope, statement_origin);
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
      fill_local_packages(
          std::span{input.vhdl_local_packages.data(),
                    input.vhdl_local_packages.size()},
          child_scope);
    }
    hir_.mutable_statements().push_back(std::move(output));
    return id;
  }

  [[nodiscard]] vh::Process& process(const semantic::ProcessId id) {
    // BD2 E1 R2: the indexed find (first record with the id), then the same
    // record through the mutable table.
    const auto* found = hir_.find_process(id);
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
    fill_local_packages(input.vhdl_local_packages, process_scope);
  }

  [[nodiscard]] vh::Declaration* find_callable(
      const std::string_view /*callable_name*/,
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const vh::DeclarationForm form) {
    return find_callable_indexed(span, scope, form);
  }

  // The HIR declaration the region builder made of a parsed item: the first
  // of its scope with its form and source text (K3: one item has one such
  // declaration; its designator is not compared).
  [[nodiscard]] vh::Declaration* find_callable_indexed(
      const frontend::SourceSpan& span,
      const semantic::ScopeId scope,
      const vh::DeclarationForm form) {
    const auto found = declaration_at(scope, source(span), form);
    return found ? &hir_.mutable_declarations()[*found] : nullptr;
  }

  // The position of the first HIR declaration of `scope` with `form` whose
  // source is `declared_at`.
  [[nodiscard]] std::optional<std::uint32_t> declaration_at(
      const semantic::ScopeId scope,
      const semantic::SourceSpanId declared_at,
      const vh::DeclarationForm form) {
    catch_up_declarations();
    const auto found = declaration_by_site_.find(Key {
        scope.value(), declared_at.value(), static_cast<std::uint32_t>(form),
        std::string { } });
    return found == declaration_by_site_.end()
        ? std::nullopt
        : std::optional { found->second };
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
      hir_.mutable_declarations()[static_cast<std::size_t>(
          refreshed_found - hir_.declarations().data())]
          .statements = std::move(statements);
      fill_callable_bodies(
          input.functions, input.procedures, callable_scope);
      fill_protected_types(input.type_aliases, callable_scope);
      fill_local_packages(input.vhdl_local_packages, callable_scope);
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
      hir_.mutable_declarations()[static_cast<std::size_t>(
          refreshed_found - hir_.declarations().data())]
          .statements = std::move(statements);
      fill_callable_bodies(
          input.functions, input.procedures, callable_scope);
      fill_protected_types(input.type_aliases, callable_scope);
      fill_local_packages(input.vhdl_local_packages, callable_scope);
    }
  }

  // The subprogram bodies and protected types of each package declaration
  // or body that is a declarative item of the region `scope` (4.7, 4.8), in
  // the package's own region.
  void fill_local_packages(
      const std::span<const frontend::DesignUnit> packages,
      const semantic::ScopeId scope) {
    for (const auto& input : packages) {
      const auto form = input.primary_name.empty()
          ? vh::DeclarationForm::package_declaration
          : vh::DeclarationForm::package_body;
      const auto* const output = find_callable(input.name, input.span, scope, form);
      if (output == nullptr || !output->nested_scope) {
        continue;
      }
      const auto package_scope = *output->nested_scope;
      fill_callable_bodies(input.functions, input.procedures, package_scope);
      fill_generic_templates(
          input.generic_function_templates,
          input.generic_procedure_templates,
          package_scope);
      fill_protected_types(input.type_aliases, package_scope);
      fill_local_packages(input.vhdl_local_packages, package_scope);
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
      const auto position = declaration_at(
          scope, input_source, vh::DeclarationForm::type);
      const vh::Declaration* found
          = position ? &hir_.declarations()[*position] : nullptr;
      if (found == nullptr || !found->nested_scope) {
        continue;
      }
      fill_callable_bodies(
          input.type.vhdl_protected->functions,
          input.type.vhdl_protected->procedures,
          *found->nested_scope);
      fill_local_packages(
          input.type.vhdl_protected->vhdl_local_packages,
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
    fill_local_packages(input.vhdl_local_packages, output.scope);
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
      // The driver's target `guard` denotes the block's own implicit GUARD,
      // declared in force from the condition's start (application_vhdl_
      // hir_builder.cpp): name analysis resolves it (12.3, 11.2).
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
      // The else region the builder kept (else_branch): an elsif branch is
      // that region itself, filled as a region (IEEE 1076-2008 11.8).
      const auto found = std::ranges::find(
          output.nested, true, &vh::GenerateRegion::else_branch);
      if (found != output.nested.end()) {
        if (input.else_body.generate_regions.size() == 1U
            && input.else_body.generate_regions.front().vhdl_elsif) {
          fill_generate(input.else_body.generate_regions.front(), *found);
        } else {
          fill_generate_body(input.else_body, *found);
        }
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
    // The check-only PSL sampling statements (gate BD2 F-K-V123): analyzed
    // and typed in the unit's scope, never lowered.
    for (const auto& item : input.vhdl_psl_checks) {
      output.psl_checks.push_back(statement(
          item, output.scope, output.origin));
    }
    fill_callable_bodies(input.functions, input.procedures, output.scope);
    fill_generic_templates(
        input.generic_function_templates,
        input.generic_procedure_templates,
        output.scope);
    fill_protected_types(input.type_aliases, output.scope);
    fill_local_packages(input.vhdl_local_packages, output.scope);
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

  void catch_up_units() {
    const auto& units = hir_.units();
    if (units_indexed_ > units.size()) {
      units_indexed_ = 0U;
      unit_by_id_.clear();
    }
    const auto before = units_indexed_;
    for (auto position = units_indexed_; position < units.size(); ++position) {
      unit_by_id_.try_emplace(units[position].id.value(), position);
    }
    units_indexed_ = units.size();
    if (before != units_indexed_) {
      // The one verify layer of the builder's indexes (gate BD2 K6): the map
      // is built again from the table and compared at each extension.
      semantic::verify_index(
          "application_vhdl_executable_hir.cpp: unit index",
          "vhdl-exec-builder", unit_by_id_,
          [&units] {
            std::unordered_map<std::uint32_t, std::size_t> fresh;
            for (std::size_t position { }; position < units.size(); ++position) {
              fresh.try_emplace(units[position].id.value(), position);
            }
            return fresh;
          },
          [](auto& index) { index.try_emplace(~0U, 0U); });
    }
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
      declaration_by_site_.clear();
      declarations_by_scope_.clear();
    }
    const auto before = declarations_indexed_;
    const auto add = [&declarations](auto& by_site, auto& by_scope,
                         const std::size_t position) {
      const auto& declaration = declarations[position];
      const auto index = static_cast<std::uint32_t>(position);
      by_site.try_emplace(
          Key { declaration.scope.value(), declaration.source.value(),
              static_cast<std::uint32_t>(declaration.form), std::string { } },
          index);
      by_scope[declaration.scope.value()].push_back(index);
    };
    for (auto position = declarations_indexed_; position < declarations.size();
        ++position) {
      add(declaration_by_site_, declarations_by_scope_, position);
    }
    declarations_indexed_ = declarations.size();
    if (before != declarations_indexed_) {
      auto view = std::tie(declaration_by_site_, declarations_by_scope_);
      semantic::verify_index(
          "application_vhdl_executable_hir.cpp: declaration indexes",
          "vhdl-exec-builder", view,
          [&] {
            std::unordered_map<Key, std::uint32_t, KeyHash> by_site;
            std::unordered_map<std::uint32_t, Positions> by_scope;
            for (std::size_t position { }; position < declarations.size();
                ++position) {
              add(by_site, by_scope, position);
            }
            return std::tuple { std::move(by_site), std::move(by_scope) };
          },
          [](auto& indexes) { std::get<1>(indexes)[~0U].push_back(0U); });
    }
  }

  void catch_up_scopes() {
    const auto& scopes = model_.scopes();
    if (scopes_indexed_ > scopes.size()) {
      scopes_indexed_ = 0U;
      scope_by_key_.clear();
    }
    const auto before = scopes_indexed_;
    const auto add = [&scopes](auto& by_key, const std::size_t position) {
      const auto& scope = scopes[position];
      if (!scope.parent) {
        return;
      }
      // Only a named scope is looked up by its name.
      by_key.try_emplace(
          Key { scope.parent->value(), scope.source.value(),
              static_cast<std::uint32_t>(scope.role),
              scope.role == semantic::ScopeRole::named
                      || scope.role == semantic::ScopeRole::generate_alternative
                  ? scope.name
                  : std::string { } },
          static_cast<std::uint32_t>(position));
    };
    for (auto position = scopes_indexed_; position < scopes.size(); ++position) {
      add(scope_by_key_, position);
    }
    scopes_indexed_ = scopes.size();
    if (before != scopes_indexed_) {
      semantic::verify_index(
          "application_vhdl_executable_hir.cpp: scope index",
          "vhdl-exec-builder", scope_by_key_,
          [&] {
            std::unordered_map<Key, std::uint32_t, KeyHash> fresh;
            for (std::size_t position { }; position < scopes.size(); ++position) {
              add(fresh, position);
            }
            return fresh;
          },
          [](auto& index) { index.try_emplace(Key { ~0U, 0U, 0U, { } }, 0U); });
    }
  }

  // The persisted overload-set table (vh::Hir::overload_sets: codec, linker
  // projection and validation read it), with the declarations this pass
  // added. The builder resolves no name from it (gate BD2 K3).
  void rebuild_overload_sets() {
    std::map<std::pair<semantic::ScopeId, std::string>,
             std::vector<semantic::DeclarationId>> groups;
    for (const auto& declaration : hir_.declarations()) {
        // An unnamed declaration has no designator (12.3).
        if (declaration.name.empty()) {
            continue;
        }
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

  semantic::Model& model_;
  vh::Hir& hir_;
  std::size_t units_indexed_ { };
  std::unordered_map<std::uint32_t, std::size_t> unit_by_id_;
  std::size_t declarations_indexed_ { };
  // (scope, source, form) -> the first declaration of that site.
  std::unordered_map<Key, std::uint32_t, KeyHash> declaration_by_site_;
  std::unordered_map<std::uint32_t, Positions> declarations_by_scope_;
  std::size_t scopes_indexed_ { };
  std::unordered_map<Key, std::uint32_t, KeyHash> scope_by_key_;
};

} // namespace

void complete_vhdl_executable_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics,
    semantic::vhdl::Hir& hir,
    frontend::ParsedDesign* const release) {
  VhdlExecutableBuilder builder{semantics, hir};
  builder.add_design(parsed, release);
}

} // namespace fsim::app::application_detail
