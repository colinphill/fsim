// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::diagnostic {

enum class Severity : std::uint8_t {
  note,
  warning,
  error,
  fatal,
};

enum class ColorMode : std::uint8_t {
  automatic,
  always,
  never,
};

enum class SeverityColor : std::uint8_t {
  cyan,
  yellow,
  red,
  bold_red,
};

/// Stable severity style mapping for text and interactive renderers.
[[nodiscard]] constexpr SeverityColor severity_color(
    const Severity severity) noexcept
{
  switch (severity) {
    case Severity::note:
      return SeverityColor::cyan;
    case Severity::warning:
      return SeverityColor::yellow;
    case Severity::error:
      return SeverityColor::red;
    case Severity::fatal:
      return SeverityColor::bold_red;
  }
  return SeverityColor::red;
}

/// Resolve automatic mode from terminal status and the NO_COLOR policy.
[[nodiscard]] constexpr bool color_enabled(
    const ColorMode mode,
    const bool is_terminal,
    const bool no_color) noexcept
{
  switch (mode) {
    case ColorMode::automatic:
      return is_terminal && !no_color;
    case ColorMode::always:
      return true;
    case ColorMode::never:
      return false;
  }
  return false;
}

struct SourcePosition {
  std::uint32_t line{1};
  std::uint32_t column{1};
  std::uint64_t offset{0};
};

struct SourceSpan {
  std::string path;
  SourcePosition begin{};
  SourcePosition end{};
};

struct Note {
  std::string message;
  SourceSpan span{};
};

struct Diagnostic {
  Severity severity{Severity::error};
  std::string code;
  std::string message;
  SourceSpan span{};
  std::vector<Note> notes;
  /// The fsim source line that made the diagnostic: the default member
  /// initializer names the aggregate initialization (the emit site); the
  /// Engine API and forwarding helpers pass their caller's line instead.
  /// Rendered by print_text/print_json only with FSIM_DIAGNOSTIC_ORIGIN=1.
  std::source_location origin{std::source_location::current()};
};

/// Whether FSIM_DIAGNOSTIC_ORIGIN asks for each diagnostic's fsim source line.
[[nodiscard]] bool origin_notes_enabled() noexcept;

/// "src/<file>:<line> (<function>)" for a diagnostic origin.
[[nodiscard]] std::string origin_text(const std::source_location& origin);

[[nodiscard]] std::string_view to_string(Severity severity) noexcept;

class Engine {
 public:
  using ReportObserver = std::function<void(const Diagnostic&)>;

  void report(Diagnostic diagnostic);

  /// Observe newly reported diagnostics without changing their stored form.
  void set_report_observer(ReportObserver observer);

  void note(std::string code, std::string message, SourceSpan span = {},
      std::source_location where = std::source_location::current());
  void warning(std::string code, std::string message, SourceSpan span = {},
      std::source_location where = std::source_location::current());
  void error(std::string code, std::string message, SourceSpan span = {},
      std::source_location where = std::source_location::current());
  void fatal(std::string code, std::string message, SourceSpan span = {},
      std::source_location where = std::source_location::current());

  [[nodiscard]] bool has_error() const noexcept;
  [[nodiscard]] bool empty() const noexcept { return diagnostics_.empty(); }
  [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept
  {
    return diagnostics_;
  }
  void clear() noexcept;

 private:
  std::vector<Diagnostic> diagnostics_;
  ReportObserver report_observer_;
};

void print_text(std::ostream& output, const Diagnostic& diagnostic);
void print_text(
    std::ostream& output,
    const Diagnostic& diagnostic,
    bool color_enabled);
void print_text(std::ostream& output, const Engine& diagnostics);
void print_text(
    std::ostream& output,
    const Engine& diagnostics,
    bool color_enabled);
void print_json(std::ostream& output, const Diagnostic& diagnostic);
void print_json(std::ostream& output, const Engine& diagnostics);

}  // namespace fsim::diagnostic
