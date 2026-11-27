// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/class_specialization.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/support/stack_growth.hpp"
#include "verilog_parser_internal.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>

namespace fsim::frontend {

namespace {

using ValueEnvironment = std::map<std::string, std::int64_t>;
using StringEnvironment = std::map<std::string, std::string>;
using TypeEnvironment = std::map<std::string, Type>;

[[nodiscard]] std::optional<std::string> evaluate_string(
    const Expression& expression,
    const StringEnvironment& values) {
  if (expression.kind == ExpressionKind::StringLiteral) {
    return expression.decoded_string.value_or(expression.text);
  }
  if (expression.kind == ExpressionKind::Identifier) {
    if (const auto found = values.find(expression.text);
        found != values.end()) {
      return found->second;
    }
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<std::int64_t> checked_add(
    const std::int64_t left,
    const std::int64_t right) {
  if ((right > 0
       && left > std::numeric_limits<std::int64_t>::max() - right)
      || (right < 0
          && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return std::nullopt;
  }
  return left + right;
}

[[nodiscard]] std::optional<std::int64_t> checked_subtract(
    const std::int64_t left,
    const std::int64_t right) {
  if ((right < 0
       && left > std::numeric_limits<std::int64_t>::max() + right)
      || (right > 0
          && left < std::numeric_limits<std::int64_t>::min() + right)) {
    return std::nullopt;
  }
  return left - right;
}

[[nodiscard]] std::optional<std::int64_t> checked_multiply(
    const std::int64_t left,
    const std::int64_t right) {
  if (left == 0 || right == 0) return 0;
  if ((left == -1
       && right == std::numeric_limits<std::int64_t>::min())
      || (right == -1
          && left == std::numeric_limits<std::int64_t>::min())) {
    return std::nullopt;
  }
  if ((left > 0
       && ((right > 0
            && left > std::numeric_limits<std::int64_t>::max() / right)
           || (right < 0
               && right
                   < std::numeric_limits<std::int64_t>::min() / left)))
      || (left < 0
          && ((right > 0
               && left
                   < std::numeric_limits<std::int64_t>::min() / right)
              || (right < 0
                  && left
                      < std::numeric_limits<std::int64_t>::max() / right)))) {
    return std::nullopt;
  }
  return left * right;
}

void diagnose(
    SystemVerilogClassSpecializationResult& result,
    std::string code,
    std::string message,
    const SourceSpan& span) {
  result.diagnostics.push_back({
      DiagnosticSeverity::Error,
      std::move(code),
      std::move(message),
      span,
      span.expansion_stack});
}

// The value of `value` held in `width` bits, sign-extended when signed.
[[nodiscard]] std::int64_t fit_width(
    const std::int64_t value, const std::uint64_t width, const bool is_signed) {
  if (width == 0U || width >= 64U) {
    return value;
  }
  const auto mask = (std::uint64_t{1} << width) - 1U;
  auto bits = static_cast<std::uint64_t>(value) & mask;
  if (is_signed && ((bits >> (width - 1U)) & 1U) != 0U) {
    bits |= ~mask;
  }
  return static_cast<std::int64_t>(bits);
}

// A based or sized literal without unknown bits (`8'd1`, `16'h1`, `4'sb10`,
// `'0`); IEEE 1800-2017 5.7.1.
[[nodiscard]] std::optional<std::int64_t> evaluate_based_literal(
    std::string_view text) {
  std::string digits_text;
  for (const char character : text) {
    if (character != '_') {
      digits_text += character;
    }
  }
  const std::string_view literal{digits_text};
  const auto quote = literal.find('\'');
  if (quote == std::string_view::npos) {
    return std::nullopt;
  }
  std::uint64_t width{};
  if (quote != 0U) {
    const auto converted = std::from_chars(
        literal.data(), literal.data() + quote, width, 10);
    if (converted.ec != std::errc{} || width == 0U) {
      return std::nullopt;
    }
  }
  auto rest = literal.substr(quote + 1U);
  if (rest == "0") {
    return 0;
  }
  bool is_signed = false;
  if (!rest.empty() && (rest.front() == 's' || rest.front() == 'S')) {
    is_signed = true;
    rest.remove_prefix(1U);
  }
  if (rest.empty()) {
    return std::nullopt;
  }
  int base = 0;
  switch (rest.front()) {
  case 'b': case 'B': base = 2; break;
  case 'o': case 'O': base = 8; break;
  case 'd': case 'D': base = 10; break;
  case 'h': case 'H': base = 16; break;
  default: return std::nullopt;
  }
  rest.remove_prefix(1U);
  std::uint64_t value{};
  const auto converted =
      std::from_chars(rest.data(), rest.data() + rest.size(), value, base);
  if (rest.empty() || converted.ec != std::errc{}
      || converted.ptr != rest.data() + rest.size()) {
    return std::nullopt;
  }
  return fit_width(static_cast<std::int64_t>(value), width, is_signed);
}

// Whether a class value parameter is declared real (IEEE 1800-2023 6.20.2),
// by the scalar kind of its type after typedef resolution (6.18), or of the
// type the class's own type parameter is bound to (8.25).
[[nodiscard]] bool real_formal(const ParameterDeclaration& formal,
    const TypeEnvironment& types,
    const std::map<std::string, Type>& aliases) {
  const Type* current = &formal.type;
  std::set<std::string> visited;
  while (current != nullptr) {
    if (is_real_scalar_kind(current->systemverilog_scalar)) return true;
    const auto& name = current->named_type;
    if (name.empty() || !visited.insert(name).second) return false;
    if (const auto bound = types.find(name); bound != types.end()) {
      current = &bound->second;
    } else if (const auto alias = aliases.find(name);
               alias != aliases.end()) {
      current = &alias->second;
    } else {
      return false;
    }
  }
  return false;
}

[[nodiscard]] std::optional<std::int64_t> evaluate(
    const Expression& expression,
    const ValueEnvironment& environment) {
  if (expression.kind == ExpressionKind::LogicLiteral) {
    return evaluate_based_literal(expression.text);
  }
  if (expression.kind == ExpressionKind::Call && expression.text == "?:"
      && expression.operands.size() == 3U) {
    const auto condition = evaluate(expression.operands[0], environment);
    if (!condition) {
      return std::nullopt;
    }
    return evaluate(expression.operands[*condition != 0 ? 1U : 2U],
        environment);
  }
  // A cast to an integral type or a size (IEEE 1800-2017 6.24.1).
  if (expression.kind == ExpressionKind::Call
      && expression.marker == support::ExpressionMarker::sv_cast
      && expression.operands.size() == 1U) {
    const auto value = evaluate(expression.operands.front(), environment);
    if (!value) {
      return std::nullopt;
    }
    if (expression.systemverilog_cast_target
        == support::SystemVerilogCastTarget::builtin) {
      const auto kind = expression.systemverilog_cast_builtin;
      if (support::systemverilog_builtin_default_signed(kind)) {
        return fit_width(
            *value, support::systemverilog_builtin_width(kind), true);
      }
      if (support::systemverilog_integer_vector(kind)) {
        return fit_width(*value, 1U, false);
      }
      return std::nullopt;
    }
    if (expression.systemverilog_cast_target
        != support::SystemVerilogCastTarget::size) {
      return std::nullopt;
    }
    const std::string_view target{expression.marker_argument};
    std::uint64_t width{};
    const auto converted = std::from_chars(
        target.data(), target.data() + target.size(), width, 10);
    if (converted.ec == std::errc{}
        && converted.ptr == target.data() + target.size() && width > 0U) {
      return fit_width(*value, width, false);
    }
    return std::nullopt;
  }
  if (expression.kind == ExpressionKind::Identifier) {
    const auto found = environment.find(expression.text);
    return found == environment.end()
        ? std::nullopt
        : std::optional{found->second};
  }
  if (expression.kind == ExpressionKind::IntegerLiteral) {
    std::int64_t value{};
    const auto* begin = expression.text.data();
    const auto* end = begin + expression.text.size();
    const auto converted = std::from_chars(begin, end, value, 10);
    return converted.ec == std::errc{} && converted.ptr == end
        ? std::optional{value}
        : std::nullopt;
  }
  if (expression.kind == ExpressionKind::Unary
      && expression.operands.size() == 1U) {
    const auto value = evaluate(expression.operands.front(), environment);
    if (!value) {
      return std::nullopt;
    }
    if (expression.text == "+") return value;
    if (expression.text == "-") {
      if (*value == std::numeric_limits<std::int64_t>::min()) {
        return std::nullopt;
      }
      return -*value;
    }
    if (expression.text == "~") return ~*value;
    if (expression.text == "!") return *value == 0 ? 1 : 0;
    return std::nullopt;
  }
  if (expression.kind != ExpressionKind::Binary
      || expression.operands.size() != 2U) {
    return std::nullopt;
  }
  const auto left = evaluate(expression.operands[0], environment);
  const auto right = evaluate(expression.operands[1], environment);
  if (!left || !right) {
    return std::nullopt;
  }
  if (expression.text == "+") return checked_add(*left, *right);
  if (expression.text == "-") return checked_subtract(*left, *right);
  if (expression.text == "*") return checked_multiply(*left, *right);
  // Division by zero and the overflowing minimum / -1 do not fold.
  const bool division_overflow = *right == 0
      || (*right == -1 && *left == std::numeric_limits<std::int64_t>::min());
  if (expression.text == "/") {
    return division_overflow ? std::nullopt
                             : std::optional{*left / *right};
  }
  if (expression.text == "%") {
    return division_overflow ? std::nullopt
                             : std::optional{*left % *right};
  }
  if (expression.text == "&&") return *left != 0 && *right != 0 ? 1 : 0;
  if (expression.text == "||") return *left != 0 || *right != 0 ? 1 : 0;
  if ((expression.text == "<<" || expression.text == "<<<"
          || expression.text == ">>" || expression.text == ">>>")
      && *right >= 0 && *right < 63) {
    if (expression.text.starts_with("<")) {
      return static_cast<std::int64_t>(
          static_cast<std::uint64_t>(*left) << *right);
    }
    return expression.text == ">>>" ? *left >> *right
        : static_cast<std::int64_t>(
              static_cast<std::uint64_t>(*left) >> *right);
  }
  if (expression.text == "&") return *left & *right;
  if (expression.text == "|") return *left | *right;
  if (expression.text == "^") return *left ^ *right;
  if (expression.text == "==") return *left == *right ? 1 : 0;
  if (expression.text == "!=") return *left != *right ? 1 : 0;
  if (expression.text == "<") return *left < *right ? 1 : 0;
  if (expression.text == "<=") return *left <= *right ? 1 : 0;
  if (expression.text == ">") return *left > *right ? 1 : 0;
  if (expression.text == ">=") return *left >= *right ? 1 : 0;
  return std::nullopt;
}

[[nodiscard]] std::string type_identity(const Type& type) {
  const auto expression_identity =
      [](const auto& self, const Expression& expression) -> std::string {
    std::string retained = std::to_string(
        static_cast<unsigned>(expression.kind));
    retained += ':' + std::to_string(expression.text.size())
        + ':' + expression.text;
    retained += '[';
    for (const auto& operand : expression.operands) {
      const auto nested = self(self, operand);
      retained += std::to_string(nested.size()) + ':' + nested;
    }
    retained += ']';
    return retained;
  };
  std::ostringstream identity;
  const auto append_expression = [&](const Expression& expression) {
    const auto retained = expression_identity(
        expression_identity, expression);
    identity << retained.size() << ':' << retained;
  };
  const auto append_range = [&](const std::optional<PackedRange>& range) {
    if (!range) {
      identity << "none";
      return;
    }
    identity << range->left << ':' << range->right << ':'
             << (range->descending ? 'd' : 'a');
  };
  const auto append_range_expression =
      [&](const std::optional<PackedRangeExpression>& range) {
        if (!range) {
          identity << "none";
          return;
        }
        append_expression(range->left);
        identity << ':';
        append_expression(range->right);
        identity << ':';
        if (range->descending) {
          identity << (*range->descending ? 'd' : 'a');
        } else {
          identity << 'i';
        }
      };
  const auto append_type = [&](const auto& self, const Type& current) -> void {
    if (!current.nominal_type.empty()
        && (current.packed_aggregate != PackedAggregateKind::None
            || !current.enumeration_literals.empty())) {
      identity << "nominal:" << current.nominal_type;
      return;
    }
    if (is_systemverilog_simple_integral_type(current)) {
      identity << "integral:" << static_cast<unsigned>(current.domain)
               << ':' << current.width().value_or(0U) << ':'
               << (current.is_signed ? 's' : 'u');
      return;
    }
    if (current.domain == ValueDomain::Unknown
        && !current.named_type.empty() && !current.width()) {
      identity << "named:" << current.named_type;
      return;
    }
    identity << "type:" << static_cast<unsigned>(current.domain)
             << ':' << static_cast<unsigned>(current.systemverilog_scalar)
             << ':' << (current.is_signed ? 's' : 'u')
             << ':' << static_cast<unsigned>(current.packed_aggregate);
    if (!current.systemverilog_class_declaration.empty()) {
      identity << ":class=" << current.systemverilog_class_declaration;
      for (const auto& actual :
           current.systemverilog_class_parameter_actuals) {
        identity << ":actual=";
        if (actual.name) identity << *actual.name;
        identity << '=';
        if (actual.type_actual) {
          identity << 't' << '{';
          self(self, *actual.type_actual);
          identity << '}';
        } else {
          identity << 'v';
          append_expression(actual.value);
        }
      }
    }
    if (current.systemverilog_virtual_interface) {
      identity << ":virtual-interface="
               << current.systemverilog_interface_type << ':'
               << current.systemverilog_interface_modport;
    }
    identity << ":range=";
    append_range(current.packed_range);
    identity << ":range-expression=";
    append_range_expression(current.packed_range_expression);
    for (const auto& dimension :
         current.systemverilog_packed_dimensions) {
      identity << ":dimension=";
      append_range_expression(dimension);
    }
    for (std::size_t index = 0;
         index < current.enumeration_literals.size(); ++index) {
      identity << ":enum=" << current.enumeration_literals[index];
      if (index < current.systemverilog_enumeration_values.size()) {
        identity << '=';
        append_expression(
            current.systemverilog_enumeration_values[index]);
      }
    }
    for (const auto& member : current.packed_members) {
      identity << ":member=" << member.name << ':'
               << static_cast<unsigned>(member.domain) << ':'
               << (member.is_signed ? 's' : 'u') << ':'
               << member.lsb_offset << ':';
      append_range(member.packed_range);
      identity << ':';
      append_range_expression(member.packed_range_expression);
      for (const auto& nested : member.nested_types) {
        identity << '{';
        self(self, nested);
        identity << '}';
      }
    }
    if (current.systemverilog_container) {
      const auto& container = *current.systemverilog_container;
      identity << ":container="
               << static_cast<unsigned>(container.kind) << ':';
      append_range(container.static_range);
      for (const auto& dimension :
           container.static_range_expressions) {
        identity << ':';
        append_range_expression(dimension);
      }
      if (container.associative_index_type) {
        identity << ":index={";
        self(self, *container.associative_index_type);
        identity << '}';
      }
      for (const auto& element : container.element_types) {
        identity << ":element={";
        self(self, element);
        identity << '}';
      }
    }
  };
  append_type(append_type, type);
  return identity.str();
}

// The packed array `T [d]` declares over a type parameter T, with T's bound
// type `bound` (IEEE 1800-2023 7.4.1): the dimensions come before the bound
// type's own. A bound that is a name keeps the dimensions over the name, which
// the HIR builder composes with the shape the name selects. A bound that is
// not a packed type keeps them uncomposed (`int [1:0]`), which elaboration
// reports.
[[nodiscard]] Type packed_array_over_bound_type(Type bound,
    std::vector<PackedRangeExpression> dimensions, const SourceSpan& span) {
  if (!bound.named_type.empty()) {
    dimensions.insert(dimensions.end(),
        bound.systemverilog_named_type_dimensions.begin(),
        bound.systemverilog_named_type_dimensions.end());
    bound.systemverilog_named_type_dimensions = std::move(dimensions);
    // A diagnostic about the dimensions points at them when the actual
    // carries no position of its own.
    if (bound.named_type_span.source_name.empty()) {
      bound.named_type_span = span;
    }
    return bound;
  }
  // Only the single bit types, enumerations and packed aggregates (and
  // packed arrays of them) are packed array elements.
  const bool aggregate = !bound.packed_members.empty()
      && (bound.packed_aggregate == PackedAggregateKind::Struct
          || bound.packed_aggregate == PackedAggregateKind::Union);
  const bool enumeration = !bound.enumeration_literals.empty();
  const bool bit_vector = bound.packed_members.empty() && !enumeration
      && !bound.systemverilog_container
      && support::systemverilog_integer_vector(bound.systemverilog_builtin);
  if (bound.systemverilog_container
      || (!aggregate && !enumeration && !bit_vector)) {
    bound.systemverilog_named_type_dimensions = std::move(dimensions);
    return bound;
  }
  // A packed array of an enumeration holds base-type elements.
  if (enumeration && bound.packed_members.empty()) {
    bound.enumeration_literals.clear();
    bound.systemverilog_enumeration_values.clear();
  }
  return packed_array_over_type(bound, std::move(dimensions), span);
}

// Substitution is simultaneous: a type parameter's bound (`T` bound to
// `pool#(T)`) names the outer scope's parameters, so the names replaced
// on the way to a type are not replaced again inside it.
[[nodiscard]] Type specialize_type(
    Type type,
    const ValueEnvironment& values,
    const TypeEnvironment& types,
    std::set<std::string>& replacing);

[[nodiscard]] Type specialize_type(
    Type type,
    const ValueEnvironment& values,
    const TypeEnvironment& types) {
  std::set<std::string> replacing;
  return specialize_type(std::move(type), values, types, replacing);
}

[[nodiscard]] Type specialize_type(
    Type type,
    const ValueEnvironment& values,
    const TypeEnvironment& types,
    std::set<std::string>& replacing) {
  const auto outer_container = type.systemverilog_container;
  std::vector<std::string> substituted;
  // The packed dimensions declared over a substituted name (`T [1:0]`),
  // outermost first.
  std::vector<PackedRangeExpression> over_dimensions;
  SourceSpan over_span;
  while (!type.named_type.empty()
         && !replacing.contains(type.named_type)) {
    const auto replacement = types.find(type.named_type);
    if (replacement == types.end()) {
      break;
    }
    replacing.insert(type.named_type);
    substituted.push_back(type.named_type);
    if (!type.systemverilog_named_type_dimensions.empty()) {
      over_span = type.named_type_span;
      over_dimensions.insert(over_dimensions.end(),
          type.systemverilog_named_type_dimensions.begin(),
          type.systemverilog_named_type_dimensions.end());
    }
    type = replacement->second;
  }
  if (!over_dimensions.empty()) {
    type = packed_array_over_bound_type(
        std::move(type), std::move(over_dimensions), over_span);
  }
  // Dimensions over a name take the specialization's values as the type's
  // own dimensions do (`T [W-1:0]`, IEEE 1800-2023 8.25).
  for (auto& dimension : type.systemverilog_named_type_dimensions) {
    for (auto* bound : {&dimension.left, &dimension.right}) {
      if (const auto value = evaluate(*bound, values)) {
        *bound = Expression{ExpressionKind::IntegerLiteral,
            std::to_string(*value), {}, bound->span};
      }
    }
  }
  if (outer_container) {
    type.systemverilog_container = outer_container;
  }
  if (type.packed_range_expression) {
    const auto left = evaluate(
        type.packed_range_expression->left, values);
    const auto right = evaluate(
        type.packed_range_expression->right, values);
    if (left && right) {
      type.packed_range = PackedRange{*left, *right, *left >= *right};
      type.packed_range_expression.reset();
    }
  }
  if (!type.systemverilog_packed_dimensions.empty()) {
    std::uint64_t flattened_width = 1U;
    bool concrete = true;
    for (auto& dimension :
         type.systemverilog_packed_dimensions) {
      const auto left = evaluate(dimension.left, values);
      const auto right = evaluate(dimension.right, values);
      if (!left || !right) {
        concrete = false;
        continue;
      }
      dimension.left = Expression{
          ExpressionKind::IntegerLiteral,
          std::to_string(*left),
          {},
          dimension.left.span};
      dimension.right = Expression{
          ExpressionKind::IntegerLiteral,
          std::to_string(*right),
          {},
          dimension.right.span};
      const auto width =
          PackedRange{*left, *right, *left >= *right}.width();
      constexpr auto maximum_width =
          static_cast<std::uint64_t>(
              std::numeric_limits<std::int64_t>::max()) + 1U;
      if (width == 0U || flattened_width > maximum_width / width) {
        concrete = false;
      } else {
        flattened_width *= width;
      }
    }
    if (concrete) {
      type.packed_range = PackedRange{
          static_cast<std::int64_t>(flattened_width - 1U),
          0,
          true};
    } else {
      type.packed_range.reset();
    }
  }
  bool layout_changed = false;
  for (auto& member : type.packed_members) {
    if (member.packed_range_expression) {
      const auto left = evaluate(
          member.packed_range_expression->left, values);
      const auto right = evaluate(
          member.packed_range_expression->right, values);
      if (left && right) {
        member.packed_range = PackedRange{
            *left, *right, *left >= *right};
        member.packed_range_expression.reset();
        layout_changed = true;
      }
    }
    for (auto& nested : member.nested_types) {
      nested = specialize_type(
          std::move(nested), values, types, replacing);
    }
    // A member typed by a type parameter (`T a;`) takes the bound type.
    if (member.nested_types.empty() && !member.packed_range
        && !member.packed_range_expression
        && !replacing.contains(member.spelling)) {
      if (const auto replacement = types.find(member.spelling);
          replacement != types.end()) {
        replacing.insert(member.spelling);
        auto bound = specialize_type(
            replacement->second, values, types, replacing);
        replacing.erase(member.spelling);
        member.domain = bound.domain;
        member.is_signed = bound.is_signed;
        member.nested_types.push_back(std::move(bound));
        layout_changed = true;
      }
    }
  }
  // Re-lay out a packed structure whose member widths changed.
  if (layout_changed && type.packed_aggregate == PackedAggregateKind::Struct
      && type.systemverilog_packed_dimensions.empty()) {
    std::uint64_t total{};
    bool concrete = true;
    for (const auto& member : type.packed_members) {
      const auto width = member.width();
      if (!width || *width == 0U) {
        concrete = false;
        break;
      }
      total += *width;
    }
    if (concrete) {
      auto offset = total;
      for (auto& member : type.packed_members) {
        offset -= *member.width();
        member.lsb_offset = offset;
      }
      type.packed_range = PackedRange{
          static_cast<std::int64_t>(total - 1U), 0, true};
    }
  }
  if (type.systemverilog_container) {
    // Unpacked bounds (`T a[SIZE-1:0]`) take the specialization's values
    // (IEEE 1800-2017 8.25, 7.4).
    auto& container = *type.systemverilog_container;
    for (std::size_t index = 0; index < container.static_range_expressions.size();
         ++index) {
      auto& dimension = container.static_range_expressions[index];
      const auto left = evaluate(dimension.left, values);
      const auto right = evaluate(dimension.right, values);
      if (!left || !right) {
        continue;
      }
      dimension.left = Expression{ExpressionKind::IntegerLiteral,
          std::to_string(*left), {}, dimension.left.span};
      dimension.right = Expression{ExpressionKind::IntegerLiteral,
          std::to_string(*right), {}, dimension.right.span};
      if (index == 0U && container.static_range) {
        container.static_range = PackedRange{*left, *right, *left >= *right};
      }
    }
    if (container.queue_maximum) {
      if (const auto maximum = evaluate(*container.queue_maximum, values)) {
        container.queue_maximum = Expression{ExpressionKind::IntegerLiteral,
            std::to_string(*maximum), {}, container.queue_maximum->span};
      }
    }
    // The element type is the declarator's own type (`t_vector m[N]`),
    // not a nested use of it, so it takes the same replacement.
    for (const auto& name : substituted) {
      replacing.erase(name);
    }
    for (auto& element : container.element_types) {
      element = specialize_type(
          std::move(element), values, types, replacing);
    }
    for (const auto& name : substituted) {
      replacing.insert(name);
    }
  }
  for (auto& actual : type.systemverilog_class_parameter_actuals) {
    if (actual.type_actual) {
      // Copies of a Type share their type actuals; rebind a copy rather
      // than moving from the shared value.
      actual.type_actual = std::make_shared<Type>(
          specialize_type(
              *actual.type_actual, values, types, replacing));
    } else if (const auto value = evaluate(actual.value, values)) {
      actual.value = Expression{
          ExpressionKind::IntegerLiteral,
          std::to_string(*value),
          {},
          actual.value.span};
    }
  }
  for (const auto& name : substituted) {
    replacing.erase(name);
  }
  return type;
}

[[nodiscard]] std::optional<std::size_t> storage_width(const Type& type) {
  if (!type.systemverilog_class_declaration.empty()
      || type.domain == ValueDomain::String
      || type.systemverilog_container
      || type.packed_aggregate
          == PackedAggregateKind::UnpackedStruct
      || type.packed_aggregate
          == PackedAggregateKind::UnpackedUnion) {
    return 32U;
  }
  if (!type.packed_members.empty()) {
    std::size_t total = 0;
    for (const auto& member : type.packed_members) {
      std::optional<std::uint64_t> width;
      if (!member.nested_types.empty()) {
        width = member.nested_types.front().width();
      } else if (member.packed_range) {
        width = member.packed_range->width();
      } else if (
          member.domain == ValueDomain::Bit2
          || member.domain == ValueDomain::Logic4
          || member.domain == ValueDomain::Logic9
          || member.domain == ValueDomain::Boolean) {
        width = 1U;
      } else if (member.domain == ValueDomain::Integer) {
        width = 32U;
      }
      if (!width
          || *width > std::numeric_limits<std::size_t>::max() - total) {
        return std::nullopt;
      }
      total += static_cast<std::size_t>(*width);
    }
    return total;
  }
  const auto width = type.width();
  if (!width || *width > std::numeric_limits<std::size_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(*width);
}

void collect_declarations(
    const SystemVerilogClassDeclaration& declaration,
    std::map<std::string, const SystemVerilogClassDeclaration*>& index,
    std::map<std::string, const SystemVerilogClassDeclaration*>* enclosing
        = nullptr) {
  index.emplace(declaration.canonical_identity, &declaration);
  for (const auto& nested : declaration.nested_classes) {
    if (enclosing != nullptr) {
      enclosing->emplace(nested.canonical_identity, &declaration);
    }
    collect_declarations(nested, index, enclosing);
  }
}

}  // namespace

// A type selected from a class specialization (`C#(8)::t`): its type and
// value parameters take the selection's actuals, then the formals'
// defaults, in declaration order (IEEE 1800-2017 8.25).
namespace class_resolution_detail {
Type specialize_selected_class_type(Type type,
    const std::vector<std::pair<std::string, const Expression*>>& values,
    const std::map<std::string, Type>& types);
}  // namespace class_resolution_detail

Type class_resolution_detail::specialize_selected_class_type(Type type,
    const std::vector<std::pair<std::string, const Expression*>>& values,
    const std::map<std::string, Type>& types) {
  ValueEnvironment environment;
  // An actual that is not a frontend constant (`C#(W)::t` with a module
  // parameter `W`) stays an expression; it replaces the formal in the
  // selected type's ranges and is evaluated where the type is used.
  std::map<std::string, const Expression*> symbolic;
  for (const auto& [name, expression] : values) {
    if (expression == nullptr) continue;
    if (const auto value = evaluate(*expression, environment)) {
      environment.insert_or_assign(name, *value);
    } else {
      symbolic.insert_or_assign(name, expression);
    }
  }
  type = specialize_type(std::move(type), environment, types);
  if (symbolic.empty()) return type;
  // A symbolic local parameter (`localparam w = $clog2(c.n)`) is itself
  // written in the formals; its replacement is substituted in turn, except
  // that a parameter is not substituted inside its own replacement.
  std::vector<std::string> substituting;
  const auto substitute_expression = [&](const auto& self,
                                         Expression& expression) -> void {
    if (expression.kind == ExpressionKind::Identifier) {
      if (const auto found = symbolic.find(expression.text);
          found != symbolic.end()) {
        const auto span = expression.span;
        expression = *found->second;
        expression.span = span;
        if (std::ranges::find(substituting, found->first)
            == substituting.end()) {
          substituting.push_back(found->first);
          self(self, expression);
          substituting.pop_back();
        }
        return;
      }
      // A member of a structure parameter (`Cfg.n`) through a named actual.
      if (const auto dot = expression.text.find('.');
          dot != std::string::npos) {
        if (const auto found = symbolic.find(expression.text.substr(0, dot));
            found != symbolic.end()
            && found->second->kind == ExpressionKind::Identifier) {
          expression.text = found->second->text + expression.text.substr(dot);
          return;
        }
      }
    }
    for (auto& operand : expression.operands) self(self, operand);
  };
  const auto substitute_type = [&](const auto& self, Type& selected) -> void {
    if (selected.packed_range_expression) {
      substitute_expression(substitute_expression,
          selected.packed_range_expression->left);
      substitute_expression(substitute_expression,
          selected.packed_range_expression->right);
    }
    for (auto& dimension : selected.systemverilog_packed_dimensions) {
      substitute_expression(substitute_expression, dimension.left);
      substitute_expression(substitute_expression, dimension.right);
    }
    for (auto& dimension : selected.systemverilog_named_type_dimensions) {
      substitute_expression(substitute_expression, dimension.left);
      substitute_expression(substitute_expression, dimension.right);
    }
    for (auto& member : selected.packed_members) {
      if (member.packed_range_expression) {
        substitute_expression(substitute_expression,
            member.packed_range_expression->left);
        substitute_expression(substitute_expression,
            member.packed_range_expression->right);
      }
      for (auto& nested : member.nested_types) self(self, nested);
    }
    if (selected.systemverilog_container) {
      for (auto& element : selected.systemverilog_container->element_types) {
        self(self, element);
      }
    }
  };
  substitute_type(substitute_type, type);
  return type;
}


bool SystemVerilogClassSpecializationResult::ok() const {
  return !has_errors(diagnostics);
}

SystemVerilogClassSpecializationResult
specialize_systemverilog_classes(const ParsedDesign& design) {
  SystemVerilogClassSpecializationResult result;
  std::map<std::string, const SystemVerilogClassDeclaration*> declarations;
  std::map<std::string, const SystemVerilogClassDeclaration*> enclosing;
  for (const auto& unit : design.units) {
    for (const auto& declaration : unit.systemverilog_classes) {
      collect_declarations(declaration, declarations, &enclosing);
    }
  }
  for (const auto& declaration : design.systemverilog_classes) {
    collect_declarations(declaration, declarations, &enclosing);
  }
  // A nested class uses the parameters of its enclosing classes (IEEE
  // 1800-2017 8.23), so its specializations bind those formals first,
  // outermost first; positional actuals bind its own formals.
  std::deque<SystemVerilogClassDeclaration> nested_with_parameters;
  std::map<std::string, std::size_t> inherited_parameters;
  for (auto& [identity, declaration] : declarations) {
    std::vector<ParameterDeclaration> inherited;
    for (auto owner = enclosing.find(identity); owner != enclosing.end();
         owner = enclosing.find(owner->second->canonical_identity)) {
      inherited.insert(inherited.begin(), owner->second->parameters.begin(),
          owner->second->parameters.end());
    }
    if (inherited.empty()) continue;
    auto& effective = nested_with_parameters.emplace_back(*declaration);
    inherited_parameters.emplace(identity, inherited.size());
    effective.parameters.insert(effective.parameters.begin(),
        inherited.begin(), inherited.end());
    declaration = &effective;
  }
  std::map<std::string, Type> package_aliases;
  std::set<std::string> ambiguous_aliases;
  for (const auto& unit : design.units) {
    for (const auto& alias : unit.type_aliases) {
      const auto retain = [&](const std::string& name) {
        if (ambiguous_aliases.contains(name)) {
          return;
        }
        if (!package_aliases.emplace(name, alias.type).second) {
          package_aliases.erase(name);
          ambiguous_aliases.insert(name);
        }
      };
      retain(alias.name);
      retain(unit.name + "::" + alias.name);
    }
  }
  std::map<std::string, Type> class_aliases;
  std::set<std::string> ambiguous_class_aliases;
  for (const auto& [identity, declaration] : declarations) {
    for (const auto& alias : declaration->type_aliases) {
      class_aliases.emplace(identity + "::" + alias.name, alias.type);
      const auto short_name =
          declaration->name + "::" + alias.name;
      if (ambiguous_class_aliases.contains(short_name)) {
        continue;
      }
      if (!class_aliases.emplace(short_name, alias.type).second) {
        class_aliases.erase(short_name);
        ambiguous_class_aliases.insert(short_name);
      }
    }
  }
  ValueEnvironment package_values;
  std::set<std::string> ambiguous_package_values;
  for (const auto& unit : design.units) {
    ValueEnvironment unit_values;
    for (const auto& parameter : unit.parameters) {
      if (parameter.kind == ParameterKind::Type
          || parameter.type.domain == ValueDomain::String) {
        continue;
      }
      const auto value = evaluate(parameter.default_value, unit_values);
      if (!value) {
        continue;
      }
      unit_values.insert_or_assign(parameter.name, *value);
      package_values.insert_or_assign(
          unit.name + "::" + parameter.name, *value);
      if (ambiguous_package_values.contains(parameter.name)) {
        continue;
      }
      if (!package_values.emplace(parameter.name, *value).second) {
        package_values.erase(parameter.name);
        ambiguous_package_values.insert(parameter.name);
      }
    }
  }

  const auto source_profile = [](const SystemVerilogClassMethod& method) {
    std::string profile = method.name + ':'
        + std::to_string(static_cast<unsigned>(method.kind)) + '(';
    for (const auto& argument : method.arguments) {
      profile += std::to_string(static_cast<unsigned>(argument.direction));
      profile += ':' + type_identity(argument.type) + ';';
    }
    profile += ')';
    return profile;
  };
  struct SlotTable {
    std::map<std::string, std::uint32_t> profiles;
    std::map<std::string, std::uint32_t> methods;
  };
  // The virtual-method slots of a specialization: those of the
  // specialization it extends, and one more for each virtual method its
  // declaration adds (IEEE 1800-2023 8.20). The slots follow the base the
  // specialization extends (8.25): a class that extends a type parameter
  // (`class P #(type IF) extends IF`) inherits the actual's methods, so its
  // own take the slots after them.
  std::map<std::string, SlotTable> specialization_slot_tables;
  const auto extend_slots = [&](SlotTable& table,
                                const SystemVerilogClassDeclaration& declaration) {
    std::uint32_t next_slot{};
    for (const auto& [profile, slot] : table.profiles) {
      (void)profile;
      if (slot == std::numeric_limits<std::uint32_t>::max()) {
        next_slot = slot;
        break;
      }
      next_slot = std::max(next_slot, static_cast<std::uint32_t>(slot + 1U));
    }
    for (const auto& method : declaration.methods) {
      if (method.kind == SystemVerilogClassMethodKind::Constructor) continue;
      const auto profile = source_profile(method);
      const auto inherited = table.profiles.find(profile);
      if (inherited != table.profiles.end()) {
        table.methods[method.canonical_identity] = inherited->second;
      } else if (method.is_virtual || method.is_pure) {
        if (next_slot == std::numeric_limits<std::uint32_t>::max()) {
          diagnose(
              result,
              "FSIM-SV-CLASS-SPEC-011",
              "class virtual-method slot domain is exhausted",
              method.span);
          continue;
        }
        table.profiles.emplace(profile, next_slot);
        table.methods.emplace(method.canonical_identity, next_slot);
        ++next_slot;
      }
    }
  };

  using Actual = SystemVerilogClassTypeActual;
  struct PendingSpecialization {
    const SystemVerilogClassDeclaration* declaration{};
    std::vector<Actual> actuals;
    SourceSpan span;
  };
  std::vector<PendingSpecialization> pending_specializations;
  std::map<std::string, std::size_t> materialized;
  std::set<std::string> active;
  // The typedefs of each materialized specialization, specialized by its
  // parameters: `T::name` through a type parameter bound to a class
  // specialization names that specialization's typedef (IEEE 1800-2023
  // 8.25.1).
  std::map<std::string, std::map<std::string, Type>> specialization_aliases;
  std::function<std::optional<std::string>(
      const SystemVerilogClassDeclaration&,
      const std::vector<Actual>&,
      const SourceSpan&)> specialize;
  specialize = [&](const SystemVerilogClassDeclaration& declaration,
                   const std::vector<Actual>& actuals,
                   const SourceSpan& reference_span)
      -> std::optional<std::string> {
    ValueEnvironment values = package_values;
    // A class declared in a package sees that package's parameters by
    // their simple names (IEEE 1800-2017 26.3).
    if (const auto owner_end = declaration.canonical_identity.rfind("::");
        owner_end != std::string::npos) {
      const auto owner = std::string_view { declaration.canonical_identity }
          .substr(0, owner_end);
      const auto package_start = owner.rfind("::");
      const auto package = package_start == std::string_view::npos
          ? owner : owner.substr(package_start + 2U);
      const auto prefix = std::string { package } + "::";
      for (const auto& [name, value] : package_values) {
        if (name.starts_with(prefix)
            && name.find("::", prefix.size()) == std::string::npos) {
          values.insert_or_assign(name.substr(prefix.size()), value);
        }
      }
    }
    std::set<std::string> bound_values;
    StringEnvironment string_values;
    TypeEnvironment types;
    std::vector<std::pair<std::string, std::string>> display_values;
    std::vector<std::pair<std::string, std::string>> identity_values;
    std::vector<bool> assigned(declaration.parameters.size(), false);
    bool saw_named = false;
    // An assignment-pattern value the semantic specialization binds.
    bool deferred_value = false;
    bool saw_positional = false;
    const auto inherited_entry =
        inherited_parameters.find(declaration.canonical_identity);
    const std::size_t inherited = inherited_entry == inherited_parameters.end()
        ? 0U
        : inherited_entry->second;
    for (std::size_t actual_index = 0;
         actual_index < actuals.size(); ++actual_index) {
      const auto& actual = actuals[actual_index];
      std::size_t formal_index = inherited + actual_index;
      if (actual.name) {
        // An enclosing class's formal, bound by name, is not one of this
        // class's own named actuals.
        const auto own = std::find_if(
            declaration.parameters.begin()
                + static_cast<std::ptrdiff_t>(inherited),
            declaration.parameters.end(),
            [&](const ParameterDeclaration& formal) {
              return formal.name == *actual.name;
            });
        saw_named = saw_named || own != declaration.parameters.end();
        const auto found = own != declaration.parameters.end()
            ? own
            : std::ranges::find(
                declaration.parameters,
                *actual.name,
                &ParameterDeclaration::name);
        if (found == declaration.parameters.end()) {
          diagnose(
              result,
              "FSIM-SV-CLASS-SPEC-001",
              "class '" + declaration.canonical_identity
                  + "' has no parameter named '" + *actual.name + "'",
              actual.span);
          continue;
        }
        formal_index = static_cast<std::size_t>(
            std::distance(declaration.parameters.begin(), found));
      } else {
        saw_positional = true;
      }
      if (formal_index >= declaration.parameters.size()) {
        diagnose(
            result,
            "FSIM-SV-CLASS-SPEC-001",
            "too many class parameter actuals for '"
                + declaration.canonical_identity + "'",
            actual.span);
        continue;
      }
      if (assigned[formal_index]) {
        diagnose(
            result,
            "FSIM-SV-CLASS-SPEC-002",
            "duplicate class parameter actual '"
                + declaration.parameters[formal_index].name + "'",
            actual.span);
        continue;
      }
      assigned[formal_index] = true;
      const auto& formal = declaration.parameters[formal_index];
      if (formal.kind == ParameterKind::Type) {
        std::optional<Type> actual_type;
        if (actual.type_actual) {
          actual_type = *actual.type_actual;
        } else if (
            actual.value.kind == ExpressionKind::Identifier
            && actual.value.operands.empty()) {
          Type inferred;
          set_systemverilog_type_name(inferred, actual.value.text);
          inferred.named_type = actual.value.text;
          inferred.named_type_span = actual.value.span;
          if (const auto alias =
                  package_aliases.find(actual.value.text);
              alias != package_aliases.end()) {
            inferred = alias->second;
          }
          const SystemVerilogClassDeclaration* selected = nullptr;
          for (const auto& [identity, candidate] : declarations) {
            const bool matches =
                candidate->name == actual.value.text
                || identity == actual.value.text
                || (identity.size() > actual.value.text.size()
                    && identity.ends_with("::" + actual.value.text));
            if (!matches) {
              continue;
            }
            if (selected != nullptr && selected != candidate) {
              selected = nullptr;
              break;
            }
            selected = candidate;
          }
          if (selected != nullptr) {
            inferred.systemverilog_class_name = selected->name;
            inferred.systemverilog_class_declaration =
                selected->canonical_identity;
          }
          actual_type = std::move(inferred);
        }
        if (!actual_type) {
          diagnose(
              result,
              "FSIM-SV-CLASS-SPEC-003",
              "type parameter '" + formal.name
                  + "' requires a data-type actual",
              actual.span);
        } else {
          if (const auto replacement =
                  types.find(actual_type->named_type);
              replacement != types.end()) {
            actual_type = replacement->second;
          }
          types.emplace(formal.name, std::move(*actual_type));
        }
      } else {
        const bool string_parameter =
            formal.type.domain == ValueDomain::String;
        const bool real_parameter =
            real_formal(formal, types, package_aliases);
        const auto value = string_parameter || real_parameter
            ? std::optional<std::int64_t>{}
            : evaluate(actual.value, values);
        const auto string_value = string_parameter
            ? evaluate_string(actual.value, string_values)
            : std::optional<std::string>{};
        if (!value && !string_value
            && (actual.value.kind == ExpressionKind::Aggregate
                || real_parameter)) {
          // An assignment pattern takes its layout from the formal's type:
          // the semantic class specialization evaluates it (IEEE 1800-2023
          // 8.25, 10.9).
          deferred_value = true;
        } else if (!value && !string_value) {
          diagnose(
              result,
              "FSIM-SV-CLASS-SPEC-004",
              "value actual for class parameter '" + formal.name
                  + "' is not locally constant",
              actual.span);
        } else if (string_value) {
          string_values.emplace(formal.name, *string_value);
        } else {
          values.insert_or_assign(formal.name, *value);
          bound_values.insert(formal.name);
        }
      }
    }
    if (saw_named && saw_positional) {
      diagnose(
          result,
          "FSIM-SV-CLASS-SPEC-005",
          "named and positional class parameter actuals cannot be mixed",
          reference_span);
    }
    bool symbolic_type_actual = false;
    for (std::size_t index = 0;
         index < declaration.parameters.size(); ++index) {
      const auto& formal = declaration.parameters[index];
      if (formal.kind == ParameterKind::Type) {
        if (!types.contains(formal.name)) {
          if (formal.default_type) {
            types.emplace(formal.name, *formal.default_type);
          } else {
            diagnose(
                result,
                "FSIM-SV-CLASS-SPEC-006",
                "type parameter '" + formal.name + "' has no actual or default",
                formal.span);
            continue;
          }
        }
        auto normalized =
            specialize_type(types.at(formal.name), values, types);
        types.insert_or_assign(formal.name, normalized);
        if (normalized.domain == ValueDomain::Unknown
            && !normalized.packed_range
            && normalized.packed_members.empty()
            && !normalized.systemverilog_container
            && normalized.systemverilog_class_declaration.empty()
            && std::ranges::any_of(
                declaration.parameters,
                [&](const ParameterDeclaration& candidate) {
                  return candidate.kind == ParameterKind::Type
                      && candidate.name == normalized.named_type;
                })) {
          symbolic_type_actual = true;
        }
        const auto identity = type_identity(types.at(formal.name));
        display_values.emplace_back(formal.name, identity);
        identity_values.emplace_back(formal.name, identity);
      } else {
        const bool string_parameter =
            formal.type.domain == ValueDomain::String;
        if (!bound_values.contains(formal.name)
            && !string_values.contains(formal.name)) {
          const bool real_parameter =
              real_formal(formal, types, package_aliases);
          const auto value = string_parameter || real_parameter
              ? std::optional<std::int64_t>{}
              : evaluate(formal.default_value, values);
          const auto string_value = string_parameter
              ? evaluate_string(
                    formal.default_value, string_values)
              : std::optional<std::string>{};
          if (!value && !string_value
              && (formal.default_value.kind == ExpressionKind::Aggregate
                  || real_parameter)) {
            // An assignment pattern or a real value is folded by the
            // semantic class specialization (IEEE 1800-2023 8.25, 6.20.2).
            deferred_value = true;
            continue;
          }
          if (!value && !string_value) {
            diagnose(
                result,
                "FSIM-SV-CLASS-SPEC-007",
                "default for class parameter '" + formal.name
                    + "' is not locally constant",
                formal.span);
            continue;
          } else if (string_value) {
            string_values.emplace(formal.name, *string_value);
          } else {
            values.insert_or_assign(formal.name, *value);
            bound_values.insert(formal.name);
          }
        }
        const auto string_value =
            string_values.find(formal.name);
        const auto spelling =
            string_value == string_values.end()
                ? std::to_string(values.at(formal.name))
                : string_value->second;
        display_values.emplace_back(formal.name, spelling);
        identity_values.emplace_back(
            formal.name,
            type_identity(formal.type) + "="
                + (string_value == string_values.end()
                       ? spelling
                       : "s" + std::to_string(spelling.size())
                             + ":" + spelling));
      }
    }
    if (symbolic_type_actual || deferred_value) {
      return std::nullopt;
    }

    std::ostringstream identity;
    identity << declaration.canonical_identity << '<';
    for (const auto& [name, value] : identity_values) {
      identity << name << '=' << value << ';';
    }
    identity << '>';
    const auto specialization_identity = identity.str();
    if (materialized.contains(specialization_identity)) {
      return specialization_identity;
    }
    if (!active.insert(specialization_identity).second) {
      diagnose(
          result,
          "FSIM-SV-CLASS-SPEC-008",
          "recursive class specialization '" + specialization_identity + "'",
          reference_span);
      return std::nullopt;
    }

    SystemVerilogClassSpecialization retained;
    retained.declaration_identity = declaration.canonical_identity;
    retained.specialization_identity = specialization_identity;
    retained.parameter_values = std::move(display_values);
    retained.parameter_identity_values = std::move(identity_values);
    const auto source = std::string{physical_source(declaration.span)};
    if (!source.empty()) {
      retained.source_dependencies.push_back(source);
    }

    const auto specialize_relation =
        [&](const SystemVerilogClassBase& relation)
            -> std::optional<std::string> {
      const SystemVerilogClassDeclaration* related_declaration = nullptr;
      if (!relation.declaration_identity.empty()) {
        if (const auto related = declarations.find(
                relation.declaration_identity);
            related != declarations.end()) {
          related_declaration = related->second;
        }
      } else if (const auto dependent = types.find(relation.name);
                 dependent != types.end()
                 && !dependent->second.systemverilog_class_declaration
                         .empty()) {
        if (const auto related = declarations.find(
                dependent->second.systemverilog_class_declaration);
            related != declarations.end()) {
          related_declaration = related->second;
        }
      } else {
        for (const auto& [candidate_identity, candidate] : declarations) {
          (void)candidate_identity;
          if (candidate->name != relation.name) continue;
          if (related_declaration != nullptr
              && related_declaration != candidate) {
            related_declaration = nullptr;
            break;
          }
          related_declaration = candidate;
        }
      }
      if (related_declaration == nullptr) {
        return std::nullopt;
      }
      std::vector<Actual> related_actuals;
      for (const auto& actual : relation.parameter_actuals) {
        Actual converted;
        if (!actual.name.empty()) converted.name = actual.name;
        converted.value = actual.value;
        if (!actual.type_actual
            && actual.value.kind == ExpressionKind::Identifier
            && actual.value.operands.empty()
            && types.contains(actual.value.text)) {
          converted.type_actual = std::make_shared<Type>(
              types.at(actual.value.text));
        } else if (const auto value = evaluate(actual.value, values)) {
          converted.value = Expression{
              ExpressionKind::IntegerLiteral,
              std::to_string(*value),
              {},
              actual.value.span};
        } else if (const auto string_value =
                       evaluate_string(actual.value, string_values)) {
          // A string parameter of this class forwarded to its base
          // (`extends S #(P)`) binds the value this specialization gives
          // it (IEEE 1800-2023 8.25, 6.20.2).
          converted.value = Expression{ExpressionKind::StringLiteral,
              *string_value, {}, actual.value.span, {}, {}, {},
              *string_value};
        }
        if (actual.type_actual) {
          auto actual_type = *actual.type_actual;
          if (const auto replacement = types.find(
                  actual_type.named_type);
              replacement != types.end()) {
            actual_type = replacement->second;
          }
          converted.type_actual = std::make_shared<Type>(
              specialize_type(
                  std::move(actual_type), values, types));
        }
        converted.span = actual.span;
        related_actuals.push_back(std::move(converted));
      }
      return specialize(
          *related_declaration, related_actuals, relation.span);
    };

    if (declaration.base) {
      if (const auto base_identity = specialize_relation(
              *declaration.base)) {
          retained.base_specialization_identity = *base_identity;
          const auto existing = materialized.find(*base_identity);
          if (existing != materialized.end()) {
            const auto& base_specialization =
                result.specializations[existing->second];
            retained.instance_bit_width =
                base_specialization.instance_bit_width;
            for (const auto& property : base_specialization.properties) {
              if (!property.is_static) {
                retained.properties.push_back(property);
              }
            }
            retained.source_dependencies.insert(
                retained.source_dependencies.end(),
                base_specialization.source_dependencies.begin(),
                base_specialization.source_dependencies.end());
          }
      }
    }
    const auto retain_interface_relation =
        [&](const SystemVerilogClassBase& relation) {
          if (const auto interface_identity =
                  specialize_relation(relation)) {
            retained.interface_specialization_identities.push_back(
                *interface_identity);
          }
        };
    for (const auto& relation : declaration.extended_interfaces) {
      retain_interface_relation(relation);
    }
    for (const auto& relation : declaration.implemented_interfaces) {
      retain_interface_relation(relation);
    }
    std::map<std::string, std::string> inherited_interfaces;
    std::set<std::string> visited_interface_specializations;
    std::function<void(const std::string&)> collect_interface_specialization;
    collect_interface_specialization = [&](const std::string& related_identity) {
      if (!visited_interface_specializations.insert(
              related_identity).second) {
        return;
      }
      const auto related_index = materialized.find(related_identity);
      if (related_index == materialized.end()) return;
      const auto& related = result.specializations[related_index->second];
      if (const auto [existing, inserted] = inherited_interfaces.emplace(
              related.declaration_identity,
              related.specialization_identity);
          !inserted && existing->second != related.specialization_identity) {
        diagnose(
            result,
            "FSIM-SV-CLASS-SPEC-012",
            "class '" + specialization_identity
                + "' inherits distinct specializations of interface class '"
                + related.declaration_identity + "'",
            reference_span);
      }
      if (!related.base_specialization_identity.empty()) {
        collect_interface_specialization(
            related.base_specialization_identity);
      }
      for (const auto& interface_identity :
           related.interface_specialization_identities) {
        collect_interface_specialization(interface_identity);
      }
    };
    if (declaration.is_interface
        && !retained.base_specialization_identity.empty()) {
      collect_interface_specialization(
          retained.base_specialization_identity);
    }
    for (const auto& interface_identity :
         retained.interface_specialization_identities) {
      collect_interface_specialization(interface_identity);
    }

    // Class-body local parameters size the class's types
    // (`localparam int W = 4; logic [W-1:0] x;`, IEEE 1800-2017 8.25).
    for (const auto& property : declaration.properties) {
      if (!property.is_parameter || !property.declaration.initializer
          || values.contains(property.declaration.name)) {
        continue;
      }
      if (const auto value = evaluate(
              *property.declaration.initializer, values)) {
        values.insert_or_assign(property.declaration.name, *value);
      }
    }
    std::map<std::string, Type> aliases;
    std::map<std::string, Type> scoped_aliases;
    for (const auto& alias : declaration.type_aliases) {
      aliases.emplace(
          alias.name,
          specialize_type(alias.type, values, types));
    }
    // A typedef of a non-parameterized base class is inherited
    // (IEEE 1800-2017 8.13); the class's own typedefs hide it.
    {
      std::set<const SystemVerilogClassDeclaration*> visited_bases;
      for (auto base = declaration.base; base;) {
        if (base->declaration_identity.empty()) break;
        const auto found = declarations.find(base->declaration_identity);
        if (found == declarations.end()
            || !visited_bases.insert(found->second).second
            || !found->second->parameters.empty()) {
          break;
        }
        for (const auto& alias : found->second->type_aliases) {
          aliases.emplace(alias.name, alias.type);
        }
        base = found->second->base;
      }
    }
    // A typedef that renames another typedef of the class (`typedef T t;
    // typedef t tt;`) denotes what that one denotes in this specialization
    // (IEEE 1800-2023 6.18, 8.25.1), so `X::tt` selected through a type
    // parameter is the type X's class binds T to.
    for (auto& [alias_name, alias_type] : aliases) {
      std::set<std::string> expanded{alias_name};
      while (!alias_type.named_type.empty()
             && !alias_type.systemverilog_container
             && !alias_type.packed_range
             && !alias_type.packed_range_expression
             && alias_type.systemverilog_packed_dimensions.empty()
             && alias_type.systemverilog_named_type_dimensions.empty()
             && expanded.insert(alias_type.named_type).second) {
        const auto renamed = aliases.find(alias_type.named_type);
        if (renamed == aliases.end()) {
          break;
        }
        alias_type = renamed->second;
      }
    }
    specialization_aliases.insert_or_assign(specialization_identity, aliases);
    // `T::name` through a class-valued type parameter names a typedef of
    // the actual class (IEEE 1800-2017 8.25.1).
    const auto scoped_type_parameter_alias =
        [&](const std::string& name) -> const Type* {
      const auto separator = name.find("::");
      if (separator == std::string::npos) return nullptr;
      const auto bound = types.find(name.substr(0, separator));
      if (bound == types.end()
          || bound->second.systemverilog_class_declaration.empty()) {
        return nullptr;
      }
      // The bound class's specialization (its defaults when the actual
      // names the class alone) holds the typedef with that
      // specialization's parameters substituted.
      if (const auto bound_declaration = declarations.find(
              bound->second.systemverilog_class_declaration);
          bound_declaration != declarations.end()
          && !bound_declaration->second->parameters.empty()) {
        if (const auto bound_identity = specialize(
                *bound_declaration->second,
                bound->second.systemverilog_class_parameter_actuals,
                reference_span)) {
          if (const auto specialized =
                  specialization_aliases.find(*bound_identity);
              specialized != specialization_aliases.end()) {
            const auto alias = specialized->second.find(
                name.substr(separator + 2U));
            if (alias != specialized->second.end()) {
              return &alias->second;
            }
          }
        }
      }
      const auto alias = class_aliases.find(
          bound->second.systemverilog_class_declaration
          + name.substr(separator));
      return alias == class_aliases.end() ? nullptr : &alias->second;
    };
    std::function<Type(Type, std::set<std::string>)>
        expand_type_aliases;
    expand_type_aliases =
        [&](Type type, std::set<std::string> expanded) -> Type {
      type = specialize_type(std::move(type), values, types);
      while (!type.named_type.empty()
             && expanded.insert(type.named_type).second) {
        const Type* replacement = nullptr;
        if (const auto scoped_alias =
                scoped_aliases.find(type.named_type);
            scoped_alias != scoped_aliases.end()) {
          replacement = &scoped_alias->second;
        } else if (const auto local_alias = aliases.find(type.named_type);
                   local_alias != aliases.end()) {
          replacement = &local_alias->second;
        } else if (const auto package_alias =
                       package_aliases.find(type.named_type);
                   package_alias != package_aliases.end()) {
          replacement = &package_alias->second;
        } else if (const auto scoped = scoped_type_parameter_alias(
                       type.named_type)) {
          replacement = scoped;
        } else if (const auto class_alias =
                       class_aliases.find(type.named_type);
                   class_alias != class_aliases.end()) {
          replacement = &class_alias->second;
        }
        if (replacement == nullptr) {
          break;
        }
        const auto outer_container = type.systemverilog_container;
        type = specialize_type(*replacement, values, types);
        if (outer_container) {
          type.systemverilog_container = outer_container;
        }
      }
      for (auto& member : type.packed_members) {
        for (auto& nested : member.nested_types) {
          nested = expand_type_aliases(
              std::move(nested), expanded);
        }
      }
      if (type.systemverilog_container) {
        for (auto& element :
             type.systemverilog_container->element_types) {
          element = expand_type_aliases(
              std::move(element), expanded);
        }
      }
      for (auto& actual :
           type.systemverilog_class_parameter_actuals) {
        if (actual.type_actual) {
          actual.type_actual = std::make_shared<Type>(
              expand_type_aliases(
                  *actual.type_actual, expanded));
        }
      }
      return type;
    };
    const auto queue_type_specializations =
        [&](const auto& self,
            const Type& type,
            const SourceSpan& span) -> void {
      const auto concrete_actual = [](const Actual& actual) {
        if (actual.type_actual) {
          const auto& actual_type = *actual.type_actual;
          return actual_type.domain != ValueDomain::Unknown
              || actual_type.packed_range
              || !actual_type.packed_members.empty()
              || actual_type.systemverilog_container
              || !actual_type.systemverilog_class_declaration.empty();
        }
        return actual.value.kind == ExpressionKind::IntegerLiteral
            || actual.value.kind == ExpressionKind::StringLiteral;
      };
      if (!type.systemverilog_class_declaration.empty()
          && !type.systemverilog_class_parameter_actuals.empty()
          && (std::ranges::all_of(
                  type.systemverilog_class_parameter_actuals,
                  concrete_actual)
              || std::ranges::any_of(
                  type.systemverilog_class_parameter_actuals,
                  [](const Actual& actual) {
                    return !actual.type_actual
                        && (actual.value.kind
                                == ExpressionKind::IntegerLiteral
                            || actual.value.kind
                                == ExpressionKind::StringLiteral);
                  }))) {
        if (const auto found = declarations.find(
                type.systemverilog_class_declaration);
            found != declarations.end()) {
          pending_specializations.push_back(PendingSpecialization{
              found->second,
              type.systemverilog_class_parameter_actuals,
              span});
        }
      }
      for (const auto& actual :
           type.systemverilog_class_parameter_actuals) {
        if (actual.type_actual) {
          self(self, *actual.type_actual, actual.span);
        }
      }
      if (type.systemverilog_container) {
        for (const auto& element :
             type.systemverilog_container->element_types) {
          self(self, element, span);
        }
      }
      for (const auto& member : type.packed_members) {
        for (const auto& nested : member.nested_types) {
          self(self, nested, span);
        }
      }
    };
    for (const auto& property : declaration.properties) {
      auto type = expand_type_aliases(
          property.declaration.type, {});
      queue_type_specializations(
          queue_type_specializations, type, property.span);
      const auto width = storage_width(type);
      if (!width) {
        diagnose(
            result,
            "FSIM-SV-CLASS-SPEC-009",
            "class property '" + property.declaration.name
                + "' has no finite specialized layout for type '"
                + type_identity(type) + "' in specialization '"
                + specialization_identity + "'",
            property.span);
        continue;
      }
      SystemVerilogClassPropertyLayout layout;
      layout.name = property.declaration.name;
      layout.owner_identity = declaration.canonical_identity;
      layout.type = std::move(type);
      layout.bit_width = *width;
      layout.is_static = property.is_static;
      layout.is_rand = property.is_rand;
      layout.is_randc = property.is_randc;
      layout.is_const = property.is_const;
      layout.initializer = property.declaration.initializer;
      if (layout.initializer) {
        if (const auto value = evaluate(*layout.initializer, values)) {
          layout.initializer = Expression{
              ExpressionKind::IntegerLiteral,
              std::to_string(*value),
              {},
              layout.initializer->span};
        }
      }
      if (property.is_static) {
        ++retained.static_property_count;
      } else {
        if (*width > std::numeric_limits<std::size_t>::max()
                         - retained.instance_bit_width) {
          diagnose(
              result,
              "FSIM-SV-CLASS-SPEC-010",
              "class instance layout exceeds host addressable storage",
              property.span);
          continue;
        }
        layout.bit_offset = retained.instance_bit_width;
        retained.instance_bit_width += *width;
      }
      retained.properties.push_back(std::move(layout));
    }
    SlotTable slots;
    if (const auto base_slots = specialization_slot_tables.find(
            retained.base_specialization_identity);
        !retained.base_specialization_identity.empty()
        && base_slots != specialization_slot_tables.end()) {
      slots.profiles = base_slots->second.profiles;
    }
    extend_slots(slots, declaration);
    for (const auto& method : declaration.methods) {
      struct PriorAlias {
        std::string name;
        std::optional<Type> type;
      };
      std::vector<PriorAlias> prior_method_aliases;
      SystemVerilogClassMethodProfile profile;
      profile.name = method.name;
      profile.canonical_identity = method.canonical_identity;
      profile.kind = method.kind;
      profile.return_type = expand_type_aliases(
          method.return_type, {});
      // Class methods always have per-invocation storage. The leading
      // `static` class-member qualifier controls callability without an
      // object; it does not grant static storage lifetime to method locals.
      profile.lifetime = SystemVerilogClassLifetime::Automatic;
      profile.is_static = method.is_static;
      profile.is_virtual = method.is_virtual;
      profile.is_pure = method.is_pure;
      profile.arguments = method.arguments;
      for (auto& argument : profile.arguments) {
        argument.type = expand_type_aliases(
            argument.type, {});
      }
      profile.type_aliases = method.type_aliases;
      for (auto& alias : profile.type_aliases) {
        alias.type = specialize_type(alias.type, values, types);
        const auto prior = scoped_aliases.find(alias.name);
        prior_method_aliases.push_back({
            alias.name,
            prior == scoped_aliases.end()
                ? std::optional<Type>{}
                : std::optional<Type>{prior->second}});
        scoped_aliases.insert_or_assign(alias.name, alias.type);
      }
      for (auto& alias : profile.type_aliases) {
        alias.type = expand_type_aliases(alias.type, {});
        scoped_aliases.insert_or_assign(alias.name, alias.type);
      }
      profile.variables = method.variables;
      for (auto& variable : profile.variables) {
        variable.type = expand_type_aliases(variable.type, {});
        queue_type_specializations(
            queue_type_specializations, variable.type, variable.span);
      }
      profile.statements = method.statements;
      const auto specialize_statement_types =
          [&](const auto& self,
              std::vector<Statement>& statements) -> void {
            if (!fsim::support::stack_growth_detail::has_room()) {
              fsim::support::with_stack([&] { self(self, statements); });
              return;
            }
            for (auto& statement : statements) {
              std::vector<PriorAlias> prior_statement_aliases;
              for (auto& alias : statement.type_aliases) {
                alias.type = specialize_type(alias.type, values, types);
                const auto prior = scoped_aliases.find(alias.name);
                prior_statement_aliases.push_back({
                    alias.name,
                    prior == scoped_aliases.end()
                        ? std::optional<Type>{}
                        : std::optional<Type>{prior->second}});
                scoped_aliases.insert_or_assign(alias.name, alias.type);
              }
              for (auto& alias : statement.type_aliases) {
                alias.type = expand_type_aliases(alias.type, {});
                scoped_aliases.insert_or_assign(alias.name, alias.type);
              }
              for (auto& variable : statement.declarations) {
                variable.type = expand_type_aliases(variable.type, {});
                queue_type_specializations(
                    queue_type_specializations,
                    variable.type,
                    variable.span);
              }
              for (auto& argument : statement.class_method_arguments) {
                argument.type = expand_type_aliases(argument.type, {});
              }
              self(self, statement.loop_updates);
              self(self, statement.loop_initializations);
              self(self, statement.statements);
              self(self, statement.else_statements);
              for (auto& alternative : statement.case_alternatives) {
                self(self, alternative.statements);
              }
              for (auto prior = prior_statement_aliases.rbegin();
                   prior != prior_statement_aliases.rend(); ++prior) {
                if (prior->type) {
                  scoped_aliases.insert_or_assign(
                      prior->name, std::move(*prior->type));
                } else {
                  scoped_aliases.erase(prior->name);
                }
              }
            }
          };
      specialize_statement_types(
          specialize_statement_types, profile.statements);
      if (const auto slot = slots.methods.find(method.canonical_identity);
          slot != slots.methods.end()) {
        profile.virtual_slot = slot->second;
        profile.is_virtual = true;
      }
      std::ostringstream profile_identity;
      profile_identity << static_cast<unsigned>(method.kind)
                       << ':' << method.name << '(';
      for (const auto& argument : method.arguments) {
        profile_identity << static_cast<unsigned>(argument.direction)
                         << ':'
                         << type_identity(expand_type_aliases(
                                argument.type, {}))
                         << ';';
      }
      profile_identity << ")->"
                       << type_identity(expand_type_aliases(
                              method.return_type, {}));
      profile.profile_identity = profile_identity.str();
      queue_type_specializations(
          queue_type_specializations,
          profile.return_type,
          method.span);
      for (const auto& argument : profile.arguments) {
        queue_type_specializations(
            queue_type_specializations,
            argument.type,
            argument.span);
      }
      retained.methods.push_back(std::move(profile));
      for (auto prior = prior_method_aliases.rbegin();
           prior != prior_method_aliases.rend(); ++prior) {
        if (prior->type) {
          scoped_aliases.insert_or_assign(
              prior->name, std::move(*prior->type));
        } else {
          scoped_aliases.erase(prior->name);
        }
      }
    }
    std::ranges::sort(retained.source_dependencies);
    retained.source_dependencies.erase(
        std::unique(
            retained.source_dependencies.begin(),
            retained.source_dependencies.end()),
        retained.source_dependencies.end());
    active.erase(specialization_identity);
    const auto index = result.specializations.size();
    materialized.emplace(specialization_identity, index);
    result.specializations.push_back(std::move(retained));
    specialization_slot_tables.emplace(
        specialization_identity, std::move(slots));
    return specialization_identity;
  };

  for (const auto& [identity, declaration] : declarations) {
    (void)identity;
    // A class whose parameter has no default is specialized only by the
    // references that supply its actuals (IEEE 1800-2017 8.25).
    const bool requires_actual = std::ranges::any_of(
        declaration->parameters, [](const ParameterDeclaration& parameter) {
          return parameter.kind == ParameterKind::Type
              ? !parameter.default_type
              : parameter.default_value.kind == ExpressionKind::Invalid;
        });
    if (requires_actual) {
      continue;
    }
    (void)specialize(*declaration, {}, declaration->span);
  }
  for (std::size_t index = 0;
       index < pending_specializations.size(); ++index) {
    const auto pending = pending_specializations[index];
    (void)specialize(
        *pending.declaration, pending.actuals, pending.span);
  }
  return result;
}

}  // namespace fsim::frontend
