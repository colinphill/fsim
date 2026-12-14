// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/coverage_sampling.hpp"
#include "fsim/support/systemverilog_builtin_type.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::frontend {

enum class SystemVerilogCoverageSampleTrigger {
  Explicit,
  Event,
  Procedural,
};

enum class SystemVerilogCoverageExecutionMode {
  Interpreter,
  LlvmO0,
  LlvmO2,
};

enum class SystemVerilogCoverageCallbackKind {
  PreSample,
  Hit,
  IllegalBin,
  PostSample,
};

struct SystemVerilogCoverageCallbackEvent {
  std::uint64_t sequence{};
  SystemVerilogCoverageCallbackKind kind{
      SystemVerilogCoverageCallbackKind::PreSample};
  SystemVerilogCoverageSampleTrigger trigger{
      SystemVerilogCoverageSampleTrigger::Explicit};
  SystemVerilogCoverageExecutionMode mode{
      SystemVerilogCoverageExecutionMode::Interpreter};
  std::string runtime_identity;
  std::optional<std::string> bin_identity;
  std::optional<std::int64_t> value;
  SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
  std::uint64_t scalar_bits { };
};

using SystemVerilogCoverageCallback =
    std::function<void(const SystemVerilogCoverageCallbackEvent&)>;

struct SystemVerilogCoverageExecutionState {
  std::uint64_t next_callback_sequence{};
  bool sampling{};
};

struct SystemVerilogCoverageExecutionResult {
  SystemVerilogCovergroupSampleResult sample;
  std::vector<SystemVerilogCoverageCallbackEvent> events;
  bool accepted{};
  bool reentrant_rejected{};
  bool trigger_rejected{};
};

[[nodiscard]] SystemVerilogCoverageExecutionResult
execute_systemverilog_covergroup_sample(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    SystemVerilogCoverageSampleTrigger trigger,
    SystemVerilogCoverageExecutionMode mode,
    std::span<const SystemVerilogCovergroupSampleInput> inputs,
    std::span<const SystemVerilogCoverageCallback> callbacks,
    SystemVerilogCoverageExecutionState& state,
    std::vector<Diagnostic>& diagnostics);

// One token of a written data type: its text and the built-in type keyword
// the parser read on it.
struct SystemVerilogTypeToken {
  std::string_view text;
  support::SystemVerilogBuiltinType builtin{support::SystemVerilogBuiltinType::none};
};

// The integral type of a `with function sample` formal (IEEE 1800-2023
// 19.3) written as a built-in type: int, integer, shortint, longint, byte,
// time, or bit/logic/reg with an optional sign and one decimal packed range.
struct SystemVerilogCoverageFormalType {
  std::uint32_t width{};
  bool signed_value{};
  bool two_state{};
};

// None for any other spelling (a typedef, an enumeration, several
// dimensions): the actual's type is kept.
[[nodiscard]] std::optional<SystemVerilogCoverageFormalType>
systemverilog_coverage_formal_integral_type(
    std::span<const SystemVerilogTypeToken> tokens);

}  // namespace fsim::frontend
