// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/constraint_solver.hpp"
#include "constraint_bounds_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <map>
#include <optional>
#include <charconv>
#include <ranges>
#include <set>
#include <span>
#include <utility>

namespace fsim::runtime {
namespace {

using Operator = SystemVerilogConstraintExpressionOperator;
using Profile = SystemVerilogConstraintVariableProfile;

[[nodiscard]] bool unary_operator(const Operator operation) noexcept {
  return operation == Operator::UnaryPlus
      || operation == Operator::UnaryMinus
      || operation == Operator::BitwiseNot
      || operation == Operator::LogicalNot;
}

[[nodiscard]] bool shift_operator(const Operator operation) noexcept {
  return operation >= Operator::ShiftLeft
      && operation <= Operator::ArithmeticShiftRight;
}

[[nodiscard]] bool binary_operator(const Operator operation) noexcept {
  return (operation >= Operator::Add && operation <= Operator::LogicalOr)
      || shift_operator(operation);
}

// The right operand of a shift and the exponent are self-determined and do
// not take part in the result's type (IEEE 1800-2023 11.4.3, Table 11-21).
[[nodiscard]] bool self_determined_right(const Operator operation) noexcept {
  return shift_operator(operation) || operation == Operator::Power;
}

[[nodiscard]] bool logical_result(const Operator operation) noexcept {
  return operation == Operator::LogicalNot
      || (operation >= Operator::Equal
          && operation <= Operator::LogicalOr);
}

[[nodiscard]] Profile logical_profile() {
  return {
      SystemVerilogConstraintDomainKind::BitVector,
      1,
      false,
      "",
      false,
      support::SystemVerilogBuiltinType::bit};
}

[[nodiscard]] bool names_type(const Profile& profile) {
  return names_constraint_type(profile);
}

[[nodiscard]] Profile common_profile(
    const Profile& left,
    const Profile& right) {
  Profile result;
  result.kind = left.kind == right.kind
      ? left.kind
      : SystemVerilogConstraintDomainKind::BitVector;
  result.width = std::max(left.width, right.width);
  result.signed_value = left.signed_value && right.signed_value;
  const bool same_type = same_constraint_type(left, right);
  result.nominal_type = same_type ? left.nominal_type
                                  : "$constraint-expression";
  result.builtin = same_type ? left.builtin
                             : support::SystemVerilogBuiltinType::none;
  result.nominal_type_id = same_type ? left.nominal_type_id : std::nullopt;
  result.state_property = same_type && left.state_property;
  result.four_state = left.four_state || right.four_state;
  return result;
}

// A value of at most 64 bits as its aval/bval words (0=00, 1=10, X=11,
// Z=01), so the solver's hot evaluations run on machine words.
struct Word {
  std::uint64_t aval{};
  std::uint64_t bval{};
  std::uint64_t mask{};
  [[nodiscard]] std::uint64_t ones() const noexcept {
    return aval & ~bval & mask;
  }
  [[nodiscard]] bool known() const noexcept { return (bval & mask) == 0U; }
};

[[nodiscard]] std::optional<Word> word_of(const PackedLogic4& value) {
  const auto width = value.width();
  if (width == 0U || width > 64U || value.is_logic9()) return std::nullopt;
  const auto aval = value.aval_words();
  const auto bval = value.bval_words();
  const auto mask = width == 64U
      ? ~std::uint64_t{} : (std::uint64_t{1} << width) - 1U;
  return Word{aval.empty() ? 0U : aval[0] & mask,
      bval.empty() ? 0U : bval[0] & mask, mask};
}

[[nodiscard]] PackedLogic4 known_word(
    const std::size_t width, const std::uint64_t value) {
  const auto mask = width == 64U
      ? ~std::uint64_t{} : (std::uint64_t{1} << width) - 1U;
  return PackedLogic4::from_aval_bval(width, value & mask, 0U);
}

[[nodiscard]] bool has_unknown(const PackedLogic4& value) {
  if (const auto word = word_of(value)) return !word->known();
  for (std::size_t index = 0; index < value.width(); ++index) {
    const auto bit = value.get(index);
    if (bit == Logic4::x || bit == Logic4::z) return true;
  }
  return false;
}

[[nodiscard]] PackedLogic4 resized(
    const PackedLogic4& value,
    const std::size_t width,
    const bool sign_extend) {
  if (width == 0) {
    throw std::invalid_argument{
        "constraint expression width must not be zero"};
  }
  if (const auto word = word_of(value); word && width <= 64U) {
    const auto source_width = value.width();
    const auto target_mask = width == 64U
        ? ~std::uint64_t{} : (std::uint64_t{1} << width) - 1U;
    auto aval = word->aval;
    auto bval = word->bval;
    if (width > source_width && sign_extend) {
      const auto high = ~word->mask & target_mask;
      if (((aval >> (source_width - 1U)) & 1U) != 0U) aval |= high;
      if (((bval >> (source_width - 1U)) & 1U) != 0U) bval |= high;
    }
    return PackedLogic4::from_aval_bval(
        width, aval & target_mask, bval & target_mask);
  }
  const auto extension = sign_extend && !value.empty()
      ? value.get(value.width() - 1U)
      : Logic4::zero;
  PackedLogic4 result(width, extension);
  for (std::size_t index = 0;
       index < std::min(width, value.width()); ++index) {
    result.set(index, value.get(index));
  }
  return result;
}

[[nodiscard]] PackedLogic4 negate_known(const PackedLogic4& value) {
  if (const auto word = word_of(value)) {
    return known_word(value.width(), ~word->ones() + 1U);
  }
  PackedLogic4 result(value.width(), Logic4::zero);
  bool carry = true;
  for (std::size_t index = 0; index < value.width(); ++index) {
    const bool inverted = value.get(index) != Logic4::one;
    result.set(index, inverted != carry ? Logic4::one : Logic4::zero);
    carry = inverted && carry;
  }
  return result;
}

[[nodiscard]] PackedLogic4 add_known(
    const PackedLogic4& left,
    const PackedLogic4& right) {
  if (const auto lhs = word_of(left), rhs = word_of(right);
      lhs && rhs && left.width() == right.width()) {
    return known_word(left.width(), lhs->ones() + rhs->ones());
  }
  PackedLogic4 result(left.width(), Logic4::zero);
  bool carry = false;
  for (std::size_t index = 0; index < left.width(); ++index) {
    const bool lhs = left.get(index) == Logic4::one;
    const bool rhs = right.get(index) == Logic4::one;
    result.set(index, (lhs != rhs) != carry
        ? Logic4::one : Logic4::zero);
    carry = (lhs && rhs) || (carry && (lhs || rhs));
  }
  return result;
}

[[nodiscard]] PackedLogic4 multiply_known(
    const PackedLogic4& left,
    const PackedLogic4& right) {
  if (const auto lhs = word_of(left), rhs = word_of(right); lhs && rhs) {
    return known_word(left.width(), lhs->ones() * rhs->ones());
  }
  PackedLogic4 result(left.width(), Logic4::zero);
  for (std::size_t rhs_bit = 0; rhs_bit < right.width(); ++rhs_bit) {
    if (right.get(rhs_bit) != Logic4::one) continue;
    PackedLogic4 shifted(left.width(), Logic4::zero);
    for (std::size_t bit = rhs_bit; bit < left.width(); ++bit) {
      shifted.set(bit, left.get(bit - rhs_bit));
    }
    result = add_known(result, shifted);
  }
  return result;
}

[[nodiscard]] int compare_unsigned(
    const PackedLogic4& left,
    const PackedLogic4& right) {
  if (const auto lhs = word_of(left), rhs = word_of(right);
      lhs && rhs && lhs->known() && rhs->known()
      && left.width() == right.width()) {
    return lhs->aval == rhs->aval ? 0 : lhs->aval > rhs->aval ? 1 : -1;
  }
  for (std::size_t offset = 0; offset < left.width(); ++offset) {
    const auto index = left.width() - offset - 1U;
    if (left.get(index) == right.get(index)) continue;
    return left.get(index) == Logic4::one ? 1 : -1;
  }
  return 0;
}

[[nodiscard]] bool is_zero(const PackedLogic4& value) {
  if (const auto word = word_of(value)) return word->ones() == 0U;
  for (std::size_t index = 0; index < value.width(); ++index) {
    if (value.get(index) == Logic4::one) return false;
  }
  return true;
}

[[nodiscard]] bool is_one(const PackedLogic4& value) {
  if (const auto word = word_of(value)) {
    return word->known() && word->aval == 1U;
  }
  if (value.get(0) != Logic4::one) return false;
  for (std::size_t index = 1; index < value.width(); ++index) {
    if (value.get(index) != Logic4::zero) return false;
  }
  return true;
}

[[nodiscard]] bool is_all_ones(const PackedLogic4& value) {
  if (const auto word = word_of(value)) return word->ones() == word->mask;
  for (std::size_t index = 0; index < value.width(); ++index) {
    if (value.get(index) != Logic4::one) return false;
  }
  return true;
}

[[nodiscard]] PackedLogic4 one_value(const std::size_t width) {
  PackedLogic4 result(width, Logic4::zero);
  result.set(0, Logic4::one);
  return result;
}

[[nodiscard]] PackedLogic4 power_known(
    const PackedLogic4& base,
    const PackedLogic4& exponent,
    const bool signed_exponent) {
  const auto negative = signed_exponent
      && exponent.get(exponent.width() - 1U) == Logic4::one;
  if (negative) {
    if (is_zero(base)) return PackedLogic4(base.width(), Logic4::x);
    if (is_one(base)) return one_value(base.width());
    if (is_all_ones(base)) {
      return exponent.get(0) == Logic4::one
          ? base : one_value(base.width());
    }
    return PackedLogic4(base.width(), Logic4::zero);
  }
  auto result = PackedLogic4(base.width(), Logic4::zero);
  result.set(0, Logic4::one);
  auto factor = base;
  for (std::size_t bit = 0; bit < exponent.width(); ++bit) {
    if (exponent.get(bit) == Logic4::one) {
      result = multiply_known(result, factor);
    }
    if (bit + 1U < exponent.width()) {
      factor = multiply_known(factor, factor);
    }
  }
  return result;
}

[[nodiscard]] std::pair<PackedLogic4, PackedLogic4> divide_unsigned(
    const PackedLogic4& dividend,
    const PackedLogic4& divisor) {
  if (is_zero(divisor)) {
    throw std::invalid_argument{"constraint expression divides by zero"};
  }
  if (const auto lhs = word_of(dividend), rhs = word_of(divisor);
      lhs && rhs && dividend.width() == divisor.width()) {
    return {known_word(dividend.width(), lhs->ones() / rhs->ones()),
        known_word(dividend.width(), lhs->ones() % rhs->ones())};
  }
  PackedLogic4 quotient(dividend.width(), Logic4::zero);
  PackedLogic4 remainder(dividend.width(), Logic4::zero);
  for (std::size_t offset = 0; offset < dividend.width(); ++offset) {
    const auto bit = dividend.width() - offset - 1U;
    for (std::size_t index = remainder.width() - 1U;
         index > 0; --index) {
      remainder.set(index, remainder.get(index - 1U));
    }
    remainder.set(0, dividend.get(bit));
    if (compare_unsigned(remainder, divisor) >= 0) {
      remainder = add_known(remainder, negate_known(divisor));
      quotient.set(bit, Logic4::one);
    }
  }
  return {std::move(quotient), std::move(remainder)};
}

enum class Truth : std::uint8_t { False, True, Unknown };

[[nodiscard]] Truth truth(const PackedLogic4& value) {
  if (const auto word = word_of(value)) {
    return word->ones() != 0U ? Truth::True
        : word->known() ? Truth::False : Truth::Unknown;
  }
  bool unknown = false;
  for (std::size_t index = 0; index < value.width(); ++index) {
    if (value.get(index) == Logic4::one) return Truth::True;
    if (value.get(index) == Logic4::x
        || value.get(index) == Logic4::z) {
      unknown = true;
    }
  }
  return unknown ? Truth::Unknown : Truth::False;
}

[[nodiscard]] PackedLogic4 truth_value(const Truth value) {
  return PackedLogic4(
      1,
      value == Truth::True
          ? Logic4::one
          : value == Truth::False ? Logic4::zero : Logic4::x);
}

[[nodiscard]] PackedLogic4 bitwise(
    const Operator operation,
    const PackedLogic4& left,
    const PackedLogic4& right) {
  if (const auto lhs = word_of(left), rhs = word_of(right);
      lhs && rhs && left.width() == right.width()) {
    const auto mask = lhs->mask;
    const auto left_one = lhs->ones();
    const auto right_one = rhs->ones();
    const auto left_zero = ~lhs->aval & ~lhs->bval & mask;
    const auto right_zero = ~rhs->aval & ~rhs->bval & mask;
    std::uint64_t one{};
    std::uint64_t zero{};
    if (operation == Operator::BitwiseAnd) {
      one = left_one & right_one;
      zero = left_zero | right_zero;
    } else if (operation == Operator::BitwiseOr) {
      one = left_one | right_one;
      zero = left_zero & right_zero;
    } else {
      const auto known = (left_one | left_zero) & (right_one | right_zero);
      one = known & (left_one ^ right_one);
      zero = known & ~one;
    }
    const auto unknown = mask & ~(one | zero);
    return PackedLogic4::from_aval_bval(
        left.width(), one | unknown, unknown);
  }
  PackedLogic4 result(left.width(), Logic4::x);
  for (std::size_t index = 0; index < left.width(); ++index) {
    const auto lhs = left.get(index);
    const auto rhs = right.get(index);
    if (operation == Operator::BitwiseAnd) {
      result.set(index,
          lhs == Logic4::zero || rhs == Logic4::zero
              ? Logic4::zero
              : lhs == Logic4::one && rhs == Logic4::one
                  ? Logic4::one : Logic4::x);
    } else if (operation == Operator::BitwiseOr) {
      result.set(index,
          lhs == Logic4::one || rhs == Logic4::one
              ? Logic4::one
              : lhs == Logic4::zero && rhs == Logic4::zero
                  ? Logic4::zero : Logic4::x);
    } else {
      result.set(index,
          (lhs == Logic4::zero || lhs == Logic4::one)
              && (rhs == Logic4::zero || rhs == Logic4::one)
          ? (lhs == rhs ? Logic4::zero : Logic4::one)
          : Logic4::x);
    }
  }
  return result;
}

[[nodiscard]] PackedLogic4 comparison(
    const Operator operation,
    const PackedLogic4& left,
    const PackedLogic4& right,
    const bool signed_values) {
  if (operation == Operator::CaseEqual
      || operation == Operator::CaseNotEqual) {
    const auto equal = left == right;
    return truth_value((operation == Operator::CaseEqual) == equal
        ? Truth::True : Truth::False);
  }
  if (has_unknown(left) || has_unknown(right)) {
    return truth_value(Truth::Unknown);
  }
  auto order = compare_unsigned(left, right);
  if (signed_values) {
    const auto left_negative = left.get(left.width() - 1U) == Logic4::one;
    const auto right_negative = right.get(right.width() - 1U) == Logic4::one;
    if (left_negative != right_negative) order = left_negative ? -1 : 1;
  }
  bool result{};
  switch (operation) {
    case Operator::Equal: result = order == 0; break;
    case Operator::NotEqual: result = order != 0; break;
    case Operator::Less: result = order < 0; break;
    case Operator::LessEqual: result = order <= 0; break;
    case Operator::Greater: result = order > 0; break;
    case Operator::GreaterEqual: result = order >= 0; break;
    default: throw std::logic_error{"invalid constraint comparison"};
  }
  return truth_value(result ? Truth::True : Truth::False);
}

[[nodiscard]] PackedLogic4 arithmetic(
    const Operator operation,
    PackedLogic4 left,
    PackedLogic4 right,
    const bool signed_values,
    const bool signed_exponent) {
  if (has_unknown(left) || has_unknown(right)) {
    return PackedLogic4(left.width(), Logic4::x);
  }
  // Division or modulus by zero yields x (IEEE 1800-2017 11.4.2).
  if ((operation == Operator::Divide || operation == Operator::Modulo)
      && is_zero(right)) {
    return PackedLogic4(left.width(), Logic4::x);
  }
  if (operation == Operator::Add) return add_known(left, right);
  if (operation == Operator::Subtract) {
    return add_known(left, negate_known(right));
  }
  if (operation == Operator::Multiply) return multiply_known(left, right);
  if (operation == Operator::Power) {
    // The exponent is self-determined (11.4.3): its own signedness
    // decides whether it is negative.
    return power_known(left, right, signed_exponent);
  }
  bool left_negative = false;
  bool right_negative = false;
  if (signed_values) {
    left_negative = left.get(left.width() - 1U) == Logic4::one;
    right_negative = right.get(right.width() - 1U) == Logic4::one;
    if (left_negative) left = negate_known(left);
    if (right_negative) right = negate_known(right);
  }
  auto [quotient, remainder] = divide_unsigned(left, right);
  if (left_negative != right_negative) quotient = negate_known(quotient);
  if (left_negative) remainder = negate_known(remainder);
  return operation == Operator::Divide ? quotient : remainder;
}

// The shift amount is self-determined and unsigned; an x or z amount
// makes the whole result x (IEEE 1800-2017 11.4.10).
[[nodiscard]] PackedLogic4 shift(
    const Operator operation,
    const PackedLogic4& value,
    const PackedLogic4& amount,
    const bool signed_value) {
  const auto width = value.width();
  if (has_unknown(amount)) return PackedLogic4(width, Logic4::x);
  std::size_t distance{};
  for (std::size_t index = amount.width(); index-- > 0;) {
    if (distance > width) break;
    distance = distance * 2U + (amount.get(index) == Logic4::one ? 1U : 0U);
  }
  const auto fill = operation == Operator::ArithmeticShiftRight
          && signed_value && width != 0U
      ? value.get(width - 1U) : Logic4::zero;
  PackedLogic4 result(width, fill);
  for (std::size_t index = 0; index < width; ++index) {
    if (operation == Operator::ShiftLeft) {
      if (index >= distance) result.set(index, value.get(index - distance));
    } else if (distance < width - index) {
      result.set(index, value.get(index + distance));
    }
  }
  return result;
}

// The width and sign an operand is evaluated in.
struct Type {
  std::size_t width{};
  bool signed_value{};
  friend bool operator==(const Type&, const Type&) = default;
};

[[nodiscard]] Type type_of(const Profile& profile) noexcept {
  return {profile.width, profile.signed_value};
}

using Node = SystemVerilogConstraintExpressionNode;

// Whether a node takes its context's type and passes it on to its
// context-determined operands (IEEE 1800-2023 11.6.1, Table 11-21); any
// other node is evaluated in its own type and its value converted.
[[nodiscard]] bool context_determined(const Operator operation) noexcept {
  return operation == Operator::UnaryMinus
      || operation == Operator::BitwiseNot
      || operation == Operator::Conditional
      || (operation >= Operator::Add && operation <= Operator::BitwiseXor)
      || shift_operator(operation);
}

// The type operand `position` of `node` is evaluated in, when `node` itself
// is evaluated in `type` (IEEE 1800-2023 11.6.1, 11.8.1, 11.8.2). This is
// the only place that rule is written for constraints.
[[nodiscard]] Type operand_type(const std::vector<Node>& nodes,
    const Node& node, const std::size_t position, const Type type) {
  const auto self = [&](const std::size_t at) {
    return type_of(nodes[node.operands[at]].profile);
  };
  if (node.operation == Operator::Convert) {
    // A cast's operand is assigned to the target type (6.24.1, 10.7).
    const auto own = self(0);
    return {std::max(own.width, node.profile.width), own.signed_value};
  }
  if (node.operation >= Operator::Equal
      && node.operation <= Operator::GreaterEqual) {
    // The two sides of a comparison are each other's context.
    const auto left = self(0);
    const auto right = self(1);
    return {std::max(left.width, right.width),
        left.signed_value && right.signed_value};
  }
  if (!context_determined(node.operation)
      || (node.operation == Operator::Conditional && position == 0U)
      || (self_determined_right(node.operation) && position == 1U)) {
    return self(position);
  }
  return type;
}

// The value of an operator over operands of the types it evaluates them in.
template <typename Value, typename OperandProfile>
[[nodiscard]] PackedLogic4 evaluate_operator(const Node& node,
    const Value& value, const OperandProfile& profile) {
  const auto arity = node.operands.size();
  if (node.operation == Operator::Conditional ? arity != 3U
      : binary_operator(node.operation)       ? arity != 2U
      : node.operation == Operator::Convert || unary_operator(node.operation)
      ? arity != 1U : true) {
    throw std::invalid_argument{
        "constraint expression has an invalid operator or arity"};
  }
  const auto same_width = [&](const std::size_t position,
                              const std::size_t width) {
    if (value(position).width() != width) {
      throw std::invalid_argument{
          "constraint expression operand is not of its operator's width"};
    }
  };
  switch (node.operation) {
    case Operator::Convert:
      return resized(value(0), node.profile.width, profile(0).signed_value);
    case Operator::UnaryMinus:
      same_width(0, node.profile.width);
      return has_unknown(value(0))
          ? PackedLogic4(node.profile.width, Logic4::x)
          : negate_known(value(0));
    case Operator::BitwiseNot: {
      same_width(0, node.profile.width);
      return bitwise(Operator::BitwiseXor, value(0),
          PackedLogic4(node.profile.width, Logic4::one));
    }
    case Operator::LogicalNot: {
      const auto state = truth(value(0));
      return truth_value(state == Truth::True ? Truth::False
              : state == Truth::False ? Truth::True : Truth::Unknown);
    }
    case Operator::LogicalAnd:
    case Operator::LogicalOr: {
      const auto left = truth(value(0));
      const auto right = truth(value(1));
      const auto absorbing = node.operation == Operator::LogicalAnd
          ? Truth::False : Truth::True;
      return truth_value(left == absorbing || right == absorbing ? absorbing
              : left == Truth::Unknown || right == Truth::Unknown
              ? Truth::Unknown : left);
    }
    case Operator::Conditional: {
      same_width(1, node.profile.width);
      same_width(2, node.profile.width);
      const auto condition = truth(value(0));
      if (condition != Truth::Unknown) {
        return value(condition == Truth::True ? 1U : 2U);
      }
      PackedLogic4 result(node.profile.width, Logic4::x);
      for (std::size_t index = 0; index < result.width(); ++index) {
        if (value(1).get(index) == value(2).get(index)) {
          result.set(index, value(1).get(index));
        }
      }
      return result;
    }
    default: break;
  }
  if (shift_operator(node.operation)) {
    same_width(0, node.profile.width);
    return shift(node.operation, value(0), value(1),
        node.profile.signed_value);
  }
  if (node.operation >= Operator::Equal
      && node.operation <= Operator::GreaterEqual) {
    same_width(1, value(0).width());
    return comparison(node.operation, value(0), value(1),
        profile(0).signed_value);
  }
  same_width(0, node.profile.width);
  if (node.operation != Operator::Power) same_width(1, node.profile.width);
  if (node.operation >= Operator::BitwiseAnd) {
    return bitwise(node.operation, value(0), value(1));
  }
  return arithmetic(node.operation, value(0), value(1),
      node.profile.signed_value, profile(1).signed_value);
}

}  // namespace

SystemVerilogConstraintExpression settled_systemverilog_constraint_expression(
    const SystemVerilogConstraintExpression& expression) {
  const auto& nodes = expression.nodes;
  const auto root = expression.root;
  // The types each node is wanted in, and the node holding it in each.
  struct Wanted {
    Type type;
    std::size_t node{};
  };
  std::vector<std::vector<Wanted>> wanted(nodes.size());
  const auto want = [&](const std::size_t id, const Type type) {
    auto& types = wanted[id];
    if (std::ranges::find(types, type, &Wanted::type) == types.end()) {
      types.push_back({type, 0U});
    }
  };
  // Operands precede their users, so one pass down reaches every node after
  // all of its users.
  want(root, type_of(nodes[root].profile));
  for (auto id = root + 1U; id-- > 0U;) {
    const auto& node = nodes[id];
    if (node.operands.empty()) continue;
    for (std::size_t at = 0; at < wanted[id].size(); ++at) {
      const auto type = wanted[id][at].type;
      for (std::size_t position = 0; position < node.operands.size();
           ++position) {
        want(node.operands[position],
            operand_type(nodes, node, position, type));
      }
    }
  }
  std::vector<Node> result;
  result.reserve(nodes.size());
  const auto emit = [&](Node node, const Type type) {
    if (type_of(node.profile) != type) {
      node.profile.kind = SystemVerilogConstraintDomainKind::BitVector;
      node.profile.width = type.width;
      node.profile.signed_value = type.signed_value;
      node.profile.nominal_type = "$constraint-expression";
      node.profile.nominal_type_id.reset();
      node.profile.builtin = support::SystemVerilogBuiltinType::none;
      node.profile.state_property = false;
    }
    const auto operand = [&](const std::size_t position) -> const Node& {
      return result[node.operands[position]];
    };
    if (node.operation == Operator::Convert
        && type_of(operand(0).profile) == type) {
      return node.operands[0];
    }
    if (node.operation == Operator::Conditional
        && operand(0).operation == Operator::Constant) {
      const auto condition = truth(operand(0).constant);
      if (condition != Truth::Unknown) {
        return node.operands[condition == Truth::True ? 1U : 2U];
      }
    }
    if (!node.operands.empty()
        && std::ranges::all_of(node.operands, [&](const auto id) {
             return result[id].operation == Operator::Constant;
           })) {
      node.constant = evaluate_operator(node,
          [&](const std::size_t position) -> const PackedLogic4& {
            return operand(position).constant;
          },
          [&](const std::size_t position) -> const auto& {
            return operand(position).profile;
          });
      node.operation = Operator::Constant;
      node.operands.clear();
    }
    result.push_back(std::move(node));
    return result.size() - 1U;
  };
  const auto converted = [&](const std::size_t id, const Type type) {
    Node node;
    node.operation = Operator::Convert;
    node.profile = result[id].profile;
    node.operands = {id};
    return emit(std::move(node), type);
  };
  for (std::size_t id = 0; id <= root; ++id) {
    const auto& node = nodes[id];
    const auto own = type_of(node.profile);
    const auto copy = [&](const Type type) {
      auto settled_node = node;
      for (std::size_t position = 0; position < node.operands.size();
           ++position) {
        const auto operand = node.operands[position];
        settled_node.operands[position] = std::ranges::find(wanted[operand],
            operand_type(nodes, node, position, type), &Wanted::type)->node;
      }
      return emit(std::move(settled_node), type);
    };
    std::optional<std::size_t> own_node;
    for (auto& [type, settled_id] : wanted[id]) {
      if (context_determined(node.operation)) {
        settled_id = copy(type);
        continue;
      }
      if (node.fill) {
        // `'1` sets every bit of its context (IEEE 1800-2023 5.7.1).
        auto filled = node;
        filled.constant = PackedLogic4(type.width, node.constant.get(0));
        settled_id = emit(std::move(filled), type);
        continue;
      }
      if (!own_node) own_node = copy(own);
      settled_id = *own_node;
      if (type == own) continue;
      // The value takes the sign of its context first and is then extended
      // by that sign (11.8.2).
      if (own.signed_value != type.signed_value) {
        settled_id = converted(settled_id, {own.width, type.signed_value});
      }
      if (own.width != type.width) settled_id = converted(settled_id, type);
    }
  }
  SystemVerilogConstraintExpression settled{
      std::move(result), wanted[root].front().node};
  sort_systemverilog_constraint_nodes(settled);
  return settled;
}

void sort_systemverilog_constraint_nodes(
    SystemVerilogConstraintExpression& expression) {
  auto& nodes = expression.nodes;
  std::vector<std::optional<std::size_t>> renumbered(nodes.size());
  std::vector<Node> sorted;
  sorted.reserve(nodes.size());
  std::vector<std::pair<std::size_t, std::size_t>> stack{
      {expression.root, 0U}};
  while (!stack.empty()) {
    auto& [id, next] = stack.back();
    if (next < nodes[id].operands.size()) {
      const auto operand = nodes[id].operands[next++];
      if (!renumbered[operand]) stack.emplace_back(operand, 0U);
      continue;
    }
    if (!renumbered[id]) {
      auto node = std::move(nodes[id]);
      for (auto& operand : node.operands) operand = *renumbered[operand];
      renumbered[id] = sorted.size();
      sorted.push_back(std::move(node));
    }
    stack.pop_back();
  }
  nodes = std::move(sorted);
  expression.root = nodes.size() - 1U;
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::append(
    SystemVerilogConstraintExpressionNode node) {
  const auto id = nodes_.size();
  nodes_.push_back(std::move(node));
  return id;
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::variable(
    const SystemVerilogConstraintVariableId variable,
    SystemVerilogConstraintVariableProfile profile) {
  if (profile.width == 0 || !names_type(profile)) {
    throw std::invalid_argument{
        "constraint expression variable requires an exact profile"};
  }
  SystemVerilogConstraintExpressionNode node;
  node.operation = Operator::Variable;
  node.profile = std::move(profile);
  node.variable = variable;
  return append(std::move(node));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::constant(
    PackedLogic4 value,
    SystemVerilogConstraintVariableProfile profile) {
  if (profile.width == 0 || profile.width != value.width()
      || !names_type(profile) || value.is_logic9()) {
    throw std::invalid_argument{
        "constraint expression constant does not match its exact profile"};
  }
  SystemVerilogConstraintExpressionNode node;
  node.operation = Operator::Constant;
  node.profile = std::move(profile);
  node.constant = std::move(value);
  return append(std::move(node));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::unary(
    const SystemVerilogConstraintExpressionOperator operation,
    const SystemVerilogConstraintExpressionId operand) {
  if (!unary_operator(operation) || operand >= nodes_.size()) {
    throw std::invalid_argument{"invalid unary constraint expression"};
  }
  // `+a` is `a`: its operand is context-determined (Table 11-21).
  if (operation == Operator::UnaryPlus) return operand;
  SystemVerilogConstraintExpressionNode node;
  node.operation = operation;
  node.profile = logical_result(operation)
      ? logical_profile() : nodes_[operand].profile;
  node.operands = {operand};
  return append(std::move(node));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::binary(
    const SystemVerilogConstraintExpressionOperator operation,
    const SystemVerilogConstraintExpressionId left,
    const SystemVerilogConstraintExpressionId right) {
  if (!binary_operator(operation)
      || left >= nodes_.size() || right >= nodes_.size()) {
    throw std::invalid_argument{"invalid binary constraint expression"};
  }
  SystemVerilogConstraintExpressionNode node;
  node.operation = operation;
  // A shift and a power have the left operand's type (Table 11-21).
  node.profile = logical_result(operation)
      ? logical_profile()
      : self_determined_right(operation)
          ? nodes_[left].profile
          : common_profile(nodes_[left].profile, nodes_[right].profile);
  node.operands = {left, right};
  return append(std::move(node));
}

namespace {

// A count, an index or a size: `int`.
[[nodiscard]] SystemVerilogConstraintVariableProfile index_profile() {
  return {SystemVerilogConstraintDomainKind::Integer, 32, true,
      std::string{}, false, support::SystemVerilogBuiltinType::int_type};
}

[[nodiscard]] SystemVerilogConstraintVariableProfile truth_profile() {
  return {SystemVerilogConstraintDomainKind::BitVector, 1, false,
      std::string{}, false, support::SystemVerilogBuiltinType::bit};
}

[[nodiscard]] std::optional<SystemVerilogConstraintVariableProfile>
integral_cast_profile(const support::SystemVerilogBuiltinType type) {
  using Kind = SystemVerilogConstraintDomainKind;
  using Builtin = support::SystemVerilogBuiltinType;
  const auto profile = [&](const Kind kind, const std::size_t width,
                           const bool signed_value, const bool four_state,
                           const Builtin builtin) {
    return SystemVerilogConstraintVariableProfile{kind, width, signed_value,
        std::string{}, four_state, builtin};
  };
  switch (type) {
  case Builtin::int_type:
    return profile(Kind::Integer, 32, true, false, Builtin::int_type);
  case Builtin::integer:
    return profile(Kind::Integer, 32, true, true, Builtin::integer);
  case Builtin::shortint:
    return profile(Kind::Integer, 16, true, false, Builtin::shortint);
  case Builtin::longint:
    return profile(Kind::Integer, 64, true, false, Builtin::longint);
  case Builtin::byte:
    return profile(Kind::Integer, 8, true, false, Builtin::byte);
  case Builtin::bit:
    return profile(Kind::BitVector, 1, false, false, Builtin::bit);
  case Builtin::logic:
  case Builtin::reg:
    return profile(Kind::BitVector, 1, false, true, Builtin::logic);
  default: return std::nullopt;
  }
}

// `width` bits with only bit `bit` set.
[[nodiscard]] PackedLogic4 one_bit(
    const std::size_t width, const std::size_t bit) {
  PackedLogic4 result(width, Logic4::zero);
  result.set(bit, Logic4::one);
  return result;
}

}  // namespace

std::optional<SystemVerilogConstraintExpressionId>
SystemVerilogConstraintExpressionBuilder::unary(
    const std::string_view spelling,
    const SystemVerilogConstraintExpressionId operand) {
  if (spelling == "+") return unary(Operator::UnaryPlus, operand);
  if (spelling == "-") return unary(Operator::UnaryMinus, operand);
  if (spelling == "~") return unary(Operator::BitwiseNot, operand);
  if (spelling == "!") return unary(Operator::LogicalNot, operand);
  // The reductions (11.4.9).
  const auto type = profile(operand);
  const bool any = spelling == "|" || spelling == "~|";
  const bool all = spelling == "&" || spelling == "~&";
  const bool odd = spelling == "^" || spelling == "~^" || spelling == "^~";
  if (!any && !all && !odd) return std::nullopt;
  const auto reduced = odd
      ? resize(*system_function(support::SystemTf::countones,
                   std::span{&operand, 1U}),
            truth_profile())
      : binary(any ? Operator::NotEqual : Operator::Equal, operand,
            constant(PackedLogic4(type.width,
                         any ? Logic4::zero : Logic4::one), type));
  return spelling.size() == 2U ? unary(Operator::LogicalNot, reduced)
                               : reduced;
}

std::optional<SystemVerilogConstraintExpressionId>
SystemVerilogConstraintExpressionBuilder::binary(
    const std::string_view spelling,
    const SystemVerilogConstraintExpressionId left,
    const SystemVerilogConstraintExpressionId right) {
  if (spelling == "~^" || spelling == "^~") {
    return unary(Operator::BitwiseNot,
        binary(Operator::BitwiseXor, left, right));
  }
  const auto operation = [&]() -> std::optional<Operator> {
    if (spelling == "+") return Operator::Add;
    if (spelling == "-") return Operator::Subtract;
    if (spelling == "*") return Operator::Multiply;
    if (spelling == "**") return Operator::Power;
    if (spelling == "/") return Operator::Divide;
    if (spelling == "%") return Operator::Modulo;
    if (spelling == "&") return Operator::BitwiseAnd;
    if (spelling == "|") return Operator::BitwiseOr;
    if (spelling == "^") return Operator::BitwiseXor;
    if (spelling == "==") return Operator::Equal;
    if (spelling == "!=") return Operator::NotEqual;
    if (spelling == "===") return Operator::CaseEqual;
    if (spelling == "!==") return Operator::CaseNotEqual;
    if (spelling == "<") return Operator::Less;
    if (spelling == "<=") return Operator::LessEqual;
    if (spelling == ">") return Operator::Greater;
    if (spelling == ">=") return Operator::GreaterEqual;
    if (spelling == "&&") return Operator::LogicalAnd;
    if (spelling == "||") return Operator::LogicalOr;
    if (spelling == "<<" || spelling == "<<<") return Operator::ShiftLeft;
    if (spelling == ">>") return Operator::ShiftRight;
    if (spelling == ">>>") return Operator::ArithmeticShiftRight;
    return std::nullopt;
  }();
  if (!operation) return std::nullopt;
  return binary(*operation, left, right);
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::concatenation(
    const std::span<const SystemVerilogConstraintExpressionId> parts) {
  SystemVerilogConstraintVariableProfile result_type{
      SystemVerilogConstraintDomainKind::BitVector, 0, false, std::string{},
      false, support::SystemVerilogBuiltinType::logic};
  for (const auto part : parts) {
    result_type.width += profile(part).width;
    result_type.four_state |= profile(part).four_state;
  }
  if (parts.empty()) {
    throw std::invalid_argument{"empty constraint concatenation"};
  }
  // The sum of the parts, each multiplied by the weight of its lowest bit.
  auto low = result_type.width;
  std::optional<SystemVerilogConstraintExpressionId> result;
  for (const auto part : parts) {
    auto type = profile(part);
    low -= type.width;
    type.signed_value = false;
    const auto placed = binary(Operator::Multiply,
        resize(resize(part, std::move(type)), result_type),
        constant(one_bit(result_type.width, low), result_type));
    result = result ? binary(Operator::Add, *result, placed) : placed;
  }
  return *result;
}

bool SystemVerilogConstraintExpressionBuilder::has_system_function(
    const support::SystemTf function) noexcept {
  using enum support::SystemTf;
  return function == bits || function == clog2
      || function == signed_conversion || function == unsigned_conversion
      || function == countbits || function == countones
      || function == onehot || function == onehot0;
}

std::optional<SystemVerilogConstraintExpressionId>
SystemVerilogConstraintExpressionBuilder::system_function(
    const support::SystemTf function,
    const std::span<const SystemVerilogConstraintExpressionId> arguments) {
  using enum support::SystemTf;
  if (!has_system_function(function) || arguments.empty()
      || (function == countbits) != (arguments.size() > 1U)) {
    return std::nullopt;
  }
  const auto operand = arguments.front();
  const auto type = profile(operand);
  const auto number = [&](const std::size_t value) {
    return constant(PackedLogic4::from_aval_bval(32, value, 0),
        index_profile());
  };
  if (function == bits) return number(type.width);
  if (function == signed_conversion || function == unsigned_conversion) {
    auto converted = type;
    converted.signed_value = function == signed_conversion;
    return resize(operand, std::move(converted));
  }
  // The number of bits `counted` gives a truth value for.
  const auto count = [&](const auto& counted) {
    std::optional<SystemVerilogConstraintExpressionId> result;
    for (std::size_t bit = 0; bit < type.width; ++bit) {
      const auto one = resize(
          counted(constant(one_bit(type.width, bit), type)), index_profile());
      result = result ? binary(Operator::Add, *result, one) : one;
    }
    return *result;
  };
  if (function == clog2) {
    // The powers of two below the argument, read as unsigned.
    auto plain = type;
    plain.signed_value = false;
    const auto value = resize(operand, plain);
    return count([&](const SystemVerilogConstraintExpressionId power) {
      return binary(Operator::Greater, value, resize(power, plain));
    });
  }
  const auto ones = count([&](const SystemVerilogConstraintExpressionId mask) {
    return binary(Operator::NotEqual,
        binary(Operator::BitwiseAnd, operand, mask),
        constant(PackedLogic4(type.width, Logic4::zero), type));
  });
  if (function == countones) return ones;
  if (function == onehot) return binary(Operator::Equal, ones, number(1U));
  if (function == onehot0) return binary(Operator::LessEqual, ones, number(1U));
  // $countbits counts the bits equal to any control bit; a two-state value
  // has only '0 and '1 bits.
  bool count_one{};
  bool count_zero{};
  for (const auto control : arguments.subspan(1U)) {
    const auto& node = nodes_[control];
    if (node.operation != Operator::Constant) return std::nullopt;
    count_one |= node.constant.get(0) == Logic4::one;
    count_zero |= node.constant.get(0) == Logic4::zero;
  }
  if (count_one && count_zero) return number(type.width);
  if (count_one) return ones;
  return count_zero ? binary(Operator::Subtract, number(type.width), ones)
                    : number(0U);
}

std::optional<SystemVerilogConstraintExpressionId>
SystemVerilogConstraintExpressionBuilder::cast(
    const support::SystemVerilogCastTarget target,
    const support::SystemVerilogBuiltinType builtin, const std::size_t width,
    const SystemVerilogConstraintExpressionId operand) {
  using Target = support::SystemVerilogCastTarget;
  auto type = profile(operand);
  if (width > 4096U) return std::nullopt;
  if (target == Target::signed_type || target == Target::unsigned_type) {
    type.signed_value = target == Target::signed_type;
    if (width != 0U) type.width = width;
  } else if (target == Target::size && width != 0U) {
    type.width = width;
  } else if (auto scalar = target == Target::builtin
                 ? integral_cast_profile(builtin) : std::nullopt) {
    type = std::move(*scalar);
  } else {
    return std::nullopt;
  }
  return resize(operand, std::move(type));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::resize(
    const SystemVerilogConstraintExpressionId operand,
    SystemVerilogConstraintVariableProfile profile) {
  if (operand >= nodes_.size() || profile.width == 0U) {
    throw std::invalid_argument{"invalid constraint expression conversion"};
  }
  SystemVerilogConstraintExpressionNode node;
  node.operation = Operator::Convert;
  node.profile = std::move(profile);
  node.operands = {operand};
  return append(std::move(node));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::fill(const Logic4 value) {
  SystemVerilogConstraintExpressionNode node;
  node.operation = Operator::Constant;
  node.profile = logical_profile();
  node.profile.four_state = value == Logic4::x || value == Logic4::z;
  node.constant = PackedLogic4(1, value);
  node.fill = true;
  return append(std::move(node));
}

const SystemVerilogConstraintVariableProfile&
SystemVerilogConstraintExpressionBuilder::profile(
    const SystemVerilogConstraintExpressionId expression) const {
  if (expression >= nodes_.size()) {
    throw std::invalid_argument{"constraint expression node does not exist"};
  }
  return nodes_[expression].profile;
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::conditional(
    const SystemVerilogConstraintExpressionId condition,
    const SystemVerilogConstraintExpressionId when_true,
    const SystemVerilogConstraintExpressionId when_false) {
  if (condition >= nodes_.size() || when_true >= nodes_.size()
      || when_false >= nodes_.size()) {
    throw std::invalid_argument{"invalid conditional constraint expression"};
  }
  SystemVerilogConstraintExpressionNode node;
  node.operation = Operator::Conditional;
  node.profile = common_profile(
      nodes_[when_true].profile, nodes_[when_false].profile);
  node.operands = {condition, when_true, when_false};
  return append(std::move(node));
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::implication(
    const SystemVerilogConstraintExpressionId antecedent,
    const SystemVerilogConstraintExpressionId consequent) {
  if (antecedent >= nodes_.size() || consequent >= nodes_.size()) {
    throw std::invalid_argument{"invalid constraint implication"};
  }
  const auto inverted = unary(Operator::LogicalNot, antecedent);
  return binary(Operator::LogicalOr, inverted, consequent);
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::conditional_constraint(
    const SystemVerilogConstraintExpressionId condition,
    const SystemVerilogConstraintExpressionId when_true,
    const std::optional<SystemVerilogConstraintExpressionId> when_false) {
  if (!when_false) return implication(condition, when_true);
  return conditional(condition, when_true, *when_false);
}

SystemVerilogConstraintExpressionId
SystemVerilogConstraintExpressionBuilder::conjunction(
    const std::span<const SystemVerilogConstraintExpressionId> predicates) {
  if (predicates.empty()) {
    return constant(PackedLogic4(1, Logic4::one), logical_profile());
  }
  if (std::ranges::any_of(
          predicates, [&](const auto predicate) {
            return predicate >= nodes_.size();
          })) {
    throw std::invalid_argument{
        "constraint conjunction references an invalid predicate"};
  }
  auto result = predicates.front();
  for (const auto predicate : predicates.subspan(1)) {
    result = binary(Operator::LogicalAnd, result, predicate);
  }
  return result;
}

SystemVerilogConstraintExpression
SystemVerilogConstraintExpressionBuilder::finish(
    const SystemVerilogConstraintExpressionId root) && {
  if (root >= nodes_.size()) {
    throw std::invalid_argument{"constraint expression root is invalid"};
  }
  return settled_systemverilog_constraint_expression(
      {std::move(nodes_), root});
}

namespace {

// With `partial`, an unassigned variable reads as all X. Evaluation is
// X-pessimistic, so a known result holds for every completion.
[[nodiscard]] PackedLogic4 evaluate_graph(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment,
    const bool partial,
    std::vector<PackedLogic4>* const node_values = nullptr) {
  if (expression.nodes.empty() || expression.root >= expression.nodes.size()) {
    throw std::invalid_argument{"constraint expression graph has no root"};
  }
  std::vector<PackedLogic4> values;
  values.reserve(expression.nodes.size());
  for (std::size_t id = 0; id < expression.nodes.size(); ++id) {
    const auto& node = expression.nodes[id];
    for (const auto operand : node.operands) {
      if (operand >= id) {
        throw std::invalid_argument{
            "constraint expression operand is not source ordered"};
      }
    }
    if (node.operation == Operator::Variable) {
      const auto& assigned_profile = assignment.profile(node.variable);
      // A non-random (state) property carries only its storage profile; the
      // constraint reads its value as the property's declared type (IEEE
      // 1800-2017 18.3).
      const bool state_variable
          = assigned_profile.state_property
          || assigned_profile.builtin
              == support::SystemVerilogBuiltinType::integer;
      if (assigned_profile.width != node.profile.width
          || (!state_variable
              && (assigned_profile.kind != node.profile.kind
                  || assigned_profile.signed_value
                      != node.profile.signed_value
                  || !same_constraint_type(
                      assigned_profile, node.profile)
                  || assigned_profile.four_state
                      != node.profile.four_state))) {
        throw std::invalid_argument{
            "constraint expression variable profile does not match the solver"};
      }
      if (partial && !assignment.assigned(node.variable)) {
        values.emplace_back(node.profile.width, Logic4::x);
        continue;
      }
      values.push_back(assignment.value(node.variable));
      continue;
    }
    if (node.operation == Operator::Constant) {
      if (node.constant.width() != node.profile.width) {
        throw std::invalid_argument{
            "constraint expression constant width is corrupt"};
      }
      values.push_back(node.constant);
      continue;
    }
    values.push_back(evaluate_operator(node,
        [&](const std::size_t position) -> const PackedLogic4& {
          return values[node.operands[position]];
        },
        [&](const std::size_t position) -> const auto& {
          return expression.nodes[node.operands[position]].profile;
        }));
  }
  auto root = values[expression.root];
  if (node_values != nullptr) {
    *node_values = std::move(values);
  }
  return root;
}

// The values a node may take under every completion of a partial
// assignment, as a range of its value read with its profile's signedness.
// An unbounded range admits every value.
struct Bounds {
  bool bounded{};
  __int128 low{};
  __int128 high{};
};

[[nodiscard]] Bounds full_bounds() { return {}; }

[[nodiscard]] Bounds bounds_range(
    const std::size_t width, const bool signed_value) {
  if (width == 0U || width > 64U) return full_bounds();
  const __int128 span = static_cast<__int128>(1) << width;
  return signed_value ? Bounds{true, -(span / 2), span / 2 - 1}
                      : Bounds{true, 0, span - 1};
}

// The same values read at `width` bits with `signed_value`: a value
// outside that range wraps, so only an exact one stays bounded.
[[nodiscard]] Bounds bounds_as(
    const Bounds& value, const std::size_t width, const bool signed_value) {
  const auto range = bounds_range(width, signed_value);
  if (!value.bounded || !range.bounded) return range;
  if (value.low >= range.low && value.high <= range.high) return value;
  // Values that wrap by the same number of periods keep their distance.
  const __int128 span = static_cast<__int128>(1) << width;
  const auto length = value.high - value.low;
  if (length >= span) return range;
  __int128 wrapped = value.low % span;
  if (wrapped < 0) wrapped += span;
  if (signed_value && wrapped > range.high) wrapped -= span;
  return wrapped + length > range.high
      ? range : Bounds{true, wrapped, wrapped + length};
}

// A known value of at most 64 bits, read with `signed_value`.
[[nodiscard]] std::optional<__int128> known_integer(
    const PackedLogic4& value, const bool signed_value) {
  const auto word = word_of(value);
  if (!word || !word->known()) return std::nullopt;
  __int128 result = word->aval;
  const auto width = value.width();
  if (signed_value && ((word->aval >> (width - 1U)) & 1U) != 0U) {
    result -= static_cast<__int128>(1) << width;
  }
  return result;
}

[[nodiscard]] Truth bounds_truth(const Bounds& value) {
  if (!value.bounded) return Truth::Unknown;
  if (value.low == 0 && value.high == 0) return Truth::False;
  return value.low > 0 || value.high < 0 ? Truth::True : Truth::Unknown;
}

[[nodiscard]] Bounds truth_bounds(const Truth value) {
  return value == Truth::True ? Bounds{true, 1, 1}
      : value == Truth::False ? Bounds{true, 0, 0}
                              : Bounds{true, 0, 1};
}

// The bits every value of a range shares, from the top: `ones` and `zeros`.
// Nothing for a range that crosses zero in a signed type.
struct SharedBits {
  std::uint64_t ones{};
  std::uint64_t zeros{};
};
[[nodiscard]] std::optional<SharedBits> shared_bits(
    const Bounds& value, const std::size_t width) {
  if (!value.bounded || width == 0U || width > 64U
      || (value.low < 0 && value.high >= 0)) {
    return std::nullopt;
  }
  const auto mask = width == 64U ? ~std::uint64_t{}
                                 : (std::uint64_t{1} << width) - 1U;
  const auto low = static_cast<std::uint64_t>(value.low) & mask;
  const auto high = static_cast<std::uint64_t>(value.high) & mask;
  const auto differing = std::bit_width(low ^ high);
  const auto shared = differing >= 64 ? std::uint64_t{}
      : mask & (~std::uint64_t{} << static_cast<unsigned>(differing));
  return SharedBits{low & shared, ~low & shared};
}

[[nodiscard]] Bounds bitwise_bounds(const Operator operation,
    const Bounds& left, const Bounds& right, const std::size_t width,
    const bool signed_value) {
  const auto full = bounds_range(width, signed_value);
  if (!full.bounded) return full;
  const auto a = shared_bits(left, width).value_or(SharedBits{});
  const auto b = shared_bits(right, width).value_or(SharedBits{});
  const auto bits = operation == Operator::BitwiseAnd
      ? SharedBits{a.ones & b.ones, a.zeros | b.zeros}
      : operation == Operator::BitwiseOr
      ? SharedBits{a.ones | b.ones, a.zeros & b.zeros}
      : SharedBits{(a.ones & b.zeros) | (a.zeros & b.ones),
            (a.ones & b.ones) | (a.zeros & b.zeros)};
  const auto mask = width == 64U ? ~std::uint64_t{}
                                 : (std::uint64_t{1} << width) - 1U;
  auto low = static_cast<__int128>(bits.ones);
  auto high = static_cast<__int128>(~bits.zeros & mask);
  if (signed_value) {
    const auto sign = std::uint64_t{1} << (width - 1U);
    const auto span = static_cast<__int128>(1) << width;
    if ((bits.ones & sign) != 0U) {
      low -= span;
      high -= span;
    } else if ((bits.zeros & sign) == 0U) {
      return full;
    }
  }
  return {true, low, high};
}

// A quotient of values that are not negative lies between those by the
// greatest and the least divisor; a shift lies between those by the least and the greatest amount.
[[nodiscard]] Bounds quotient_bounds(const Operator operation,
    const Bounds& left, const Bounds& right, const std::size_t width,
    const bool signed_value) {
  const auto full = bounds_range(width, signed_value);
  if (!full.bounded || !left.bounded || !right.bounded || right.low < 0) {
    return full;
  }
  const auto amount = right.low;
  if (operation == Operator::Divide || operation == Operator::Modulo) {
    // (By zero the result is unknown: decide_by_bounds.)
    if (left.low < 0 || right.high == 0) return full;
    if (operation == Operator::Divide) {
      return {true, left.low / right.high,
          left.high / std::max(amount, __int128{1})};
    }
    if (amount != right.high) {
      return {true, 0, std::min(right.high - 1, left.high)};
    }
    return left.low / amount == left.high / amount
        ? Bounds{true, left.low % amount, left.high % amount}
        : Bounds{true, 0, std::min(amount - 1, left.high)};
  }
  if (left.low < 0) {
    // (A logical right shift of a negative value brings in zeros.)
    if (amount != right.high || amount >= static_cast<__int128>(width)
        || operation == Operator::ShiftRight) {
      return full;
    }
  } else if (left.high == 0) {
    return {true, 0, 0};
  }
  // No bit is left beyond this amount.
  constexpr __int128 greatest = 64;
  const auto shifted = [&](const __int128 value, const __int128 by) {
    const auto factor = static_cast<__int128>(1)
        << static_cast<unsigned>(std::min(by, greatest));
    if (operation == Operator::ShiftLeft) return value * factor;
    return value >= 0 ? value / factor : -((-value + factor - 1) / factor);
  };
  if (operation == Operator::ShiftLeft) {
    return right.high + static_cast<__int128>(width) >= 126
        ? full
        : bounds_as(Bounds{true,
                        shifted(left.low, left.low < 0 ? right.high : amount),
                        shifted(left.high, right.high)},
              width, signed_value);
  }
  return {true, shifted(left.low, right.high), shifted(left.high, amount)};
}

// How far the range of a node may be relied on: `partial` when its value is
// in the range or unknown (a division by zero, 11.4.3), `none` when its
// computed value says nothing about completions.
enum class Trust : std::uint8_t { full, partial, none };

// Decides a predicate over a partial assignment by the ranges its sums,
// differences and comparisons can reach: `a.sum() with (int'(item == v))
// == 3` fails once too few unassigned elements remain (IEEE 1800-2017
// 18.5). The X-pessimistic node values supply every exact operand; a
// `===` reading an unassigned X is never trusted.
[[nodiscard]] Truth decide_by_bounds(
    const SystemVerilogConstraintExpression& expression,
    const std::vector<PackedLogic4>& values,
    std::vector<Bounds>& bounds,
    std::vector<Trust>& trust,
    const std::optional<SystemVerilogConstraintVariableId> ranged = {},
    const Bounds& range = {},
    const std::vector<bool>* const reread = nullptr) {
  // A `===` over an unassigned operand compares its X placeholder, so its
  // value and everything computed from it says nothing about completions.
  bounds.resize(expression.nodes.size());
  trust.resize(expression.nodes.size());
  for (std::size_t id = 0; id < expression.nodes.size(); ++id) {
    if (reread != nullptr && !(*reread)[id]) continue;
    const auto& node = expression.nodes[id];
    const auto& profile = node.profile;
    const auto known = known_integer(values[id], profile.signed_value);
    trust[id] = Trust::full;
    for (const auto operand : node.operands) {
      // A range of one value does not help: the value compared is still the
      // placeholder.
      const bool compares_placeholder
          = (node.operation == Operator::CaseEqual
              || node.operation == Operator::CaseNotEqual)
          && !known_integer(values[operand],
              expression.nodes[operand].profile.signed_value);
      trust[id] = std::max(
          trust[id], compares_placeholder ? Trust::none : trust[operand]);
    }
    if (known && trust[id] != Trust::none) {
      trust[id] = Trust::full;
      bounds[id] = {true, *known, *known};
      continue;
    }
    if (node.operation == Operator::Divide
        || node.operation == Operator::Modulo) {
      const auto& divisor = bounds[node.operands[1]];
      if (!divisor.bounded || (divisor.low <= 0 && divisor.high >= 0)) {
        trust[id] = std::max(trust[id], Trust::partial);
      }
    }
    const auto operand = [&](const std::size_t index) -> const Bounds& {
      return bounds[node.operands[index]];
    };
    switch (node.operation) {
      case Operator::Variable:
        bounds[id] = ranged == node.variable
            ? bounds_as(range, profile.width, profile.signed_value)
            : bounds_range(profile.width, profile.signed_value);
        break;
      case Operator::BitwiseNot: {
        // The complement of v is -1 - v, read in the node's own type.
        const auto& value = operand(0);
        const auto full = bounds_range(profile.width, profile.signed_value);
        const auto top = profile.signed_value ? __int128{-1} : full.high;
        bounds[id] = value.bounded && full.bounded
            ? bounds_as(Bounds{true, top - value.high, top - value.low},
                  profile.width, profile.signed_value)
            : full;
        break;
      }
      case Operator::BitwiseAnd:
      case Operator::BitwiseOr:
      case Operator::BitwiseXor:
        bounds[id] = bitwise_bounds(node.operation, operand(0), operand(1),
            profile.width, profile.signed_value);
        break;
      case Operator::ShiftLeft:
      case Operator::ShiftRight:
      case Operator::ArithmeticShiftRight:
      case Operator::Divide:
      case Operator::Modulo:
        bounds[id] = quotient_bounds(node.operation, operand(0), operand(1),
            profile.width, profile.signed_value);
        break;
      case Operator::Convert:
        bounds[id] = bounds_as(
            operand(0), profile.width, profile.signed_value);
        break;
      case Operator::UnaryMinus: {
        const auto& value = operand(0);
        bounds[id] = value.bounded
            ? bounds_as(Bounds{true, -value.high, -value.low},
                  profile.width, profile.signed_value)
            : bounds_range(profile.width, profile.signed_value);
        break;
      }
      case Operator::LogicalNot: {
        const auto value = bounds_truth(operand(0));
        bounds[id] = truth_bounds(value == Truth::True ? Truth::False
                : value == Truth::False ? Truth::True : Truth::Unknown);
        break;
      }
      case Operator::LogicalAnd:
      case Operator::LogicalOr: {
        const auto left = bounds_truth(operand(0));
        const auto right = bounds_truth(operand(1));
        const auto absorbing = node.operation == Operator::LogicalAnd
            ? Truth::False : Truth::True;
        bounds[id] = truth_bounds(
            left == absorbing || right == absorbing ? absorbing
                : left != Truth::Unknown && right != Truth::Unknown
                ? left : Truth::Unknown);
        break;
      }
      case Operator::Conditional: {
        const auto condition = bounds_truth(operand(0));
        if (condition == Truth::True) {
          bounds[id] = operand(1);
        } else if (condition == Truth::False) {
          bounds[id] = operand(2);
        } else {
          const auto& when_true = operand(1);
          const auto& when_false = operand(2);
          bounds[id] = when_true.bounded && when_false.bounded
              ? Bounds{true, std::min(when_true.low, when_false.low),
                    std::max(when_true.high, when_false.high)}
              : bounds_range(profile.width, profile.signed_value);
        }
        break;
      }
      case Operator::Add:
      case Operator::Subtract:
      case Operator::Multiply:
      case Operator::Equal:
      case Operator::NotEqual:
      case Operator::Less:
      case Operator::LessEqual:
      case Operator::Greater:
      case Operator::GreaterEqual: {
        const auto& left = operand(0);
        const auto& right = operand(1);
        if (!left.bounded || !right.bounded) {
          bounds[id] = node.operation >= Operator::Equal
              ? truth_bounds(Truth::Unknown)
              : bounds_range(profile.width, profile.signed_value);
          break;
        }
        switch (node.operation) {
          case Operator::Add:
            bounds[id] = bounds_as(Bounds{true, left.low + right.low,
                                       left.high + right.high},
                profile.width, profile.signed_value);
            break;
          case Operator::Subtract:
            bounds[id] = bounds_as(Bounds{true, left.low - right.high,
                                       left.high - right.low},
                profile.width, profile.signed_value);
            break;
          case Operator::Multiply: {
            const std::array products{left.low * right.low,
                left.low * right.high, left.high * right.low,
                left.high * right.high};
            bounds[id] = bounds_as(
                Bounds{true, std::ranges::min(products),
                    std::ranges::max(products)},
                profile.width, profile.signed_value);
            break;
          }
          case Operator::Equal:
          case Operator::NotEqual: {
            const bool disjoint
                = left.high < right.low || right.high < left.low;
            const auto equal = disjoint ? Truth::False : Truth::Unknown;
            bounds[id] = truth_bounds(node.operation == Operator::Equal
                    ? equal
                    : equal == Truth::False ? Truth::True : Truth::Unknown);
            break;
          }
          case Operator::Less:
          case Operator::GreaterEqual: {
            const auto less = left.high < right.low ? Truth::True
                : left.low >= right.high ? Truth::False : Truth::Unknown;
            bounds[id] = truth_bounds(node.operation == Operator::Less
                    ? less
                    : less == Truth::True ? Truth::False
                    : less == Truth::False ? Truth::True : Truth::Unknown);
            break;
          }
          default: {
            const auto greater = left.low > right.high ? Truth::True
                : left.high <= right.low ? Truth::False : Truth::Unknown;
            bounds[id] = truth_bounds(node.operation == Operator::Greater
                    ? greater
                    : greater == Truth::True ? Truth::False
                    : greater == Truth::False ? Truth::True
                                              : Truth::Unknown);
            break;
          }
        }
        break;
      }
      default:
        bounds[id] = logical_result(node.operation)
            ? truth_bounds(Truth::Unknown)
            : bounds_range(profile.width, profile.signed_value);
        break;
    }
  }
  if (trust[expression.root] == Trust::none) return Truth::Unknown;
  if (const auto root = truth(values[expression.root]); root != Truth::Unknown) {
    return root;
  }
  const auto result = bounds_truth(bounds[expression.root]);
  // An unknown predicate is not satisfied (18.3).
  return result == Truth::True && trust[expression.root] != Trust::full
      ? Truth::Unknown : result;
}

[[nodiscard]] Truth decide_by_bounds(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment) {
  std::vector<PackedLogic4> values;
  std::vector<Bounds> bounds;
  std::vector<Trust> trust;
  (void)evaluate_graph(expression, assignment, true, &values);
  return decide_by_bounds(expression, values, bounds, trust);
}

}  // namespace

PackedLogic4 evaluate_systemverilog_constraint_expression(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment) {
  return evaluate_graph(expression, assignment, false);
}

void visit_systemverilog_constraint_candidates(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment,
    const SystemVerilogConstraintVariableId variable,
    const std::span<const __int128> ascending,
    const std::function<bool(std::size_t, std::size_t, bool)>& visit) {
  std::vector<PackedLogic4> values;
  std::vector<Bounds> bounds;
  std::vector<Trust> trust;
  (void)evaluate_graph(expression, assignment, true, &values);
  (void)decide_by_bounds(expression, values, bounds, trust);
  std::vector<bool> reread(expression.nodes.size());
  for (std::size_t id = 0; id < expression.nodes.size(); ++id) {
    const auto& node = expression.nodes[id];
    reread[id] = (node.operation == Operator::Variable
                     && node.variable == variable)
        || std::ranges::any_of(node.operands,
            [&](const auto operand) { return reread[operand]; });
  }
  std::vector<std::pair<std::size_t, std::size_t>> open;
  if (!ascending.empty()) open.emplace_back(0U, ascending.size());
  while (!open.empty()) {
    const auto [first, last] = open.back();
    open.pop_back();
    const auto state = decide_by_bounds(expression, values, bounds, trust,
        variable, Bounds{true, ascending[first], ascending[last - 1U]},
        &reread);
    if (state == Truth::False) {
      if (!visit(first, first, false)) return;
      continue;
    }
    if (state == Truth::True || last - first == 1U) {
      if (!visit(first, last, state == Truth::True)) return;
      continue;
    }
    const auto middle = first + (last - first) / 2U;
    open.emplace_back(middle, last);
    open.emplace_back(first, middle);
  }
}

PackedLogic4 evaluate_systemverilog_constraint_expression_partially(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment) {
  return evaluate_graph(expression, assignment, true);
}

SystemVerilogConstraintClause systemverilog_constraint_expression_clause(
    std::string canonical_identity,
    std::vector<SystemVerilogConstraintVariableId> variables,
    SystemVerilogConstraintExpression expression) {
  std::set<SystemVerilogConstraintVariableId> declared(
      variables.begin(), variables.end());
  for (const auto& node : expression.nodes) {
    if (node.operation == Operator::Variable
        && !declared.contains(node.variable)) {
      throw std::invalid_argument{
          "constraint expression dependency list omits a variable"};
    }
  }
  SystemVerilogConstraintClause clause;
  clause.canonical_identity = std::move(canonical_identity);
  clause.variables = std::move(variables);
  clause.expression = std::make_shared<const SystemVerilogConstraintExpression>(
      std::move(expression));
  // A clause selecting or combining terms (`?:`, `&&`, `||`, as for an
  // indexed element `q[idx]`) can be decided before all of its variables
  // are assigned; `===` reads X as a value, so it cannot.
  const bool resolves_early = [&] {
    bool resolving{};
    for (const auto& node : clause.expression->nodes) {
      if (node.operation == Operator::CaseEqual
          || node.operation == Operator::CaseNotEqual) {
        return false;
      }
      resolving = resolving || node.operation == Operator::Conditional
          || node.operation == Operator::LogicalAnd
          || node.operation == Operator::LogicalOr;
    }
    return resolving;
  }();
  // A clause comparing sums or differences of several variables can be
  // decided by the ranges its unassigned terms may still reach.
  const bool bounded_early = clause.variables.size() > 1U
      && clause.expression->nodes.size() <= 4096U
      && clause.expression->nodes[clause.expression->root].profile.width == 1U
      && std::ranges::any_of(clause.expression->nodes, [](const auto& node) {
           return node.operation == Operator::Add
               || node.operation == Operator::Subtract;
         });
  clause.evaluate = [expression = clause.expression,
                     dependencies = clause.variables, resolves_early,
                     bounded_early](
      const SystemVerilogConstraintAssignment& assignment) {
    const bool complete = std::ranges::all_of(
        dependencies, [&](const SystemVerilogConstraintVariableId variable) {
          return assignment.assigned(variable);
        });
    if (!complete) {
      if (bounded_early && std::ranges::any_of(dependencies,
              [&](const SystemVerilogConstraintVariableId variable) {
                return assignment.assigned(variable);
              })) {
        const auto decided = decide_by_bounds(*expression, assignment);
        return decided == Truth::True
            ? SystemVerilogConstraintClauseState::Satisfied
            : decided == Truth::False
            ? SystemVerilogConstraintClauseState::Violated
            : SystemVerilogConstraintClauseState::Undetermined;
      }
      if (!resolves_early) {
        return SystemVerilogConstraintClauseState::Undetermined;
      }
      const auto partial = evaluate_graph(*expression, assignment, true);
      if (partial.width() != 1U) {
        return SystemVerilogConstraintClauseState::Undetermined;
      }
      const auto bit = partial.get(0);
      return bit == Logic4::one ? SystemVerilogConstraintClauseState::Satisfied
          : bit == Logic4::zero ? SystemVerilogConstraintClauseState::Violated
                                : SystemVerilogConstraintClauseState::Undetermined;
    }
    const auto result = evaluate_systemverilog_constraint_expression(
        *expression, assignment);
    if (result.width() != 1) {
      throw std::invalid_argument{
          "constraint expression root is not a scalar predicate"};
    }
    // An unknown result (`0 ** -1`, division by zero) is not true, so the
    // candidate does not satisfy the constraint (IEEE 1800-2017 18.5,
    // 11.4.5, 11.4.2).
    return result.get(0) == Logic4::one
        ? SystemVerilogConstraintClauseState::Satisfied
        : SystemVerilogConstraintClauseState::Violated;
  };
  return clause;
}

namespace {

    using Template = SystemVerilogConstraintTemplate;
    using TemplateKind = SystemVerilogConstraintTemplateKind;
    using TemplateRole = SystemVerilogConstraintTemplateRole;

    [[nodiscard]] std::optional<SystemVerilogConstraintVariableId>
    find_optional_template_variable(
        const SystemVerilogConstraintVariables& variables,
        const std::string_view name)
    {
        const auto exact = variables.find(std::string { name });
        return exact == variables.end() ? std::nullopt
                                        : std::optional { exact->second };
    }

    [[nodiscard]] SystemVerilogConstraintVariableId find_template_variable(
        const SystemVerilogConstraintVariables& variables,
        const std::string_view name)
    {
        const auto result = find_optional_template_variable(variables, name);
        if (!result) {
            throw std::invalid_argument {
                "inline constraint name '" + std::string { name }
                + "' has no solver variable"
            };
        }
        return *result;
    }

    // The canonical identity a template name denotes.
    [[nodiscard]] std::optional<std::string> find_template_key(
        const SystemVerilogConstraintVariables& variables,
        const std::string_view name)
    {
        std::string key { name };
        return variables.contains(key) ? std::optional { std::move(key) }
                                       : std::nullopt;
    }

    class InlineTemplateLowerer final {
    public:
        InlineTemplateLowerer(
            const SystemVerilogConstraintSolver& solver,
            const SystemVerilogConstraintVariables& variables)
            : solver_(solver)
            , variables_(variables)
        {
        }

        struct Clause {
            SystemVerilogConstraintExpression expression;
            std::vector<SystemVerilogConstraintVariableId> dependencies;
            bool soft { };
        };

        /// The value of an index, a count or a weight known while lowering.
        [[nodiscard]] std::optional<std::int64_t> constant_value(
            const Template& expression)
        {
            auto outer = std::exchange(builder_, { });
            const auto dependencies = dependencies_;
            std::optional<std::int64_t> result;
            if (const auto value = lower(expression))
                result = systemverilog_constraint_integer(
                    std::move(builder_).finish(*value), solver_.variables());
            builder_ = std::move(outer);
            dependencies_ = dependencies;
            return result;
        }

        /// Lower a constraint as separate clauses: block members, foreach
        /// iterations and unique pairs, each under its guards. A clause
        /// naming an array whose size is still being solved is left out.
        void lower_clauses(const Template& expression,
            std::vector<Clause>& clauses)
        {
            split(expression, clauses, false);
        }

        [[nodiscard]] std::optional<SystemVerilogConstraintExpressionId> lower(
            const Template& expression)
        {
            if (expression.kind == TemplateKind::Name) {
                // A loop index, or a with-clause item and its index (IEEE
                // 1800-2017 18.5.8.1, 7.12.4).
                if (const auto* frame = iterator(expression.text)) {
                    if (!frame->item) {
                        return builder_.constant(
                            PackedLogic4::from_aval_bval(32, frame->index, 0),
                            index_profile());
                    }
                    use(*frame->element);
                    return builder_.variable(*frame->element,
                        solver_.variables()[*frame->element].profile);
                }
                if (const auto dot = expression.text.rfind('.');
                    expression.role
                        == SystemVerilogConstraintTemplateRole::iterator_index
                    && dot != std::string::npos) {
                    if (const auto* frame = iterator(
                            std::string_view { expression.text }.substr(0, dot));
                        frame != nullptr && frame->item) {
                        return builder_.constant(
                            PackedLogic4::from_aval_bval(32, frame->index, 0),
                            index_profile());
                    }
                }
                // `a.size` without parentheses (IEEE 1800-2017 13.4.5).
                if (const auto size = size_method(expression))
                    return lower_method(*size);
                // A name the object does not declare reads the calling
                // scope's value carried as the operand (IEEE 1800-2017 18.7).
                if (expression.operands.size() == 1U
                    && !find_optional_template_variable(
                        variables_, expression.text)) {
                    if (container(expression.text) != nullptr || deferred_)
                        throw std::invalid_argument {
                            "inline constraint array '" + expression.text
                            + "' is used as a value"
                        };
                    return lower(expression.operands.front());
                }
                if (!find_optional_template_variable(
                        variables_, expression.text)) {
                    (void)container(expression.text);
                    if (deferred_)
                        return std::nullopt;
                }
                const auto variable = find_template_variable(
                    variables_, expression.text);
                if (variable >= solver_.variables().size()) {
                    throw std::invalid_argument {
                        "inline constraint variable id is outside the solver"
                    };
                }
                use(variable);
                return builder_.variable(
                    variable, solver_.variables()[variable].profile);
            }
            if (expression.kind == TemplateKind::Constant) {
                if (expression.constant.empty()
                    || expression.profile.width != expression.constant.width()) {
                    throw std::invalid_argument {
                        "inline constraint constant has inconsistent metadata"
                    };
                }
                if (expression.role
                    == SystemVerilogConstraintTemplateRole::fill_literal) {
                    return builder_.fill(expression.constant.get(0));
                }
                return builder_.constant(expression.constant, expression.profile);
            }
            if (expression.kind == TemplateKind::Soft
                && expression.operands.size() == 1U) {
                return lower(expression.operands.front());
            }
            // `a[i][j]` with constant outer selections names the nested
            // array the class randomizer materializes as `a[i]`.
            const auto array_name = [&](const auto& self,
                                        const Template& array)
                -> std::optional<std::string> {
                if (array.kind == TemplateKind::Name) {
                    return array.text;
                }
                if (array.kind != TemplateKind::Index
                    || array.operands.size() < 2U) {
                    return std::nullopt;
                }
                const auto outer = self(self, array.operands[0]);
                const auto position = constant_value(array.operands[1]);
                if (!outer || !position) {
                    return std::nullopt;
                }
                return *outer + "[" + std::to_string(*position) + "]";
            };
            // `a[i].m`: a member of a structure or object element of an
            // array is a solver variable of its own, which the class
            // randomizer names `a[i].m` or, for an object, by the member's
            // canonical identity `a[i].<class>::m` (IEEE 1800-2017 18.4).
            if (expression.kind == TemplateKind::Member
                && expression.operands.size() == 1U
                && expression.operands[0].kind == TemplateKind::Index
                && expression.operands[0].operands.size() >= 2U) {
                const auto& selection = expression.operands[0];
                const auto base = array_name(array_name, selection.operands[0]);
                const auto position = constant_value(selection.operands[1]);
                if (!base || !position) {
                    if (deferred_)
                        return std::nullopt;
                    throw std::invalid_argument {
                        "inline constraint member selection needs a constant "
                        "or loop index"
                    };
                }
                const auto member = std::string_view { expression.text };
                const auto element
                    = *base + "[" + std::to_string(*position) + "]";
                std::optional<SystemVerilogConstraintVariableId> found;
                const auto suffix = "::" + std::string { member };
                element_members(element,
                    [&](const std::string_view rest,
                        const SystemVerilogConstraintVariableId variable) {
                        if (!found
                            && (rest == member
                                || (rest.ends_with(suffix)
                                    && rest.find_first_of(".[")
                                        == std::string_view::npos))) {
                            found = variable;
                        }
                    });
                if (!found) {
                    if (const auto* elements = container(*base);
                        elements != nullptr
                        && (*position < 0
                            || static_cast<std::uint64_t>(*position)
                                >= elements->size())) {
                        // Outside the array: guarded from constraining
                        // (IEEE 1800-2017 18.5.8.1).
                        return builder_.constant(
                            PackedLogic4(32U, Logic4::zero), index_profile());
                    }
                    if (deferred_)
                        return std::nullopt;
                    throw std::invalid_argument {
                        "inline constraint member '" + element + "."
                        + std::string { member } + "' has no solver variable"
                    };
                }
                if (*found >= solver_.variables().size()) {
                    throw std::invalid_argument {
                        "inline constraint variable id is outside the solver"
                    };
                }
                use(*found);
                return builder_.variable(*found,
                    solver_.variables()[*found].profile);
            }
            if (expression.kind == TemplateKind::Index
                && (expression.operands.size() == 2U
                    || expression.operands.size() == 3U)
                && (expression.operands[0].kind == TemplateKind::Name
                    || expression.operands[0].kind == TemplateKind::Index)) {
                const auto select_from = [&](const std::string& name,
                                             const std::string& typed)
                    -> std::optional<SystemVerilogConstraintExpressionId> {
                    if (name.empty()) {
                        // Outside the array: guarded from constraining.
                        const auto* typing = container(typed);
                        const auto profile = typing != nullptr
                            ? element_profile(*typing) : index_profile();
                        return builder_.constant(
                            PackedLogic4(profile.width, Logic4::zero), profile);
                    }
                    const auto* elements = container(name);
                    if (elements == nullptr) {
                        if (deferred_)
                            return std::nullopt;
                        // An element of an array of the calling scope.
                        if (expression.operands.size() == 3U)
                            return lower(expression.operands[2]);
                        throw std::invalid_argument {
                            "inline constraint array '" + name
                            + "' has no element solver variables"
                        };
                    }
                    const auto profile = element_profile(*elements);
                    const auto outside = [&] {
                        // A selection outside the array occurs only where a
                        // guard keeps it from constraining.
                        return builder_.constant(
                            PackedLogic4(profile.width, Logic4::zero), profile);
                    };
                    if (const auto position = constant_value(expression.operands[1])) {
                        if (*position < 0
                            || static_cast<std::uint64_t>(*position)
                                >= elements->size()) {
                            return outside();
                        }
                        const auto element
                            = (*elements)[static_cast<std::size_t>(*position)];
                        use(element);
                        return builder_.variable(element, profile);
                    }
                    const auto selector = lower(expression.operands[1]);
                    if (!selector)
                        return std::nullopt;
                    auto result = outside();
                    for (std::size_t index = elements->size(); index-- > 0U;) {
                        use((*elements)[index]);
                        result = builder_.conditional(
                            builder_.binary(Operator::Equal, *selector,
                                builder_.constant(
                                    PackedLogic4::from_aval_bval(32, index, 0),
                                    index_profile())),
                            builder_.variable((*elements)[index], profile), result);
                    }
                    return result;
                };
                if (const auto name
                    = array_name(array_name, expression.operands[0])) {
                    return select_from(*name, *name);
                }
                // A random index of an outer dimension selects among its
                // subarrays (IEEE 1800-2017 7.4.5, 18.3).
                const auto alternatives
                    = subarray_alternatives(expression.operands[0]);
                if (!alternatives)
                    return std::nullopt;
                std::string typed;
                for (const auto& alternative : *alternatives) {
                    if (!alternative.second.empty()) {
                        typed = alternative.second;
                        break;
                    }
                }
                std::optional<SystemVerilogConstraintExpressionId> result;
                for (auto at = alternatives->size(); at-- > 0U;) {
                    const auto& [guard, name] = (*alternatives)[at];
                    const auto value = select_from(name, typed);
                    if (!value)
                        return std::nullopt;
                    result = result && guard
                        ? builder_.conditional(*guard, *value, *result)
                        : *value;
                }
                return result;
            }
            if (expression.kind == TemplateKind::Foreach
                && expression.operands.size() == 2U) {
                const auto selection = foreach_selection(expression);
                if (!selection)
                    return std::nullopt;
                std::vector<SystemVerilogConstraintExpressionId> predicates;
                for (std::size_t index = 0;
                     index < selection->second->size(); ++index) {
                    iterators_.push_back({ selection->first, index,
                        (*selection->second)[index], false });
                    const auto predicate = lower(expression.operands[1]);
                    iterators_.pop_back();
                    if (!predicate)
                        return std::nullopt;
                    predicates.push_back(*predicate);
                }
                if (predicates.empty()) {
                    return builder_.constant(
                        PackedLogic4::from_aval_bval(1, 1, 0), truth_profile());
                }
                return builder_.conjunction(predicates);
            }
            if (expression.kind == TemplateKind::Method) {
                return lower_method(expression);
            }
            if (expression.kind == TemplateKind::InsideSet
                && expression.operands.size() >= 2U) {
                const auto subject = lower(expression.operands.front());
                if (!subject)
                    return std::nullopt;
                std::optional<SystemVerilogConstraintExpressionId> membership;
                for (std::size_t index = 1; index < expression.operands.size(); ++index) {
                    const auto& item = expression.operands[index];
                    std::optional<SystemVerilogConstraintExpressionId> selected;
                    if (item.kind == TemplateKind::InsideRange
                        && item.operands.size() == 2U) {
                        const auto low = lower(item.operands[0]);
                        const auto high = lower(item.operands[1]);
                        if (!low || !high)
                            return std::nullopt;
                        const auto above_low = builder_.binary(
                            Operator::GreaterEqual, *subject, *low);
                        const auto below_high = builder_.binary(
                            Operator::LessEqual, *subject, *high);
                        selected = builder_.binary(
                            Operator::LogicalAnd, above_low, below_high);
                    } else if (const auto* elements = item.kind
                                       == TemplateKind::Name
                                   ? container(item.text) : nullptr) {
                        // An unpacked array in the set contributes its
                        // elements (IEEE 1800-2017 11.4.13).
                        for (const auto element : *elements) {
                            use(element);
                            const auto equal = builder_.binary(Operator::Equal,
                                *subject,
                                builder_.variable(element,
                                    solver_.variables()[element].profile));
                            selected = selected
                                ? builder_.binary(
                                      Operator::LogicalOr, *selected, equal)
                                : equal;
                        }
                        if (!selected) {
                            selected = builder_.constant(
                                PackedLogic4::from_aval_bval(1, 0, 0),
                                truth_profile());
                        }
                    } else if (const auto* values = inline_elements(item)) {
                        // An array of the calling scope contributes its
                        // elements at the call (IEEE 1800-2017 18.7).
                        for (const auto& value : values->operands) {
                            const auto element = lower(value);
                            if (!element)
                                return std::nullopt;
                            const auto equal = builder_.binary(
                                Operator::Equal, *subject, *element);
                            selected = selected
                                ? builder_.binary(
                                      Operator::LogicalOr, *selected, equal)
                                : equal;
                        }
                        if (!selected) {
                            selected = builder_.constant(
                                PackedLogic4::from_aval_bval(1, 0, 0),
                                truth_profile());
                        }
                    } else {
                        if (deferred_)
                            return std::nullopt;
                        const auto choice = lower(item);
                        if (!choice)
                            return std::nullopt;
                        selected = builder_.binary(
                            Operator::Equal, *subject, *choice);
                    }
                    membership = membership
                        ? std::optional { builder_.binary(
                              Operator::LogicalOr, *membership, *selected) }
                        : selected;
                }
                return membership;
            }
            if (expression.kind == TemplateKind::Unique) {
                std::vector<SystemVerilogConstraintExpressionId> values;
                values.reserve(expression.operands.size());
                for (const auto& item : expression.operands) {
                    if (item.kind != TemplateKind::Name
                        && item.kind != TemplateKind::Index) {
                        throw std::invalid_argument {
                            "inline unique constraint items must be named variables"
                        };
                    }
                    if (const auto* elements = item.kind == TemplateKind::Name
                            ? container(item.text) : nullptr) {
                        for (const auto element : *elements) {
                            use(element);
                            values.push_back(builder_.variable(element,
                                solver_.variables()[element].profile));
                        }
                        continue;
                    }
                    const auto value = lower(item);
                    if (!value)
                        return std::nullopt;
                    values.push_back(*value);
                }
                if (values.size() < 2U) {
                    return builder_.constant(
                        PackedLogic4::from_aval_bval(1, 1, 0),
                        SystemVerilogConstraintVariableProfile {
                            SystemVerilogConstraintDomainKind::BitVector,
                            1, false, "$unique-result", false });
                }
                std::vector<SystemVerilogConstraintExpressionId> comparisons;
                for (std::size_t left = 0; left < values.size(); ++left) {
                    for (std::size_t right = left + 1U;
                         right < values.size(); ++right) {
                        comparisons.push_back(builder_.binary(
                            Operator::NotEqual, values[left], values[right]));
                    }
                }
                return builder_.conjunction(comparisons);
            }

            if (expression.kind == TemplateKind::Binary
                && expression.operands.size() == 2U
                && (expression.text == "==" || expression.text == "!=")) {
                // Unpacked arrays are equal when their elements are (IEEE
                // 1800-2017 7.4.5, 11.4.5).
                const auto left = array_elements(expression.operands[0]);
                const auto right = left
                    ? array_elements(expression.operands[1]) : std::nullopt;
                if (left && right) {
                    if (left->size() != right->size()) {
                        throw std::invalid_argument {
                            "inline constraint array comparison of unequal "
                            "sizes"
                        };
                    }
                    const bool equal = expression.text == "==";
                    std::optional<SystemVerilogConstraintExpressionId> result;
                    for (std::size_t index = 0; index < left->size(); ++index) {
                        const auto compared = builder_.binary(
                            equal ? Operator::Equal : Operator::NotEqual,
                            (*left)[index], (*right)[index]);
                        result = result
                            ? builder_.binary(equal ? Operator::LogicalAnd
                                                    : Operator::LogicalOr,
                                  *result, compared)
                            : compared;
                    }
                    if (result)
                        return result;
                    return builder_.constant(PackedLogic4::from_aval_bval(
                        1, equal ? 1U : 0U, 0), truth_profile());
                }
            }
            std::vector<SystemVerilogConstraintExpressionId> operands;
            operands.reserve(expression.operands.size());
            for (const auto& operand : expression.operands) {
                const auto retained = lower(operand);
                if (!retained)
                    return std::nullopt;
                operands.push_back(*retained);
            }
            if (expression.kind == TemplateKind::Unary
                && operands.size() == 1U) {
                if (const auto result
                    = builder_.unary(expression.text, operands.front()))
                    return result;
            }
            if (expression.kind == TemplateKind::Binary
                && operands.size() == 2U) {
                if (const auto result = builder_.binary(
                        expression.text, operands[0], operands[1]))
                    return result;
            }
            if (expression.kind == TemplateKind::Concatenation
                && !operands.empty()) {
                return builder_.concatenation(operands);
            }
            if (expression.kind == TemplateKind::Replication
                && operands.size() >= 2U) {
                const auto count = constant_value(expression.operands.front());
                if (!count || *count <= 0 || *count > 4096) {
                    throw std::invalid_argument {
                        "inline constraint replication count is not a "
                        "constant from 1 to 4096"
                    };
                }
                std::vector<SystemVerilogConstraintExpressionId> parts;
                for (std::int64_t copy = 0; copy < *count; ++copy) {
                    parts.insert(parts.end(), operands.begin() + 1,
                        operands.end());
                }
                return builder_.concatenation(parts);
            }
            if (expression.kind == TemplateKind::Conditional
                && operands.size() == 3U) {
                return builder_.conditional(operands[0], operands[1], operands[2]);
            }
            if (expression.kind == TemplateKind::Block) {
                return builder_.conjunction(operands);
            }
            if (expression.kind == TemplateKind::Implication
                && operands.size() == 2U) {
                return builder_.implication(operands[0], operands[1]);
            }
            if (expression.kind == TemplateKind::ConditionalConstraint
                && (operands.size() == 2U || operands.size() == 3U)) {
                return builder_.conditional_constraint(
                    operands[0], operands[1],
                    operands.size() == 3U
                        ? std::optional { operands[2] }
                        : std::nullopt);
            }
            throw std::invalid_argument {
                "unsupported inline constraint operator '" + expression.text + "'"
            };
        }

        [[nodiscard]] SystemVerilogConstraintExpression finish(
            const SystemVerilogConstraintExpressionId root) &&
        {
            return std::move(builder_).finish(root);
        }

        [[nodiscard]] std::vector<SystemVerilogConstraintVariableId>
        dependencies() &&
        {
            return std::move(dependencies_);
        }

    private:
        struct Iterator {
            std::string name;
            std::size_t index { };
            std::optional<SystemVerilogConstraintVariableId> element;
            bool item { };
        };
        struct Guard {
            const Template* condition { };
            bool holds { };
        };

        [[nodiscard]] const Iterator* iterator(const std::string_view name) const
        {
            for (auto frame = iterators_.rbegin(); frame != iterators_.rend();
                 ++frame) {
                if (frame->name == name)
                    return &*frame;
            }
            return nullptr;
        }

        void use(const SystemVerilogConstraintVariableId variable)
        {
            if (std::ranges::find(dependencies_, variable)
                == dependencies_.end()) {
                dependencies_.push_back(variable);
            }
        }

        /// Visit each variable of the element `a[k]` of an array of
        /// objects, which the class randomizer names `<path>a[k].<member>`
        /// (IEEE 1800-2017 18.5.9), with the part after `a[k].`.
        template <typename Visit>
        void element_members(const std::string_view element, Visit visit) const
        {
            const auto needle = std::string { element } + ".";
            for (const auto& [key, variable] : variables_) {
                for (auto at = key.find(needle); at != std::string::npos;
                     at = key.find(needle, at + 1U)) {
                    const auto before = std::string_view { key }.substr(0, at);
                    if (at == 0U || before.ends_with("::")
                        || before.ends_with('.')) {
                        visit(std::string_view { key }.substr(
                                  at + needle.size()),
                            variable);
                        break;
                    }
                }
            }
        }

        /// The elements of the array a name denotes, materialized by the
        /// class randomizer as `a[]` and `a[0]`, `a[1]`, ... An array whose
        /// size is still a variable defers the expression. The elements of
        /// an array of objects are its objects, each standing for its first
        /// member variable.
        [[nodiscard]] const std::vector<SystemVerilogConstraintVariableId>*
        container(const std::string_view name)
        {
            if (iterator(name) != nullptr)
                return nullptr;
            const auto cached = containers_.find(std::string { name });
            if (cached != containers_.end())
                return &cached->second;
            const auto marker = find_template_key(
                variables_, std::string { name } + "[]");
            if (!marker) {
                auto objects = object_elements(name);
                if (!objects.empty()) {
                    return &containers_.emplace(std::string { name },
                        std::move(objects)).first->second;
                }
                if (find_template_key(
                        variables_, std::string { name } + ".size()")) {
                    deferred_ = true;
                }
                return nullptr;
            }
            const auto base = marker->substr(0, marker->size() - 2U);
            std::vector<SystemVerilogConstraintVariableId> elements;
            for (std::size_t index = 0;; ++index) {
                const auto element = variables_.find(
                    base + "[" + std::to_string(index) + "]");
                if (element == variables_.end())
                    break;
                elements.push_back(element->second);
            }
            if (elements.empty())
                elements = object_elements(base);
            return &containers_.emplace(std::string { name },
                std::move(elements)).first->second;
        }

        /// The objects of an array of handles, each standing for its first
        /// member variable.
        [[nodiscard]] std::vector<SystemVerilogConstraintVariableId>
        object_elements(const std::string_view name) const
        {
            std::vector<SystemVerilogConstraintVariableId> objects;
            for (std::size_t index = 0;; ++index) {
                std::optional<SystemVerilogConstraintVariableId> first;
                element_members(std::string { name } + "["
                        + std::to_string(index) + "]",
                    [&](const std::string_view,
                        const SystemVerilogConstraintVariableId variable) {
                        if (!first)
                            first = variable;
                    });
                if (!first)
                    break;
                objects.push_back(*first);
            }
            return objects;
        }

        /// The subarrays a selection of a nested array names when an outer
        /// index is random: each name with the guard under which it is
        /// selected, the first whose guard holds applying, and a final
        /// unguarded selection outside the array (an empty name). Nothing
        /// when it names no nested array.
        [[nodiscard]] std::optional<std::vector<std::pair<
            std::optional<SystemVerilogConstraintExpressionId>, std::string>>>
        subarray_alternatives(const Template& array)
        {
            using Alternatives = std::vector<std::pair<
                std::optional<SystemVerilogConstraintExpressionId>,
                std::string>>;
            if (array.kind == TemplateKind::Name)
                return Alternatives { { std::nullopt, array.text } };
            if (array.kind != TemplateKind::Index
                || array.operands.size() < 2U) {
                return std::nullopt;
            }
            const auto bases = subarray_alternatives(array.operands[0]);
            if (!bases)
                return std::nullopt;
            const auto nested = [&](const std::string& base,
                                    const std::size_t index) {
                return find_template_key(variables_,
                    base + "[" + std::to_string(index) + "][]")
                    .has_value();
            };
            std::optional<SystemVerilogConstraintExpressionId> selector;
            Alternatives result;
            for (const auto& [guard, base] : *bases) {
                if (base.empty()) {
                    result.emplace_back(guard, std::string { });
                    continue;
                }
                if (const auto position = constant_value(array.operands[1])) {
                    result.emplace_back(guard, *position >= 0
                            && nested(base,
                                static_cast<std::size_t>(*position))
                        ? base + "[" + std::to_string(*position) + "]"
                        : std::string { });
                    continue;
                }
                if (!nested(base, 0U))
                    return std::nullopt;
                if (!selector) {
                    selector = lower(array.operands[1]);
                    if (!selector)
                        return std::nullopt;
                }
                for (std::size_t index = 0; nested(base, index); ++index) {
                    const auto chosen = builder_.binary(Operator::Equal,
                        *selector,
                        builder_.constant(
                            PackedLogic4::from_aval_bval(32, index, 0),
                            index_profile()));
                    result.emplace_back(guard
                            ? builder_.binary(
                                  Operator::LogicalAnd, *guard, chosen)
                            : chosen,
                        base + "[" + std::to_string(index) + "]");
                }
                result.emplace_back(guard, std::string { });
            }
            return result;
        }

        /// The element values of a whole unpacked array an expression
        /// names, which a random outer index selects among (IEEE 1800-2017
        /// 7.4.5). Nothing when it names no array of solver variables.
        [[nodiscard]] std::optional<
            std::vector<SystemVerilogConstraintExpressionId>>
        array_elements(const Template& expression)
        {
            if (expression.kind != TemplateKind::Name
                && expression.kind != TemplateKind::Index) {
                return std::nullopt;
            }
            if (expression.kind == TemplateKind::Name
                && (iterator(expression.text) != nullptr
                    || !find_template_key(variables_, expression.text + "[]"))) {
                return std::nullopt;
            }
            const auto* root = &expression;
            while (root->kind == TemplateKind::Index && !root->operands.empty())
                root = &root->operands.front();
            if (root->kind != TemplateKind::Name
                || !find_template_key(variables_, root->text + "[0][]")) {
                if (expression.kind != TemplateKind::Name)
                    return std::nullopt;
            }
            const auto alternatives = subarray_alternatives(expression);
            if (!alternatives)
                return std::nullopt;
            std::optional<std::size_t> size;
            std::string typed;
            for (const auto& [guard, name] : *alternatives) {
                if (name.empty())
                    continue;
                if (find_template_key(variables_, name + "[0][]"))
                    return std::nullopt;
                const auto* elements = container(name);
                if (elements == nullptr || elements->empty())
                    return std::nullopt;
                if (size && *size != elements->size()) {
                    throw std::invalid_argument {
                        "inline constraint array selection has subarrays of "
                        "unequal sizes"
                    };
                }
                size = elements->size();
                if (typed.empty())
                    typed = name;
            }
            if (!size)
                return std::nullopt;
            const auto profile = element_profile(*container(typed));
            std::vector<SystemVerilogConstraintExpressionId> values;
            for (std::size_t index = 0; index < *size; ++index) {
                std::optional<SystemVerilogConstraintExpressionId> value;
                for (auto at = alternatives->size(); at-- > 0U;) {
                    const auto& [guard, name] = (*alternatives)[at];
                    SystemVerilogConstraintExpressionId chosen;
                    if (name.empty()) {
                        chosen = builder_.constant(
                            PackedLogic4(profile.width, Logic4::zero), profile);
                    } else {
                        const auto element = (*container(name))[index];
                        use(element);
                        chosen = builder_.variable(element, profile);
                    }
                    value = value && guard
                        ? builder_.conditional(*guard, chosen, *value) : chosen;
                }
                values.push_back(*value);
            }
            return values;
        }

        [[nodiscard]] SystemVerilogConstraintVariableProfile element_profile(
            const std::vector<SystemVerilogConstraintVariableId>& elements) const
        {
            return elements.empty()
                ? index_profile()
                : solver_.variables()[elements.front()].profile;
        }

        [[nodiscard]] std::optional<std::pair<std::string,
            const std::vector<SystemVerilogConstraintVariableId>*>>
        foreach_selection(const Template& expression)
        {
            const auto& selection = expression.operands[0];
            if (selection.kind != TemplateKind::Index
                || selection.operands.size() != 2U
                || selection.operands[0].kind != TemplateKind::Name
                || selection.operands[1].kind != TemplateKind::Name) {
                throw std::invalid_argument {
                    "inline foreach requires one named array index"
                };
            }
            const auto* elements = container(selection.operands[0].text);
            if (elements == nullptr) {
                if (deferred_)
                    return std::nullopt;
                throw std::invalid_argument {
                    "inline foreach array '" + selection.operands[0].text
                    + "' has no materialized elements"
                };
            }
            return std::pair { selection.operands[1].text, elements };
        }

        /// `a.size` names the size method of array `a`.
        /// The elements of an array of the calling scope that `node` names
        /// when the randomized object has no array of its name (IEEE
        /// 1800-2017 18.7).
        [[nodiscard]] const Template* inline_elements(const Template& node)
        {
            if (node.kind != TemplateKind::Name)
                return nullptr;
            if (node.role == TemplateRole::inline_elements)
                return &node;
            if (node.operands.size() == 1U
                && node.operands.front().kind == TemplateKind::Name
                && node.operands.front().role == TemplateRole::inline_elements
                && container(node.text) == nullptr && !deferred_
                && !find_optional_template_variable(variables_, node.text))
                return &node.operands.front();
            return nullptr;
        }

        [[nodiscard]] std::optional<Template> size_method(
            const Template& expression)
        {
            constexpr std::string_view suffix = ".size";
            if (!expression.text.ends_with(suffix)
                || find_optional_template_variable(variables_, expression.text))
                return std::nullopt;
            const auto array = expression.text.substr(
                0, expression.text.size() - suffix.size());
            const bool sized = container(array) != nullptr || deferred_;
            if (!sized)
                return std::nullopt;
            Template method;
            method.kind = TemplateKind::Method;
            method.text = ".size";
            Template name;
            name.kind = TemplateKind::Name;
            name.text = array;
            method.operands.push_back(std::move(name));
            return method;
        }

        [[nodiscard]] std::optional<SystemVerilogConstraintExpressionId>
        lower_method(const Template& expression)
        {
            const auto& method = expression.text;
            if (method == ".size" && !expression.operands.empty()
                && expression.operands.size() <= 2U
                && expression.operands[0].kind == TemplateKind::Name) {
                if (const auto* elements
                    = container(expression.operands[0].text)) {
                    return builder_.constant(PackedLogic4::from_aval_bval(
                                                 32, elements->size(), 0),
                        index_profile());
                }
                if (const auto* values
                    = inline_elements(expression.operands[0])) {
                    return builder_.constant(values->constant,
                        index_profile());
                }
                // While sizes are solved, a random array's size is a
                // variable (IEEE 1800-2017 18.4).
                const auto size = find_optional_template_variable(variables_,
                    expression.operands[0].text + ".size()");
                // An array of the calling scope passes its size.
                if (!size && expression.operands.size() == 2U)
                    return lower(expression.operands[1]);
                if (!size) {
                    throw std::invalid_argument {
                        "inline constraint array '"
                        + expression.operands[0].text + "' has no size"
                    };
                }
                use(*size);
                return builder_.variable(
                    *size, solver_.variables()[*size].profile);
            }
            if ((method == ".sum" || method == ".product" || method == ".and"
                    || method == ".or" || method == ".xor")
                && !expression.operands.empty()
                && expression.operands.size() <= 3U
                && expression.operands[0].kind == TemplateKind::Name) {
                // Array reductions, optionally through a with-clause (IEEE
                // 1800-2017 7.12.3, 18.5.8.2).
                const auto* elements = container(expression.operands[0].text);
                if (elements == nullptr) {
                    if (deferred_)
                        return std::nullopt;
                    throw std::invalid_argument {
                        "inline constraint array '"
                        + expression.operands[0].text
                        + "' has no element solver variables"
                    };
                }
                const auto profile = element_profile(*elements);
                const auto* with = expression.operands.size() >= 2U
                    ? &expression.operands.back() : nullptr;
                const std::string item = expression.operands.size() == 3U
                    ? expression.operands[1].text : std::string { "item" };
                const auto operation = method == ".sum" ? Operator::Add
                    : method == ".product"              ? Operator::Multiply
                    : method == ".and"                  ? Operator::BitwiseAnd
                    : method == ".or"                   ? Operator::BitwiseOr
                                                        : Operator::BitwiseXor;
                std::optional<SystemVerilogConstraintExpressionId> result;
                for (std::size_t index = 0; index < elements->size(); ++index) {
                    std::optional<SystemVerilogConstraintExpressionId> value;
                    if (with != nullptr) {
                        iterators_.push_back(
                            { item, index, (*elements)[index], true });
                        value = lower(*with);
                        iterators_.pop_back();
                        if (!value)
                            return std::nullopt;
                    } else {
                        use((*elements)[index]);
                        value = builder_.variable((*elements)[index], profile);
                    }
                    result = result
                        ? builder_.binary(operation, *result, *value) : *value;
                }
                if (result)
                    return result;
                PackedLogic4 identity(profile.width,
                    operation == Operator::BitwiseAnd ? Logic4::one
                                                      : Logic4::zero);
                if (operation == Operator::Multiply)
                    identity.set(0, Logic4::one);
                return builder_.constant(std::move(identity), profile);
            }
            // A cast (IEEE 1800-2023 6.24.1): a signedness cast, with the
            // width of a resolved typedef beside it; an integral built-in
            // type; or a size.
            if (expression.cast_target != support::SystemVerilogCastTarget::none
                && expression.operands.size() == 1U) {
                const auto operand = lower(expression.operands[0]);
                if (!operand)
                    return std::nullopt;
                if (const auto result = builder_.cast(expression.cast_target,
                        support::SystemVerilogBuiltinType::none,
                        expression.cast_width, *operand))
                    return result;
                throw std::invalid_argument {
                    "unsupported inline constraint cast"
                };
            }
            if (expression.system_tf != support::SystemTf::none) {
                std::vector<SystemVerilogConstraintExpressionId> arguments;
                for (const auto& argument : expression.operands) {
                    const auto value = lower(argument);
                    if (!value)
                        return std::nullopt;
                    arguments.push_back(*value);
                }
                if (const auto result = builder_.system_function(
                        expression.system_tf, arguments))
                    return result;
            }
            throw std::invalid_argument {
                "unsupported inline constraint method '" + method + "'"
            };
        }

        [[nodiscard]] bool leaf(const Template& body,
            std::vector<Clause>& clauses, const bool soft)
        {
            return leaf([&] { return lower(body); }, clauses, soft);
        }

        // One clause from the expression `body` builds, under the active
        // guards.
        template <typename Body>
        [[nodiscard]] bool leaf(const Body& body,
            std::vector<Clause>& clauses, const bool soft)
        {
            builder_ = { };
            dependencies_.clear();
            deferred_ = false;
            auto root = body();
            for (auto guard = guards_.rbegin(); root && guard != guards_.rend();
                 ++guard) {
                auto condition = lower(*guard->condition);
                if (!condition) {
                    root.reset();
                    break;
                }
                if (!guard->holds) {
                    condition = builder_.unary(Operator::LogicalNot, *condition);
                }
                root = builder_.implication(*condition, *root);
            }
            if (!root) {
                if (deferred_)
                    return true;
                throw std::invalid_argument {
                    "inline constraint could not be lowered"
                };
            }
            clauses.push_back({ std::move(builder_).finish(*root),
                dependencies_, soft });
            builder_ = { };
            return true;
        }

        void split(const Template& expression, std::vector<Clause>& clauses,
            const bool soft)
        {
            if (expression.kind == TemplateKind::Block) {
                for (const auto& item : expression.operands)
                    split(item, clauses, soft);
                return;
            }
            if (expression.kind == TemplateKind::Soft
                && expression.operands.size() == 1U) {
                split(expression.operands.front(), clauses, true);
                return;
            }
            if (expression.kind == TemplateKind::Implication
                && expression.operands.size() == 2U) {
                guards_.push_back({ &expression.operands[0], true });
                split(expression.operands[1], clauses, soft);
                guards_.pop_back();
                return;
            }
            if (expression.kind == TemplateKind::ConditionalConstraint
                && (expression.operands.size() == 2U
                    || expression.operands.size() == 3U)) {
                guards_.push_back({ &expression.operands[0], true });
                split(expression.operands[1], clauses, soft);
                guards_.pop_back();
                if (expression.operands.size() == 3U) {
                    guards_.push_back({ &expression.operands[0], false });
                    split(expression.operands[2], clauses, soft);
                    guards_.pop_back();
                }
                return;
            }
            // Each pair of the unique items differs, one clause per pair
            // (IEEE 1800-2017 18.5.5).
            if (expression.kind == TemplateKind::Unique) {
                struct Item {
                    const Template* expression { };
                    std::optional<SystemVerilogConstraintVariableId> element;
                };
                std::vector<Item> items;
                for (const auto& item : expression.operands) {
                    if (item.kind != TemplateKind::Name
                        && item.kind != TemplateKind::Index) {
                        throw std::invalid_argument {
                            "inline unique constraint items must be named variables"
                        };
                    }
                    if (const auto* elements = item.kind == TemplateKind::Name
                            ? container(item.text) : nullptr) {
                        for (const auto element : *elements) {
                            items.push_back({ nullptr, element });
                        }
                        continue;
                    }
                    items.push_back({ &item, std::nullopt });
                }
                const auto value = [&](const Item& item)
                    -> std::optional<SystemVerilogConstraintExpressionId> {
                    if (item.element) {
                        use(*item.element);
                        return builder_.variable(*item.element,
                            solver_.variables()[*item.element].profile);
                    }
                    return lower(*item.expression);
                };
                for (std::size_t left = 0; left < items.size(); ++left) {
                    for (std::size_t right = left + 1U; right < items.size();
                         ++right) {
                        (void)leaf([&]()
                                -> std::optional<
                                    SystemVerilogConstraintExpressionId> {
                            const auto first = value(items[left]);
                            if (!first)
                                return std::nullopt;
                            const auto second = value(items[right]);
                            if (!second)
                                return std::nullopt;
                            return builder_.binary(
                                Operator::NotEqual, *first, *second);
                        }, clauses, soft);
                    }
                }
                return;
            }
            if (expression.kind == TemplateKind::Foreach
                && expression.operands.size() == 2U) {
                deferred_ = false;
                const auto selection = foreach_selection(expression);
                if (!selection)
                    return;
                for (std::size_t index = 0;
                     index < selection->second->size(); ++index) {
                    iterators_.push_back({ selection->first, index,
                        (*selection->second)[index], false });
                    split(expression.operands[1], clauses, soft);
                    iterators_.pop_back();
                }
                return;
            }
            (void)leaf(expression, clauses, soft);
        }

        const SystemVerilogConstraintSolver& solver_;
        const SystemVerilogConstraintVariables& variables_;
        SystemVerilogConstraintExpressionBuilder builder_;
        std::vector<SystemVerilogConstraintVariableId> dependencies_;
        std::vector<Iterator> iterators_;
        std::vector<Guard> guards_;
        std::map<std::string, std::vector<SystemVerilogConstraintVariableId>,
            std::less<>>
            containers_;
        bool deferred_ { };
    };

    [[nodiscard]] SystemVerilogConstraintDistribution
    template_distribution(
        const Template& expression,
        const SystemVerilogConstraintSolver& solver,
        const SystemVerilogConstraintVariables& variables,
        const std::string_view identity)
    {
        if (expression.kind != TemplateKind::Distribution
            || expression.operands.size() < 2U
            || expression.operands.front().kind != TemplateKind::Name) {
            throw std::invalid_argument {
                "inline distribution requires a named variable and entries"
            };
        }
        SystemVerilogConstraintDistribution result;
        result.canonical_identity = std::string { identity };
        result.variable = find_template_variable(
            variables, expression.operands.front().text);
        if (result.variable >= solver.variables().size()) {
            throw std::invalid_argument {
                "inline distribution variable id is outside the solver"
            };
        }
        for (const auto& item : expression.operands | std::views::drop(1)) {
            if (item.kind != TemplateKind::DistributionItem
                || item.operands.size() != 2U) {
                throw std::invalid_argument {
                    "inline distribution has an invalid weighted item"
                };
            }
            // The item is compared with the variable as in `inside`.
            Template membership;
            membership.kind = TemplateKind::InsideSet;
            membership.operands = { expression.operands.front(),
                item.operands[0] };
            InlineTemplateLowerer lowerer { solver, variables };
            const auto weight = lowerer.constant_value(item.operands[1]);
            if (!weight || *weight < 0) {
                throw std::invalid_argument {
                    "inline distribution weight must be a constant that is "
                    "not negative"
                };
            }
            std::vector<InlineTemplateLowerer::Clause> clauses;
            lowerer.lower_clauses(membership, clauses);
            auto entries = clauses.size() != 1U
                ? std::nullopt
                : systemverilog_constraint_distribution_entries(
                    clauses.front().expression, result.variable,
                    solver.variables(),
                    static_cast<std::uint64_t>(*weight),
                    item.weight_kind);
            if (!entries) {
                throw std::invalid_argument {
                    "inline distribution choices must be constant values or ranges"
                };
            }
            std::ranges::move(*entries, std::back_inserter(result.entries));
        }
        return result;
    }

    [[nodiscard]] std::vector<SystemVerilogConstraintVariableId>
    template_solve_list(
        const Template& expression,
        const SystemVerilogConstraintVariables& variables)
    {
        if (expression.kind != TemplateKind::SolveList) {
            throw std::invalid_argument {
                "inline solve-before operand is not a solve list"
            };
        }
        std::vector<SystemVerilogConstraintVariableId> result;
        result.reserve(expression.operands.size());
        for (const auto& operand : expression.operands) {
            if (operand.kind != TemplateKind::Name) {
                throw std::invalid_argument {
                    "inline solve-before list requires named variables"
                };
            }
            result.push_back(find_template_variable(variables, operand.text));
        }
        return result;
    }

} // namespace

void configure_systemverilog_inline_constraints(
    SystemVerilogConstraintSolver& solver,
    const SystemVerilogConstraintVariables& variables,
    const std::span<const SystemVerilogConstraintTemplate> expressions,
    const std::string_view identity_prefix)
{
    if (identity_prefix.empty()) {
        throw std::invalid_argument {
            "inline constraint identity prefix must not be empty"
        };
    }
    for (std::size_t index = 0; index < expressions.size(); ++index) {
        const auto& expression = expressions[index];
        const auto identity = std::string { identity_prefix } + "::"
            + std::to_string(index);
        if (expression.kind == TemplateKind::Distribution) {
            solver.add_distribution(template_distribution(
                expression, solver, variables, identity));
            continue;
        }
        if (expression.kind == TemplateKind::SolveBefore) {
            if (expression.operands.size() != 2U) {
                throw std::invalid_argument {
                    "inline solve-before requires two variable lists"
                };
            }
            const auto earlier = template_solve_list(
                expression.operands[0], variables);
            const auto later = template_solve_list(
                expression.operands[1], variables);
            for (const auto left : earlier) {
                for (const auto right : later) {
                    solver.add_solve_before(left, right);
                }
            }
            continue;
        }
        InlineTemplateLowerer lowerer { solver, variables };
        std::vector<InlineTemplateLowerer::Clause> clauses;
        lowerer.lower_clauses(expression, clauses);
        for (std::size_t part = 0; part < clauses.size(); ++part) {
            auto clause = systemverilog_constraint_expression_clause(
                part == 0U ? identity : identity + "::" + std::to_string(part),
                std::move(clauses[part].dependencies),
                std::move(clauses[part].expression));
            clause.soft = clauses[part].soft;
            solver.add_clause(std::move(clause));
        }
    }
}

} // namespace fsim::runtime
