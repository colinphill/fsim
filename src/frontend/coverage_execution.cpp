// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/coverage_execution.hpp"
#include "fsim/frontend/coverage_limits.hpp"

#include <charconv>
#include <utility>

namespace fsim::frontend {
namespace {

bool trigger_matches(
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageSampleTrigger trigger) {
  if (trigger == SystemVerilogCoverageSampleTrigger::Explicit) {
      return !declaration.sampling
          || declaration.sampling->kind
          == SystemVerilogCovergroupSamplingKind::Event;
  }
  if (!declaration.sampling) return false;
  if (trigger == SystemVerilogCoverageSampleTrigger::Event) {
    return declaration.sampling->kind
        == SystemVerilogCovergroupSamplingKind::Event;
  }
  return declaration.sampling->kind
      == SystemVerilogCovergroupSamplingKind::WithFunctionSample;
}

void emit(
    SystemVerilogCoverageExecutionResult& result,
    SystemVerilogCoverageExecutionState& state,
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCoverageSampleTrigger trigger,
    const SystemVerilogCoverageExecutionMode mode,
    const SystemVerilogCoverageCallbackKind kind,
    std::optional<std::string> identity,
    const SystemVerilogCoverageSampleValue* value,
    const std::span<const SystemVerilogCoverageCallback> callbacks) {
  SystemVerilogCoverageCallbackEvent event;
  event.sequence = state.next_callback_sequence++;
  event.kind = kind;
  event.trigger = trigger;
  event.mode = mode;
  event.runtime_identity = instance.runtime_identity;
  event.bin_identity = std::move(identity);
  if (value != nullptr) {
    if (!value->is_real()) event.value = value->value;
    event.scalar_kind = value->scalar_kind;
    event.scalar_bits = value->scalar_bits;
  }
  result.events.push_back(event);
  for (const auto& callback : callbacks) callback(event);
}

class SamplingGuard {
 public:
  explicit SamplingGuard(SystemVerilogCoverageExecutionState& state)
      : state_{state} {
    state_.sampling = true;
  }

  SamplingGuard(const SamplingGuard&) = delete;
  SamplingGuard& operator=(const SamplingGuard&) = delete;

  ~SamplingGuard() { state_.sampling = false; }

 private:
  SystemVerilogCoverageExecutionState& state_;
};

}  // namespace

SystemVerilogCoverageExecutionResult
execute_systemverilog_covergroup_sample(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageSampleTrigger trigger,
    const SystemVerilogCoverageExecutionMode mode,
    const std::span<const SystemVerilogCovergroupSampleInput> inputs,
    const std::span<const SystemVerilogCoverageCallback> callbacks,
    SystemVerilogCoverageExecutionState& state,
    std::vector<Diagnostic>& diagnostics) {
  SystemVerilogCoverageExecutionResult result;
  if (state.sampling) {
    result.reentrant_rejected = true;
    diagnostics.push_back(Diagnostic{
        DiagnosticSeverity::Error,
        "FSIM-SV-COV-003",
        "reentrant covergroup sampling is not permitted for '"
            + declaration.canonical_identity + "'",
        declaration.span,
        {}});
    return result;
  }
  if (!trigger_matches(declaration, trigger)) {
    result.trigger_rejected = true;
    diagnostics.push_back(Diagnostic{
        DiagnosticSeverity::Error,
        "FSIM-SV-COV-004",
        "covergroup sampling trigger does not match declaration '"
            + declaration.canonical_identity + "'",
        declaration.span,
        {}});
    return result;
  }
  if (!validate_systemverilog_coverage_sample_resources(
          instance, declaration, inputs.size(), diagnostics)) {
    return result;
  }

  SamplingGuard guard{state};
  result.accepted = true;
  emit(
      result, state, instance, trigger, mode,
      SystemVerilogCoverageCallbackKind::PreSample,
      std::nullopt, nullptr, callbacks);
  result.sample = sample_systemverilog_covergroup(
      instance, declaration, inputs, diagnostics);
  for (const auto& sampled : result.sample.coverpoints) {
    const auto input = std::ranges::find(
        inputs,
        sampled.coverage_declaration_index,
        &SystemVerilogCovergroupSampleInput::coverage_declaration_index);
    const auto* value = input == inputs.end() ? nullptr : &input->value;
    for (const auto& identity : sampled.result.hit_bin_identities) {
      emit(
          result, state, instance, trigger, mode,
          SystemVerilogCoverageCallbackKind::Hit,
          identity, value, callbacks);
    }
    if (sampled.result.illegal
        && sampled.result.selected_bin_identity) {
      emit(
          result, state, instance, trigger, mode,
          SystemVerilogCoverageCallbackKind::IllegalBin,
          sampled.result.selected_bin_identity, value, callbacks);
    }
  }
  for (const auto& identity : result.sample.hit_cross_bin_identities) {
    emit(
        result, state, instance, trigger, mode,
        SystemVerilogCoverageCallbackKind::Hit,
        identity, nullptr, callbacks);
  }
  emit(
      result, state, instance, trigger, mode,
      SystemVerilogCoverageCallbackKind::PostSample,
      std::nullopt, nullptr, callbacks);
  return result;
}

std::optional<SystemVerilogCoverageFormalType>
systemverilog_coverage_formal_integral_type(
    const std::span<const SystemVerilogTypeToken> tokens) {
  using Builtin = support::SystemVerilogBuiltinType;
  if (tokens.empty()) {
    return std::nullopt;
  }
  SystemVerilogCoverageFormalType type;
  bool vector_type{};
  switch (tokens.front().builtin) {
    case Builtin::int_type: type = {32U, true, true}; break;
    case Builtin::integer: type = {32U, true, false}; break;
    case Builtin::shortint: type = {16U, true, true}; break;
    case Builtin::longint: type = {64U, true, true}; break;
    case Builtin::byte: type = {8U, true, true}; break;
    case Builtin::time: type = {64U, false, false}; break;
    case Builtin::bit: type = {1U, false, true}; vector_type = true; break;
    case Builtin::logic:
    case Builtin::reg: type = {1U, false, false}; vector_type = true; break;
    default: return std::nullopt;
  }
  std::size_t at{1U};
  // The signing keyword (6.8, 6.11).
  if (at < tokens.size()
      && (tokens[at].text == "signed" || tokens[at].text == "unsigned")) {
    type.signed_value = tokens[at].text == "signed";
    ++at;
  }
  if (vector_type && at + 5U == tokens.size() && tokens[at].text == "["
      && tokens[at + 2U].text == ":" && tokens[at + 4U].text == "]") {
    std::uint32_t left{};
    std::uint32_t right{};
    const auto l = tokens[at + 1U].text;
    const auto r = tokens[at + 3U].text;
    if (std::from_chars(l.data(), l.data() + l.size(), left).ptr != l.data() + l.size()
        || std::from_chars(r.data(), r.data() + r.size(), right).ptr != r.data() + r.size()) {
      return std::nullopt;
    }
    type.width = (left > right ? left - right : right - left) + 1U;
    at += 5U;
  }
  return at == tokens.size()
      ? std::optional<SystemVerilogCoverageFormalType>{type}
      : std::nullopt;
}

}  // namespace fsim::frontend
