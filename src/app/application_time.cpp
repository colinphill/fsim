// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_time.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "application_compiled_source.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/stack_growth.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

std::optional<ParsedMagnitude> magnitude_and_unit(std::string_view text)  {
  std::string compact;
  compact.reserve(text.size());
  for (const char character : text) {
    if (std::isspace(static_cast<unsigned char>(character)) == 0
        && character != '_') {
      compact.push_back(static_cast<char>(
          std::tolower(static_cast<unsigned char>(character))));
    }
  }
  const auto split = std::find_if(
      compact.begin(), compact.end(),
      [](const char character) {
        return character < '0' || character > '9';
      });
  if (split == compact.begin()) {
    return std::nullopt;
  }
  const auto* number_end =
      compact.data() + std::distance(compact.begin(), split);
  std::uint64_t magnitude = 0;
  const auto [end, conversion_error] =
      std::from_chars(compact.data(), number_end, magnitude);
  if (conversion_error != std::errc{} || end != number_end) {
    return std::nullopt;
  }
  return ParsedMagnitude{
      magnitude, std::string(split, compact.end())};
}

std::optional<std::uint64_t> unit_femtoseconds(std::string_view unit)  {
  return support::vhdl_time_unit_femtoseconds(unit == "s" ? "sec" : unit);
}

template <typename Function>
void visit_delay(frontend::Delay& delay, Function& function)  {
  function(delay);
  for (auto& additional : delay.additional_values) {
    visit_delay(additional, function);
  }
}

template <typename Function>
void visit_delays(
    std::vector<frontend::Statement>& statements,
    Function&& function)  {
  if (!fsim::support::stack_growth_detail::has_room()) {
      return fsim::support::with_stack(
          [&] { return visit_delays(statements, function); });
  }
  for (auto& statement : statements) {
    if (!statement.vhdl_waveform.empty()) {
      for (auto& element : statement.vhdl_waveform) {
        if (element.delay) {
          visit_delay(*element.delay, function);
        }
      }
      statement.delay = statement.vhdl_waveform.front().delay;
    } else if (statement.delay) {
      visit_delay(*statement.delay, function);
    }
    if (statement.vhdl_rejection_limit) {
      visit_delay(*statement.vhdl_rejection_limit, function);
    }
    visit_delays(statement.statements, function);
    visit_delays(statement.else_statements, function);
    for (auto& alternative : statement.case_alternatives) {
      visit_delays(alternative.statements, function);
    }
  }
}

template <typename Function>
void visit_signal_delays(
    std::vector<frontend::SignalDeclaration>& signals,
    Function& function) {
  for (auto& signal : signals) {
    if (signal.net_delay) {
      visit_delay(*signal.net_delay, function);
    }
    if (signal.charge_decay) {
      visit_delay(*signal.charge_decay, function);
    }
  }
}

template <typename Function>
void visit_instance_delays(
    std::vector<frontend::Instance>& instances,
    Function& function) {
  for (auto& instance : instances) {
    if (instance.udp_delay) {
      visit_delay(*instance.udp_delay, function);
    }
  }
}

template <typename Function>
void visit_primitive_delays(
    std::vector<frontend::VerilogPrimitiveInstance>& primitives,
    Function& function) {
  for (auto& primitive : primitives) {
    if (primitive.delay) {
      visit_delay(*primitive.delay, function);
    }
  }
}

template <typename Function>
void visit_specify_delays(
    std::vector<frontend::VerilogSpecifyBlock>& blocks,
    Function& function) {
  for (auto& block : blocks) {
    for (auto& specparam : block.specparams) {
      if (specparam.path_pulse_reject_delay) {
        visit_delay(*specparam.path_pulse_reject_delay, function);
      }
      if (specparam.path_pulse_error_delay) {
        visit_delay(*specparam.path_pulse_error_delay, function);
      }
    }
    for (auto& path : block.module_paths) {
      for (auto& delay : path.delays) {
        visit_delay(delay, function);
      }
    }
    for (auto& check : block.timing_checks) {
      for (auto& limit : check.normalized_limits) {
        visit_delay(limit, function);
      }
      if (check.normalized_threshold) {
        visit_delay(*check.normalized_threshold, function);
      }
    }
  }
}

template <typename Function>
void visit_clocking_delays(
    std::vector<frontend::SystemVerilogClockingBlock>& blocks,
    Function& function) {
  const auto visit_skew = [&](frontend::SystemVerilogClockingSkew& skew) {
    if (skew.delay) {
      visit_delay(*skew.delay, function);
    }
  };
  for (auto& block : blocks) {
    if (block.default_input_skew) {
      visit_skew(*block.default_input_skew);
    }
    if (block.default_output_skew) {
      visit_skew(*block.default_output_skew);
    }
    for (auto& signal : block.signals) {
      if (signal.skew) {
        visit_skew(*signal.skew);
      }
      if (signal.output_skew) {
        visit_skew(*signal.output_skew);
      }
    }
  }
}

template <typename Function>
void visit_procedure_delays(
    frontend::ProcedureDeclaration& procedure,
    Function& function) {
  visit_delays(procedure.statements, function);
  for (auto& nested : procedure.procedures) {
    visit_procedure_delays(nested, function);
  }
}

template <typename Function>
void visit_class_delays(
    std::vector<frontend::SystemVerilogClassDeclaration>& classes,
    Function& function) {
  for (auto& declaration : classes) {
    for (auto& method : declaration.methods) {
      visit_delays(method.statements, function);
    }
    visit_class_delays(declaration.nested_classes, function);
  }
}

template <typename Function>
void visit_generate_delays(
    std::vector<frontend::GenerateRegion>& regions,
    Function& function) {
  const auto visit_body = [&](frontend::GenerateBody& body) {
    visit_signal_delays(body.signals, function);
    visit_instance_delays(body.instances, function);
    visit_primitive_delays(body.verilog_primitives, function);
    visit_delays(body.concurrent_statements, function);
    for (auto& process : body.processes) {
      visit_delays(process.statements, function);
      for (auto& procedure : process.procedures) {
        visit_procedure_delays(procedure, function);
      }
    }
    for (auto& task : body.tasks) {
      visit_delays(task.statements, function);
    }
    for (auto& procedure : body.procedures) {
      visit_procedure_delays(procedure, function);
    }
    visit_class_delays(body.systemverilog_classes, function);
    visit_clocking_delays(body.systemverilog_clocking_blocks, function);
    visit_generate_delays(body.generate_regions, function);
  };
  for (auto& region : regions) {
    visit_body(region.then_body);
    visit_body(region.else_body);
    for (auto& alternative : region.alternatives) {
      visit_body(alternative.body);
    }
  }
}

void validate_vhdl_rejection_limits(
    const std::vector<frontend::Statement>& statements,
    diagnostic::Engine& diagnostics,
    bool& valid)  {
  if (!fsim::support::stack_growth_detail::has_room()) {
      return fsim::support::with_stack(
          [&] { return validate_vhdl_rejection_limits(statements, diagnostics, valid); });
  }
  for (const auto& statement : statements) {
    if (statement.vhdl_waveform.size() > 1) {
      auto previous =
          statement.vhdl_waveform.front().delay
              ? statement.vhdl_waveform.front().delay->magnitude
              : 0;
      for (std::size_t index = 1;
           index < statement.vhdl_waveform.size();
           ++index) {
        const auto current =
            statement.vhdl_waveform[index].delay
                ? statement.vhdl_waveform[index].delay->magnitude
                : 0;
        const auto expression_delay = [](const auto& delay) {
          return delay && delay->expression;
        };
        if (current <= previous
            && !expression_delay(statement.vhdl_waveform[index].delay)
            && !expression_delay(statement.vhdl_waveform[index - 1].delay)) {
          diagnostics.error(
              "FSIM-VHDL-SEM-034",
              "VHDL waveform-element delays must be strictly ascending",
              span(statement.vhdl_waveform[index].span));
          valid = false;
        }
        previous = current;
      }
    }
    if (statement.vhdl_rejection_limit) {
      const auto mechanism =
          statement.vhdl_delay_mechanism.value_or(
              frontend::VhdlDelayMechanism::ImplicitInertial);
      if (mechanism == frontend::VhdlDelayMechanism::Transport) {
        diagnostics.error(
            "FSIM-VHDL-SEM-033",
            "a VHDL reject clause requires the inertial delay mechanism",
            span(statement.vhdl_rejection_limit->span));
        valid = false;
      }
      const auto first_delay =
          !statement.vhdl_waveform.empty()
              ? (statement.vhdl_waveform.front().delay
                     ? statement.vhdl_waveform.front().delay->magnitude
                     : 0)
              : (statement.delay ? statement.delay->magnitude : 0);
      if (statement.vhdl_rejection_limit->magnitude > first_delay) {
        diagnostics.error(
            "FSIM-VHDL-SEM-032",
            "a VHDL rejection limit cannot exceed the first waveform "
            "element delay",
            span(statement.vhdl_rejection_limit->span));
        valid = false;
      }
    }
    validate_vhdl_rejection_limits(
        statement.statements, diagnostics, valid);
    validate_vhdl_rejection_limits(
        statement.else_statements, diagnostics, valid);
    for (const auto& alternative : statement.case_alternatives) {
      validate_vhdl_rejection_limits(
          alternative.statements, diagnostics, valid);
    }
  }
}

