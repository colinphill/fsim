// SPDX-License-Identifier: Apache-2.0
#include "fsim/diagnostic/diagnostic.hpp"

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <ostream>
#include <utility>

namespace fsim::diagnostic {
namespace {

void print_json_string(std::ostream& output, const std::string_view value) {
  output.put('"');
  for (const char raw_character : value) {
    const auto character = static_cast<unsigned char>(raw_character);
    switch (character) {
      case '"':
        output << "\\\"";
        break;
      case '\\':
        output << "\\\\";
        break;
      case '\b':
        output << "\\b";
        break;
      case '\f':
        output << "\\f";
        break;
      case '\n':
        output << "\\n";
        break;
      case '\r':
        output << "\\r";
        break;
      case '\t':
        output << "\\t";
        break;
      default:
        if (character < 0x20U) {
          const auto flags = output.flags();
          const auto fill = output.fill();
          output << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                 << static_cast<unsigned>(character);
          output.flags(flags);
          output.fill(fill);
        } else {
          output.put(static_cast<char>(character));
        }
        break;
    }
  }
  output.put('"');
}

void print_json_position(std::ostream& output, const SourcePosition& position) {
  output << "{\"line\":" << position.line << ",\"column\":" << position.column
         << ",\"offset\":" << position.offset << '}';
}

void print_json_span(std::ostream& output, const SourceSpan& span) {
  output << "{\"path\":";
  print_json_string(output, span.path);
  output << ",\"begin\":";
  print_json_position(output, span.begin);
  output << ",\"end\":";
  print_json_position(output, span.end);
  output << '}';
}

std::string_view ansi_color_code(const SeverityColor color) noexcept {
  switch (color) {
    case SeverityColor::cyan:
      return "\033[36m";
    case SeverityColor::yellow:
      return "\033[33m";
    case SeverityColor::red:
      return "\033[31m";
    case SeverityColor::bold_red:
      return "\033[1;31m";
  }
  return "\033[31m";
}

void print_severity(
    std::ostream& output,
    const Severity severity,
    const bool color_enabled) {
  if (!color_enabled) {
    output << to_string(severity);
    return;
  }
  output << ansi_color_code(severity_color(severity)) << to_string(severity)
         << "\033[0m";
}

}  // namespace

std::string_view to_string(const Severity severity) noexcept {
  switch (severity) {
    case Severity::note:
      return "note";
    case Severity::warning:
      return "warning";
    case Severity::error:
      return "error";
    case Severity::fatal:
      return "fatal";
  }
  return "error";
}

bool origin_notes_enabled() noexcept {
  static const bool enabled = [] {
    const char* const value = std::getenv("FSIM_DIAGNOSTIC_ORIGIN");
    return value != nullptr && *value != '\0' && std::string_view{value} != "0";
  }();
  return enabled;
}

std::string origin_text(const std::source_location& origin) {
  std::string_view file{origin.file_name()};
  for (const std::string_view root : {"/src/", "/include/", "/tests/"}) {
    if (const auto at = file.rfind(root); at != std::string_view::npos) {
      file.remove_prefix(at + 1U);
      break;
    }
  }
  // The function's qualified name without return type and parameters
  // ("void (anonymous namespace)::f(int) const" -> "f"), keeping the last
  // two named scopes ("Class::member").
  std::string_view function{origin.function_name()};
  if (const auto close = function.rfind(')'); close != std::string_view::npos) {
    std::size_t depth = 0U;
    for (auto at = close + 1U; at-- > 0U;) {
      if (function[at] == ')') {
        ++depth;
      } else if (function[at] == '(' && --depth == 0U) {
        function = function.substr(0U, at);
        break;
      }
    }
  }
  {
    std::size_t depth = 0U;
    auto begin = function.size();
    while (begin > 0U) {
      const char character = function[begin - 1U];
      if (character == ')' || character == '>') {
        ++depth;
      } else if ((character == '(' || character == '<') && depth > 0U) {
        --depth;
      } else if (character == ' ' && depth == 0U) {
        break;
      }
      --begin;
    }
    function.remove_prefix(begin);
  }
  // Anonymous-namespace scopes anywhere in the name carry no information.
  std::string name{function};
  for (const std::string_view anonymous :
       {std::string_view{"(anonymous namespace)::"}, std::string_view{"{anonymous}::"}}) {
    for (auto at = name.find(anonymous); at != std::string::npos; at = name.find(anonymous)) {
      name.erase(at, anonymous.size());
    }
  }
  function = name;
  if (const auto last = function.rfind("::"); last != std::string_view::npos && last > 0U) {
    if (const auto previous = function.rfind("::", last - 1U);
        previous != std::string_view::npos) {
      function.remove_prefix(previous + 2U);
    }
  }
  std::string text{file};
  text += ':';
  text += std::to_string(origin.line());
  if (!function.empty()) {
    text += " (";
    text += function;
    text += ')';
  }
  return text;
}

void Engine::report(Diagnostic diagnostic) {
  diagnostics_.push_back(std::move(diagnostic));
  if (report_observer_) {
    report_observer_(diagnostics_.back());
  }
}

void Engine::set_report_observer(ReportObserver observer) {
  report_observer_ = std::move(observer);
}

void Engine::note(std::string code, std::string message, SourceSpan span,
    const std::source_location where) {
  report({Severity::note, std::move(code), std::move(message), std::move(span), {},
      where});
}

void Engine::warning(std::string code, std::string message, SourceSpan span,
    const std::source_location where) {
  report({Severity::warning, std::move(code), std::move(message), std::move(span), {},
      where});
}

void Engine::error(std::string code, std::string message, SourceSpan span,
    const std::source_location where) {
  report({Severity::error, std::move(code), std::move(message), std::move(span), {},
      where});
}

void Engine::fatal(std::string code, std::string message, SourceSpan span,
    const std::source_location where) {
  report({Severity::fatal, std::move(code), std::move(message), std::move(span), {},
      where});
}

bool Engine::has_error() const noexcept {
  return std::any_of(diagnostics_.begin(), diagnostics_.end(), [](const auto& value) {
    return value.severity == Severity::error || value.severity == Severity::fatal;
  });
}

void Engine::clear() noexcept {
  diagnostics_.clear();
}

void print_text(std::ostream& output, const Diagnostic& diagnostic) {
  print_text(output, diagnostic, false);
}

void print_text(
    std::ostream& output,
    const Diagnostic& diagnostic,
    const bool color_enabled) {
  if (!diagnostic.span.path.empty()) {
    output << diagnostic.span.path << ':' << diagnostic.span.begin.line << ':'
           << diagnostic.span.begin.column << ": ";
  }
  print_severity(output, diagnostic.severity, color_enabled);
  if (!diagnostic.code.empty()) {
    output << '[' << diagnostic.code << ']';
  }
  output << ": " << diagnostic.message << '\n';

  for (const auto& note : diagnostic.notes) {
    if (!note.span.path.empty()) {
      output << note.span.path << ':' << note.span.begin.line << ':'
             << note.span.begin.column << ": ";
    }
    print_severity(output, Severity::note, color_enabled);
    output << ": " << note.message << '\n';
  }
  // Rendered, not stored: a diagnostic copied from one engine into another
  // carries one origin, and stored notes stay what tests compare.
  if (origin_notes_enabled()) {
    print_severity(output, Severity::note, color_enabled);
    output << ": emitted at " << origin_text(diagnostic.origin) << '\n';
  }
}

void print_text(std::ostream& output, const Engine& diagnostics) {
  print_text(output, diagnostics, false);
}

void print_text(
    std::ostream& output,
    const Engine& diagnostics,
    const bool color_enabled) {
  for (const auto& diagnostic : diagnostics.diagnostics()) {
    print_text(output, diagnostic, color_enabled);
  }
}

void print_json(std::ostream& output, const Diagnostic& diagnostic) {
  output << "{\"severity\":";
  print_json_string(output, to_string(diagnostic.severity));
  output << ",\"code\":";
  print_json_string(output, diagnostic.code);
  output << ",\"message\":";
  print_json_string(output, diagnostic.message);
  output << ",\"span\":";
  print_json_span(output, diagnostic.span);
  output << ",\"notes\":[";
  for (std::size_t index = 0; index < diagnostic.notes.size(); ++index) {
    if (index != 0) {
      output.put(',');
    }
    output << "{\"message\":";
    print_json_string(output, diagnostic.notes[index].message);
    output << ",\"span\":";
    print_json_span(output, diagnostic.notes[index].span);
    output.put('}');
  }
  output.put(']');
  if (origin_notes_enabled()) {
    output << ",\"origin\":";
    print_json_string(output, origin_text(diagnostic.origin));
  }
  output.put('}');
}

void print_json(std::ostream& output, const Engine& diagnostics) {
  output.put('[');
  for (std::size_t index = 0; index < diagnostics.diagnostics().size(); ++index) {
    if (index != 0) {
      output.put(',');
    }
    print_json(output, diagnostics.diagnostics()[index]);
  }
  output << "]\n";
}

}  // namespace fsim::diagnostic
