// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/constraint_solver.hpp"
#include "constraint_bounds_internal.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace fsim::runtime {
namespace {

using Operator = SystemVerilogConstraintExpressionOperator;
using Ranges = std::vector<SystemVerilogConstraintKeyRange>;
using Wide = __int128;

struct Analysis {
  Ranges ranges;
  // The ranges are exactly the satisfying keys, not a superset; only an
  // exact result can be complemented.
  bool exact{};
};

[[nodiscard]] Ranges normalized(Ranges ranges) {
  std::ranges::sort(ranges, {}, &SystemVerilogConstraintKeyRange::low);
  Ranges result;
  for (const auto& range : ranges) {
    if (!result.empty()
        && (result.back().high == std::numeric_limits<std::uint64_t>::max()
            || range.low <= result.back().high + 1U)) {
      result.back().high = std::max(result.back().high, range.high);
      continue;
    }
    result.push_back(range);
  }
  return result;
}

[[nodiscard]] Ranges intersected(const Ranges& left, const Ranges& right) {
  Ranges result;
  for (const auto& a : left) {
    for (const auto& b : right) {
      const auto low = std::max(a.low, b.low);
      const auto high = std::min(a.high, b.high);
      if (low <= high) result.push_back({low, high});
    }
  }
  return normalized(std::move(result));
}

[[nodiscard]] Ranges united(const Ranges& left, const Ranges& right) {
  auto result = left;
  result.insert(result.end(), right.begin(), right.end());
  return normalized(std::move(result));
}

[[nodiscard]] Ranges complemented(
    const Ranges& ranges, const std::uint64_t maximum_key) {
  Ranges result;
  std::uint64_t next{};
  bool done{};
  for (const auto& range : ranges) {
    if (range.low > next) result.push_back({next, range.low - 1U});
    if (range.high == maximum_key) {
      done = true;
      break;
    }
    next = range.high + 1U;
  }
  if (!done) result.push_back({next, maximum_key});
  return result;
}

// Numbers of more than 126 bits are read in a 126-bit type that keeps the
// order and equality of every value a 64-bit variable can have there.
constexpr std::size_t widest_number = 126U;
constexpr std::size_t exact_bits = 124U;

struct NumberType {
  std::size_t width{};
  bool signed_value{};
};

[[nodiscard]] NumberType number_type(
    const SystemVerilogConstraintVariableProfile& profile) {
  return {std::min(profile.width, widest_number), profile.signed_value};
}

[[nodiscard]] SystemVerilogConstraintValueInterval number_range(
    const NumberType type) {
  const Wide one{1};
  return type.signed_value
      ? SystemVerilogConstraintValueInterval{-(one << (type.width - 1U)),
            (one << (type.width - 1U)) - 1}
      : SystemVerilogConstraintValueInterval{0, (one << type.width) - 1};
}

[[nodiscard]] bool within(const SystemVerilogConstraintValueInterval& inner,
    const SystemVerilogConstraintValueInterval& outer) {
  return outer.low <= inner.low && inner.high <= outer.high;
}

// The number a known constant has in its node's type.
[[nodiscard]] std::optional<Wide> known_number(
    const SystemVerilogConstraintExpressionNode& node) {
  const auto& constant = node.constant;
  const auto width = constant.width();
  if (node.operation != Operator::Constant || width == 0U
      || constant.is_logic9()
      || std::ranges::any_of(constant.bval_words(),
             [](const auto word) { return word != 0U; })) {
    return std::nullopt;
  }
  const Wide one{1};
  const auto type = number_type(node.profile);
  const auto words = constant.aval_words();
  if (width <= widest_number) {
    auto value = static_cast<Wide>(words[0]);
    if (width > 64U) value |= static_cast<Wide>(words[1]) << 64U;
    value &= (one << width) - 1;
    return type.signed_value && (value >> (width - 1U)) != 0
        ? value - (one << width) : value;
  }
  // The constant's distance from the end of the type its high bits put it
  // near, or a number no value of a 64-bit variable has.
  const auto high = constant.get(width - 1U);
  bool uniform = true;
  for (auto bit = exact_bits; bit < width && uniform; ++bit) {
    uniform = constant.get(bit) == high;
  }
  const auto range = number_range(type);
  if (!uniform) {
    return type.signed_value && high == Logic4::one ? -(one << exact_bits)
                                                    : one << exact_bits;
  }
  const auto low = (static_cast<Wide>(words[0])
      | static_cast<Wide>(words[1]) << 64U) & ((one << exact_bits) - 1);
  if (high != Logic4::one) return low;
  const auto below = (one << exact_bits) - low;
  return type.signed_value ? -below : range.high + 1 - below;
}

// How an expression reads the variable's value: each piece maps a run of the
// expression's numbers to consecutive keys of the variable, rising or
// (`falling`) dropping from `low_key`, the key of `low`.
struct VariablePiece {
  Wide low{};
  Wide high{};
  Wide low_key{};
  bool falling{};
  friend bool operator==(const VariablePiece&, const VariablePiece&) = default;
};

// The pieces of the variable, of value-preserving conversions of it, and of
// sums, differences, negation and complement of such a reading with
// constants, each in the modular arithmetic of its type (IEEE 1800-2023
// 11.4.3); nothing for any other expression.
[[nodiscard]] std::optional<std::vector<VariablePiece>> variable_pieces(
    const std::vector<SystemVerilogConstraintExpressionNode>& nodes,
    std::size_t id, const SystemVerilogConstraintVariableId variable) {
  // Each step reads `offset + value`, or `offset - value`.
  struct Step {
    std::size_t node{};
    Wide offset{};
    bool negated{};
  };
  std::vector<Step> steps;
  while (nodes[id].operation != Operator::Variable) {
    const auto& node = nodes[id];
    Step step{id, 0, false};
    std::size_t next{};
    switch (node.operation) {
    case Operator::Convert: break;
    case Operator::UnaryMinus: step.negated = true; break;
    case Operator::BitwiseNot:
      step.negated = true;
      step.offset = -1;
      break;
    case Operator::Add:
    case Operator::Subtract: {
      // A constant of more bits than a number is not exact here.
      if (node.profile.width > widest_number) return std::nullopt;
      const auto left = known_number(nodes[node.operands[0]]);
      const auto right = known_number(nodes[node.operands[1]]);
      const bool subtract = node.operation == Operator::Subtract;
      if (right) {
        step.offset = subtract ? -*right : *right;
      } else if (left) {
        step.offset = *left;
        step.negated = subtract;
        next = 1U;
      } else {
        return std::nullopt;
      }
      break;
    }
    default: return std::nullopt;
    }
    steps.push_back(step);
    id = node.operands[next];
  }
  if (nodes[id].variable != variable || nodes[id].profile.width == 0U
      || nodes[id].profile.width > 64U) {
    return std::nullopt;
  }
  auto width = nodes[id].profile.width;
  const auto values = number_range(number_type(nodes[id].profile));
  std::vector<VariablePiece> pieces{{values.low, values.high, 0, false}};
  for (const auto& step : steps | std::views::reverse) {
    const auto& profile = nodes[step.node].profile;
    // The top of a type of `exact_bits` or more is not its own number in a
    // wider one.
    if (profile.width < width
        || (width >= exact_bits && profile.width > width
            && std::ranges::any_of(pieces, [](const auto& piece) {
                 return piece.high >= Wide{1} << 64U;
               }))) {
      return std::nullopt;
    }
    width = profile.width;
    // A number outside the type moves by a multiple of its span.
    const auto type = number_type(profile);
    const auto range = number_range(type);
    const auto span = Wide{1} << type.width;
    std::vector<VariablePiece> moved;
    for (auto piece : pieces) {
      if (step.negated) {
        const auto last = piece.high - piece.low;
        piece = {-piece.high, -piece.low,
            piece.low_key + (piece.falling ? -last : last), !piece.falling};
      }
      piece.low += step.offset;
      piece.high += step.offset;
      for (auto by = -2; by <= 2; ++by) {
        const auto shift = by * span;
        const auto low = std::max(piece.low + shift, range.low);
        const auto high = std::min(piece.high + shift, range.high);
        if (low > high) continue;
        const auto skipped = low - (piece.low + shift);
        moved.push_back({low, high,
            piece.low_key + (piece.falling ? -skipped : skipped),
            piece.falling});
      }
    }
    pieces = std::move(moved);
  }
  return pieces;
}

// The keys whose value satisfies `expression op value`.
[[nodiscard]] std::optional<Ranges> comparison_ranges(
    const std::span<const VariablePiece> pieces, const Operator operation,
    const Wide value, const NumberType type) {
  const auto range = number_range(type);
  std::vector<std::pair<Wide, Wide>> accepted;
  switch (operation) {
  case Operator::Equal:
  case Operator::CaseEqual:
    accepted.emplace_back(value, value);
    break;
  case Operator::NotEqual:
  case Operator::CaseNotEqual:
    accepted.emplace_back(range.low, value - 1);
    accepted.emplace_back(value + 1, range.high);
    break;
  case Operator::Less: accepted.emplace_back(range.low, value - 1); break;
  case Operator::LessEqual: accepted.emplace_back(range.low, value); break;
  case Operator::Greater: accepted.emplace_back(value + 1, range.high); break;
  case Operator::GreaterEqual:
    accepted.emplace_back(value, range.high);
    break;
  default: return std::nullopt;
  }
  Ranges result;
  for (const auto& [low, high] : accepted) {
    for (const auto& piece : pieces) {
      const auto from = std::max(low, piece.low);
      const auto to = std::min(high, piece.high);
      if (from > to) continue;
      const auto key = [&](const Wide number) {
        const auto distance = number - piece.low;
        return static_cast<std::uint64_t>(
            piece.low_key + (piece.falling ? -distance : distance));
      };
      result.push_back(piece.falling
              ? SystemVerilogConstraintKeyRange{key(to), key(from)}
              : SystemVerilogConstraintKeyRange{key(from), key(to)});
    }
  }
  return normalized(std::move(result));
}

// A comparison read with its variable side first.
struct VariableComparison {
  std::vector<VariablePiece> pieces;
  Operator operation{};
  std::size_t other{};
  NumberType type;
};

[[nodiscard]] std::optional<VariableComparison> variable_comparison(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintExpressionNode& node,
    const SystemVerilogConstraintVariableId variable) {
  if (node.operands.size() != 2U) return std::nullopt;
  for (std::size_t side = 0; side < 2U; ++side) {
    auto pieces = variable_pieces(
        expression.nodes, node.operands[side], variable);
    if (!pieces) continue;
    auto operation = node.operation;
    if (side == 1U) {
      switch (operation) {
      case Operator::Less: operation = Operator::Greater; break;
      case Operator::LessEqual: operation = Operator::GreaterEqual; break;
      case Operator::Greater: operation = Operator::Less; break;
      case Operator::GreaterEqual: operation = Operator::LessEqual; break;
      default: break;
      }
    }
    return VariableComparison{std::move(*pieces), operation,
        node.operands[1U - side],
        number_type(expression.nodes[node.operands[side]].profile)};
  }
  return std::nullopt;
}

// Keys within ranges: every key when there are at most 4096, otherwise
// each range's ends and a uniform sample of 2048, so a constraint the range
// analysis does not bound (a byte select equal to a constant) still meets a
// candidate with high probability.
[[nodiscard]] std::vector<std::uint64_t> bounded_keys(
    const Ranges& ranges, const std::function<std::uint64_t()>& random) {
  constexpr unsigned __int128 enumerated_values = 4096U;
  constexpr std::size_t sampled_values = 2048U;
  unsigned __int128 count{};
  for (const auto& range : ranges) {
    count += static_cast<unsigned __int128>(range.high - range.low) + 1U;
  }
  std::vector<std::uint64_t> keys;
  if (count <= enumerated_values) {
    for (const auto& range : ranges) {
      for (auto key = range.low;; ++key) {
        keys.push_back(key);
        if (key == range.high) break;
      }
    }
    return keys;
  }
  for (const auto& range : ranges) {
    keys.push_back(range.low);
    keys.push_back(range.high);
  }
  for (std::size_t sample = 0; sample < sampled_values; ++sample) {
    const unsigned __int128 high_word = random();
    auto offset = ((high_word << 64U) | random()) % count;
    for (const auto& range : ranges) {
      const auto size
          = static_cast<unsigned __int128>(range.high - range.low) + 1U;
      if (offset < size) {
        keys.push_back(range.low + static_cast<std::uint64_t>(offset));
        break;
      }
      offset -= size;
    }
  }
  return keys;
}

}  // namespace