namespace {

[[nodiscard]] std::optional<std::uint64_t> unsigned_literal(
    std::string_view text);

template <typename Delay, typename Function>
void visit_hir_delay(
    const Delay& delay,
    const project::DelayMode mode,
    Function& function) {
  const auto* selected = &delay.primary;
  switch (mode) {
    case project::DelayMode::minimum:
      selected = delay.minimum ? &*delay.minimum : selected;
      break;
    case project::DelayMode::typical:
      selected = delay.typical ? &*delay.typical : selected;
      break;
    case project::DelayMode::maximum:
      selected = delay.maximum ? &*delay.maximum : selected;
      break;
  }
  function(*selected);
  for (const auto& additional : delay.additional) {
    visit_hir_delay(additional, mode, function);
  }
}

template <typename Expression, typename Function>
void visit_physical_time_units(
    const std::vector<const Expression*>& expressions,
    const semantic::ExpressionId id,
    std::set<semantic::ExpressionId>& visited,
    Function& function) {
  if (!visited.insert(id).second) {
    return;
  }
  if (!id.valid() || id.value() >= expressions.size()
      || expressions[id.value()] == nullptr) {
    return;
  }
  const auto& expression = *expressions[id.value()];
  if (expression.marker == support::ExpressionMarker::vhdl_physical) {
    const auto unit = std::string_view { expression.marker_argument };
    if (unit_femtoseconds(unit)) {
      function("1" + std::string { unit });
    }
  }
  for (const auto operand : expression.operands) {
    visit_physical_time_units(expressions, operand, visited, function);
  }
}

template <typename Expression>
[[nodiscard]] std::vector<const Expression*> index_hir_expressions(
    const std::vector<Expression>& expressions,
    const std::size_t identity_count) {
  std::vector<const Expression*> result(identity_count, nullptr);
  for (const auto& expression : expressions) {
    if (!expression.id.valid()) {
      continue;
    }
    if (expression.id.value() >= result.size()) {
      result.resize(expression.id.value() + 1U, nullptr);
    }
    result[expression.id.value()] = &expression;
  }
  return result;
}

template <typename Function>
void visit_systemverilog_hir_delays(
    const semantic::sv::Hir& hir,
    const project::DelayMode mode,
    Function& function) {
  for (const auto& declaration : hir.declarations()) {
    if (declaration.delay) {
      visit_hir_delay(*declaration.delay, mode, function);
    }
  }
  for (const auto& statement : hir.statements()) {
    if (statement.delay) {
      visit_hir_delay(*statement.delay, mode, function);
    }
  }
  for (const auto& instance : hir.instances()) {
    if (instance.udp_delay) {
      visit_hir_delay(*instance.udp_delay, mode, function);
    }
  }
  for (const auto& unit : hir.units()) {
    for (const auto& timing : unit.timing) {
      for (const auto& specparam : timing.specparams) {
        if (specparam.path_pulse_reject_delay) {
          visit_hir_delay(
              *specparam.path_pulse_reject_delay, mode, function);
        }
        if (specparam.path_pulse_error_delay) {
          visit_hir_delay(
              *specparam.path_pulse_error_delay, mode, function);
        }
      }
      for (const auto& path : timing.module_paths) {
        for (const auto& delay : path.delays) {
          visit_hir_delay(delay, mode, function);
        }
      }
      for (const auto& check : timing.timing_checks) {
        for (const auto& limit : check.normalized_limits) {
          visit_hir_delay(limit, mode, function);
        }
        if (check.normalized_threshold) {
          visit_hir_delay(
              *check.normalized_threshold, mode, function);
        }
      }
    }
    for (const auto& block : unit.clocking_blocks) {
      if (block.default_input_skew
          && block.default_input_skew->delay) {
        visit_hir_delay(
            *block.default_input_skew->delay, mode, function);
      }
      if (block.default_output_skew
          && block.default_output_skew->delay) {
        visit_hir_delay(
            *block.default_output_skew->delay, mode, function);
      }
      for (const auto& signal : block.signals) {
        if (signal.skew && signal.skew->delay) {
          visit_hir_delay(*signal.skew->delay, mode, function);
        }
        if (signal.output_skew && signal.output_skew->delay) {
          visit_hir_delay(*signal.output_skew->delay, mode, function);
        }
      }
    }
  }
  // Generated declarations, statements, and instances are owned by the
  // same dense HIR tables and are therefore visited exactly once above.
}

template <typename Function>
void visit_vhdl_generate_disconnection_delays(
    const semantic::vhdl::GenerateRegion& region,
    const project::DelayMode mode,
    Function& function) {
  for (const auto& specification : region.disconnection_specifications) {
    visit_hir_delay(specification.delay, mode, function);
  }
  for (const auto& nested : region.nested) {
    visit_vhdl_generate_disconnection_delays(nested, mode, function);
  }
}

template <typename Function>
void visit_vhdl_hir_delays(
    const semantic::vhdl::Hir& hir,
    const project::DelayMode mode,
    Function& function) {
  for (const auto& statement : hir.statements()) {
    if (statement.delay) {
      visit_hir_delay(*statement.delay, mode, function);
    }
    if (statement.rejection_limit) {
      visit_hir_delay(*statement.rejection_limit, mode, function);
    }
    if (statement.disconnection_delay) {
      visit_hir_delay(*statement.disconnection_delay, mode, function);
    }
    for (const auto& element : statement.waveform) {
      if (element.delay) {
        visit_hir_delay(*element.delay, mode, function);
      }
    }
  }
  for (const auto& unit : hir.units()) {
    for (const auto& specification : unit.disconnection_specifications) {
      visit_hir_delay(specification.delay, mode, function);
    }
    for (const auto& generate : unit.generates) {
      visit_vhdl_generate_disconnection_delays(generate, mode, function);
    }
  }
  // Generate alternatives are represented by nested GenerateRegion records;
  // their statement IDs refer to the dense table visited above.
}

// Bare predefined unit names have the same value as a physical literal with
// magnitude one. A visible declaration, including a non-unit homograph,
// prevents the implicit STD.STANDARD fallback.
std::optional<std::uint64_t> implicit_vhdl_time_unit(
    const semantic::CompiledDesign& compiled,
    const semantic::vhdl::Expression& expression)
{
    if (expression.kind != semantic::vhdl::ExpressionKind::name
        || !expression.scope.valid()
        || expression.scope.value() >= compiled.semantics.scopes().size()
        || (expression.referenced_name
            && expression.referenced_name->selected)) {
        return std::nullopt;
    }
    auto spelling = expression.text;
    std::ranges::transform(spelling, spelling.begin(),
        [](const unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });
    const auto factor = spelling == "s"
        ? std::nullopt : unit_femtoseconds(spelling);
    if (!factor) {
        return std::nullopt;
    }
    const semantic::CompiledDesignResolver resolver {
        compiled, compiled.semantics.scopes()[expression.scope.value()].unit
    };
    semantic::vhdl::Name name;
    name.spelling = spelling;
    name.canonical = spelling;
    return resolver.resolve_vhdl(name, expression.scope).status
            == semantic::CompiledResolutionStatus::not_found
        ? factor : std::nullopt;
}

} // namespace

