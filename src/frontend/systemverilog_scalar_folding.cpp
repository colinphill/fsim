// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/systemverilog_scalar_folding.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <cstdint>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fsim::frontend {
namespace {

static_assert(std::numeric_limits<float>::is_iec559);
static_assert(std::numeric_limits<double>::is_iec559);

SystemVerilogScalarConstant integer_constant(
    const std::int64_t value,
    const SystemVerilogScalarKind kind = SystemVerilogScalarKind::None) {
  return {kind, std::bit_cast<std::uint64_t>(value)};
}

SystemVerilogScalarConstant real_constant(
    const double value,
    const SystemVerilogScalarKind kind) {
  return kind == SystemVerilogScalarKind::ShortReal
      ? SystemVerilogScalarConstant{
            kind, std::bit_cast<std::uint32_t>(static_cast<float>(value))}
      : SystemVerilogScalarConstant{kind, std::bit_cast<std::uint64_t>(value)};
}

std::string real_spelling(const SystemVerilogScalarConstant& value) {
  std::array<char, 64> buffer{};
  std::to_chars_result converted;
  if (value.kind == SystemVerilogScalarKind::ShortReal) {
    converted = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(),
        std::bit_cast<float>(static_cast<std::uint32_t>(value.bits)),
        std::chars_format::general, std::numeric_limits<float>::max_digits10);
  } else {
    converted = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(),
        std::bit_cast<double>(value.bits), std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
  }
  return converted.ec == std::errc{}
      ? std::string{buffer.data(), converted.ptr}
      : std::string{"0.0"};
}

SystemVerilogDecimalLiteral decimal_payload(std::string spelling) {
  SystemVerilogDecimalLiteral result;
  const auto exponent_position = spelling.find_first_of("eE");
  std::int64_t exponent{};
  if (exponent_position != std::string::npos) {
    const auto exponent_text = std::string_view{spelling}.substr(
        exponent_position + 1);
    (void)std::from_chars(
        exponent_text.data(), exponent_text.data() + exponent_text.size(),
        exponent);
    spelling.resize(exponent_position);
  }
  const auto point = spelling.find('.');
  if (point != std::string::npos) {
    exponent -= static_cast<std::int64_t>(spelling.size() - point - 1);
    spelling.erase(point, 1);
  }
  const auto first = spelling.find_first_not_of('0');
  if (first == std::string::npos) return {result.kind, "0", 0, {}};
  spelling.erase(0, first);
  while (spelling.size() > 1 && spelling.back() == '0') {
    spelling.pop_back();
    ++exponent;
  }
  result.digits = std::move(spelling);
  result.decimal_exponent = exponent;
  return result;
}

std::optional<double> numeric(
    const SystemVerilogScalarConstant& value) noexcept {
  if (const auto real = value.real()) return real;
  if (const auto integer = value.integral()) return static_cast<double>(*integer);
  return std::nullopt;
}

}  // namespace

std::optional<std::int64_t>
SystemVerilogScalarConstant::integral() const noexcept {
  return kind == SystemVerilogScalarKind::None
          || kind == SystemVerilogScalarKind::Time
      ? std::optional<std::int64_t>{std::bit_cast<std::int64_t>(bits)}
      : std::nullopt;
}

std::optional<double> SystemVerilogScalarConstant::real() const noexcept {
  if (kind == SystemVerilogScalarKind::ShortReal) {
    return static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
  }
  return kind == SystemVerilogScalarKind::Real
          || kind == SystemVerilogScalarKind::Realtime
      ? std::optional<double>{std::bit_cast<double>(bits)} : std::nullopt;
}

bool SystemVerilogScalarConstant::truth() const noexcept {
  if (const auto value = real()) return *value != 0.0;
  return integral().value_or(0) != 0;
}

std::string SystemVerilogScalarConstant::display() const {
  if (kind == SystemVerilogScalarKind::Chandle) {
    return bits == 0 ? "null" : "<opaque-chandle>";
  }
  if (const auto value = integral()) return std::to_string(*value);
  return real_spelling(*this);
}

std::string SystemVerilogScalarConstant::canonical() const {
  std::ostringstream output;
  output << "svscalar-v1:k=" << static_cast<unsigned>(kind)
         << ":b=" << std::hex << std::setw(16) << std::setfill('0') << bits;
  return output.str();
}

Expression SystemVerilogScalarConstant::expression(
    const SourceSpan& use_span) const {
  if (kind == SystemVerilogScalarKind::Chandle) {
    auto value = marked_expression(
        support::ExpressionMarker::sv_null, {}, {}, use_span);
    value.systemverilog_scalar_kind = SystemVerilogScalarKind::Chandle;
    return value;
  }
  if (const auto value = integral()) {
    Expression literal{
        ExpressionKind::IntegerLiteral, std::to_string(*value), {}, use_span};
    if (kind == SystemVerilogScalarKind::None) return literal;
    Expression result = systemverilog_builtin_cast(
        support::SystemVerilogBuiltinType::time, std::move(literal), use_span);
    result.systemverilog_scalar_kind = kind;
    return result;
  }
  auto spelling = real_spelling(*this);
  const bool negative = !spelling.empty() && spelling.front() == '-';
  if (negative) spelling.erase(0, 1);
  Expression literal{
      ExpressionKind::IntegerLiteral, spelling, {}, use_span};
  literal.systemverilog_decimal_literal = decimal_payload(spelling);
  literal.systemverilog_scalar_kind = SystemVerilogScalarKind::Real;
  Expression result = systemverilog_builtin_cast(
      kind == SystemVerilogScalarKind::ShortReal
          ? support::SystemVerilogBuiltinType::shortreal
          : kind == SystemVerilogScalarKind::Realtime
              ? support::SystemVerilogBuiltinType::realtime
              : support::SystemVerilogBuiltinType::real,
      std::move(literal), use_span);
  result.systemverilog_scalar_kind = kind;
  if (!negative) return result;
  Expression negated{
      ExpressionKind::Unary, "-", {std::move(result)}, use_span};
  negated.systemverilog_scalar_kind = kind;
  return negated;
}

std::optional<SystemVerilogScalarConstant>
convert_systemverilog_scalar_constant(
    const SystemVerilogScalarConstant& value,
    const SystemVerilogScalarKind target,
    std::string& error) {
  error.clear();
  if (target == value.kind) return value;
  if (target == SystemVerilogScalarKind::Chandle) {
    const auto integral = value.integral();
    if (integral && *integral == 0) {
      return SystemVerilogScalarConstant {
          SystemVerilogScalarKind::Chandle, 0U};
    }
    error = "chandle casts require a chandle or null operand";
    return std::nullopt;
  }
  if (value.kind == SystemVerilogScalarKind::Chandle) {
    error = "chandle casts require a chandle or null operand";
    return std::nullopt;
  }
  const auto number = numeric(value);
  if (!number || !std::isfinite(*number)) {
    error = "scalar value is not finite and convertible";
    return std::nullopt;
  }
  if (is_real_scalar_kind(target)) return real_constant(*number, target);
  if (*number > static_cast<double>(std::numeric_limits<std::int64_t>::max())
      || *number < static_cast<double>(std::numeric_limits<std::int64_t>::min())) {
    error = "real-family conversion exceeds the signed 64-bit range";
    return std::nullopt;
  }
  return integer_constant(static_cast<std::int64_t>(std::round(*number)), target);
}

}  // namespace fsim::frontend