namespace {

// The 64-bit value of a known constant node, extended by its signedness.
[[nodiscard]] std::optional<std::uint64_t> constant_bits(
    const SystemVerilogConstraintExpressionNode& node) {
  if (node.constant.width() > 64U) return std::nullopt;
  const auto value = known_number(node);
  if (!value) return std::nullopt;
  return static_cast<std::uint64_t>(*value);
}

[[nodiscard]] PackedLogic4 constant_of_width(
    std::uint64_t value, const std::size_t bits) {
  if (bits < 64U) value &= (std::uint64_t{1} << bits) - 1U;
  return PackedLogic4::from_aval_bval(bits, value, 0U);
}

// Inverts equalities with a constant until the variable stands alone:
// `v + c == k`, `v - c == k`, `c - v == k`, `v ^ c == k`, `~v == k`, `-v ==
// k`, `c * v == k` and a widening of any of these, each in the modular
// arithmetic of its type (IEEE 1800-2023 11.4.3), so the range analysis
// bounds `v`.
[[nodiscard]] SystemVerilogConstraintExpression normalized_expression(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintVariableId variable) {
  auto result = expression;
  auto& nodes = result.nodes;
  const auto is_constant = [&](const std::size_t id) {
    return nodes[id].operation == Operator::Constant;
  };
  // The value of `operation` over constants, in `profile`.
  const auto computed = [&](const Operator operation,
                            const SystemVerilogConstraintVariableProfile& profile,
                            std::vector<SystemVerilogConstraintExpressionNode>
                                operands) {
    SystemVerilogConstraintExpression single;
    single.nodes = std::move(operands);
    SystemVerilogConstraintExpressionNode node;
    node.operation = operation;
    node.profile = profile;
    for (std::size_t at = 0; at < single.nodes.size(); ++at) {
      node.operands.push_back(at);
    }
    single.nodes.push_back(std::move(node));
    single.root = single.nodes.size() - 1U;
    single = settled_systemverilog_constraint_expression(single);
    return std::move(single.nodes[single.root]);
  };
  // `c * v == k` and `v + v == k` hold for the few values of `v` that solve
  // the congruence modulo 2^w (IEEE 1800-2017 11.4.3): a disjunction of
  // equalities, or a constant when no value does.
  std::vector<std::size_t> open;
  const auto rewrite_scaled = [&](const std::size_t index,
                                  const std::size_t arithmetic_id,
                                  const std::uint64_t known,
                                  const std::size_t context) {
    const auto& arithmetic = nodes[arithmetic_id];
    std::optional<std::size_t> found;
    std::optional<std::uint64_t> factor;
    if (arithmetic.operands.size() != 2U || context > 64U) return false;
    const auto left = arithmetic.operands[0];
    const auto right = arithmetic.operands[1];
    if (arithmetic.operation == Operator::Add) {
      const auto pieces = variable_pieces(nodes, left, variable);
      if (left == right
          || (pieces && pieces == variable_pieces(nodes, right, variable))) {
        found = left;
        factor = 2U;
      }
    } else if (arithmetic.operation == Operator::Multiply) {
      found = is_constant(right) ? left : right;
      factor = constant_bits(nodes[is_constant(right) ? right : left]);
    } else if (arithmetic.operation == Operator::ShiftLeft) {
      found = left;
      if (const auto distance = known_number(nodes[right]);
          distance && *distance >= 0 && *distance < 64) {
        factor = std::uint64_t{1} << static_cast<unsigned>(*distance);
      }
    }
    if (!found || !factor) return false;
    const auto mask = context == 64U
        ? ~std::uint64_t{} : (std::uint64_t{1} << context) - 1U;
    const auto scale = *factor & mask;
    const auto target = known & mask;
    if (scale == 0U) return false;
    const auto shift = static_cast<std::size_t>(std::countr_zero(scale));
    if (shift > 2U || shift >= context) return false;
    const bool equal = nodes[index].operation == Operator::Equal
        || nodes[index].operation == Operator::CaseEqual;
    if ((target & ((std::uint64_t{1} << shift) - 1U)) != 0U) {
      const auto width = nodes[index].profile.width;
      nodes[index].operation = Operator::Constant;
      nodes[index].constant = constant_of_width(equal ? 0U : 1U, width);
      nodes[index].operands.clear();
      return true;
    }
    // The inverse of the odd part modulo 2^64 by Newton's iteration.
    const auto odd = scale >> shift;
    auto inverse = odd;
    for (int step = 0; step < 6; ++step) inverse *= 2U - odd * inverse;
    const auto low_bits = context - shift;
    const auto low_mask = low_bits == 64U
        ? ~std::uint64_t{} : (std::uint64_t{1} << low_bits) - 1U;
    const auto first = ((target >> shift) * inverse) & low_mask;
    const auto subject_profile = nodes[*found].profile;
    std::optional<std::size_t> combined;
    for (std::uint64_t step = 0; step < (std::uint64_t{1} << shift); ++step) {
      SystemVerilogConstraintExpressionNode value;
      value.operation = Operator::Constant;
      value.constant = constant_of_width(
          first + (low_bits == 64U ? 0U : step << low_bits), context);
      value.profile = subject_profile;
      nodes.push_back(std::move(value));
      SystemVerilogConstraintExpressionNode compare;
      compare.operation = equal ? Operator::Equal : Operator::NotEqual;
      compare.profile = nodes[index].profile;
      compare.operands = { *found, nodes.size() - 1U };
      nodes.push_back(std::move(compare));
      open.push_back(nodes.size() - 1U);
      if (combined) {
        SystemVerilogConstraintExpressionNode join;
        join.operation = equal ? Operator::LogicalOr : Operator::LogicalAnd;
        join.profile = nodes[index].profile;
        join.operands = { *combined, nodes.size() - 1U };
        nodes.push_back(std::move(join));
      }
      combined = nodes.size() - 1U;
    }
    const auto replacement = nodes[*combined];
    nodes[index].operation = replacement.operation;
    nodes[index].operands = replacement.operands;
    open.push_back(index);
    return true;
  };
  const auto original_count = nodes.size();
  for (std::size_t index = 0; index < original_count; ++index) {
    open.push_back(index);
  }
  while (!open.empty()) {
    const auto index = open.back();
    open.pop_back();
    const auto operation = nodes[index].operation;
    if ((operation != Operator::Equal && operation != Operator::NotEqual
            && operation != Operator::CaseEqual
            && operation != Operator::CaseNotEqual)
        || nodes[index].operands.size() != 2U) {
      continue;
    }
    const bool constant_first = is_constant(nodes[index].operands[0]);
    const auto arithmetic_id = nodes[index].operands[constant_first ? 1U : 0U];
    const auto known_id = nodes[index].operands[constant_first ? 0U : 1U];
    if (!known_number(nodes[known_id])
        || variable_pieces(nodes, arithmetic_id, variable)) {
      continue;
    }
    const auto arithmetic = nodes[arithmetic_id];
    const auto known = nodes[known_id];
    const auto width = arithmetic.profile.width;
    // The comparison becomes `subject == value`.
    const auto replace = [&](const std::size_t subject,
                             SystemVerilogConstraintExpressionNode value) {
      nodes.push_back(std::move(value));
      nodes[index].operands = {subject, nodes.size() - 1U};
      open.push_back(index);
    };
    switch (arithmetic.operation) {
    case Operator::BitwiseNot:
    case Operator::UnaryMinus:
      replace(arithmetic.operands[0],
          computed(arithmetic.operation, arithmetic.profile, {known}));
      break;
    case Operator::Convert: {
      // A widening keeps every value, so one the operand cannot have
      // equals none of them.
      const auto& operand = nodes[arithmetic.operands[0]].profile;
      if (operand.width > width) break;
      auto narrow = computed(Operator::Convert, operand, {known});
      if (computed(Operator::Convert, arithmetic.profile, {narrow}).constant
          != known.constant) {
        const bool equal = operation == Operator::Equal
            || operation == Operator::CaseEqual;
        nodes[index].operation = Operator::Constant;
        nodes[index].constant = constant_of_width(equal ? 0U : 1U, 1U);
        nodes[index].operands.clear();
        break;
      }
      replace(arithmetic.operands[0], std::move(narrow));
      break;
    }
    case Operator::Add:
    case Operator::Subtract:
    case Operator::BitwiseXor: {
      const auto left = arithmetic.operands[0];
      const auto right = arithmetic.operands[1];
      if (is_constant(right)) {
        replace(left, computed(arithmetic.operation == Operator::Add
                    ? Operator::Subtract
                    : arithmetic.operation == Operator::Subtract
                    ? Operator::Add : Operator::BitwiseXor,
                arithmetic.profile, {known, nodes[right]}));
      } else if (is_constant(left)) {
        replace(right, arithmetic.operation == Operator::Subtract
                ? computed(Operator::Subtract, arithmetic.profile,
                      {nodes[left], known})
                : computed(arithmetic.operation == Operator::Add
                          ? Operator::Subtract : Operator::BitwiseXor,
                      arithmetic.profile, {known, nodes[left]}));
      } else if (const auto bits = constant_bits(known)) {
        (void)rewrite_scaled(index, arithmetic_id, *bits, width);
      }
      break;
    }
    case Operator::Multiply:
    case Operator::ShiftLeft:
      if (const auto bits = constant_bits(known)) {
        (void)rewrite_scaled(index, arithmetic_id, *bits, width);
      }
      break;
    default: break;
    }
  }
  // A rewritten comparison names nodes appended after it.
  sort_systemverilog_constraint_nodes(result);
  return result;
}

// The values an expression over constants and variables of known
// intervals can take, when no step wraps (IEEE 1800-2017 11.4.3, 11.8.1).
[[nodiscard]] std::optional<SystemVerilogConstraintValueInterval>
node_interval(const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintExpressionId id,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintValueIntervals& intervals,
    const std::size_t depth) {
  const auto& node = expression.nodes[id];
  if (node.profile.width == 0U || node.profile.width > 64U) {
    return std::nullopt;
  }
  const auto representable = number_range(number_type(node.profile));
  const auto operand = [&](const std::size_t position)
      -> std::optional<SystemVerilogConstraintValueInterval> {
    if (position >= node.operands.size()) return std::nullopt;
    auto value = node_interval(expression, node.operands[position], variable,
        intervals, depth + 1U);
    // A conversion keeps its operand's value only when the node's profile
    // represents every value the operand can take.
    if (!value || !within(*value, representable)) return std::nullopt;
    return value;
  };
  switch (node.operation) {
  case Operator::Constant: {
    const auto value = known_number(node);
    if (!value) return std::nullopt;
    return SystemVerilogConstraintValueInterval{*value, *value};
  }
  case Operator::Variable: {
    if (node.variable == variable) return std::nullopt;
    const auto found = intervals.find(node.variable);
    if (found == intervals.end() || !within(found->second, representable)) {
      return std::nullopt;
    }
    return found->second;
  }
  case Operator::Convert:
    if (node.operands.size() != 1U) return std::nullopt;
    return operand(0);
  case Operator::Add:
  case Operator::Subtract: {
    if (node.operands.size() != 2U) return std::nullopt;
    const auto left = operand(0);
    const auto right = operand(1);
    if (!left || !right) return std::nullopt;
    const SystemVerilogConstraintValueInterval result
        = node.operation == Operator::Add
        ? SystemVerilogConstraintValueInterval{
              left->low + right->low, left->high + right->high}
        : SystemVerilogConstraintValueInterval{
              left->low - right->high, left->high - right->low};
    if (!within(result, representable)) return std::nullopt;
    return result;
  }
  default:
    return std::nullopt;
  }
}

// The keys `variable op e` allows for every value of an expression `e`
// over variables of known intervals: a superset bounded by e's extreme
// values (IEEE 1800-2017 18.5).
[[nodiscard]] std::optional<Ranges> interval_comparison_ranges(
    const SystemVerilogConstraintExpression& expression,
    const VariableComparison& read,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintValueIntervals& intervals) {
  const auto bound = node_interval(
      expression, read.other, variable, intervals, 0U);
  if (!bound) return std::nullopt;
  const auto compare = [&](const Operator with, const Wide value) {
    return comparison_ranges(read.pieces, with, value, read.type);
  };
  switch (read.operation) {
  case Operator::Less: return compare(Operator::Less, bound->high);
  case Operator::LessEqual: return compare(Operator::LessEqual, bound->high);
  case Operator::Greater: return compare(Operator::Greater, bound->low);
  case Operator::GreaterEqual:
    return compare(Operator::GreaterEqual, bound->low);
  case Operator::Equal:
  case Operator::CaseEqual: {
    const auto low = compare(Operator::GreaterEqual, bound->low);
    const auto high = compare(Operator::LessEqual, bound->high);
    if (!low || !high) return std::nullopt;
    return intersected(*low, *high);
  }
  default:
    return std::nullopt;
  }
}

[[nodiscard]] Analysis satisfying_keys(
    const SystemVerilogConstraintExpression& source_expression,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const SystemVerilogConstraintValueIntervals* intervals) {
  const auto expression = normalized_expression(source_expression, variable);
  const auto width = profile.width;
  if (width == 0U || width > 64U) {
    throw std::invalid_argument{
        "constraint key ranges require a 1- to 64-bit variable"};
  }
  const auto maximum_key = width == 64U
      ? std::numeric_limits<std::uint64_t>::max()
      : (std::uint64_t{1} << width) - 1U;
  const Analysis full{{{0U, maximum_key}}, false};
  std::vector<std::optional<Analysis>> results(expression.nodes.size());
  const auto operand = [&](const SystemVerilogConstraintExpressionId id) {
    return id < results.size() && results[id] ? *results[id] : full;
  };
  for (std::size_t index = 0; index < expression.nodes.size(); ++index) {
    const auto& node = expression.nodes[index];
    switch (node.operation) {
    case Operator::Constant:
      // A decided predicate allows every key or none.
      if (const auto value = known_number(node)) {
        results[index] = Analysis{
            *value != 0 ? Ranges{{0U, maximum_key}} : Ranges{}, true};
      }
      break;
    case Operator::LogicalAnd:
    case Operator::LogicalOr: {
      if (node.operands.size() != 2U) break;
      const auto left = operand(node.operands[0]);
      const auto right = operand(node.operands[1]);
      results[index] = Analysis{
          node.operation == Operator::LogicalAnd
              ? intersected(left.ranges, right.ranges)
              : united(left.ranges, right.ranges),
          left.exact && right.exact};
      break;
    }
    case Operator::LogicalNot: {
      if (node.operands.size() != 1U) break;
      const auto inner = operand(node.operands[0]);
      if (inner.exact) {
        results[index] = Analysis{
            complemented(inner.ranges, maximum_key), true};
      }
      break;
    }
    case Operator::Equal:
    case Operator::NotEqual:
    case Operator::CaseEqual:
    case Operator::CaseNotEqual:
    case Operator::Less:
    case Operator::LessEqual:
    case Operator::Greater:
    case Operator::GreaterEqual: {
      const auto read = variable_comparison(expression, node, variable);
      if (!read) break;
      if (const auto value = known_number(expression.nodes[read->other])) {
        if (auto ranges = comparison_ranges(
                read->pieces, read->operation, *value, read->type)) {
          results[index] = Analysis{std::move(*ranges), true};
        }
      } else if (intervals != nullptr) {
        if (auto bounded = interval_comparison_ranges(
                expression, *read, variable, *intervals)) {
          results[index] = Analysis{std::move(*bounded), false};
        }
      }
      break;
    }
    default:
      break;
    }
  }
  return operand(expression.root);
}

[[nodiscard]] Ranges key_ranges(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const SystemVerilogConstraintValueIntervals* intervals) {
  return satisfying_keys(expression, variable, profile, intervals).ranges;
}

[[nodiscard]] SystemVerilogConstraintDomain variable_domain(
    const std::span<const SystemVerilogConstraintClause> clauses,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const std::function<std::uint64_t()>& random,
    const SystemVerilogConstraintValueIntervals* intervals) {
  if (profile.width == 0U || profile.width > 64U || !random) {
    throw std::invalid_argument{
        "a bounded constraint domain requires a 1- to 64-bit variable"};
  }
  const auto depends = [&](const SystemVerilogConstraintClause& clause) {
    return clause.expression
        && std::ranges::find(clause.variables, variable)
            != clause.variables.end();
  };
  Ranges hard{{0U, profile.width == 64U
          ? std::numeric_limits<std::uint64_t>::max()
          : (std::uint64_t{1} << profile.width) - 1U}};
  for (const auto& clause : clauses) {
    if (!clause.soft && depends(clause)) {
      hard = intersected(hard,
          key_ranges(
              *clause.expression, variable, profile, intervals));
    }
  }
  if (hard.empty()) return {};
  auto keys = bounded_keys(hard, random);
  // A value the variable is compared equal to under a guard
  // (`if (c) x == 'h333`) is a candidate even when the guard keeps the
  // comparison from bounding the domain (18.5.6, 18.5.7).
  const auto width_mask = profile.width == 64U
      ? std::numeric_limits<std::uint64_t>::max()
      : (std::uint64_t{1} << profile.width) - 1U;
  for (const auto& clause : clauses) {
    if (!depends(clause)) continue;
    const auto inverted = normalized_expression(*clause.expression, variable);
    const auto& nodes = inverted.nodes;
    // How the compared operand reads the variable, possibly in the arms of a
    // conditional (`(b ? x : y) == 5` offers 5 to both x and y).
    const auto readings = [&](const std::size_t id) {
      std::vector<std::vector<VariablePiece>> result;
      std::vector<std::size_t> open{id};
      while (!open.empty()) {
        const auto next = open.back();
        open.pop_back();
        if (nodes[next].operation == Operator::Conditional) {
          open.push_back(nodes[next].operands[1]);
          open.push_back(nodes[next].operands[2]);
        } else if (auto pieces = variable_pieces(nodes, next, variable)) {
          result.push_back(std::move(*pieces));
        }
      }
      return result;
    };
    for (const auto& node : nodes) {
      // A comparison with a constant under a guard (`if (c) {x > 4;
      // x < 7;}`) bounds nothing either; its boundary values and their
      // neighbours are candidates.
      const bool equality = node.operation == Operator::Equal
          || node.operation == Operator::CaseEqual;
      const bool relational = node.operation == Operator::Less
          || node.operation == Operator::LessEqual
          || node.operation == Operator::Greater
          || node.operation == Operator::GreaterEqual
          || node.operation == Operator::NotEqual
          || node.operation == Operator::CaseNotEqual;
      if ((!equality && !relational) || node.operands.size() != 2U) {
        continue;
      }
      for (std::size_t side = 0; side < 2U; ++side) {
        const auto& other = nodes[node.operands[1U - side]];
        const auto value = known_number(other);
        if (!value) continue;
        const auto add = [&](const std::uint64_t candidate) {
          if (std::ranges::any_of(hard, [&](const auto& range) {
                return range.low <= candidate && candidate <= range.high;
              })) {
            keys.push_back(candidate);
          }
        };
        for (const auto& pieces : readings(node.operands[side])) {
          const auto equal = comparison_ranges(pieces, Operator::Equal, *value,
              number_type(nodes[node.operands[side]].profile));
          if (!equal) continue;
          for (const auto& [key, last] : *equal) {
            add(key);
            if (relational) {
              if (key != 0U) add(key - 1U);
              if (key != width_mask) add(key + 1U);
            }
          }
        }
      }
    }
  }
  for (const auto& clause : clauses) {
    if (!clause.soft || !depends(clause)) continue;
    const auto preferred = intersected(hard,
        key_ranges(
            *clause.expression, variable, profile, intervals));
    if (preferred.empty()) continue;
    const auto more = bounded_keys(preferred, random);
    keys.insert(keys.end(), more.begin(), more.end());
  }
  std::ranges::sort(keys);
  keys.erase(std::ranges::unique(keys).begin(), keys.end());
  const auto sign = profile.signed_value
      ? std::uint64_t{1} << (profile.width - 1U)
      : std::uint64_t{};
  unsigned __int128 allowed{};
  for (const auto& range : hard) {
    allowed += static_cast<unsigned __int128>(range.high - range.low) + 1U;
  }
  SystemVerilogConstraintDomain result;
  if (allowed != keys.size()) {
    result.extent = SystemVerilogConstraintDomainExtent::Sampled;
  }
  result.values.reserve(keys.size());
  for (const auto key : keys) {
    result.values.push_back(
        PackedLogic4::from_aval_bval(profile.width, key ^ sign, 0));
  }
  return result;
}

// Whether `left` orders before `right` as known values of one width.
[[nodiscard]] bool value_less(const PackedLogic4& left,
                              const PackedLogic4& right,
                              const bool signed_value) {
  // Known single-word values compare as integers.
  if (left.width() > 0U && left.width() <= 64U
      && left.width() == right.width() && !left.is_logic9()
      && !right.is_logic9()) {
    const auto l = left.low_word();
    const auto r = right.low_word();
    if ((l.bval | r.bval) == 0U) {
      const auto flip = signed_value
          ? std::uint64_t{1} << (left.width() - 1U) : std::uint64_t{};
      return (l.aval ^ flip) < (r.aval ^ flip);
    }
  }
  for (std::size_t bit = left.width(); bit-- > 0U;) {
    auto a = left.get(bit) == Logic4::one;
    auto b = right.get(bit) == Logic4::one;
    if (signed_value && bit + 1U == left.width()) std::swap(a, b);
    if (a != b) return b;
  }
  return false;
}

// `expression` with each variable `value` knows read as that constant.
template <typename Value>
[[nodiscard]] SystemVerilogConstraintExpression with_constants(
    SystemVerilogConstraintExpression expression, const Value& value) {
  for (auto& node : expression.nodes) {
    if (node.operation != Operator::Variable) continue;
    const auto* constant = value(node.variable);
    if (constant == nullptr || constant->width() != node.profile.width) {
      continue;
    }
    node.operation = Operator::Constant;
    node.constant = *constant;
  }
  return settled_systemverilog_constraint_expression(expression);
}

}  // namespace