namespace {

// The exact tick count of a real physical time literal (`8.2 ms`) at a
// project resolution; empty when it is not a whole number of ticks within
// the INTEGER range of TIME.
std::optional<std::uint64_t> real_time_literal_ticks(
    const std::string_view magnitude, const std::uint64_t unit_scale,
    const std::uint64_t tick_femtoseconds) {
  const auto femtoseconds =
      semantic::detail::decimal_physical_magnitude(magnitude, unit_scale);
  if (!femtoseconds || *femtoseconds % tick_femtoseconds != 0
      || *femtoseconds / tick_femtoseconds > static_cast<std::uint64_t>(
             std::numeric_limits<std::int64_t>::max())) {
      return std::nullopt;
  }
  return *femtoseconds / tick_femtoseconds;
}

struct QuantizedDelayTicks {
  std::uint64_t per_quantum = 1;
  std::uint64_t total = 0;
  std::string error;
};

// `quanta` delay quanta in ticks: one tick each, or a rounding quantum of
// `rounding_femtoseconds` for a delay rounded to a declared precision.
QuantizedDelayTicks quantized_delay_ticks(const std::uint64_t quanta,
    const bool rounds, const std::uint64_t rounding_femtoseconds,
    const std::uint64_t tick_femtoseconds, const std::string_view resolution) {
  QuantizedDelayTicks result;
  if (rounds) {
    if (rounding_femtoseconds % tick_femtoseconds != 0) {
      result.error = "rounded SystemVerilog delay is not representable at "
                     "project resolution '"
          + std::string{resolution} + "'";
      return result;
    }
    result.per_quantum = rounding_femtoseconds / tick_femtoseconds;
  }
  if (quanta != 0
      && result.per_quantum
          > std::numeric_limits<std::uint64_t>::max() / quanta) {
      result.error = "normalized HDL delay overflows 64-bit simulation ticks";
      return result;
  }
  result.total = quanta * result.per_quantum;
  return result;
}

} // namespace

