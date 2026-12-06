// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/source.hpp"

#include <source_location>
#include <string>
#include <vector>

namespace fsim::frontend {

enum class DiagnosticSeverity {
  Note,
  Warning,
  Error,
};

struct Diagnostic {
  DiagnosticSeverity severity{DiagnosticSeverity::Error};
  std::string code;
  std::string message;
  SourceSpan span;
  std::vector<std::string> expansion_stack;
  /// The fsim source line that made it (FSIM_DIAGNOSTIC_ORIGIN; see
  /// diagnostic::Diagnostic::origin). Not part of its value.
  std::source_location origin{std::source_location::current()};

  friend bool operator==(const Diagnostic& left, const Diagnostic& right) {
    return left.severity == right.severity && left.code == right.code
        && left.message == right.message && left.span == right.span
        && left.expansion_stack == right.expansion_stack;
  }
};

[[nodiscard]] const char* to_string(DiagnosticSeverity severity) noexcept;
[[nodiscard]] std::string format_diagnostic(const Diagnostic& diagnostic);
[[nodiscard]] bool has_errors(const std::vector<Diagnostic>& diagnostics);

}  // namespace fsim::frontend