std::vector<SystemVerilogConstraintKeyRange>
systemverilog_constraint_key_ranges(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile) {
  return key_ranges(expression, variable, profile, nullptr);
}

SystemVerilogConstraintDomain systemverilog_constraint_wide_variable_domain(
    const std::span<const SystemVerilogConstraintClause> clauses,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const std::function<std::uint64_t()>& random,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed) {
  const auto width = profile.width;
  if (width <= 64U || !random) {
    throw std::invalid_argument{
        "a wide constraint domain requires a variable wider than 64 bits"};
  }
  // A state variable is a constant during the call (18.3).
  if (!fixed.empty()) {
    return systemverilog_constraint_wide_variable_domain(
        clauses_with_fixed(clauses, variable, fixed), variable, profile,
        random);
  }
  const auto words = (width + 63U) / 64U;
  const auto widened = [&](const std::uint64_t low) {
    std::vector<std::uint64_t> aval(words);
    const std::vector<std::uint64_t> bval(words);
    aval.front() = low;
    return PackedLogic4::from_word_planes(width, aval, bval);
  };
  const auto depends = [&](const SystemVerilogConstraintClause& clause) {
    return clause.expression
        && std::ranges::find(clause.variables, variable)
            != clause.variables.end();
  };
  // A constant whose bits above the low word are zero.
  const auto low_constant = [](const SystemVerilogConstraintExpressionNode& node)
      -> std::optional<std::uint64_t> {
    if (node.operation != Operator::Constant || node.constant.is_logic9()) {
      return std::nullopt;
    }
    const auto aval = node.constant.aval_words();
    const auto bval = node.constant.bval_words();
    if (aval.empty()
        || std::ranges::any_of(bval, [](const auto word) { return word != 0U; })
        || std::ranges::any_of(aval | std::views::drop(1),
               [](const auto word) { return word != 0U; })
       ) {
      return std::nullopt;
    }
    return aval.front();
  };
  // Whether the operand is the variable, or a widening of it.
  const auto reads_variable = [&](const auto& nodes, std::size_t id) {
    while (nodes[id].operation == Operator::Convert) {
      const auto operand = nodes[id].operands.front();
      if (nodes[operand].profile.width > nodes[id].profile.width) return false;
      id = operand;
    }
    return nodes[id].operation == Operator::Variable
        && nodes[id].variable == variable;
  };
  if (!profile.signed_value) {
    // The variable's comparisons with such constants read as 64-bit
    // comparisons: below 2^64 they order values alike.
    std::vector<SystemVerilogConstraintClause> narrowed;
    narrowed.reserve(clauses.size());
    for (const auto& clause : clauses) {
      auto copy = clause;
      if (depends(clause)) {
        auto expression = normalized_expression(*clause.expression, variable);
        const auto count = expression.nodes.size();
        for (std::size_t index = 0; index < count; ++index) {
          const auto operation = expression.nodes[index].operation;
          if (operation < Operator::Equal || operation > Operator::GreaterEqual
              || expression.nodes[index].operands.size() != 2U) {
            continue;
          }
          for (std::size_t side = 0; side < 2U; ++side) {
            const auto variable_id = expression.nodes[index].operands[side];
            const auto constant_id
                = expression.nodes[index].operands[1U - side];
            const auto value = low_constant(expression.nodes[constant_id]);
            if (!reads_variable(expression.nodes, variable_id) || !value) {
              continue;
            }
            SystemVerilogConstraintExpressionNode subject;
            subject.operation = Operator::Variable;
            subject.variable = variable;
            subject.profile = profile;
            subject.profile.width = 64U;
            SystemVerilogConstraintExpressionNode constant;
            constant.operation = Operator::Constant;
            constant.profile = subject.profile;
            constant.constant = PackedLogic4::from_aval_bval(64U, *value, 0U);
            expression.nodes.push_back(std::move(subject));
            expression.nodes.push_back(std::move(constant));
            expression.nodes[index].operands[side]
                = expression.nodes.size() - 2U;
            expression.nodes[index].operands[1U - side]
                = expression.nodes.size() - 1U;
            break;
          }
        }
        copy.expression = std::make_shared<const SystemVerilogConstraintExpression>(
            std::move(expression));
      }
      narrowed.push_back(std::move(copy));
    }
    auto proxy = profile;
    proxy.width = 64U;
    auto bounded = variable_domain(narrowed, variable, proxy, random,
        nullptr);
    if (!bounded.values.empty()
        && bounded.values.back().low_word().aval
            != std::numeric_limits<std::uint64_t>::max()) {
      for (auto& value : bounded.values) {
        value = widened(value.low_word().aval);
      }
      return bounded;
    }
  }
  // The constants the variable is compared equal to, and uniform samples.
  std::vector<PackedLogic4> values;
  for (const auto& clause : clauses) {
    if (!depends(clause)) continue;
    const auto inverted = normalized_expression(*clause.expression, variable);
    const auto& nodes = inverted.nodes;
    for (const auto& node : nodes) {
      if ((node.operation != Operator::Equal
              && node.operation != Operator::CaseEqual)
          || node.operands.size() != 2U) {
        continue;
      }
      for (std::size_t side = 0; side < 2U; ++side) {
        const auto& other = nodes[node.operands[1U - side]];
        if (!reads_variable(nodes, node.operands[side])
            || other.operation != Operator::Constant
            || other.constant.is_logic9()) {
          continue;
        }
        PackedLogic4 value(width, Logic4::zero);
        for (std::size_t bit = 0; bit < width; ++bit) {
          value.set(bit, other.constant.get(bit));
        }
        values.push_back(std::move(value));
      }
    }
  }
  for (std::size_t sample = 0; sample < 16U; ++sample) {
    std::vector<std::uint64_t> aval(words);
    const std::vector<std::uint64_t> bval(words);
    for (auto& word : aval) word = random();
    values.push_back(PackedLogic4::from_word_planes(width, aval, bval));
  }
  // The corner values follow the samples, as a bounded domain's endpoints
  // do: zero, all ones, and either side of the sign bit.
  {
    PackedLogic4 sign_bit(width, Logic4::zero);
    sign_bit.set(width - 1U, Logic4::one);
    PackedLogic4 below_sign(width, Logic4::one);
    below_sign.set(width - 1U, Logic4::zero);
    values.emplace_back(width, Logic4::zero);
    values.emplace_back(width, Logic4::one);
    values.push_back(std::move(sign_bit));
    values.push_back(std::move(below_sign));
  }
  SystemVerilogConstraintDomain result{
      {}, SystemVerilogConstraintDomainExtent::Sampled};
  for (auto& value : values) {
    if (std::ranges::find(result.values, value) == result.values.end()) {
      result.values.push_back(std::move(value));
    }
  }
  return result;
}