std::string effective_resolution(
    const project::Config& config,
    const semantic::CompiledDesign& compiled)  {
  if (config.project.time_resolution != "auto") {
    return config.project.time_resolution;
  }
  // A design with VHDL units counts time in femtoseconds, the primary unit
  // of TIME (IEEE 1076-2008 5.2.4.2; owner decision 2026-10-17), so every
  // TIME literal and computed delay keeps its exact value.
  if (std::ranges::any_of(compiled.vhdl_units(), [](const auto& unit) {
        return !support::equal_ignoring_ascii_case(unit.library, "std")
            && !support::equal_ignoring_ascii_case(unit.library, "ieee");
      })) {
    return "1fs";
  }
  std::uint64_t finest_femtoseconds = 1'000'000;
  std::string finest_spelling{"1ns"};
  bool found = false;
  const auto consider_resolution =
      [&](const std::string_view spelling) {
        const auto parsed_time = magnitude_and_unit(spelling);
        if (!parsed_time || parsed_time->unit.empty()) {
          return;
        }
        const auto factor = unit_femtoseconds(parsed_time->unit);
        if (!factor
            || parsed_time->magnitude
                > std::numeric_limits<std::uint64_t>::max() / *factor) {
          return;
        }
        const auto femtoseconds = parsed_time->magnitude * *factor;
        if (!found || femtoseconds < finest_femtoseconds) {
          finest_femtoseconds = femtoseconds;
          finest_spelling =
              std::to_string(parsed_time->magnitude) + parsed_time->unit;
          found = true;
        }
      };
  for (const auto& unit : compiled.systemverilog_hir.units()) {
    consider_resolution(unit.compilation.time_unit);
    consider_resolution(unit.compilation.time_precision);
  }
  for (const auto& udp : compiled.systemverilog_hir.udps()) {
    consider_resolution(udp.time_unit);
    consider_resolution(udp.time_precision);
  }
  const auto systemverilog_expression_index = index_hir_expressions(
      compiled.systemverilog_hir.expressions(),
      compiled.semantics.expression_identities().size());
  std::set<semantic::ExpressionId> systemverilog_expressions;
  const auto consider_systemverilog_delay =
      [&](const semantic::sv::DelayValue& delay) {
        if (!delay.unit.empty()) {
          consider_resolution("1" + delay.unit);
        }
        if (delay.expression) {
          visit_physical_time_units(
              systemverilog_expression_index,
              *delay.expression,
              systemverilog_expressions,
              consider_resolution);
        }
      };
  visit_systemverilog_hir_delays(
      compiled.systemverilog_hir,
      config.run.delay_mode,
      consider_systemverilog_delay);
  // A VHDL predefined environment lists every legal physical unit; it is not
  // a declared design precision. Only retained VHDL delay values select the
  // project resolution.
  const auto vhdl_expression_index = index_hir_expressions(
      compiled.vhdl_hir.expressions(),
      compiled.semantics.expression_identities().size());
  std::set<semantic::ExpressionId> vhdl_expressions;
  const auto consider_vhdl_delay =
      [&](const semantic::vhdl::DelayValue& delay) {
        if (!delay.unit.empty()) {
          consider_resolution("1" + delay.unit);
        }
        if (delay.expression) {
          visit_physical_time_units(
              vhdl_expression_index,
              *delay.expression,
              vhdl_expressions,
              consider_resolution);
        }
      };
  visit_vhdl_hir_delays(
      compiled.vhdl_hir, config.run.delay_mode, consider_vhdl_delay);
  // Without a delay to set it, the resolution stays at least as fine as the
  // 1 ns default; a literal only refines it.
  const bool delay_selected = found;
  // Every nonzero TIME literal of the design must be exactly representable
  // (IEEE 1076-2008 5.2.4.3 leaves the resolution limit to the
  // implementation): select the coarsest of 1 ns, 1 ps and 1 fs that
  // divides each one, wherever the literal appears.
  for (const auto& expression : compiled.vhdl_hir.expressions()) {
    if (implicit_vhdl_time_unit(compiled, expression)) {
      consider_resolution("1" + expression.text);
      continue;
    }
    if (expression.marker != support::ExpressionMarker::vhdl_physical
        || expression.operands.size() != 1U) {
      continue;
    }
    const auto factor = unit_femtoseconds(
        std::string_view { expression.marker_argument });
    const auto operand = expression.operands.front();
    const auto* magnitude_expression = operand.valid()
            && operand.value() < vhdl_expression_index.size()
        ? vhdl_expression_index[operand.value()]
        : nullptr;
    if (!factor || magnitude_expression == nullptr
        || magnitude_expression->kind
            != semantic::vhdl::ExpressionKind::integer_literal) {
      continue;
    }
    const auto magnitude = unsigned_literal(magnitude_expression->text);
    if (!magnitude || *magnitude == 0U
        || *magnitude > std::numeric_limits<std::uint64_t>::max() / *factor) {
      continue;
    }
    const auto femtoseconds = *magnitude * *factor;
    // The coarsest decimal unit (a power of ten of a second, as the
    // resolution must be) that divides the value exactly.
    constexpr std::array<std::pair<std::string_view, std::uint64_t>, 6U>
        units { {
            { "1sec", 1'000'000'000'000'000U },
            { "1ms", 1'000'000'000'000U },
            { "1us", 1'000'000'000U },
            { "1ns", 1'000'000U },
            { "1ps", 1'000U },
            { "1fs", 1U },
        } };
    for (const auto& [spelling, unit_femtoseconds_value] : units) {
      if (femtoseconds % unit_femtoseconds_value == 0U) {
        consider_resolution(!delay_selected
                && unit_femtoseconds_value > 1'000'000U
            ? std::string_view { "1ns" }
            : spelling);
        break;
      }
    }
  }
  return finest_spelling;
}

void select_delay_alternatives(
    frontend::ParsedDesign& parsed,
    const project::DelayMode mode)  {
  for (auto& unit : parsed.units) {
    const auto select = [mode](frontend::Delay& delay) {
      const frontend::DelayAlternative* alternative = nullptr;
      switch (mode) {
        case project::DelayMode::minimum:
          alternative =
              delay.minimum ? &*delay.minimum : nullptr;
          break;
        case project::DelayMode::typical:
          alternative =
              delay.typical ? &*delay.typical : nullptr;
          break;
        case project::DelayMode::maximum:
          alternative =
              delay.maximum ? &*delay.maximum : nullptr;
          break;
      }
      if (alternative == nullptr) {
        return;
      }
      delay.magnitude = alternative->magnitude;
      delay.divisor = alternative->divisor;
      delay.unit = alternative->unit;
      delay.expression = alternative->expression;
    };
    visit_signal_delays(unit.ports, select);
    visit_signal_delays(unit.signals, select);
    visit_instance_delays(unit.instances, select);
    visit_primitive_delays(unit.verilog_primitives, select);
    visit_specify_delays(unit.verilog_specify_blocks, select);
    visit_delays(unit.concurrent_statements, select);
    for (auto& process : unit.processes) {
      visit_delays(process.statements, select);
    }
    for (auto& task : unit.tasks) {
      visit_delays(task.statements, select);
    }
    for (auto& procedure : unit.procedures) {
      visit_procedure_delays(procedure, select);
    }
    visit_class_delays(unit.systemverilog_classes, select);
    visit_generate_delays(unit.generate_regions, select);
  }
}

namespace {

// A literal the time normalization builds or rewrites is a value of
// STD.STANDARD TIME (5.2.4.1, 16.3): it carries that stored type, as the
// compile-time typing stores it on the literal it replaces (12.5).
void stamp_standard_time(semantic::vhdl::Expression& expression)
{
    expression.type.kind = semantic::vhdl::TypeIdentity::Kind::standard;
    expression.type.standard = support::StandardDeclaration::time;
    expression.type.declared = { };
}

template<typename Delay>
void select_hir_delay(Delay& delay, const project::DelayMode mode,
    const bool keep_alternatives = false)
{
    const auto* selected = [&]() -> const decltype(delay.minimum)* {
        switch (mode) {
        case project::DelayMode::minimum:
            return &delay.minimum;
        case project::DelayMode::typical:
            return &delay.typical;
        case project::DelayMode::maximum:
            return &delay.maximum;
        }
        return nullptr;
    }();
    if (selected != nullptr && *selected) {
        delay.primary = **selected;
    }
    if (!keep_alternatives) {
        delay.minimum.reset();
        delay.typical.reset();
        delay.maximum.reset();
    }
    for (auto& additional : delay.additional) {
        select_hir_delay(additional, mode, keep_alternatives);
    }
}

template<typename Function>
void visit_systemverilog_hir_delays(
    semantic::sv::Hir& hir,
    Function&& function)
{
    for (auto& declaration : hir.mutable_declarations()) {
        if (declaration.delay) {
            function(*declaration.delay, declaration.scope);
        }
        if (declaration.charge_decay) {
            function(*declaration.charge_decay, declaration.scope);
        }
    }
    for (auto& statement : hir.mutable_statements()) {
        if (statement.delay) {
            function(*statement.delay, statement.scope);
        }
    }
    for (auto& instance : hir.mutable_instances()) {
        if (instance.udp_delay) {
            function(*instance.udp_delay, instance.scope);
        }
    }
    for (auto& unit : hir.mutable_units()) {
        for (auto& timing : unit.timing) {
            for (auto& specparam : timing.specparams) {
                if (specparam.path_pulse_reject_delay) {
                    function(
                        *specparam.path_pulse_reject_delay, unit.scope);
                }
                if (specparam.path_pulse_error_delay) {
                    function(
                        *specparam.path_pulse_error_delay, unit.scope);
                }
            }
            for (auto& check : timing.timing_checks) {
                for (auto& limit : check.normalized_limits) {
                    function(limit, unit.scope);
                }
                if (check.normalized_threshold) {
                    function(*check.normalized_threshold, unit.scope);
                }
            }
        }
        const auto visit_skew = [&](auto& skew) {
            if (skew && skew->delay) {
                function(*skew->delay, unit.scope);
            }
        };
        for (auto& clocking : unit.clocking_blocks) {
            visit_skew(clocking.default_input_skew);
            visit_skew(clocking.default_output_skew);
            for (auto& signal : clocking.signals) {
                visit_skew(signal.skew);
                visit_skew(signal.output_skew);
            }
        }
    }
}

// The delays of module paths normalize like any other, and selection gives
// them the delay-mode value while keeping their minimum, typical and maximum
// values: the VPI reports all three (IEEE 1800-2023 37.39, 37.80).
template<typename Function>
void visit_systemverilog_hir_path_delays(
    semantic::sv::Hir& hir,
    Function&& function)
{
    for (auto& unit : hir.mutable_units()) {
        for (auto& timing : unit.timing) {
            for (auto& path : timing.module_paths) {
                for (auto& delay : path.delays) {
                    function(delay, unit.scope);
                }
            }
        }
    }
}

// The delays of primitive instances normalize like any other, and selection
// gives them the delay-mode value while keeping their minimum, typical and
// maximum values: the VPI reports all three (IEEE 1800-2023 37.35).
template<typename Function>
void visit_systemverilog_primitive_delays(
    std::vector<semantic::sv::PrimitiveInstance>& primitives,
    const semantic::ScopeId scope,
    Function& function)
{
    for (auto& primitive : primitives) {
        if (primitive.delay) {
            function(*primitive.delay, scope);
        }
    }
}

template<typename Function>
void visit_systemverilog_generate_primitive_delays(
    semantic::sv::GenerateRegion& generate,
    Function& function)
{
    visit_systemverilog_primitive_delays(
        generate.primitives, generate.scope, function);
    for (auto& nested : generate.nested) {
        visit_systemverilog_generate_primitive_delays(nested, function);
    }
}

template<typename Function>
void visit_systemverilog_hir_primitive_delays(
    semantic::sv::Hir& hir,
    Function&& function)
{
    for (auto& unit : hir.mutable_units()) {
        visit_systemverilog_primitive_delays(
            unit.primitives, unit.scope, function);
        for (auto& generate : unit.generates) {
            visit_systemverilog_generate_primitive_delays(generate, function);
        }
    }
}

template<typename Function>
void visit_vhdl_generate_delays(
    semantic::vhdl::GenerateRegion& generate,
    Function&& function)
{
    for (auto& disconnection : generate.disconnection_specifications) {
        function(disconnection.delay, generate.scope);
    }
    for (auto& nested : generate.nested) {
        visit_vhdl_generate_delays(nested, function);
    }
}

template<typename Function>
void visit_vhdl_hir_delays(
    semantic::vhdl::Hir& hir,
    Function&& function)
{
    for (auto& statement : hir.mutable_statements()) {
        if (statement.delay) {
            function(*statement.delay, statement.scope);
        }
        if (statement.rejection_limit) {
            function(*statement.rejection_limit, statement.scope);
        }
        if (statement.disconnection_delay) {
            function(*statement.disconnection_delay, statement.scope);
        }
        for (auto& waveform : statement.waveform) {
            if (waveform.delay) {
                function(*waveform.delay, statement.scope);
            }
        }
    }
    for (auto& unit : hir.mutable_units()) {
        for (auto& disconnection : unit.disconnection_specifications) {
            function(disconnection.delay, unit.scope);
        }
        for (auto& generate : unit.generates) {
            visit_vhdl_generate_delays(generate, function);
        }
    }
}

[[nodiscard]] std::optional<std::uint64_t> unsigned_literal(
    std::string_view text)
{
    std::string compact;
    compact.reserve(text.size());
    for (const auto character : text) {
        if (character != '_'
            && std::isspace(static_cast<unsigned char>(character)) == 0) {
            compact.push_back(character);
        }
    }
    if (!compact.empty() && compact.front() == '+') {
        compact.erase(compact.begin());
    }
    if (compact.empty()) {
        return std::nullopt;
    }
    std::uint64_t value { };
    const auto [end, error] = std::from_chars(
        compact.data(), compact.data() + compact.size(), value);
    if (error != std::errc { }
        || end != compact.data() + compact.size()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<std::uint64_t> systemverilog_delay_expression(
    const std::vector<const semantic::sv::Expression*>& expressions,
    const semantic::ExpressionId id)
{
    if (!id.valid() || id.value() >= expressions.size()
        || expressions[id.value()] == nullptr) {
        return std::nullopt;
    }
    const auto& expression = *expressions[id.value()];
    if (expression.kind != semantic::sv::ExpressionKind::integer_literal) {
        return std::nullopt;
    }
    return unsigned_literal(expression.text);
}

struct VhdlDelayExpression {
    std::uint64_t magnitude { };
    std::string unit;
};

[[nodiscard]] std::optional<VhdlDelayExpression> vhdl_delay_expression(
    const std::vector<const semantic::vhdl::Expression*>& expressions,
    const semantic::ExpressionId id)
{
    if (!id.valid() || id.value() >= expressions.size()
        || expressions[id.value()] == nullptr) {
        return std::nullopt;
    }
    const auto& expression = *expressions[id.value()];
    if (expression.kind == semantic::vhdl::ExpressionKind::integer_literal) {
        const auto value = unsigned_literal(expression.text);
        return value ? std::optional<VhdlDelayExpression> {
                           { *value, { } } }
                     : std::nullopt;
    }
    if (expression.kind != semantic::vhdl::ExpressionKind::call
        || expression.marker != support::ExpressionMarker::vhdl_physical
        || expression.operands.size() != 1U) {
        return std::nullopt;
    }
    const auto magnitude = vhdl_delay_expression(
        expressions, expression.operands.front());
    if (!magnitude || !magnitude->unit.empty()) {
        return std::nullopt;
    }
    return VhdlDelayExpression {
        magnitude->magnitude,
        expression.marker_argument
    };
}

class HirDelayNormalizer {
public:
    HirDelayNormalizer(
        semantic::CompiledDesign& compiled,
        const std::string_view resolution,
        diagnostic::Engine& diagnostics)
        : compiled_ { compiled }
        , diagnostics_ { diagnostics }
        , systemverilog_expression_index_ { index_hir_expressions(
              compiled.systemverilog_hir.expressions(),
              compiled.semantics.expression_identities().size()) }
        , vhdl_expression_index_ { index_hir_expressions(
              compiled.vhdl_hir.expressions(),
              compiled.semantics.expression_identities().size()) }
        , resolution_ { resolution == "auto"
              ? std::string { "1ns" }
              : std::string { resolution } }
        , tick_femtoseconds_ { femtoseconds(resolution_) }
    {
    }

    bool user_units_built_ { };
    std::multimap<std::string, std::uint32_t> user_units_;
    // BD2 E1 R2 (W5): per-normalizer maps over the unit tables, which this
    // pass does not change: the first SystemVerilog HIR unit of each id, and
    // the (id, scope) of the semantic units of each lower-cased (library,
    // name), in table order.
    mutable bool sv_units_by_id_built_ { };
    mutable std::unordered_map<std::uint32_t, const semantic::sv::Unit*>
        sv_units_by_id_;
    bool units_by_name_built_ { };
    std::unordered_map<std::string,
        std::vector<std::pair<std::uint32_t, std::uint32_t>>>
        units_by_library_name_;

    [[nodiscard]] bool normalize()
    {
        normalize_vhdl_expressions();
        visit_systemverilog_hir_delays(
            compiled_.systemverilog_hir,
            [&](auto& delay, const semantic::ScopeId scope) {
                normalize_systemverilog(delay, scope);
            });
        visit_systemverilog_hir_path_delays(
            compiled_.systemverilog_hir,
            [&](auto& delay, const semantic::ScopeId scope) {
                normalize_systemverilog(delay, scope);
            });
        visit_systemverilog_hir_primitive_delays(
            compiled_.systemverilog_hir,
            [&](auto& delay, const semantic::ScopeId scope) {
                normalize_systemverilog(delay, scope);
            });
        visit_vhdl_hir_delays(
            compiled_.vhdl_hir,
            [&](auto& delay, const semantic::ScopeId) {
                normalize_vhdl(delay);
            });
        validate_vhdl_projected_assignments();
        return valid_;
    }

private:
    [[nodiscard]] static std::optional<std::uint64_t> femtoseconds(
        const std::string_view spelling)
    {
        const auto parsed = magnitude_and_unit(spelling);
        if (!parsed || parsed->unit.empty()) {
            return std::nullopt;
        }
        const auto factor = unit_femtoseconds(parsed->unit);
        if (!factor || parsed->magnitude
                > std::numeric_limits<std::uint64_t>::max() / *factor) {
            return std::nullopt;
        }
        return parsed->magnitude * *factor;
    }

    // Whether a physical type declared in the design (not TIME) declares a
    // unit of this name in a scope enclosing `scope`: there the name denotes
    // that unit, not the TIME unit (IEEE 1076-2008 12.3).
    [[nodiscard]] bool user_physical_unit(
        const std::string_view unit, semantic::ScopeId scope)
    {
        const auto lowercase = [](std::string_view text) {
            std::string result { text };
            std::ranges::transform(result, result.begin(),
                [](const unsigned char character) {
                    return static_cast<char>(std::tolower(character));
                });
            return result;
        };
        if (!user_units_built_) {
            user_units_built_ = true;
            // TIME is identified by its declaration in STD.STANDARD, not by
            // its name: a design may declare its own type `time`.
            const auto in_standard = [&](const semantic::ScopeId scope) {
                const auto& all_scopes = compiled_.semantics.scopes();
                if (!scope.valid() || scope.value() >= all_scopes.size()) {
                    return false;
                }
                const auto unit = all_scopes[scope.value()].unit;
                const auto& units = compiled_.semantics.units();
                return unit.valid() && unit.value() < units.size()
                    && lowercase(units[unit.value()].library) == "std"
                    && lowercase(units[unit.value()].name) == "standard";
            };
            for (const auto& type : compiled_.vhdl_hir.types()) {
                if (type.form != semantic::vhdl::TypeForm::physical) {
                    continue;
                }
                const auto declaration
                    = compiled_.find_declaration(type.declaration);
                if (!declaration || declaration->vhdl == nullptr
                    || in_standard(declaration->vhdl->scope)) {
                    continue;
                }
                for (const auto& physical : type.physical_units) {
                    user_units_.emplace(lowercase(physical.name),
                        declaration->vhdl->scope.value());
                }
            }
        }
        const auto lower = lowercase(unit);
        const auto [first, last] = user_units_.equal_range(lower);
        if (first == last) {
            return false;
        }
        const auto& scopes = compiled_.semantics.scopes();
        for (std::size_t depth { };
             scope.valid() && scope.value() < scopes.size()
             && depth <= scopes.size();
             ++depth) {
            for (auto entry = first; entry != last; ++entry) {
                if (entry->second == scope.value()) {
                    return true;
                }
            }
            if (!scopes[scope.value()].parent) {
                // An architecture also sees its entity's declarations
                // (IEEE 1076-2008 12.1): check the root scopes of the units
                // of the same library named like this one.
                const auto& units = compiled_.semantics.units();
                const auto owner = scopes[scope.value()].unit;
                if (!owner.valid() || owner.value() >= units.size()) {
                    break;
                }
                const auto& unit_record = units[owner.value()];
                // BD2 E1 R2: the units of the same library whose name is
                // this unit's name or secondary name (lower-cased), from a
                // map built once.
                const auto indexed_found = [&]() {
                    if (!units_by_name_built_) {
                        units_by_name_built_ = true;
                        for (const auto& candidate : units) {
                            units_by_library_name_[lowercase(candidate.library)
                                + '\0' + lowercase(candidate.name)]
                                .emplace_back(candidate.id.value(),
                                    candidate.scope.value());
                        }
                    }
                    const auto library_key = lowercase(unit_record.library) + '\0';
                    for (const auto& wanted : { lowercase(unit_record.name),
                             lowercase(unit_record.secondary_name) }) {
                        const auto named
                            = units_by_library_name_.find(library_key + wanted);
                        if (named == units_by_library_name_.end()) {
                            continue;
                        }
                        for (const auto& [candidate_id, candidate_scope] :
                            named->second) {
                            if (candidate_id == unit_record.id.value()) {
                                continue;
                            }
                            for (auto entry = first; entry != last; ++entry) {
                                if (entry->second == candidate_scope) {
                                    return true;
                                }
                            }
                        }
                    }
                    return false;
                }();
                if (semantic::detail::verify_lookup_shadow()) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 walk over
                    // every unit.
                    bool old_found { };
                    for (const auto& candidate : units) {
                        if (candidate.id == unit_record.id
                            || lowercase(candidate.library)
                                != lowercase(unit_record.library)
                            || (lowercase(candidate.name)
                                    != lowercase(unit_record.name)
                                && lowercase(candidate.name)
                                    != lowercase(unit_record.secondary_name))) {
                            continue;
                        }
                        for (auto entry = first; entry != last; ++entry) {
                            if (entry->second == candidate.scope.value()) {
                                old_found = true;
                            }
                        }
                    }
                    if (old_found != indexed_found) {
                        semantic::detail::lookup_shadow_mismatch(
                            "application_time.cpp:user_physical_unit: "
                            "units of the same library and name");
                    }
                }
                if (indexed_found) {
                    return true;
                }
                break;
            }
            scope = *scopes[scope.value()].parent;
        }
        return false;
    }

    [[nodiscard]] std::string declared_precision(
        const semantic::ScopeId scope) const
    {
        if (!scope.valid()
            || scope.value() >= compiled_.semantics.scopes().size()) {
            return { };
        }
        const auto unit = compiled_.semantics.scopes()[scope.value()].unit;
        if (!unit.valid()) {
            return { };
        }
        // BD2 E1 R2: the first SystemVerilog HIR unit with the id, from a
        // map built once (this pass does not change the unit table).
        if (!sv_units_by_id_built_) {
            sv_units_by_id_built_ = true;
            for (const auto& candidate : compiled_.systemverilog_hir.units()) {
                sv_units_by_id_.try_emplace(candidate.id.value(), &candidate);
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find by id,
                // checked once for every id of the table (the map holds
                // exactly the first unit of each id, and the pass does not
                // change the table, so each later lookup is that find).
                const auto& hir_units = compiled_.systemverilog_hir.units();
                // The 2ca63ec8 find returns the first unit of an id: walk
                // the table in order, the first unit seen for an id is that
                // answer, and the map must hold it.
                std::unordered_set<std::uint32_t> seen_ids;
                for (const auto& candidate : hir_units) {
                    if (!seen_ids.insert(candidate.id.value()).second) {
                        continue;
                    }
                    const auto mapped = sv_units_by_id_.find(
                        candidate.id.value());
                    if (mapped == sv_units_by_id_.end()
                        || mapped->second != &candidate) {
                        semantic::detail::lookup_shadow_mismatch(
                            "application_time.cpp:declared_precision: first "
                            "SystemVerilog HIR unit of an id");
                    }
                }
                if (sv_units_by_id_.size() != seen_ids.size()) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_time.cpp:declared_precision: ids of "
                        "the SystemVerilog HIR units");
                }
            }
        }
        const auto found = sv_units_by_id_.find(unit.value());
        return found == sv_units_by_id_.end()
            ? std::string { }
            : found->second->compilation.time_precision;
    }

    void normalize_vhdl_expressions()
    {
        auto& expressions = compiled_.vhdl_hir.mutable_expressions();
        std::vector<semantic::vhdl::Expression*> index(
            compiled_.semantics.expression_identities().size(), nullptr);
        for (auto& expression : expressions) {
            if (!expression.id.valid()) {
                continue;
            }
            if (expression.id.value() >= index.size()) {
                index.resize(expression.id.value() + 1U, nullptr);
            }
            index[expression.id.value()] = &expression;
        }

        // Physical literals occur in constants, qualified expressions, wait
        // conditions, and procedure arguments as well as Delay records.  The
        // compiled-HIR boundary must normalize every such occurrence before
        // elaboration, just as the former syntax-tree pass did.
        std::vector<std::uint8_t> state(index.size());
        const auto visit = [&](const auto& self,
                               const semantic::ExpressionId id) -> void {
            if (!id.valid() || id.value() >= index.size()
                || index[id.value()] == nullptr
                || state[id.value()] == 2U) {
                return;
            }
            if (state[id.value()] == 1U) {
                return;
            }
            state[id.value()] = 1U;
            auto& expression = *index[id.value()];
            const auto operands = expression.operands;
            for (const auto operand : operands) {
                self(self, operand);
            }

            if (expression.kind == semantic::vhdl::ExpressionKind::call
                && expression.marker
                    == support::ExpressionMarker::vhdl_qualified
                && expression.denoted_provided_type
                    == semantic::vhdl::ProvidedType::time
                && expression.operands.size() == 1U) {
                const auto operand = expression.operands.front();
                if (operand.valid() && operand.value() < index.size()
                    && index[operand.value()] != nullptr) {
                    const auto retained_id = expression.id;
                    const auto retained_scope = expression.scope;
                    const auto retained_source = expression.source;
                    const auto retained_origin = expression.origin;
                    const auto retained_dependencies = expression.dependencies;
                    const auto retained_folded = expression.folded;
                    expression = *index[operand.value()];
                    expression.id = retained_id;
                    expression.scope = retained_scope;
                    expression.source = retained_source;
                    expression.origin = retained_origin;
                    expression.dependencies = retained_dependencies;
                    expression.folded = retained_folded;
                    expression.nominal_type = "time";
                    expression.builtin_nominal = true;
                    stamp_standard_time(expression);
                }
            }

            if (const auto factor = implicit_vhdl_time_unit(
                    compiled_, expression)) {
                if (!tick_femtoseconds_ || *tick_femtoseconds_ == 0U
                    || *factor % *tick_femtoseconds_ != 0U) {
                    vhdl_error(
                        "FSIM-ELAB-VHTIME-003",
                        "physical time unit is not exactly representable at "
                        "project resolution '" + resolution_ + "'",
                        expression.source);
                } else {
                    // Preserve the proven predefined unit name for consumers
                    // such as TextIO and TO_STRING. The expression is now a
                    // tick-valued integer, so its original spelling is no
                    // longer available in `text`. This branch is reached
                    // only after implicit_vhdl_time_unit has proved that the
                    // bare name is an unshadowed predefined unit.
                    semantic::vhdl::Name unit_name;
                    unit_name.spelling = expression.text;
                    unit_name.canonical = expression.text;
                    std::ranges::transform(unit_name.canonical,
                        unit_name.canonical.begin(),
                        [](const unsigned char character) {
                            return static_cast<char>(
                                std::tolower(character));
                        });
                    unit_name.source = expression.source;
                    expression.kind
                        = semantic::vhdl::ExpressionKind::integer_literal;
                    expression.text = std::to_string(
                        *factor / *tick_femtoseconds_);
                    expression.referenced_name = std::move(unit_name);
                    expression.nominal_type = "time";
                    expression.builtin_nominal = true;
                    expression.folded = true;
                    stamp_standard_time(expression);
                }
            }
            if (expression.kind == semantic::vhdl::ExpressionKind::call
                && expression.marker
                    == support::ExpressionMarker::vhdl_physical) {
                normalize_vhdl_physical_expression(expression, index);
            }
            state[id.value()] = 2U;
        };
        for (const auto& expression : expressions) {
            visit(visit, expression.id);
        }
    }

    void normalize_vhdl_physical_expression(
        semantic::vhdl::Expression& expression,
        const std::span<semantic::vhdl::Expression* const> expressions)
    {
        const auto unit = std::string_view { expression.marker_argument };
        const auto factor = unit_femtoseconds(unit);
        if (!factor || user_physical_unit(unit, expression.scope)) {
            return;
        }
        if (expression.operands.size() != 1U) {
            vhdl_error(
                "FSIM-ELAB-VHTIME-001",
                "a physical time literal requires a static integer magnitude",
                expression.source);
            return;
        }
        const auto operand = expression.operands.front();
        // A real magnitude (`8.2 ms`).
        if (operand.valid() && operand.value() < expressions.size()
            && expressions[operand.value()] != nullptr
            && expressions[operand.value()]->kind
                == semantic::vhdl::ExpressionKind::real_literal
            && tick_femtoseconds_ && *tick_femtoseconds_ != 0U) {
            const auto ticks = real_time_literal_ticks(
                expressions[operand.value()]->text, *factor,
                *tick_femtoseconds_);
            if (!ticks) {
                vhdl_error(
                    "FSIM-ELAB-VHTIME-003",
                    "physical time literal is not exactly representable at "
                    "project resolution '" + resolution_ + "'",
                    expression.source);
                return;
            }
            const auto retained_id = expression.id;
            const auto retained_scope = expression.scope;
            const auto retained_source = expression.source;
            const auto retained_origin = expression.origin;
            semantic::vhdl::Expression replacement;
            replacement.id = retained_id;
            replacement.scope = retained_scope;
            replacement.kind = semantic::vhdl::ExpressionKind::integer_literal;
            replacement.text = std::to_string(*ticks);
            replacement.source = retained_source;
            replacement.origin = retained_origin;
            replacement.nominal_type = "time";
            replacement.builtin_nominal = true;
            replacement.folded = true;
            stamp_standard_time(replacement);
            expression = std::move(replacement);
            return;
        }
        if (!operand.valid() || operand.value() >= expressions.size()
            || expressions[operand.value()] == nullptr
            || expressions[operand.value()]->kind
                != semantic::vhdl::ExpressionKind::integer_literal) {
            vhdl_error(
                "FSIM-ELAB-VHTIME-001",
                "a physical time literal requires a static integer magnitude",
                expression.source);
            return;
        }
        const auto magnitude = unsigned_literal(
            expressions[operand.value()]->text);
        if (!magnitude || !tick_femtoseconds_ || *tick_femtoseconds_ == 0U) {
            vhdl_error(
                "FSIM-ELAB-VHTIME-002",
                "physical time literal overflows the supported exact range",
                expression.source);
            return;
        }
        const auto common = std::gcd(*factor, *tick_femtoseconds_);
        const auto literal_factor = *factor / common;
        const auto resolution_factor = *tick_femtoseconds_ / common;
        if (*magnitude % resolution_factor != 0U) {
            vhdl_error(
                "FSIM-ELAB-VHTIME-003",
                "physical time literal is not exactly representable at "
                "project resolution '" + resolution_ + "'",
                expression.source);
            return;
        }
        const auto scaled = *magnitude / resolution_factor;
        if (scaled > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) / literal_factor) {
            vhdl_error(
                "FSIM-ELAB-VHTIME-002",
                "physical time literal overflows the supported exact range",
                expression.source);
            return;
        }

        const auto retained_id = expression.id;
        const auto retained_scope = expression.scope;
        const auto retained_source = expression.source;
        const auto retained_origin = expression.origin;
        semantic::vhdl::Expression replacement;
        replacement.id = retained_id;
        replacement.scope = retained_scope;
        replacement.kind = semantic::vhdl::ExpressionKind::integer_literal;
        replacement.text = std::to_string(scaled * literal_factor);
        replacement.source = retained_source;
        replacement.origin = retained_origin;
        replacement.nominal_type = "time";
        replacement.builtin_nominal = true;
        replacement.folded = true;
        stamp_standard_time(replacement);
        // The magnitude is no longer an operand of a stored expression; it
        // stays the abstract literal of a TIME value (IEEE 1076-2008
        // 5.2.4.1), which portable INTEGER range checks do not apply to.
        expressions[operand.value()]->nominal_type = "time";
        expressions[operand.value()]->builtin_nominal = true;
        stamp_standard_time(*expressions[operand.value()]);
        expression = std::move(replacement);
    }

    template<typename Value>
    void normalize_value(
        Value& value,
        const std::string_view precision,
        const std::optional<std::uint64_t> expression_magnitude,
        const std::string_view expression_unit = { })
    {
        auto magnitude = value.magnitude;
        auto divisor = value.divisor;
        auto unit = value.unit;
        if (expression_magnitude) {
            if (*expression_magnitude != 0U
                && magnitude > std::numeric_limits<std::uint64_t>::max()
                        / *expression_magnitude) {
                error(value.source,
                    "HDL delay overflows the 64-bit simulation time range");
                return;
            }
            magnitude *= *expression_magnitude;
            if (!expression_unit.empty()) {
                if (!unit.empty() && unit != expression_unit) {
                    error(value.source,
                        "HDL delay expression has conflicting time units");
                    return;
                }
                unit = expression_unit;
            }
            value.expression.reset();
        }
        if (unit.empty()) {
            // A fraction of a project-resolution tick rounds to the
            // nearest tick.
            value.magnitude = divisor > 1U
                ? magnitude / divisor
                    + (magnitude % divisor >= (divisor + 1U) / 2U ? 1U : 0U)
                : magnitude;
            return;
        }
        const auto unit_factor = unit_femtoseconds(unit);
        if (!unit_factor || !tick_femtoseconds_ || divisor == 0U) {
            error(value.source,
                "invalid HDL delay unit, precision, or project resolution");
            return;
        }
        const bool rounds = !precision.empty();
        auto rounding_femtoseconds = *tick_femtoseconds_;
        if (rounds) {
            const auto declared = femtoseconds(precision);
            if (!declared) {
                error(value.source,
                    "invalid HDL delay unit, precision, or project resolution");
                return;
            }
            rounding_femtoseconds = *declared;
        }
        std::array<std::uint64_t, 2> numerator {
            magnitude, *unit_factor
        };
        std::array<std::uint64_t, 2> denominator {
            divisor, rounding_femtoseconds
        };
        for (auto& numerator_factor : numerator) {
            for (auto& denominator_factor : denominator) {
                const auto common = std::gcd(
                    numerator_factor, denominator_factor);
                numerator_factor /= common;
                denominator_factor /= common;
            }
        }
        if ((numerator[0] != 0U
                && numerator[1]
                    > std::numeric_limits<std::uint64_t>::max()
                        / numerator[0])
            || (denominator[0] != 0U
                && denominator[1]
                    > std::numeric_limits<std::uint64_t>::max()
                        / denominator[0])) {
            error(value.source,
                "HDL delay exceeds the supported exact decimal range");
            return;
        }
        const auto numerator_value = numerator[0] * numerator[1];
        const auto denominator_value = denominator[0] * denominator[1];
        if (denominator_value == 0U) {
            error(value.source,
                "HDL delay has a zero normalization denominator");
            return;
        }
        auto quanta = numerator_value / denominator_value;
        const auto remainder = numerator_value % denominator_value;
        if (rounds) {
            const auto half = denominator_value / 2U
                + static_cast<std::uint64_t>(
                    denominator_value % 2U != 0U);
            if (remainder >= half) {
                if (quanta == std::numeric_limits<std::uint64_t>::max()) {
                    error(value.source,
                        "rounded HDL delay overflows 64-bit simulation time");
                    return;
                }
                ++quanta;
            }
        } else if (remainder != 0U) {
            error(value.source,
                "time is not exactly representable at resolution '"
                    + resolution_ + "'");
            return;
        }
        const auto ticks = quantized_delay_ticks(quanta, rounds,
            rounding_femtoseconds, *tick_femtoseconds_, resolution_);
        if (!ticks.error.empty()) {
            error(value.source, ticks.error);
            return;
        }
        value.magnitude = ticks.total;
        value.divisor = 1U;
        value.unit.clear();
    }

    void normalize_systemverilog(
        semantic::sv::Delay& delay,
        const semantic::ScopeId scope)
    {
        const auto precision = declared_precision(scope);
        const auto normalize = [&](auto& value) {
            const auto expression = value.expression
                ? systemverilog_delay_expression(
                    systemverilog_expression_index_, *value.expression)
                : std::nullopt;
            normalize_value(value, precision, expression);
        };
        normalize(delay.primary);
        if (delay.minimum) {
            normalize(*delay.minimum);
        }
        if (delay.typical) {
            normalize(*delay.typical);
        }
        if (delay.maximum) {
            normalize(*delay.maximum);
        }
        for (auto& additional : delay.additional) {
            normalize_systemverilog(additional, scope);
        }
    }

    void normalize_vhdl(semantic::vhdl::Delay& delay)
    {
        const auto normalize = [&](auto& value) {
            const auto expression = value.expression
                ? vhdl_delay_expression(
                    vhdl_expression_index_, *value.expression)
                : std::nullopt;
            normalize_value(
                value,
                { },
                expression
                    ? std::optional<std::uint64_t> {
                        expression->magnitude }
                    : std::nullopt,
                expression ? expression->unit : std::string_view { });
        };
        normalize(delay.primary);
        if (delay.minimum) {
            normalize(*delay.minimum);
        }
        if (delay.typical) {
            normalize(*delay.typical);
        }
        if (delay.maximum) {
            normalize(*delay.maximum);
        }
        for (auto& additional : delay.additional) {
            normalize_vhdl(additional);
        }
    }

    void validate_vhdl_projected_assignments()
    {
        for (const auto& statement : compiled_.vhdl_hir.statements()) {
            if (statement.kind
                    != semantic::vhdl::StatementKind::signal_assignment) {
                continue;
            }
            const auto delay_magnitude = [](const auto& delay) {
                return delay ? delay->primary.magnitude : 0U;
            };
            if (statement.waveform.size() > 1U) {
                auto previous = delay_magnitude(
                    statement.waveform.front().delay);
                for (std::size_t index { 1U };
                    index < statement.waveform.size(); ++index) {
                    const auto current = delay_magnitude(
                        statement.waveform[index].delay);
                    // An expression delay (`n * t`) is checked when the
                    // waveform executes.
                    const auto expression_delay = [](const auto& delay) {
                        return delay && delay->primary.expression;
                    };
                    if (current <= previous
                        && !expression_delay(statement.waveform[index].delay)
                        && !expression_delay(
                            statement.waveform[index - 1U].delay)) {
                        vhdl_error(
                            "FSIM-VHDL-SEM-034",
                            "VHDL waveform-element delays must be strictly "
                            "ascending",
                            statement.waveform[index].source);
                    }
                    previous = current;
                }
            }
            if (!statement.rejection_limit) {
                continue;
            }
            if (statement.delay_mechanism
                    == semantic::vhdl::DelayMechanism::transport) {
                vhdl_error(
                    "FSIM-VHDL-SEM-033",
                    "a VHDL reject clause requires the inertial delay "
                    "mechanism",
                    statement.rejection_limit->primary.source);
            }
            const auto first_delay = !statement.waveform.empty()
                ? delay_magnitude(statement.waveform.front().delay)
                : delay_magnitude(statement.delay);
            if (statement.rejection_limit->primary.magnitude
                > first_delay) {
                vhdl_error(
                    "FSIM-VHDL-SEM-032",
                    "a VHDL rejection limit cannot exceed the first "
                    "waveform element delay",
                    statement.rejection_limit->primary.source);
            }
        }
    }

    void vhdl_error(
        const std::string_view code,
        std::string message,
        const semantic::SourceSpanId source)
    {
        diagnostics_.error(
            std::string { code },
            std::move(message),
            compiled_source_span(compiled_.semantics, source));
        valid_ = false;
    }

    void error(
        const semantic::SourceSpanId source,
        std::string message)
    {
        diagnostics_.error(
            "FSIM-TIME-0003",
            std::move(message),
            compiled_source_span(compiled_.semantics, source));
        valid_ = false;
    }

    semantic::CompiledDesign& compiled_;
    diagnostic::Engine& diagnostics_;
    std::vector<const semantic::sv::Expression*>
        systemverilog_expression_index_;
    std::vector<const semantic::vhdl::Expression*> vhdl_expression_index_;
    std::string resolution_;
    std::optional<std::uint64_t> tick_femtoseconds_;
    bool valid_ { true };
};

} // namespace

// A specparam written as a minimum:typical:maximum triple stands for the value
// the delay mode selects (IEEE 1800-2023 6.20.5 and 30.4.1: a specparam's
// value is a constant mintypmax expression; 1364-2005 14.3.3 and 16.2
// delay selection): its `value`, the local parameter the front end exposes
// for it, and so every delay, limit or expression that names it, take the
// selected alternative. The three alternatives stay on the declaration, which
// the path and limit elaboration reads for the minimum:typical:maximum
// values the VPI reports (vpi_get_delays with mtm_flag, 38.10).
static void select_specparam_alternatives(
    semantic::CompiledDesign& compiled, const project::DelayMode mode)
{
    if (mode == project::DelayMode::typical) {
        return;
    }
    auto& hir = compiled.systemverilog_hir;
    for (auto& unit : hir.mutable_units()) {
        for (auto& timing : unit.timing) {
            for (auto& specparam : timing.specparams) {
                const auto& chosen = mode == project::DelayMode::minimum
                    ? specparam.minimum : specparam.maximum;
                if (specparam.path_pulse || !chosen) {
                    continue;
                }
                specparam.value = *chosen;
                for (auto& declaration : hir.mutable_declarations()) {
                    if (declaration.scope == unit.scope
                        && declaration.form
                            == semantic::sv::DeclarationForm::local_parameter
                        && declaration.name == specparam.name
                        && declaration.initializer) {
                        declaration.initializer = *chosen;
                        break;
                    }
                }
            }
        }
    }
}

void select_delay_alternatives(
    semantic::CompiledDesign& compiled,
    const project::DelayMode mode)
{
    select_specparam_alternatives(compiled, mode);
    visit_systemverilog_hir_delays(
        compiled.systemverilog_hir,
        [&](auto& delay, const semantic::ScopeId) {
            select_hir_delay(delay, mode);
        });
    const auto keep_alternatives = [&](auto& delay, const semantic::ScopeId) {
        select_hir_delay(delay, mode, true);
    };
    visit_systemverilog_hir_path_delays(
        compiled.systemverilog_hir, keep_alternatives);
    visit_systemverilog_hir_primitive_delays(
        compiled.systemverilog_hir, keep_alternatives);
    visit_vhdl_hir_delays(
        compiled.vhdl_hir,
        [&](auto& delay, const semantic::ScopeId) {
            select_hir_delay(delay, mode);
        });
}

bool normalize_delays(
    semantic::CompiledDesign& compiled,
    const std::string_view resolution,
    diagnostic::Engine& diagnostics)
{
    return HirDelayNormalizer {
        compiled, resolution, diagnostics
    }.normalize();
}

bool validate_declared_time_precisions(
    const semantic::CompiledDesign& compiled,
    const std::string_view resolution,
    diagnostic::Engine& diagnostics)  {
  bool valid = true;
  const auto validate = [&](const std::string& precision,
                            const semantic::SourceSpanId source) {
    if (precision.empty()) {
      return;
    }
    std::string error;
    if (!parse_time(precision, resolution, error)) {
      diagnostics.error(
          "FSIM-TIME-0004",
          "declared SystemVerilog time precision '"
              + precision
              + "' is not representable at project resolution '"
              + std::string { resolution } + "'",
          compiled_source_span(compiled.semantics, source));
      valid = false;
    }
  };
  for (const auto& unit : compiled.systemverilog_hir.units()) {
    validate(unit.compilation.time_precision, unit.source);
  }
  for (const auto& udp : compiled.systemverilog_hir.udps()) {
    validate(udp.time_precision, udp.source);
  }
  return valid;
}

} // namespace fsim::app::application_detail

namespace fsim::app {
using namespace application_detail;

std::optional<PackedLogic4> parse_value(
    const std::string_view text,
    const std::size_t width,
    std::string& error) {
  std::string normalized;
  normalized.reserve(text.size());
  for (const char character : text) {
    if (character == '_') {
      continue;
    }
    normalized.push_back(static_cast<char>(
        std::toupper(static_cast<unsigned char>(character))));
  }
  if (normalized.starts_with("0B")) {
    normalized.erase(0, 2);
  }
  if (normalized.size() != width) {
    error = "value width is " + std::to_string(normalized.size())
        + " but the signal width is " + std::to_string(width);
    return std::nullopt;
  }
  try {
    if (normalized.find_first_of("UWLH-")
        != std::string::npos) {
      return PackedLogic4::from_logic9_msb_string(
          normalized);
    }
    return PackedLogic4::from_msb_string(normalized);
  } catch (const std::invalid_argument&) {
    error =
        "value must contain only 0, 1, X, Z, U, W, L, H, or -";
    return std::nullopt;
  }
}

std::optional<SimulationTick> parse_time(
    const std::string_view text,
    const std::string_view resolution,
    std::string& error) {
  const auto requested = magnitude_and_unit(text);
  if (!requested) {
    error = "invalid time '" + std::string(text) + "'";
    return std::nullopt;
  }
  if (requested->unit.empty()) {
    return requested->magnitude;
  }
  const auto requested_factor = unit_femtoseconds(requested->unit);
  if (!requested_factor) {
    error = "unknown time unit '" + requested->unit + "'";
    return std::nullopt;
  }
  const auto effective_resolution =
      resolution == "auto" ? std::string_view{"1ns"} : resolution;
  const auto tick = magnitude_and_unit(effective_resolution);
  if (!tick || tick->unit.empty()) {
    error = "invalid project time resolution '"
        + std::string(effective_resolution) + "'";
    return std::nullopt;
  }
  const auto tick_factor = unit_femtoseconds(tick->unit);
  if (!tick_factor) {
    error = "unknown project time-resolution unit '" + tick->unit + "'";
    return std::nullopt;
  }
  if (requested->magnitude
      > std::numeric_limits<std::uint64_t>::max() / *requested_factor) {
    error = "time value overflows 64-bit simulation ticks";
    return std::nullopt;
  }
  if (tick->magnitude
      > std::numeric_limits<std::uint64_t>::max() / *tick_factor) {
    error = "time resolution overflows its internal representation";
    return std::nullopt;
  }
  const auto requested_fs = requested->magnitude * *requested_factor;
  const auto tick_fs = tick->magnitude * *tick_factor;
  if (tick_fs == 0 || requested_fs % tick_fs != 0) {
    error = "time is not exactly representable at resolution '"
        + std::string(effective_resolution) + "'";
    return std::nullopt;
  }
  return requested_fs / tick_fs;
}

} // namespace fsim::app