// The implicit uniform distribution of a randomized property over its
// domain (IEEE 1800-2023 18.5.10: every combination of legal values is
// equally probable). A sampled domain holds uniform draws of a wide range
// beside probe values (the range's ends and simple bit structures, which
// counting and masking constraints select). Each draw stands for many
// legal values and a probe value for one, so a probe value is the first
// choice only as rarely as its single value would be.
SystemVerilogConstraintDistribution
systemverilog_constraint_implicit_uniform_distribution(std::string identity,
    const SystemVerilogConstraintVariableId variable,
    const std::span<const PackedLogic4> domain,
    const SystemVerilogConstraintVariableProfile& profile,
    const bool sampled) {
  auto [lowest, highest] = systemverilog_constraint_domain_bounds(
      domain, profile.signed_value);
  SystemVerilogConstraintDistribution result{std::move(identity), variable,
      {{lowest, highest, 1, SystemVerilogConstraintDistributionWeight::PerValue}}};
  const auto width = profile.width;
  if (!sampled || width == 0U || width > 64U) return result;
  const auto mask = width == 64U
      ? ~std::uint64_t{} : (std::uint64_t{1} << width) - 1U;
  const auto sign = profile.signed_value
      ? std::uint64_t{1} << (width - 1U) : std::uint64_t{};
  for (const auto& value : domain) {
    if (value.width() != width || value.is_logic9()
        || value.low_word().bval != 0U) {
      return result;
    }
  }
  const auto low_key = (lowest.low_word().aval & mask) ^ sign;
  const auto high_key = (highest.low_word().aval & mask) ^ sign;
  constexpr std::uint64_t draw_weight = std::uint64_t{1} << 20U;
  result.value_weights.reserve(domain.size());
  for (const auto& value : domain) {
    const auto bits = value.low_word().aval & mask;
    const auto key = bits ^ sign;
    const bool probe = key == low_key || key == high_key
        || (bits & (bits - 1U)) == 0U
        || ((bits + 1U) & bits & mask) == 0U
        || (key & (key - 1U)) == 0U
        || ((key + 1U) & key & mask) == 0U;
    result.value_weights.push_back(probe ? 1U : draw_weight);
  }
  return result;
}

std::optional<SystemVerilogConstraintValueInterval>
systemverilog_constraint_value_interval(
    const std::span<const PackedLogic4> domain,
    const SystemVerilogConstraintVariableProfile& profile) {
  const auto width = profile.width;
  if (domain.empty() || width == 0U || width > 64U) return std::nullopt;
  std::optional<SystemVerilogConstraintValueInterval> result;
  for (const auto& value : domain) {
    if (value.width() != width || value.is_logic9()
        || value.low_word().bval != 0U) {
      return std::nullopt;
    }
    auto bits = value.low_word().aval;
    Wide number{};
    if (width < 64U) bits &= (std::uint64_t{1} << width) - 1U;
    if (profile.signed_value && ((bits >> (width - 1U)) & 1U) != 0U) {
      number = static_cast<Wide>(bits) - (Wide{1} << width);
    } else {
      number = static_cast<Wide>(bits);
    }
    if (!result) {
      result = SystemVerilogConstraintValueInterval{number, number};
    } else {
      result->low = std::min(result->low, number);
      result->high = std::max(result->high, number);
    }
  }
  return result;
}

SystemVerilogConstraintDomain
systemverilog_constraint_variable_domain_with_fixed(
    const std::span<const SystemVerilogConstraintClause> clauses,
    const SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const std::function<std::uint64_t()>& random,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed,
    const SystemVerilogConstraintValueIntervals* intervals) {
  if (fixed.empty()) {
    return variable_domain(clauses, variable, profile, random, intervals);
  }
  return variable_domain(clauses_with_fixed(clauses, variable, fixed),
      variable, profile, random, intervals);
}

std::vector<SystemVerilogConstraintClause> clauses_with_fixed(
    const std::span<const SystemVerilogConstraintClause> clauses,
    const SystemVerilogConstraintVariableId variable,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed) {
  std::vector<SystemVerilogConstraintClause> substituted;
  substituted.reserve(clauses.size());
  for (const auto& clause : clauses) {
    auto copy = clause;
    if (clause.expression) {
      copy.expression = std::make_shared<const SystemVerilogConstraintExpression>(
          with_constants(*clause.expression,
              [&](const SystemVerilogConstraintVariableId id)
                  -> const PackedLogic4* {
                const auto value = fixed.find(id);
                return value == fixed.end() || id == variable
                    ? nullptr : &value->second;
              }));
      std::erase_if(copy.variables,
          [&](const SystemVerilogConstraintVariableId id) {
            return id != variable && fixed.contains(id);
          });
    }
    substituted.push_back(std::move(copy));
  }
  return substituted;
}

std::optional<std::int64_t> systemverilog_constraint_integer(
    const SystemVerilogConstraintExpression& expression,
    const std::span<const SystemVerilogConstraintVariable> variables) {
  const auto settled = with_constants(expression,
      [&](const SystemVerilogConstraintVariableId id) {
        return id < variables.size() ? variables[id].fixed_value() : nullptr;
      });
  const auto number = known_number(settled.nodes[settled.root]);
  if (!number || *number < std::numeric_limits<std::int64_t>::min()
      || *number > std::numeric_limits<std::int64_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::int64_t>(*number);
}

std::optional<std::vector<SystemVerilogConstraintDistributionEntry>>
systemverilog_constraint_distribution_entries(
    const SystemVerilogConstraintExpression& membership,
    const SystemVerilogConstraintVariableId variable,
    const std::span<const SystemVerilogConstraintVariable> variables,
    const std::uint64_t weight,
    const SystemVerilogConstraintDistributionWeight weight_kind) {
  if (variable >= variables.size()) return std::nullopt;
  const auto& profile = variables[variable].profile;
  const auto expression = normalized_expression(
      with_constants(membership,
          [&](const SystemVerilogConstraintVariableId id)
              -> const PackedLogic4* {
            return id == variable || id >= variables.size()
                ? nullptr : variables[id].fixed_value();
          }),
      variable);
  std::vector<SystemVerilogConstraintDistributionEntry> entries;
  const auto add = [&](PackedLogic4 low, PackedLogic4 high) {
    entries.push_back(
        {std::move(low), std::move(high), weight, weight_kind});
  };
  if (profile.width > 64U) {
    // A wider variable: `v == k`, or `v >= low && v <= high`.
    const auto bound = [&](const SystemVerilogConstraintExpressionNode& node,
                           const Operator operation) -> const PackedLogic4* {
      if (node.operation != operation) return nullptr;
      const auto& subject = expression.nodes[node.operands[0]];
      const auto& value = expression.nodes[node.operands[1]];
      return subject.operation == Operator::Variable
              && subject.variable == variable
              && value.operation == Operator::Constant
          ? &value.constant : nullptr;
    };
    const auto& root = expression.nodes[expression.root];
    if (root.operation == Operator::Constant) {
      return root.constant.get(0) == Logic4::one ? std::nullopt
                                                 : std::optional{entries};
    }
    if (const auto* value = bound(root, Operator::Equal)) {
      add(*value, *value);
      return entries;
    }
    if (root.operation != Operator::LogicalAnd) return std::nullopt;
    const auto* low = bound(
        expression.nodes[root.operands[0]], Operator::GreaterEqual);
    const auto* high = bound(
        expression.nodes[root.operands[1]], Operator::LessEqual);
    if (low == nullptr || high == nullptr) return std::nullopt;
    if (!value_less(*high, *low, profile.signed_value)) add(*low, *high);
    return entries;
  }
  const auto keys = satisfying_keys(expression, variable, profile, nullptr);
  // Several runs would each take the whole weight of a `:/` item.
  if (!keys.exact
      || (keys.ranges.size() > 1U
          && weight_kind
              == SystemVerilogConstraintDistributionWeight::AcrossRange)) {
    return std::nullopt;
  }
  const auto sign = profile.signed_value
      ? std::uint64_t{1} << (profile.width - 1U) : std::uint64_t{};
  for (const auto& range : keys.ranges) {
    add(PackedLogic4::from_aval_bval(profile.width, range.low ^ sign, 0),
        PackedLogic4::from_aval_bval(profile.width, range.high ^ sign, 0));
  }
  return entries;
}

std::pair<PackedLogic4, PackedLogic4> systemverilog_constraint_domain_bounds(
    const std::span<const PackedLogic4> domain, const bool signed_value) {
  auto lowest = domain.front();
  auto highest = domain.front();
  for (const auto& value : domain) {
    if (value.width() != lowest.width()) continue;
    if (value_less(value, lowest, signed_value)) lowest = value;
    if (value_less(highest, value, signed_value)) highest = value;
  }
  return {std::move(lowest), std::move(highest)};
}

}  // namespace fsim::runtime
